// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.simulation;

namespace {
using namespace ib;
void check(bool valid, std::source_location at = std::source_location::current()) {
  if (!valid)
    throw std::runtime_error(std::format("Simulation check failed at line {}", at.line()));
}

enum class Id { anchor, spring, observer };
using enum Id;
struct Motion {
  double position{}, velocity{};
  bool operator==(const Motion&) const = default;
};
struct Observation {
  double sum{};
  std::int64_t count{};
  bool operator==(const Observation&) const = default;
};
double move_anchor(Step step, Previous<anchor, double> old) {
  check(step.seconds_per_step == Rational(1, 120));
  check(old.value == (step.time.seconds - step.seconds_per_step).value());
  return step.time.seconds.value();
}
Motion integrate(Step step, Previous<spring, Motion> old, Held<anchor, double> target) {
  check(target.time == step_time({step.index.value / 2}, Rate(120)));
  check(target.value == target.time.seconds.value());
  const double dt = step.seconds_per_step.value();
  auto m = old.value;
  m.velocity += dt * (80 * (target.value - m.position) - 6 * m.velocity);
  m.position += dt * m.velocity;
  return m;
}
Observation observe(Step step, Previous<observer, Observation> old, Held<spring, Motion> input) {
  check(step.index.value == old.value.count + 1);
  check(input.time == step_time({2 * step.index.value / 3}, Rate(240)));
  return {old.value.sum + input.value.position, step.index.value};
}
Observation fail(Step step, Previous<observer, Observation> old, Held<spring, Motion> input) {
  if (step.index.value == 3)
    throw std::domain_error("Failure after both upstream updates");
  return observe(step, old, input);
}
template <auto& Observe> auto setup() {
  // Reverse declaration order forces the graph to choose the correct tie order.
  return Simulation(Group<observer, Observe>{Rate(360), {}}, Group<spring, integrate>{Rate(240), {}},
                    Group<anchor, move_anchor>{Rate(120), 0.});
}

double feedback(Step, Previous<anchor, double>, Held<spring, Motion>) {
  return 0.;
}
using Cycle = graph::Plan<Inputs<>, Group<anchor, feedback>, Group<spring, integrate>>;
static_assert(Cycle::layout.status == graph::Error::cycle);
using Missing = graph::Plan<Inputs<>, Group<spring, integrate>>;
static_assert(Missing::layout.status == graph::Error::missing_input);

void play() {
  auto skipped = setup<observe>();
  auto initial = skipped.acquire();
  auto end = skipped.advance_to({Rational(1)});
  // 240 + 360 ticks, with 120 shared boundaries that also include the anchor.
  check(end.revision() == 480);
  check(initial.revision() == 0 && initial.get().get<spring>() == Motion{});
  check(end.get().index<anchor>().value == 120);
  check(end.get().index<spring>().value == 240);
  check(end.get().index<observer>().value == 360);
  check(end.get().get<anchor>() == 1.);
  check(end.get().get<spring>().position > 0.);
  check(skipped.advance_to({Rational(1)}).revision() == end.revision());

  for (int hz : {24, 60, 144}) {
    auto run = setup<observe>();
    for (int i : std::views::iota(1, hz + 1)) {
      auto frame = run.advance_to(frame_time({i}, Rate(hz)));
      check(frame.get().index<anchor>().value == 120 * i / hz);
      check(frame.get().index<spring>().value == 240 * i / hz);
      check(frame.get().index<observer>().value == 360 * i / hz);
      if (12 * i % hz == 0) {
        auto direct = setup<observe>();
        auto same = direct.advance_to(frame_time({i}, Rate(hz)));
        check(frame.revision() == same.revision() && frame.get().values == same.get().values);
      }
    }
    auto final = run.acquire();
    check(final.get().values == end.get().values);
  }
  try {
    (void)skipped.advance_to({});
    check(false);
  } catch (const std::invalid_argument&) {
  }
  check(skipped.acquire().revision() == end.revision());
}

std::int64_t tick(Step step, Previous<anchor, std::int64_t> old) noexcept {
  return old.value + 1;
}
void fractional() {
  Simulation run(Group<anchor, tick>{Rate(24000, 1001), 0});
  auto first = run.advance_to({Rational(1)});
  check(first.get().get<anchor>() == 23);
  check(first.get().time.seconds == Rational(23 * 1001, 24000));
  auto between = run.advance_to({Rational(10009, 10000)});
  check(&first.get() == &between.get());
  auto boundary = run.advance_to({Rational(1001, 1000)});
  check(boundary.get().get<anchor>() == 24);
  check(boundary.get().time.seconds == Rational(1001, 1000));
}

void rollback() {
  auto run = setup<fail>();
  auto before = run.advance_to({Rational(2, 360)});
  for (int attempt : std::views::iota(0, 2)) {
    try {
      (void)run.advance_to({Rational(1 + attempt)});
      check(false);
    } catch (const std::domain_error&) {
    }
    auto after = run.acquire();
    check(&after.get() == &before.get());
    check(after.get().index<anchor>().value == 0);
    check(after.get().index<spring>().value == 1);
    check(after.get().index<observer>().value == 2);
  }
}
} // namespace
int main() {
  fractional();
  play();
  rollback();
  std::puts("120/240/360 Hz, 480 atomic instants, display skips, cycle detection and rollback OK");
}
