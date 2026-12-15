// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.arena;

import std;
export import inbetween.lifetime;

export namespace ib {
struct OutputMemory {
  CacheMode mode{};
  std::size_t rows{}, batch{}, resident_bytes{}, scratch_bytes{};
  constexpr std::size_t bytes() const { return resident_bytes + scratch_bytes; }
};

namespace graph {
template <class Plan> constexpr auto& placement_of(CacheMode mode) {
  switch (mode) {
  case CacheMode::normal:
    return Plan::placement;
  case CacheMode::preferred:
    return Plan::preferred;
  case CacheMode::required:
    return Plan::required;
  }
  throw std::invalid_argument("Invalid cache policy");
}

template <class Plan> constexpr OutputMemory fit(std::size_t rows, OutputBudget budget) {
  if (!rows)
    return {};
  for (auto mode : {CacheMode::normal, CacheMode::preferred, CacheMode::required}) {
    const auto& layout = placement_of<Plan>(mode);
    if (layout.permanent && rows > budget.bytes / layout.permanent)
      continue;
    // Align the first scratch lane once, not every retained row.
    const auto resident = rows * layout.permanent;
    const auto alignment = layout.scratch_alignment;
    const auto pad = (alignment - resident % alignment) % alignment;
    if (pad > budget.bytes - resident)
      continue;
    const auto fixed = resident + pad;
    const auto batch = layout.scratch ? std::min(rows, (budget.bytes - fixed) / layout.scratch) : rows;
    if (batch)
      return {mode, rows, batch, fixed, batch * layout.scratch};
  }
  throw std::length_error("Output budget cannot fit all retained rows and one scratch lane");
}

// A single aligned allocation holds persistent outputs and a bounded set
// of scratch lanes. Metadata and allocations owned by nodes are separate.
template <class Plan> class OutputArena {
  static constexpr auto n = Plan::count;
  // Reuse the port tuple. Clang 22 crashed during code generation for an
  // imported arm graph when the arena deduced references from a second type pack.
  template <std::size_t I> using Element = std::tuple_element_t<Plan::sources + I, typename Plan::Values>;
  using Cells = std::array<void*, n>;
  OutputMemory memory_;
  const Placement<n>& layout_;
  std::vector<Cells> resident_, scratch_;
  std::byte* base_;

  template <std::size_t I> static void destroy(Cells& cells) {
    if (auto p = std::exchange(cells[I], nullptr))
      std::destroy_at(static_cast<Element<I>*>(p));
  }
  static void clear(Cells& cells) {
    [&]<std::size_t... I>(std::index_sequence<I...>) { (destroy<I>(cells), ...); }(std::make_index_sequence<n>{});
  }

 public:
  explicit OutputArena(OutputMemory memory)
      : memory_(memory), layout_(placement_of<Plan>(memory.mode)), resident_(memory.rows),
        scratch_(memory.scratch_bytes ? memory.batch : 0),
        base_(memory.bytes() ? static_cast<std::byte*>(
                                   std::pmr::new_delete_resource()->allocate(memory.bytes(), layout_.alignment))
                             : nullptr) {}
  OutputArena(const OutputArena&) = delete;
  ~OutputArena() {
    for (auto& row : resident_)
      clear(row);
    for (auto& lane : scratch_)
      clear(lane);
    if (base_)
      std::pmr::new_delete_resource()->deallocate(base_, memory_.bytes(), layout_.alignment);
  }
  const auto& layout() const { return layout_; }
  const auto& memory() const { return memory_; }

  template <std::size_t I> Element<I>& output(std::size_t row) {
    using Value = Element<I>;
    const auto slot = layout_.storage[I];
    const auto lane = row % memory_.batch;
    auto& cells = layout_.retained[I] ? resident_[row] : scratch_[lane];
    auto& ptr = cells[layout_.mixed[slot] ? I : slot];
    if (!ptr) {
      const auto start =
          layout_.retained[I] ? row * layout_.permanent : memory_.resident_bytes + lane * layout_.scratch;
      void* address = base_ + start + layout_.offset[I];
      ptr = std::construct_at(static_cast<Value*>(address));
    }
    return *static_cast<Value*>(ptr);
  }
  template <std::size_t I> const Element<I>& retained(std::size_t row) const {
    if (!layout_.retained[I])
      throw std::logic_error("Cache unavailable under this output budget");
    return *static_cast<const Element<I>*>(resident_[row][I]);
  }

  // Only slots shared by different types need destruction at a wave
  // boundary. A homogeneous slot keeps its object and allocation capacity.
  void retire(std::size_t wave, std::size_t active) {
    [&]<std::size_t... I>(std::index_sequence<I...>) {
      auto release = [&]<std::size_t J>() {
        if (layout_.mixed[layout_.storage[J]] && layout_.last_read[J] == wave)
          for (auto& lane : scratch_ | std::views::take(active))
            destroy<J>(lane);
      };
      (release.template operator()<I>(), ...);
    }(std::make_index_sequence<n>{});
  }
};
} // namespace graph
} // namespace ib
