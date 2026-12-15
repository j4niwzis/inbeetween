// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.constraints;
namespace {
using namespace ib;
using namespace ib::constraints;
using namespace ib::exchange;
constexpr SceneTime tick(int i) {
  return {Rational(i, 120)};
}
constexpr Interval interval(int i) {
  return {tick(i), tick(i + 1)};
}
constexpr Interval whole{tick(0), tick(10)};
constexpr Chain arm{{{1}, {.28}}, {{2}, {.25}}, {{3}, {0}, {std::numbers::pi * 2 / 3}}};
constexpr Support ground{{{70, 1}, {0, 0, 1}, 0}, .5};
constexpr Request request{{0, 0, .4}, {.1, 0, .2}, {0, 1, 0}};
static_assert(!std::convertible_to<Radians, Metres>);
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
const Residual& row(const Report& report, Id id) {
  auto it = std::ranges::find(report.rows, id, &Residual::id);
  check(it != report.rows.end());
  return *it;
}
void valid(Pose p, Chain chain = arm) {
  close(norm(p.root - p.joint), chain.upper.length.value);
  close(norm(p.joint - p.tip), chain.lower.length.value);
  check(p.bend.value >= chain.bend.min.value - 1.e-8 && p.bend.value <= chain.bend.max.value + 1.e-8);
}
void priorities() {
  std::vector<Row> rows{{{4}, whole, Plant{{}}},
                        {{5}, whole, ground},
                        {{6}, whole, Reach{{0, 1, 0}, 1.e200, {.01}}},
                        {{7}, whole, Silhouette{{1, 0, 0}, 1, {.01}}},
                        {{8}, whole, Silhouette{{0, 1, 0}, 12, {.02}}},
                        {{9}, whole, Silhouette{{0, 0, -1}, .75, {.005}}}};
  auto best = Program(arm, rows).solve(interval(0), request);
  valid(best.pose);
  close(best.pose.tip, {});
  close(best.pose.joint.y, 3 * best.pose.joint.x);
  check(best.pose.joint.x > 0);
  check(row(best.report, {4}).status == Status::met);
  check(row(best.report, {5}).status == Status::met);
  check(row(best.report, {6}).status == Status::relaxed);
  check(row(best.report, {7}).status == Status::relaxed);
  unsigned count = 0;
  do {
    auto current = Program(arm, rows).solve(interval(0), request);
    check(current == best);
    ++count;
  } while (std::ranges::next_permutation(rows, {}, &Row::id).found);
  check(count == 720);
  rows.push_back({{10}, whole, Comfort{{-1, 0, 0}, 1.e-200, {.01}}});
  auto comfort = Program(arm, rows).solve(interval(0), request);
  close(comfort.pose.tip, {});
  check(comfort.pose.joint.x < 0);
  close(comfort.pose.joint.y, 0);
  Program free(arm, {{{4}, whole, Reach{{.3, 0, 0}, 1, {.1}}}, {{5}, whole, Reach{{.1, 0, 0}, 3, {.1}}}});
  auto weighted = free.solve(interval(0), request);
  close(weighted.pose.tip, {.15, 0, 0});
  valid(weighted.pose);
  // A soft reach below the floor can slide along the support.
  auto planted =
      Program(arm, {{{5}, whole, ground}, {{6}, whole, Reach{{.12, 0, -.3}, 1, {.01}}}}).solve(interval(0), request);
  close(planted.pose.tip, {.12, 0, 0});
  valid(planted.pose);
  auto far = Program(arm, {{{5}, whole, ground}}).solve(interval(0), {request.root, {.5, 0, -1}, request.pole});
  close(far.pose.tip, {std::sqrt(.53 * .53 - .16), 0, 0});
  valid(far.pose);
  std::puts("720 input permutations, weighted fit, bend, reach and support OK");
}
void limits() {
  auto spec = arm;
  spec.bend.min = {.35};
  spec.bend.max = {2.2};
  Program free(spec, {});
  for (int i : std::views::iota(0, 301)) {
    const double r = i / 350.;
    auto p = free.solve(interval(1), {{}, {r, 0, 0}, {0, 1, 0}}).pose;
    valid(p, spec);
    if (i == 0)
      close(p.bend.value, 2.2);
    if (i == 300)
      close(p.bend.value, .35);
  }
  spec.upper.length.value = .25;
  spec.bend.max = {std::numbers::pi};
  auto folded = Program(spec, {}).solve(interval(0), {{}, {}, {0, 1, 0}}).pose;
  close(folded.tip, {});
  close(folded.joint, {0, .25, 0});
  valid(folded, spec);
}
void locked() {
  for (auto limit : {0., .35, 1.5, std::numbers::pi}) {
    auto chain = arm;
    chain.bend.min = chain.bend.max = {limit};
    Program plan(chain, {});
    const Vector root{.2, .3, .1};
    for (int i : std::views::iota(1, 2001)) {
      Vector v{std::cos(.671 * i), std::sin(.671 * i), std::sin(.457 * i)};
      auto p = plan.solve(interval(0), {root, root + v * .79, request.pole}).pose;
      valid(p, chain);
      close(p.bend.value, limit);
    }
  }
  std::puts("8000 locked bends under translation and rotation OK");
}
void invalid() {
  auto reject = [](auto test) {
    try {
      test();
    } catch (const std::invalid_argument&) {
      return;
    }
    throw std::runtime_error("Expected a bad constraint");
  };
  reject([] { Program bad(arm, {{{1}, whole, ground}}); });
  reject([] { Program bad(arm, {{{6}, whole, Plant{{}}}, {{7}, interval(2), Plant{{}}}}); });
  reject([] { Program bad(arm, {{{5}, whole, Reach{{}, 0, {1}}}}); });
  reject([] { Program bad(arm, {{{5}, whole, Comfort{{}, 1, {0}}}}); });
  reject([] { Program bad(arm, {{{7}, {tick(2), tick(2)}, ground}}); });
  reject([] {
    auto plane = ground;
    plane.friction = -1;
    Program bad(arm, {{{7}, whole, plane}});
  });
  reject([] {
    auto chain = arm;
    chain.bend.min = {4};
    Program bad(chain, {});
  });
}
enum class KeyId { limb, station, foot, contact };
Solution move(Step step, Previous<KeyId::limb, Solution>, const Program& program) {
  auto q = request;
  if (step.index.value == 3)
    q.root.z = .61;
  return program.solve({{step.time.seconds - step.seconds_per_step}, step.time}, q);
}
void conflicts() {
  Program p(
      arm, {{{4}, {tick(1), tick(4)}, Plant{{}}}, {{5}, whole, ground}, {{6}, whole, Silhouette{{0, 0, 1}, 1, {.01}}}});
  check(p.solve(interval(0), request).pose.tip != Vector{});
  close(p.solve(interval(1), request).pose.tip, {});
  check(p.solve(interval(4), request).pose.tip != Vector{});
  try {
    p.solve({tick(0), tick(5)}, request);
    check(false);
  } catch (const SplitAt& s) {
    check(s.time == tick(1));
  }
  Simulation scene(Driver<KeyId::limb, move>{Rate(120), p.solve(interval(0), request), p});
  auto old = scene.advance_to(tick(2));
  try {
    scene.advance_to(tick(3));
    check(false);
  } catch (const Conflict& c) {
    check(c.report.interval == interval(2));
    check(std::string_view(c.what()).contains("constraint 4"));
    check(!c.report.feasible());
    valid(c.witness);
    for (auto id : {1u, 2u, 3u})
      check(row(c.report, {id}).status == Status::met);
    close(std::get<Error<Radians>>(row(c.report, {3}).error).magnitude.value, 0);
    const auto& failed = row(c.report, {4});
    check(failed.status == Status::violated);
    double gap = std::get<Error<Metres>>(failed.error).magnitude.value;
    close(gap, .08);
    check(row(c.report, {6}).status == Status::relaxed);
    std::cout << std::format("Blocked plant {} on [2/120, 3/120), residual {:.6f} m\n", failed.id.value, gap);
  }
  auto after = scene.acquire();
  check(&old.get() == &after.get());
  close(after.get().get<KeyId::limb>().pose.tip, {});
  try {
    p.solve(interval(3), {{0, 0, .05}, {}, {1, 0, 0}});
    check(false);
  } catch (const Conflict& c) {
    valid(c.witness);
    close(c.witness.bend.value, arm.bend.max.value);
    // The floor removes the straight-down solution. The nearest point
    // lies on the circle where the inner sphere meets z = 0.
    close(c.witness.tip.z, 0);
    close(std::get<Error<Metres>>(row(c.report, {4}).error).magnitude.value,
          std::sqrt(.28 * .28 + .25 * .25 - .28 * .25 - .05 * .05));
  }
  try {
    Program(arm, {{{4}, whole, Plant{{}}}}).solve(interval(3), {{0, 0, .05}, {}, {1, 0, 0}});
    check(false);
  } catch (const Conflict& c) {
    close(std::get<Error<Metres>>(row(c.report, {4}).error).magnitude.value,
          std::sqrt(.28 * .28 + .25 * .25 - .28 * .25) - .05);
  }
  try {
    Program(arm, {{{4}, whole, Plant{{0, 0, -.01}}}, {{5}, whole, ground}}).solve(interval(2), request);
    check(false);
  } catch (const Conflict& c) {
    check(row(c.report, {4}).status == Status::violated && row(c.report, {5}).status == Status::met);
    close(std::get<Error<Metres>>(row(c.report, {4}).error).magnitude.value, .01);
  }
}
struct FloorLaw {
  Program program;
  Constraint operator()(Step step, const Particle::State&, const Particle::State& foot) const {
    const auto p = foot.position;
    collision::Triangle start{p, p + Vector{.1, 0, 0}, p + Vector{0, .05, 0}};
    auto end = start;
    for (auto& x : end)
      x = x + foot.velocity * step.seconds_per_step.value();
    return program.contact({{step.time.seconds - step.seconds_per_step}, step.time}, {start, end});
  }
};
void friction() {
  using enum KeyId;
  Clock clock{Rate(120)};
  Program program(arm, {{{16}, {tick(0), tick(4)}, ground}});
  auto cluster_1 = cluster<contact>({1.e-11, 12},
                                    std::tuple{port<station>(clock, Particle{20}, {}),
                                               port<foot>(clock, Particle{2, {{0, 0, -240}}}, {{}, {1.5, 0, 0}})},
                                    link<station, foot>(Drive{}, FloorLaw{program}));
  Simulation scene(cluster_1);
  for (auto i : std::views::iota(1, 6)) {
    auto snap = scene.advance_to(tick(i));
    const auto& state = snap.get().get<contact>();
    const auto& t = state.transfers[0];
    const auto& p = state.get<foot>();
    check(t.phase == (i <= 2 ? Phase::sliding : i <= 4 ? Phase::sticking : Phase::free));
    close(p.velocity.x, std::max(0., 1.5 - .5 * i));
    close(t.on_target.value.z, i <= 4 ? 2 : 0);
    close(t.on_target.value.x, i <= 3 ? -1 : 0);
    close(p.velocity.z, i <= 4 ? 0 : -1);
    check(t.relative_work <= 0);
  }
  Plan<2, 1> plan({{{0, 1, 1, false}}}, {1.e-11, 8});
  const Vector n{0, .6, .8}, side{1, 0, 0};
  for (double speed : {-3., -.01, 0., .01, 3.}) {
    Plan<2, 1>::Boundaries v{Boundary{{}, .5}, Boundary{side * speed - n * 3, 1}};
    auto prior = v;
    auto r = plan.solve({tick(1), {1}, Rational(1, 120)}, v, prior, {Normal{n, .4}})[0];
    const auto j = r.on_target.value;
    close(dot(n, j), 2);
    close(j.x, std::clamp(-speed / 1.5, -.8, .8));
    close(r.on_source.value + j, {});
    close(dot(v[0].velocity - v[1].velocity, n), 0);
    check(r.phase == (std::abs(speed) > 1.2 ? Phase::sliding : Phase::sticking));
    check(r.relative_work <= 0);
  }
  Plan<2, 1>::Boundaries v{Boundary{{}, 1}, Boundary{n, 1}};
  auto prior = v;
  auto separate = plan.solve({tick(1), {1}, Rational(1, 120)}, v, prior, {Normal{n, .4}});
  check(separate[0].phase == Phase::free);
  close(separate[0].on_target.value, {});
  // The second mass feeds load back into the sliding first mass.
  // Projecting each correction separately would allow an excess impulse.
  Plan<3, 2> coupled({{{0, 1, 0, false}, {1, 2, 1, false}}}, {1.e-11, 64});
  Plan<3, 2>::Boundaries velocities{Boundary{{}, 0}, Boundary{{2, 0, -1}, 1}, Boundary{{2, 0, -1}, 1}};
  const auto initial = velocities;
  auto transfers =
      coupled.solve({tick(1), {1}, Rational(1, 120)}, velocities, initial, {Normal{{0, 0, 1}, .5}, Together{}});
  check(transfers[0].sweeps > 1 && transfers[0].phase == Phase::sliding);
  close(transfers[0].on_target.value, {-1, 0, 2});
  close(velocities[1].velocity, {1.5, 0, 0});
  close(velocities[2].velocity, velocities[1].velocity);
  std::puts("Contact activation, slip, sticking, release and oblique friction OK");
}
} // namespace
int main() {
  priorities();
  limits();
  locked();
  invalid();
  conflicts();
  friction();
}
