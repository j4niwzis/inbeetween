// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.human;

namespace {
using namespace ib::rig;
namespace geo = ib::geo;
void check(bool valid, std::source_location at = std::source_location::current()) {
  if (!valid)
    throw std::runtime_error(std::format("Rig check failed at {}", at.line()));
}
void rejects(auto f) {
  try {
    f();
  } catch (const std::logic_error&) {
    return;
  }
  throw std::runtime_error("Expected a rig error");
}
void close(Vector a, Vector b) {
  check(geo::norm(a - b) < 1.e-10);
}
void curves() {
  Curve cubic{std::vector<Knot>{{0, 0, 0}, {1, 1, 3}, {2, 8, 12}}};
  for (double q : {0., .3, 1., 1.4, 2.})
    check(std::abs(cubic({q}) - q * q * q) < 1.e-12);
  rejects([&] { cubic({2.001}); });
  rejects([&] { cubic({-.01}); });
  rejects([&] { Curve{std::vector<Knot>{{0, 0, 0}, {0, 1, 1}}}; });
  Hierarchy r;
  auto c = r.control({{{0}, {2.4}}});
  rejects([&] { r.attach(root, {{}, {}, {{c, x, cubic}}}); });
  auto locked = r.control({{{-1}, {1}}, {.1}, true});
  auto q = r.rest();
  q[locked.index] = {.11};
  rejects([&] { r.forward(q); });
  auto rest = turn(y, {.7}) * Rigid{x * .3};
  auto inverse = rest.inverse();
  close(inverse.apply(rest.apply(y)), y);
  auto b = r.attach(root, {rest, rest, {{c, x}, {c, z}}, {{c, y}}});
  close(r.forward(r.rest())[b].origin, {});
  q = r.rest();
  q[c.index] = {.55};
  auto frame = r.forward(q)[b];
  close(frame.apply(rest.origin), rest.apply(y * .55));
  close(frame.rotate(rest.i),
        rest.rotate({std::cos(.55), std::sin(.55) * std::cos(.55), std::sin(.55) * std::sin(.55)}));
  rejects([&] { r.attach(b, {Rigid{{}, x, y, z * -1}}); });
}
void exercise(Dimensions d) {
  namespace aa = ib::atlas;
  aa::Leg sockets{{{aa::Bone::femur, aa::Side::right}, x, x + y * d.leg.femur},
                  {{aa::Bone::tibia, aa::Side::right}, y, y + z * d.leg.tibia}};
  auto base = d;
  base.leg = {.3, .3};
  auto h = human(fit_dimensions(base, sockets));
  check(std::abs(h.dimensions.leg.femur - d.leg.femur) < 1.e-12);
  check(std::abs(h.dimensions.leg.tibia - d.leg.tibia) < 1.e-12);
  auto& r = h.rig;
  auto q = r.rest();
  auto flat = r.forward(q);
  for (auto& l : {h.left, h.right}) {
    auto p = q;
    p[l.ankle.index] = {.7};
    rejects([&] { r.forward(p); });
    p[l.knee.index] = {2};
    r.forward(p);
    p = q;
    p[l.raise.index] = {1.7};
    auto elevated = r.forward(p);
    check(elevated[l.clavicle].k != flat[l.clavicle].k);
    check(elevated[l.scapula].origin.y > flat[l.scapula].origin.y);
    check(elevated[l.hand].origin.y > flat[l.hand].origin.y);
    p[l.elbow.index] = {1.3};
    auto bent = r.forward(p);
    p[l.twist.index] = {.8};
    auto twisted = r.forward(p);
    close(twisted[l.hand].origin, bent[l.hand].origin);
    check(twisted[l.hand].i != bent[l.hand].i);
    for (auto digit : l.digits) {
      p[digit.curl.index] = {1};
      auto curled = r.forward(p);
      check(geo::norm(curled.at({digit.last, y * -.03}) - twisted.at({digit.last, y * -.03})) > .025);
    }
    p[l.toe.index] = {.4};
    auto toes = r.forward(p);
    close(toes[l.foot].origin, flat[l.foot].origin);
    check(toes[l.toes].i != flat[l.toes].i);
    close(toes[l.toes].origin, flat.at({l.foot, h.sole().ball}));
  }
  auto& l = h.right;
  auto p = q;
  p[h.bend.index] = {.36};
  p[h.twist.index] = {.28};
  auto spine = r.forward(p);
  close(spine[l.femur].origin, flat[l.femur].origin);
  check(spine[h.spine].k != flat[h.spine].k);
  p[h.tilt.index] = {.3};
  check(r.forward(p)[l.femur].j != flat[l.femur].j);
  auto sole = h.sole();
  Rigid floor{{0, .06, 0}};
  auto planted = foot(sole, floor, Support::planted, {});
  auto roll = foot(sole, floor, Support::rolling, {.35});
  close(planted.apply(sole.ball), roll.apply(sole.ball));
  check(roll.apply(sole.heel).y > .04);
  close(foot(sole, floor, Support::free, {}, Rigid{y}).origin, y);
  rejects([&] { foot(sole, floor, Support::planted, {.35}); });
  p = q;
  p[l.adduction.index] = {-.15};
  p[l.rotation.index] = {-.08};
  p[l.hip.index] = {1.15};
  p[l.knee.index] = {1.85};
  p[l.ankle.index] = {.52};
  auto deep = r.forward(p);
  for (double angle : {0., .1, .35, .55}) {
    auto supported = h.supported(p, l, floor, Support::rolling, {angle});
    close(supported[l.toes].origin, planted.apply(sole.ball));
    close(supported[l.toes].i, x);
    close(supported[l.toes].j, y);
    check(std::abs(supported.at({l.foot, sole.heel}).y - (sole.ball.x - sole.heel.x) * std::sin(angle)) < 1.e-10);
  }
  close(h.supported(p, l, floor, Support::free, {}, Rigid{z})[l.foot].origin, z);
  check(geo::norm(deep[l.tibia].k - flat[l.tibia].k) > .05);
  check(geo::norm((deep[l.patella].origin - deep[l.tibia].origin) - (flat[l.patella].origin - flat[l.tibia].origin)) >
        .02);
  Landmark tip{l.foot, sole.ball};
  auto seed = p;
  seed[l.hip.index] = {.8};
  seed[l.knee.index] = {1.25};
  seed[l.ankle.index] = {.3};
  seed[l.adduction.index] = {0};
  std::vector<Control> active{l.hip, l.adduction, l.knee, l.ankle};
  auto fit = solve(r, seed, tip, deep.at(tip), {}, 1.e-7, active);
  check(fit.pose[h.tilt.index] == seed[h.tilt.index] && fit.pose[l.rotation.index] == seed[l.rotation.index]);
  rejects([&] { solve(r, seed, tip, deep.at(tip), {}, 1.e-7, {l.hip, l.hip}); });
  std::cout << std::format("IK {:.6g} m\n", fit.residual);
  check(fit.reached);
  r.validate(fit.pose);
  auto far = solve(r, p, tip, y * 5, {}, 1.e-7, active);
  check(!far.reached && far.residual > 3);
  r.validate(far.pose);
}
} // namespace
int main() {
  curves();
  exercise({{.42, .39}});
  exercise({{.48, .35}, .2, .56, .31, .23, .26});
  rejects([] { human({{0, .4}}); });
}
