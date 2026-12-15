// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.simulation;

import std;
export import inbetween.timeline;
export import inbetween.graph;
export import inbetween.snapshot;

export namespace ib {
struct Step {
  SceneTime time;
  StepIndex index;
  Rational seconds_per_step;
};

template <auto Id, class T> struct Previous {
  const T& value;
};

template <auto Id, class T> struct Held {
  using Port = From<Id, T>;
  const T& value;
  SceneTime time;
};

// Only current dependencies participate in the same-instant DAG.
// Previous always refers to this group's own last committed state.
template <auto Id, auto& Advance, class Signature = std::remove_reference_t<decltype(Advance)>> struct Group;

template <auto Id, auto& Advance, class T, class... In> struct Group<Id, Advance, T(Step, Previous<Id, T>, In...)> {
  using Output = From<Id, T>;
  using Dependencies = Inputs<typename In::Port...>;
  Rate rate;
  T initial;

  static T run(Step step, const T& prior, const auto& read) {
    return Advance(step, Previous<Id, T>{prior}, read.template operator()<In>()...);
  }
};

template <auto Id, auto& Advance, class T, class... In>
struct Group<Id, Advance, T(Step, Previous<Id, T>, In...) noexcept>
    : Group<Id, Advance, T(Step, Previous<Id, T>, In...)> {
  using Base = Group<Id, Advance, T(Step, Previous<Id, T>, In...)>;
  Group(Rate rate, T initial) : Base{rate, std::move(initial)} {}
};

template <class... Groups> class Simulation {
  static constexpr auto count = sizeof...(Groups);
  static_assert(count > 0);
  using Plan = graph::Plan<Inputs<>, Groups...>;
  static_assert(Plan::layout.status == graph::Error::none,
                "Invalid same-step dependencies. Inspect Plan::layout.status.");
  struct Clock {
    StepIndex step{};
    SceneTime time{};
  };

 public:
  struct State {
    typename Plan::Values values;
    std::array<Clock, count> clocks{};
    SceneTime time{};

    template <auto Id> const auto& get() const& { return std::get<Plan::template index<Key<Id>>()>(values); }
    template <auto Id> StepIndex index() const {
      constexpr auto slot = Plan::template index<Key<Id>>();
      static_assert(slot < count);
      return clocks[slot].step;
    }
  };

 private:
  const std::array<Rate, count> rates_;
  Publisher<State> state_;
  std::mutex writer_;

  static StepIndex next(StepIndex index) {
    if (index.value == std::numeric_limits<std::int64_t>::max())
      throw std::overflow_error("Simulation step index exhausted");
    return {index.value + 1};
  }

  template <std::size_t I> void run(State& draft, SceneTime instant) const {
    using Op = Groups...[I];
    auto& clock = draft.clocks[I];
    auto step = next(clock.step);
    if (step_time(step, rates_[I]) != instant)
      return;
    auto read = [&]<class Edge>() {
      constexpr auto slot = Plan::template slot<typename Edge::Port>;
      return Edge{std::get<slot>(draft.values), draft.clocks[slot].time};
    };
    auto& value = std::get<I>(draft.values);
    value = Op::run({instant, step, Rational(1) / rates_[I].hz()}, std::as_const(value), read);
    clock = {step, instant};
  }

 public:
  explicit Simulation(Groups... groups) : rates_{groups.rate...}, state_(State{{std::move(groups.initial)...}}) {}

  auto acquire() const { return state_.acquire(); }
  auto advance_to(SceneTime target) {
    std::lock_guard lock(writer_);
    auto current = acquire();
    if (target < current.get().time)
      throw std::invalid_argument("Restore a previous state before advancing backwards");
    while (target > current.get().time) {
      auto times = std::views::iota(std::size_t{}, count) | std::views::transform([&](auto i) {
                     return step_time(next(current.get().clocks[i].step), rates_[i]);
                   });
      const auto instant = std::ranges::min(times);
      if (instant > target)
        break;

      // Readers see one publication per instant. A thrown update discards
      // every candidate at this instant, including upstream results.
      current = state_.modify([&](State& draft) {
        [&]<std::size_t... I>(std::index_sequence<I...>) {
          (run<Plan::layout.order[I]>(draft, instant), ...);
        }(std::index_sequence_for<Groups...>{});
        draft.time = instant;
      });
    }
    return current;
  }
};
} // namespace ib
