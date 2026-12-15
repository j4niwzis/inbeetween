// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.frame;
import std;
export import inbetween.snapshot;
export import inbetween.arena;
import inbetween.workers;

export namespace ib {
template <class Sources, class... Ops> class FrameGraph;
template <class... Source, class... Ops> class FrameGraph<Inputs<Source...>, Ops...> {
  using Plan = graph::FramePlan<Inputs<Source...>, Ops...>;
  static constexpr auto n = Plan::count, inputs = Plan::sources;
  static constexpr auto indices = std::views::iota(std::size_t{}, n);
  static constexpr auto& placement = Plan::placement;
  static constexpr auto& edges = Plan::layout.edges;
  using Arena = graph::OutputArena<Plan>;

  struct Row {
    Arena* arena{};
    std::size_t index{};
    std::tuple<typename Source::Value...> values;
    std::array<std::uint64_t, n> revisions{};
    std::array<bool, n> needed{};
    template <std::size_t I> auto& read() {
      if constexpr (I < inputs)
        return std::get<I>(values);
      else
        return arena->template output<I - inputs>(index);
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
      const auto& retained = arena->layout().retained;
      needed.fill(false);
      for (auto i : Plan::layout.order) {
        bool dirty = cold;
        for (auto j : std::views::iota(std::size_t{}, inputs + n))
          dirty |= edges[i][j] && changed[j];
        changed[inputs + i] = dirty;
        needed[i] = dirty && retained[i];
      }
      // A clean transient may have been overwritten. Regenerate it only
      // if a consumer will run. Clean retained parents stop this walk.
      for (auto i : Plan::layout.order | std::views::reverse)
        if (needed[i])
          for (auto j : indices)
            if (edges[i][inputs + j] && !retained[j])
              needed[j] = true;
    }
  };
  struct Task {
    Row* row;
    std::size_t node;
  };
  // Workers borrow the execution state. Moving a viewport must preserve its address.
  struct Execution {
    OutputBudget budget;
    std::unique_ptr<Arena> arena;
    std::vector<std::unique_ptr<Row>> rows;
    std::vector<Task> tasks;
    bool valid{};
    std::size_t parallel_from;
    graph::Workers<Execution> workers;
    Execution(OutputBudget limit, std::size_t width, std::size_t threshold)
        : budget(limit), parallel_from(threshold), workers(*this, width) {}
    void run_task(std::size_t i) { tasks[i].row->dispatch(tasks[i].node); }
  };
  std::unique_ptr<Execution> state_;

  void batch(std::size_t first, std::size_t active) {
    for (auto wave : std::views::iota(std::size_t{}, placement.waves)) {
      state_->tasks.clear();
      for (auto row : std::views::iota(first, first + active))
        for (auto i : indices)
          if (placement.level[i] == wave && state_->rows[row]->needed[i])
            state_->tasks.push_back({state_->rows[row].get(), i});
      if (state_->tasks.size() < state_->parallel_from) {
        for (auto task : state_->tasks)
          task.row->dispatch(task.node);
      } else {
        state_->workers.run(state_->tasks.size());
      }
      state_->arena->retire(wave, active);
    }
  }
  void run(std::size_t count, auto&& bind) {
    // Reject an impossible resize before invalidating a completed frame.
    auto memory = graph::fit<Plan>(count, state_->budget);
    auto& arena = state_->arena;
    const bool cold = !state_->valid || count != state_->rows.size();
    state_->valid = false;
    if (cold) {
      // Free the old output allocation before resizing.
      arena.reset();
      arena = std::make_unique<Arena>(memory);
      state_->rows.resize(count);
    }
    try {
      for (auto i : std::views::iota(std::size_t{}, count)) {
        auto& row = state_->rows[i];
        if (!row)
          row = std::make_unique<Row>();
        row->arena = arena.get();
        row->index = i;
        row->prepare(bind(i), cold);
      }
      if (count) {
        const auto batches = 1 + (count - 1) / memory.batch;
        for (auto i : std::views::iota(std::size_t{}, batches)) {
          const auto first = i * memory.batch;
          batch(first, std::min(memory.batch, count - first));
        }
      }
    } catch (...) {
      // Workers drain before rethrowing. Destroy live scratch objects even
      // if their planned last read was skipped.
      arena.reset();
      throw;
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
      : FrameGraph(OutputBudget{}, workers, parallel_from) {}
  explicit FrameGraph(OutputBudget budget, std::size_t workers = 1, std::size_t parallel_from = 2)
      : state_(std::make_unique<Execution>(budget, workers, parallel_from)) {}
  static constexpr OutputMemory plan_memory(std::size_t count, OutputBudget budget = {}) {
    return graph::fit<Plan>(count, budget);
  }
  OutputMemory memory() const { return state_->arena ? state_->arena->memory() : OutputMemory{}; }
  template <auto Id> bool retained() const { return state_->arena && state_->arena->layout().retained[node<Id>()]; }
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
      return checked(row).arena->template retained<i>(row);
    }
  }
  template <auto Id> auto revision(std::size_t row = 0) const { return checked(row).revisions[node<Id>()]; }
};
} // namespace ib
