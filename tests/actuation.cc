// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.actuation;

namespace {
using namespace ib;
using namespace ib::actuation;
void check(bool valid, std::source_location at = std::source_location::current()) {
  if (!valid)
    throw std::runtime_error(std::format("Actuation check failed at {}", at.line()));
}
void close(double a, double b, double tolerance = 1.e-10, std::source_location at = std::source_location::current()) {
  check(std::abs(a - b) <= tolerance, at);
}
void rejects(auto f) {
  try {
    f();
  } catch (const std::logic_error&) {
    return;
  }
  throw std::runtime_error("Expected actuation rejection");
}
void recruitment() {
  std::vector<Channel> c{{.04, 100, {}, 1}, {-.02, 200, {}, 2}};
  auto a = recruit(c, {2}, {0, 0});
  check(a.feasible && a.ambiguous);
  close(a.estimates[0].activation, .5);
  close(a.estimates[1].activation, 0);
  close(a.objective, .25);
  close(a.estimates[0].compatible.low, .5);
  close(a.estimates[0].compatible.high, 1);
  close(a.estimates[1].compatible.high, .5);
  close(torque(c, {.8, .3}).nm, a.produced.nm);
  auto co = recruit(c, {2}, {.8, .3});
  close(co.objective, 0);
  close(co.estimates[0].activation, .8);
  auto impossible = recruit(c, {-6}, {0, 0});
  check(!impossible.feasible && !impossible.ambiguous);
  close(impossible.produced.nm, -4);
  close(impossible.residual.nm, -2);
  c[1].arm = .02;
  auto share = recruit(c, {3}, {0, 0});
  close(share.estimates[0].activation, .5);
  close(share.estimates[1].activation, .25);
  c[0].limits = {0, .25};
  auto bounded = recruit(c, {3}, {0, 0});
  close(bounded.estimates[0].activation, .25);
  close(bounded.estimates[1].activation, .5);
  c[0].limits = {.1, .25};
  auto minimum = recruit(c, {0}, {.1, 0});
  check(!minimum.feasible);
  close(minimum.produced.nm, .4);
  c[1].arm = 0;
  auto silent = recruit(c, {.6}, {.1, .7});
  check(silent.ambiguous);
  close(silent.estimates[1].activation, .7);
  rejects([&] { torque(c, {0, 0}); });
  rejects([&] { recruit(c, {1}, {.2}); });
  c[0].weight = 0;
  rejects([&] { recruit(c, {1}, {.2, 0}); });
}
void hinge() {
  rig::Hierarchy h;
  auto q = h.control({{{-2}, {2}}});
  auto b = h.attach(rig::root, {{}, {}, {{q, rig::z}}});
  rig::Landmark tip{b, {.5, 0, 0}};
  Joint joint{q, .1, {{2, tip}}, {{Lever{.04}, 100}, {Lever{-.02}, 200}}};
  auto pose = h.rest();
  auto dt = Rational(1, 120);
  auto prescribed = step(h, pose, joint, {}, Prescribe{{{{0}, 1}, 3}}, {{{0, -2, 0}, tip}}, dt);
  close(prescribed.model.balance.inertia, .6);
  close(prescribed.model.balance.gravity.nm, -9.81);
  close(prescribed.model.balance.external.nm, -1);
  close(prescribed.prescribed.nm, 12.61);
  check(!prescribed.estimate && prescribed.requested.has_value());
  auto req = missing_force(h, pose, q, tip, {1});
  close(req->newtons.y, 2);
  check(!missing_force(h, pose, q, {rig::root, {}}, {1}));
  joint.gravity = {};
  State state{};
  for (int i = 0; i < 60; i++) {
    auto r = step(h, pose, joint, state, Activate{{.3, 0}}, {}, dt);
    check(!r.requested && !r.estimate);
    close(r.acceleration, 2);
    state = r.next;
  }
  close(state.speed, 1);
  close(state.angle.value, 61. / 240);
  close(step(h, pose, joint, {}, Activate{{0, .3}}, {}, dt).acceleration, -2);
  auto stop = step(h, pose, joint, {{1.999}, 1}, Activate{{0, 0}}, {}, dt);
  close(stop.next.angle.value, 2);
  close(stop.next.speed, 0);
  close(stop.stop_impulse, -.6);
  joint.stiffness = 3;
  joint.damping = .5;
  auto passive = step(h, pose, joint, {}, Prescribe{{{{.2}, .8}, 0}}, {}, dt);
  close(passive.model.balance.passive().nm, -1);
  close(passive.prescribed.nm, 1);
  auto track = Track{{{{0}, 0}, 0}, {.05, .05}, 100, 20};
  for (double force : {0., -4., -16.}) {
    auto r = step(h, pose, joint, {}, track, {{{0, force, 0}, tip}}, dt);
    close(r.active.nm, std::min(-.5 * force, 4.));
    check(r.estimate->feasible == (force >= -8));
    close(r.estimate->residual.nm, force >= -8 ? 0 : 4);
    close(r.next.speed, force >= -8 ? 0 : -4. / (.6 * 120));
  }
  rejects([&] { step(h, pose, joint, {}, Activate{{1.1, 0}}, {}, dt); });
  rejects([&] { step(h, pose, joint, {}, track, {}, Rational{}); });
  rejects([&] { step(h, pose, joint, {}, Prescribe{{{{2.01}, 0}, 0}}, {}, dt); });
}
void locked() {
  rig::Hierarchy h;
  auto c = h.control({{{-1}, {1}}, {.1}, true});
  Joint joint{c, .2, {}, {{Lever{.1}, 10}}};
  auto dt = Rational(1, 120);
  auto r = step(h, h.rest(), joint, {{.1}, 0}, Activate{{1}}, {}, dt);
  close(r.next.angle.value, .1);
  close(r.next.speed, 0);
  close(r.stop_impulse, -1. / 120);
  rejects([&] { step(h, h.rest(), joint, {}, Prescribe{{{{.1}, 0}, 1}}, {}, dt); });
  rejects([&] { sample(h, h.rest(), joint, .2); });
}
void derivatives() {
  auto h = rig::human({{.42, .39}});
  auto& leg = h.right;
  auto pose = h.rig.rest();
  pose[leg.hip.index] = {.56};
  rig::Landmark end{leg.foot, {.13, -.03, .026}};
  Path route{{{leg.femur, {.037, -.22, 0}}, {leg.patella, {}}, {leg.tibia, {.028, -.085, 0}}}};
  auto length = [&](const rig::Pose& p) {
    auto f = h.rig.forward(p);
    return norm(f.at(route.points[0]) - f.at(route.points[1])) + norm(f.at(route.points[1]) - f.at(route.points[2]));
  };
  for (int i = 1; i <= 21; i++) {
    pose[leg.knee.index] = {i * .1};
    auto sample = h.rig.sample(end, leg.knee, pose);
    auto value = h.rig.forward(pose).at(end);
    close(norm(value - sample.position), 0);
    auto a = pose, b = pose;
    double eps = 1.e-4;
    a[leg.knee.index].value += eps;
    b[leg.knee.index].value -= eps;
    auto u = h.rig.forward(a).at(end), v = h.rig.forward(b).at(end);
    close(norm((u - v) * (.5 / eps) - sample.first), 0, 1.e-8);
    close(norm((u + v - value * 2) * (1 / (eps * eps)) - sample.second), 0, 2.e-7);
    close(arm(h.rig, pose, leg.knee, route), -(length(a) - length(b)) / (2 * eps), 1.e-8);
  }
  rig::Curve curve{std::vector<rig::Knot>{{0, 0, 0}, {1, 1, 3}, {2, 8, 12}}};
  for (auto x : {0., .2, 1., 1.4, 2.}) {
    auto d = curve.derivatives({x});
    close(d.first, 3 * x * x);
    close(d.second, 6 * x);
  }
  rig::Hierarchy slide;
  auto c = slide.control({{{0}, {2}}});
  auto body = slide.attach(rig::root, {{}, {}, {}, {{c, rig::x, rig::Curve{std::vector<double>{1, 0, 0}}}}});
  auto model = sample(slide, {{.5}}, Joint{c, .1, {{2, {body, {}}}}, {}}, 3);
  close(model.balance.inertia, 2.1);
  close(model.balance.bias, 36);
}
void tissue_link() {
  auto h = rig::human({{.42, .39}});
  auto& leg = h.right;
  auto pose = h.rig.rest();
  auto frames = h.rig.forward(pose);
  tissue::Patch patch({tissue::Quality::interactive});
  auto s = patch.initial();
  auto report = patch.advance(s, tissue::load(h, frames, leg));
  auto load = tendon_load(report, frames, leg);
  check(report.tension > 0);
  close(norm(load.newtons), report.tension);
  auto balance = sample(h.rig, pose, Joint{leg.knee, .1, {}, {}}, 0, {load}).balance;
  check(balance.external.nm > 0);
}
} // namespace
int main() {
  recruitment();
  hinge();
  locked();
  derivatives();
  tissue_link();
  std::cout << "Joint moments, bounded recruitment, curvature, tracking, stops and tendon load OK\n";
}
