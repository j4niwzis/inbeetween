// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.exchange;

namespace {
using namespace ib;
using namespace ib::exchange;
enum class Id { arm, sleeve, hand, group, observer };
using enum Id;
constexpr Rules rules{1.e-11, 64};
constexpr Clock clock_120{Rate(120)};
static_assert(!std::convertible_to<Force, Impulse>);
static_assert(!std::convertible_to<Impulse, Force>);
constexpr Plan<4, 3> graph_test({{{2, 0, 1, false}, {0, 1, 0, false}, {3, 2, 0, false}}}, rules);
static_assert(graph_test.component(3) < graph_test.component(2));
static_assert(graph_test.component(0) == graph_test.component(2));
static_assert(graph_test.component(1) > graph_test.component(0));
static_assert(graph_test.feedback(2) && !graph_test.feedback(1));

void check(bool ok, std::source_location at = std::source_location::current()) {
  if (!ok)
    throw std::runtime_error(std::format("Check failed on line {}", at.line()));
}
void close(double a, double b, std::source_location at = std::source_location::current()) {
  if (!(std::abs(a - b) <= 1.e-10))
    throw std::runtime_error(std::format("Line {} got {} expected {}", at.line(), a, b));
}
void close(Vector a, Vector b, std::source_location at = std::source_location::current()) {
  close(norm(a - b), 0, at);
}
template <class E> void rejects(auto test, std::string_view text) {
  try {
    test();
  } catch (const E& error) {
    check(std::string_view(error.what()).contains(text));
    return;
  }
  throw std::runtime_error("Expected a solver error");
}
struct Track {
  static constexpr std::uint64_t schema = 7;
  struct State {
    double x{}, speed{};
  };
  State predict(Step step, State state) const {
    const auto t = step.time.seconds.value();
    state.speed = t;
    state.x += t * step.seconds_per_step.value();
    return state;
  }
  Boundary boundary(State s) const { return {{s.speed, 0, 0}, 0}; }
  void correct(Step, State&, Impulse j) const { check(j.value == Vector{}); }
  void validate(State s) const { check(std::isfinite(s.x)); }
};
void driven() {
  auto group_1 = cluster<group>(rules,
                                std::tuple{port<hand>(clock_120, Particle{3}, {}),
                                           port<sleeve>(clock_120, Particle{2}, {}), port<arm>(clock_120, Track{}, {})},
                                link<sleeve, hand>(Drive{}), link<arm, sleeve>(Drive{}));
  check(group_1.system.schemas[2] == 7);
  Simulation scene(std::move(group_1));
  auto pin = scene.advance_to({Rational(1)});
  const auto& state = pin.get().get<group>();
  close(state.get<arm>().speed, 1);
  close(state.get<arm>().x, 121. / 240);
  close(state.get<hand>().position.x, state.get<arm>().x);
  close(state.get<sleeve>().position.x, state.get<arm>().x);
  close(state.transfers[1].on_source.value, {});
  close(state.transfers[1].on_target.value.x, 2. / 120);
  auto delayed =
      cluster<group>(rules, std::tuple{port<arm>(clock_120, Track{}, {0, 3}), port<hand>(clock_120, Particle{1}, {})},
                     link<arm, hand>(Lag{}));
  Simulation lagged(delayed);
  auto first = lagged.advance_to({Rational(1, 120)});
  close(first.get().get<group>().get<hand>().velocity.x, 3);
  auto second = lagged.advance_to({Rational(2, 120)});
  close(second.get().get<group>().get<hand>().velocity.x, 1. / 120);
}
auto pair_group(Mode mode, Clock a = clock_120, Clock b = clock_120, Rules config = rules) {
  return cluster<group>(
      config, std::tuple{port<arm>(a, Particle{2}, {{}, {3, 1, 0}}), port<sleeve>(b, Particle{1}, {{}, {-1, 1, 0}})},
      link<arm, sleeve>(mode));
}
auto pair_step(Mode mode) {
  Simulation run(pair_group(mode));
  auto pin = run.advance_to({Rational(1, 120)});
  return pin.get().get<group>();
}
void interaction() {
  auto zero = pair_step(Influence{0}), one = pair_step(Influence{1});
  check(zero.values == pair_step(Drive{}).values && one.values == pair_step(Mutual{}).values);
  close(zero.get<arm>().velocity.x, 3);
  close(zero.get<sleeve>().velocity.x, 3);
  close(zero.transfers[0].driver_work, 12);
  close(one.get<arm>().velocity.x, 5. / 3);
  close(one.get<sleeve>().velocity.x, 5. / 3);
  close(one.transfers[0].on_source.value + one.transfers[0].on_target.value, {});
  close(one.transfers[0].on_target.value.x, 8. / 3);
  close(one.transfers[0].artistic_work, 0);
  auto partial = pair_step(Influence{.5});
  const auto& t = partial.transfers[0];
  close(t.route.feedback, .5);
  close(t.on_source.value.x, -1.6);
  close(t.on_target.value.x, 3.2);
  close(t.artistic_work, 4.16);
  close(t.driver_work, 0);
  for (auto& state : {zero, partial, one}) {
    const auto a = state.get<arm>().velocity, b = state.get<sleeve>().velocity;
    const auto& report = state.transfers[0];
    close(a, b);
    close(dot(a, a) + .5 * dot(b, b) - 11, report.driver_work + report.artistic_work + report.relative_work);
    close(a * 2 + b - Vector{5, 3, 0}, report.on_source.value + report.on_target.value);
  }
  std::cout << std::format("Mutual impulses {:+.9f} and {:+.9f} N s, half feedback external work {:.6f} J\n",
                           one.transfers[0].on_source.value.x, one.transfers[0].on_target.value.x, t.artistic_work);
}
void validation() {
  rejects<std::invalid_argument>([] { pair_group(Mutual{}, clock_120, Clock{Rate(240)}); }, "ports 0 and 1");
  rejects<std::invalid_argument>([] { pair_group(Mutual{}, clock_120, Clock{Rate(120), {{}, Rational(-1)}}); },
                                 "reversed");
  rejects<std::invalid_argument>([] { pair_group(Mutual{}, clock_120, Clock{Rate(120), {{}, Rational(0)}}); },
                                 "Frozen");
  rejects<std::invalid_argument>(
      [] { pair_group(Mutual{}, clock_120, Clock{Rate(120), {{Rational(1)}, Rational(1)}}); }, "ports");
  rejects<std::invalid_argument>([] { pair_group(Mutual{}, clock_120, clock_120, {1.e-8, 0}); }, "Feedback on ports");
  rejects<std::invalid_argument>([] { pair_group(Drive{}, clock_120, clock_120, {0, 20}); }, "tolerance");
  rejects<std::invalid_argument>([] { pair_group(Influence{1.01}); }, "Feedback");
  rejects<std::invalid_argument>([] { pair_group(Influence{std::numeric_limits<double>::quiet_NaN()}); }, "Feedback");
  rejects<std::invalid_argument>(
      [] { Plan<3, 3> bad({{{0, 1, 0, false}, {1, 2, 0, false}, {2, 0, 0, false}}}, {.01, 0}); }, "Feedback");
  constexpr Plan<3, 3> cut({{{0, 1, 0, false}, {1, 2, 0, false}, {2, 0, 0, true}}}, {.01, 0});
  static_assert(!cut.feedback(1));
}
struct Kick : Particle {
  State predict(Step step, State state) const {
    if (step.index.value == 2)
      state.velocity.x += 3;
    return state;
  }
};
auto chain(unsigned limit) {
  return cluster<group>({1.e-11, limit},
                        std::tuple{port<arm>(clock_120, Kick{{1}}, {}), port<sleeve>(clock_120, Particle{1}, {}),
                                   port<hand>(clock_120, Particle{1}, {})},
                        link<arm, sleeve>(Mutual{}), link<sleeve, hand>(Mutual{}));
}
int tick(Step, Previous<observer, int> old) {
  return old.value + 1;
}
void feedback() {
  auto system = chain(64);
  check(system.system.plan().feedback(0));
  check(system.system.plan().component(0) == system.system.plan().component(2));
  Simulation run(system);
  auto pin = run.advance_to({Rational(2, 120)});
  const auto& state = pin.get().get<group>();
  check(state.transfers[0].sweeps > 1 && state.transfers[0].sweeps == state.transfers[1].sweeps);
  close(state.get<arm>().velocity.x, 1);
  close(state.get<sleeve>().velocity.x, 1);
  close(state.get<hand>().velocity.x, 1);
  close(state.get<hand>().position.x, 1. / 120);
  close(state.transfers[0].relative_work + state.transfers[1].relative_work, -3);
  std::cout << std::format("Three bodies converged in {} sweeps, residual {:.3e} m/s\n", state.transfers[0].sweeps,
                           state.transfers[0].residual);
  // tick is earlier in the outer DAG. Its second update must also roll back.
  Simulation failed(Group<observer, tick>{Rate(120), 0}, chain(1));
  auto before = failed.advance_to({Rational(1, 120)});
  for (int repeat : std::views::iota(0, 2)) {
    try {
      (void)failed.advance_to({Rational(3 + repeat, 120)});
      check(false);
    } catch (const Failure& e) {
      check(e.step.index.value == 2 && e.edge == 0 && e.transfer.sweeps == 1);
      close(e.transfer.residual, .75);
    }
    auto after = failed.acquire();
    check(&before.get() == &after.get() && after.revision() == 1);
    check(after.get().index<group>().value == 1 && after.get().get<observer>() == 1);
    close(after.get().get<group>().get<arm>().velocity.x, 0);
  }
}
void loads() {
  for (auto hz : {30, 120, 240}) {
    Clock clock{Rate(hz)};
    auto setup = cluster<group>(
        rules, std::tuple{port<arm>(clock, Particle{2, {{6, 0, 0}}}, {}), port<hand>(clock, Particle{1}, {})},
        link<arm, hand>(Mutual{}));
    Simulation scene(setup);
    double sum = 0;
    auto end = scene.advance_to(
        {Rational(1)}, [&](const auto& pin) { sum += pin.get().template get<group>().transfers[0].on_target.value.x; });
    close(end.get().get<group>().get<arm>().velocity.x, 2);
    close(end.get().get<group>().get<hand>().velocity.x, 2);
    close(sum, 2);
  }
  Clock slow{Rate(120), {{Rational(4)}, Rational(1, 2)}};
  auto system = cluster<group>(
      rules, std::tuple{port<arm>(slow, Particle{2, {{6, 0, 0}}}, {}), port<hand>(slow, Particle{1}, {})},
      link<arm, hand>(Mutual{}));
  Simulation playback(system);
  auto end = playback.advance_to({Rational(1)});
  close(end.get().get<group>().get<hand>().velocity.x, 1);
}
struct Stop {
  Constraint operator()(Step step, const Particle::State& ground, const Particle::State& foot) const {
    const collision::Plane plane{{9, 1}, {0, 0, 1}, ground.position.z};
    const auto p = foot.position;
    collision::Triangle start{p, p + Vector{.1, 0, 0}, p + Vector{0, .05, 0}};
    auto end = start;
    for (auto& x : end)
      x = x + foot.velocity * step.seconds_per_step.value();
    return touching(collision::sweep({start, end}, plane));
  }
};
auto floor_scene(double z, double vz) {
  return cluster<group>(
      rules,
      std::tuple{port<arm>(clock_120, Particle{5}, {}), port<hand>(clock_120, Particle{2}, {{0, 0, z}, {1, 0, vz}})},
      link<arm, hand>(Drive{}, Stop{}));
}
void contact() {
  Simulation planted(floor_scene(0, -2));
  auto pin = planted.advance_to({Rational(1, 120)});
  const auto& at = pin.get().get<group>();
  close(at.get<hand>().velocity, {1, 0, 0});
  close(at.get<hand>().position, {1. / 120, 0, 0});
  close(at.transfers[0].on_target.value, {0, 0, 4});
  Simulation release(floor_scene(0, 2));
  auto apart = release.advance_to({Rational(1, 120)});
  close(apart.get().get<group>().get<hand>().velocity.z, 2);
  close(apart.get().get<group>().transfers[0].on_target.value, {});
  Simulation air(floor_scene(.2, -2));
  auto free = air.advance_to({Rational(1, 120)});
  close(free.get().get<group>().get<hand>().velocity.z, -2);
  Simulation crossing(floor_scene(.001, -2));
  try {
    (void)crossing.advance_to({Rational(1, 120)});
    check(false);
  } catch (const SplitRequired& split) {
    close(split.impact.time, .06);
  }
  check(crossing.acquire().revision() == 0);
}
struct Drift : Particle {
  double error;
  void correct(Step step, State& state, Impulse j) const {
    Particle::correct(step, state, j);
    state.velocity.x += error;
  }
};
struct Broken : Particle {
  void correct(Step, State&, Impulse) const {}
};
void bad_solver() {
  auto drift = cluster<group>(
      rules, std::tuple{port<arm>(clock_120, Drift{{1}, 8.e-12}, {}), port<hand>(clock_120, Drift{{1}, -8.e-12}, {})},
      link<arm, hand>(Mutual{}));
  Simulation inconsistent(drift);
  rejects<Failure>([&] { (void)inconsistent.advance_to({Rational(1, 120)}); }, "residual");
  check(inconsistent.acquire().revision() == 0);
  auto fixed =
      cluster<group>(rules, std::tuple{port<arm>(clock_120, Track{}, {}), port<hand>(clock_120, Particle{1}, {})},
                     link<arm, hand>(Mutual{}));
  Simulation invalid(fixed);
  rejects<std::domain_error>([&] { (void)invalid.advance_to({Rational(1, 120)}); }, "prescribed");
  check(invalid.acquire().revision() == 0);
  auto system = cluster<group>(
      rules, std::tuple{port<arm>(clock_120, Particle{1}, {{}, {1, 0, 0}}), port<hand>(clock_120, Broken{{1}}, {})},
      link<arm, hand>(Mutual{}));
  Simulation run(system);
  rejects<std::domain_error>([&] { (void)run.advance_to({Rational(1, 120)}); }, "correction");
  check(run.acquire().revision() == 0);
}
} // namespace
int main() {
  driven();
  interaction();
  validation();
  feedback();
  loads();
  contact();
  bad_solver();
  std::puts("Clocks, lag, impulse balance, work, contact, convergence and rollback OK");
}
