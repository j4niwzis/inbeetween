// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.lifetime;

import std;
export import inbetween.graph;

export namespace ib {
enum class Lifetime { automatic, retain, prefer_cache, prefer_recompute, transient };
template <class Op, Lifetime Policy = Lifetime::automatic, bool Exclusive = false> struct Store : Op {
  static constexpr auto policy = Policy;
  static constexpr bool exclusive = Exclusive;
};

enum class CacheMode { normal, preferred, required };
struct OutputBudget {
  std::size_t bytes = std::numeric_limits<std::size_t>::max();
};

namespace graph {
template <std::size_t N> struct Placement {
  std::array<std::size_t, N> level{}, last_read{}, storage{};
  std::array<bool, N> retained{};
  std::array<std::size_t, N> offset{};
  std::array<bool, N> mixed{};
  std::size_t waves{}, slots{}, permanent{}, scratch{}, alignment{1}, resident_alignment{1}, scratch_alignment{1};
};

// The scheduler joins a whole wave before starting the next one. Independent
// operations in one wave must never overlap in storage, even with one worker.
template <class Sources, class... Ops> struct FramePlan : Plan<Sources, Ops...> {
  using Base = Plan<Sources, Ops...>;
  static_assert(Base::layout.status == Error::none, "Invalid dependency graph");
  static constexpr auto n = Base::count;
  template <class Op> static consteval auto policy() {
    if constexpr (requires { Op::policy; })
      return Op::policy;
    return Lifetime::automatic;
  }
  template <class Op> static consteval bool exclusive() {
    if constexpr (requires { Op::exclusive; })
      return Op::exclusive;
    return false;
  }
  template <class Op> static consteval auto compatible() {
    return std::array<bool, n>{std::same_as<typename Op::Output::Value, typename Ops::Output::Value>...};
  }
  static consteval auto place(CacheMode mode) {
    Placement<n> result;
    constexpr auto indices = std::views::iota(std::size_t{}, n);
    constexpr std::array<Lifetime, n> policies{policy<Ops>()...};
    constexpr std::array<bool, n> separate{exclusive<Ops>()...};
    constexpr std::array<std::array<bool, n>, n> matches{compatible<Ops>()...};
    constexpr std::array<std::size_t, n> sizes{sizeof(typename Ops::Output::Value)...};
    constexpr std::array<std::size_t, n> alignments{alignof(typename Ops::Output::Value)...};
    std::array<std::size_t, n> readers{}, free_after{}, capacity{}, align{};
    for (auto i : Base::layout.order) {
      auto& level = result.level[i];
      for (auto j : indices)
        if (Base::layout.edges[i][Base::sources + j])
          level = std::max(level, result.level[j] + 1);
      result.last_read[i] = level;
      result.waves = std::max(result.waves, level + 1);
      for (auto j : indices)
        if (Base::layout.edges[i][Base::sources + j]) {
          ++readers[j];
          result.last_read[j] = std::max(result.last_read[j], level);
        }
    }
    for (auto i : indices) {
      if (!readers[i] && policies[i] == Lifetime::transient)
        throw "A terminal output must outlive its wave";
      result.retained[i] = !readers[i] || policies[i] == Lifetime::retain ||
                           (mode != CacheMode::required && policies[i] == Lifetime::prefer_cache) ||
                           (mode == CacheMode::normal && policies[i] == Lifetime::automatic && readers[i] > 1);
    }
    // A compatible slot can keep an object alive. For dissimilar types we
    // must end the previous lifetime before constructing its successor.
    for (auto wave : std::views::iota(std::size_t{}, result.waves))
      for (auto i : indices) {
        if (result.level[i] != wave)
          continue;
        auto slot = i;
        if (!result.retained[i] && !separate[i]) {
          auto growth = sizes[i];
          for (auto j : indices) {
            if (result.level[j] >= wave || result.storage[j] != j || separate[j] || result.retained[j] ||
                free_after[j] >= wave)
              continue;
            const auto extra = sizes[i] - std::min(capacity[j], sizes[i]);
            if (extra < growth || (extra == growth && matches[i][j] && !matches[i][slot])) {
              slot = j;
              growth = extra;
            }
          }
        }
        result.storage[i] = slot;
        result.mixed[slot] |= !matches[i][slot];
        capacity[slot] = std::max(capacity[slot], sizes[i]);
        align[slot] = std::max(align[slot], alignments[i]);
        result.alignment = std::max(result.alignment, align[slot]);
        free_after[slot] = result.last_read[i];
        result.slots += slot == i;
      }
    auto round_up = [](std::size_t value, std::size_t alignment) {
      return (value + alignment - 1) / alignment * alignment;
    };
    // Place the most aligned slots first to avoid padding between them.
    for (auto alignment = result.alignment; alignment; alignment /= 2)
      for (auto i : indices)
        if (align[i] == alignment) {
          auto& group = result.retained[i] ? result.resident_alignment : result.scratch_alignment;
          group = std::max(group, alignment);
          auto& cursor = result.retained[i] ? result.permanent : result.scratch;
          result.offset[i] = cursor;
          cursor += round_up(capacity[i], alignment);
        }
    result.permanent = round_up(result.permanent, result.resident_alignment);
    result.scratch = round_up(result.scratch, result.scratch_alignment);
    for (auto i : indices)
      result.offset[i] = result.offset[result.storage[i]];
    return result;
  }
  static constexpr auto placement = place(CacheMode::normal);
  static constexpr auto preferred = place(CacheMode::preferred);
  static constexpr auto required = place(CacheMode::required);
};
} // namespace graph
} // namespace ib
