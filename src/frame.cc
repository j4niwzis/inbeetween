// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.frame;
import std;
export import inbetween.snapshot;
export import inbetween.lifetime;
import inbetween.workers;

export namespace ib {
template <class Sources, class... Ops> class FrameGraph;
template <class... Source, class... Ops> class FrameGraph<Inputs<Source...>, Ops...> {
  using Plan = graph::FramePlan<Inputs<Source...>, Ops...>;
  static constexpr auto n = Plan::count, inputs = Plan::sources;
  static constexpr auto indices = std::views::iota(std::size_t{}, n);
  static constexpr auto& placement = Plan::placement;
  static constexpr auto& edges = Plan::layout.edges;
  template <std::size_t I> struct Empty {};
  template <std::size_t I> using Operation = Ops...[I];
  template <std::size_t I>
  using Slot = std::conditional_t<placement.storage[I] == I, typename Operation<I>::Output::Value, Empty<I>>;
  template <std::size_t... I> static auto arena(std::index_sequence<I...>) -> std::tuple<Slot<I>...>;

  struct Row {
    std::tuple<typename Source::Value...> values;
    decltype(arena(std::index_sequence_for<Ops...>{})) outputs;
    std::array<std::uint64_t, n> revisions{};
    std::array<bool, n> needed{};
    template <std::size_t I> auto& read() {
      if constexpr (I < inputs)
        return std::get<I>(values);
      else
        return std::get<placement.storage[I - inputs]>(outputs);
    }
    template <class Op, class... In> void invoke(Inputs<In...>) {
      Op::run(read<Plan::template slot<typename Op::Output>>(), In{read<Plan::template slot<In>>()}...);
    }
    template <std::size_t I> void execute() {
      using Op = Ops...[I];
      invoke<Op>(typename Op::Dependencies{});
      ++revisions[I];
    }
    void dispatch(std::size_t node) {
      [&]<std::size_t... I>(std::index_sequence<I...>) {
        static_cast<void>(((node == I && (execute<I>(), true)) || ...));
      }(std::index_sequence_for<Ops...>{});
    }

    void prepare(auto&& next, bool cold) {
      std::array<bool, inputs + n> changed{};
      [&]<std::size_t... I>(std::index_sequence<I...>) {
        auto update = [&]<std::size_t J>() {
          auto& current = std::get<J>(values);
          if (cold || current != std::get<J>(next)) {
            current = std::get<J>(std::forward<decltype(next)>(next));
            changed[J] = true;
          }
        };
        (update.template operator()<I>(), ...);
      }(std::index_sequence_for<Source...>{});
      needed.fill(false);
      for (auto i : Plan::layout.order) {
        bool dirty = cold;
        for (auto j : std::views::iota(std::size_t{}, inputs + n))
          dirty |= edges[i][j] && changed[j];
        changed[inputs + i] = dirty;
        needed[i] = dirty && placement.retained[i];
      }
      // A clean transient may have been overwritten. Regenerate it only
      // if a consumer will run. Clean retained parents stop this walk.
      for (auto i : Plan::layout.order | std::views::reverse)
        if (needed[i])
          for (auto j : indices)
            if (edges[i][inputs + j] && !placement.retained[j])
              needed[j] = true;
    }
  };
  struct Task {
    Row* row;
    std::size_t node;
  };
  // Workers borrow the execution state. Moving a viewport must preserve its address.
  struct Execution {
    std::vector<std::unique_ptr<Row>> rows;
    std::vector<Task> tasks;
    bool valid{};
    std::size_t parallel_from;
    graph::Workers<Execution> workers;
    Execution(std::size_t width, std::size_t threshold) : parallel_from(threshold), workers(*this, width) {}
    void run_task(std::size_t i) { tasks[i].row->dispatch(tasks[i].node); }
  };
  std::unique_ptr<Execution> state_;

  void run(std::size_t count, auto&& bind) {
    const auto old_count = state_->rows.size();
    const bool cold = !std::exchange(state_->valid, false);
    state_->rows.resize(count);
    for (auto i : std::views::iota(std::size_t{}, count)) {
      if (!state_->rows[i])
        state_->rows[i] = std::make_unique<Row>();
      state_->rows[i]->prepare(bind(i), cold || i >= old_count);
    }
    for (auto wave : std::views::iota(std::size_t{}, placement.waves)) {
      state_->tasks.clear();
      for (const auto& row : state_->rows)
        for (auto i : indices)
          if (placement.level[i] == wave && row->needed[i])
            state_->tasks.push_back({row.get(), i});
      if (state_->tasks.size() < state_->parallel_from) {
        for (auto task : state_->tasks)
          task.row->dispatch(task.node);
      } else {
        state_->workers.run(state_->tasks.size());
      }
    }
    state_->valid = true;
  }
  template <auto Id> static consteval auto node() {
    constexpr auto slot = Plan::template index<Key<Id>>();
    static_assert(slot >= inputs && slot < inputs + n, "Expected an output port");
    return slot - inputs;
  }
  const Row& checked(std::size_t row) const {
    if (!state_->valid)
      throw std::logic_error("No complete frame");
    return *state_->rows.at(row);
  }

 public:
  static constexpr auto& layout = placement;
  FrameGraph() : FrameGraph(1) {}
  explicit FrameGraph(std::size_t workers, std::size_t parallel_from = 2)
      : state_(std::make_unique<Execution>(workers, parallel_from)) {}
  void evaluate(Source... source) {
    run(1, [&](std::size_t) { return std::tie(source.value...); });
  }
  template <class State, class Size, class Bind> void evaluate(SnapshotHandle<State> frame, Size count, Bind bind) {
    run(count(frame.get()), [&](std::size_t i) { return bind(frame.get(), i); });
  }
  template <auto Id> const auto& get(std::size_t row = 0) const {
    constexpr auto slot = Plan::template index<Key<Id>>();
    if constexpr (slot < inputs)
      return std::get<slot>(checked(row).values);
    else {
      constexpr auto i = node<Id>();
      static_assert(placement.retained[i], "Retain this output before reading it outside the graph");
      return std::get<i>(checked(row).outputs);
    }
  }
  template <auto Id> auto revision(std::size_t row = 0) const { return checked(row).revisions[node<Id>()]; }
};
} // namespace ib
