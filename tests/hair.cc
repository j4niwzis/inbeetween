// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.hair_action;

namespace {
using namespace ib::direction;
using namespace ib::hair;
using ib::SceneTime;
using ib::rig::Rigid;
enum class Part { fringe };
enum class View { front };
struct Actor {};
struct Jacket {};
void check(bool value, std::source_location at = std::source_location::current()) {
  if (!value)
    throw std::logic_error(std::format("Hair check failed at line {}", at.line()));
}
Groom style() {
  Groom groom;
  for (double sign : {-1., 1.}) {
    Lock lock{{}, {0, 1, 0}, .007, .003};
    for (auto [r, z] : std::array<std::pair<double, double>, 9>{{{.060, .091},
                                                                 {.088, .072},
                                                                 {.106, .043},
                                                                 {.112, .009},
                                                                 {.112, -.026},
                                                                 {.115, -.061},
                                                                 {.120, -.096},
                                                                 {.127, -.131},
                                                                 {.140, -.163}}})
      lock.rest.push_back({sign * r, 0, z});
    groom.locks.push_back(lock);
  }
  return groom;
}
Boundary motion(SceneTime time) {
  double t = time.seconds.value();
  auto ramp = [t](double start, double end) {
    auto u = std::clamp((t - start) / (end - start), 0., 1.);
    return u * u * (3 - 2 * u);
  };
  auto f = ramp(.50, .83) - ramp(.83, 1.22);
  auto h = ib::rig::turn(ib::rig::z, {1.14 * f});
  h.origin = {.052 * f, 0, -.074 * f};
  return {h, {{h.origin, h.origin, .095}, {{-.19, 0, -.235}, {.19, 0, -.235}, .052}}};
}
Rigid pose(FrameTime k) {
  return motion(ib::frame_time({k.value}, ib::Rate(24))).skull;
}
constexpr auto clip = animation(0, 96, 24);
constexpr auto story =
    scene(clip, cuts<View>(perspective(0, {0, 2, 0}, {}, .5)),
          perform<pose>(character<Actor>(clip, eyelids(0, 2, 0, 1), garment<Jacket>(simulation(96), folds()))),
          locks<Part::fringe, style, motion>(animation(6, 87, 24), simulation(240)));
void seek() {
  auto player = compile<story>().bind();
  auto get = [&]() -> const auto& { return player.get<Part::fringe>().locks; };
  player.evaluate(5);
  check(get().empty());
  player.evaluate(20);
  auto a = get();
  auto revision = player.revision<Part::fringe>();
  player.evaluate(20, true);
  check(revision == player.revision<Part::fringe>());
  check(a.front().front().center == player.actor<Actor>()->apply(style().locks.front().rest.front()));
  player.evaluate(88);
  check(get().empty());
  player.evaluate(8);
  player.evaluate(20);
  check(a == get());
}
auto study(int fps) {
  auto groom = style();
  ib::Simulation sim(ib::hair::track<Part::fringe, motion>(groom, ib::Rate(240)));
  std::vector<State> samples;
  double lag = 0, settled = 0, drift = 0, stretch = 0, change = 0, relative = 0;
  std::array<double, 2> gaps{1, 1};
  Surface surface;
  for (int k = 0; k <= 4 * fps; ++k) {
    auto time = ib::frame_time({k}, ib::Rate(fps));
    auto input = motion(time);
    auto snapshot = sim.advance_to(time);
    auto& state = snapshot.get().get<Part::fringe>();
    if (k % (fps / 12) == 0)
      samples.push_back(state);
    deform(surface, groom, state, input.skull);
    for (std::size_t n = 0; n < state.size(); ++n) {
      auto& g = state[n];
      auto& p = g.position;
      auto& lock = groom.locks[n];
      drift = std::max(drift, norm(p[0] - input.skull.apply(lock.rest[0])));
      for (std::size_t i = 1; i < p.size(); ++i) {
        auto& section = surface[n][i];
        check(section.center == p[i] && std::abs(dot(section.side, section.normal)) < 1.e-12);
        check(std::abs(norm(section.point(1, 0) - p[i]) - norm(section.side)) < 1.e-12);
        stretch = std::max(stretch, std::abs(norm(p[i] - p[i - 1]) / norm(lock.rest[i] - lock.rest[i - 1]) - 1));
        for (std::size_t j = 0; j < input.obstacles.size(); ++j)
          gaps[j] = std::min(gaps[j], ib::collision::clearance({p[i - 1], p[i], lock.width}, input.obstacles[j]));
      }
      auto offset = [&](std::size_t i) { return input.skull.inverse().apply(p[i]) - lock.rest[i]; };
      if (k >= fps / 2 && k <= fps * 3 / 2) {
        lag = std::max(lag, norm(offset(8)));
        change = std::max(change, norm(offset(8) - offset(4) * 2));
        relative = std::max(relative, norm(p[8] - state[1 - n].position[8]) - .280);
      }
      if (k >= fps * 3)
        settled = std::max(settled, norm(g.velocity.back()));
    }
  }
  std::println("{} fps: root {} m, tip lag {:.3f} mm, settled speed {:.5f} mm/s, stretch {:.3f}%, gaps {:.5f}/{:.5f} "
               "mm, curvature {:.2f} mm, separation {:.2f} mm",
               fps, drift, lag * 1000, settled * 1000, stretch * 100, gaps[0] * 1000, gaps[1] * 1000, change * 1000,
               relative * 1000);
  check(drift == 0 && settled < .001 && stretch < .012);
  check(lag > .02 && change > .01 && relative > .005);
  for (double gap : gaps)
    check(gap > -1.e-6 && gap < 1.e-6);
  return samples;
}
Boundary still(SceneTime) {
  auto input = motion({});
  input.gravity = {};
  return input;
}
Boundary breeze(SceneTime t) {
  auto input = still(t);
  input.air = {0, .5, 0};
  return input;
}
void air() {
  auto groom = style();
  ib::Simulation calm(ib::hair::track<Part::fringe, still>(groom, ib::Rate(240)));
  ib::Simulation windy(ib::hair::track<Part::fringe, breeze>(groom, ib::Rate(240)));
  SceneTime end{ib::Rational(1)};
  auto a = calm.advance_to(end);
  auto b = windy.advance_to(end);
  auto tip = [](const auto& result) { return result.get().template get<Part::fringe>().front().position.back(); };
  check(norm(tip(a) - groom.locks.front().rest.back()) < 1.e-10);
  check(tip(b).y > .005);
}
Boundary emptyRoom(SceneTime) {
  return {{}, {}, {}, {}};
}
void neighbors() {
  Groom groom;
  groom.self_contact = true;
  groom.contact_iterations = 3;
  groom.drag = 0;
  for (double sign : {-1., 1.})
    groom.locks.push_back(
        {{{sign * .012, 0, 0}, {sign * .012, 0, -.04}, {sign * .012, 0, -.08}}, ib::rig::y, .01, .004});
  auto run = [&](bool enabled) {
    groom.self_contact = enabled;
    auto track = ib::hair::track<Part::fringe, emptyRoom>(groom, ib::Rate(240));
    for (auto& guide : track.initial)
      guide.velocity.back().x = -guide.position.back().x * 120;
    ib::Simulation sim(track);
    auto state = sim.advance_to({ib::Rational(1, 240)});
    return state.get().get<Part::fringe>();
  };
  auto free = run(false), constrained = run(true);
  auto separation = [](const State& result) {
    auto tip = [&](std::size_t n) {
      auto& p = result[n].position;
      return ib::collision::Capsule{p[1], p[2], .01};
    };
    return ib::collision::clearance(tip(0), tip(1));
  };
  check(separation(free) < -.001);
  check(separation(constrained) > -1.e-6);
  for (unsigned i : {0, 1})
    check(constrained[i].position.front() == groom.locks[i].rest.front());
  check(norm(constrained[0].position.back() + constrained[1].position.back() -
             ib::rig::z * (2 * constrained[0].position.back().z)) < 1.e-9);
  check(constrained == run(true));
}
void invalid() {
  auto reject = [](Groom groom) {
    try {
      (void)ib::hair::bind(groom, still({}));
    } catch (const std::invalid_argument&) {
      return;
    }
    check(false);
  };
  auto groom = style();
  groom.locks[0].rest[1] = groom.locks[0].rest[0];
  reject(groom);
  groom = style();
  groom.locks[0].rest[3] = {};
  reject(groom);
  groom = style();
  groom.self_contact = true;
  groom.contact_iterations = 3;
  groom.locks[1].rest.back() = groom.locks[0].rest.back();
  reject(groom);
  groom.locks[1] = groom.locks[0];
  reject(groom);
  groom = style();
  groom.drag = -1;
  reject(groom);
}
} // namespace
int main() {
  neighbors();
  air();
  invalid();
  auto reference = study(240);
  check(reference == study(60));
  check(reference == study(24));
  seek();
  std::println("Hair checks passed");
}
