// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.wardrobe;

namespace {
using namespace ib;
using namespace ib::cloth;
using namespace ib::wardrobe;
void check(bool valid, std::source_location at = std::source_location::current()) {
  if (!valid)
    throw std::runtime_error(std::format("Cloth check failed at line {}", at.line()));
}
void elastic() {
  Pattern p{{}, {{0, 1, .1, Mode::warp}}, {0, 1}};
  State s{{{0, 0, 0}, {.14, 0, 0}}, Points(2)};
  Drive d{s.x, Points(2), {}};
  Fabric f;
  auto soft = solve(p, f, s, d, .01);
  f.warp = 0;
  auto stiff = solve(p, f, s, d, .01);
  check(soft.x[1].x < .14 && soft.x[1].x > stiff.x[1].x);
  check(std::abs(stiff.x[1].x - .1) < 1.e-10 && stiff.x[0] == s.x[0]);
  f.friction = -1;
  try {
    solve(p, f, s, d, .01);
    check(false);
  } catch (const std::invalid_argument&) {
  }
}
void rubbing() {
  auto x = Vector{0, 0, .099};
  Body b{{{-.2, 0, 0}, {.2, 0, 0}, .1}, {{-.201, 0, 0}, {.199, 0, 0}, .1}};
  auto smooth = x, rough = x;
  check(collide(smooth, x, b, 0, 0) && collide(rough, x, b, 0, .4));
  check(smooth.x == 0 && std::abs(rough.x - .0004) < 1.e-9);
  check(std::abs(rough.z - .1) < 1.e-9);
}
void sheets() {
  // The moving tip lands in the interior, far from the three fixed vertices.
  Pattern p{{{0, 1, 2}, {3, 4, 5}}, {}, {0, 0, 0, 1, 1, 1}};
  State s{{{-.2, -.2, 0}, {.2, -.2, 0}, {0, .2, 0}, {0, 0, .006}, {.02, 0, .05}, {0, .02, .05}}, Points(6)};
  s.velocity[3] = {.10, 0, -1.};
  Drive d{s.x, Points(6), {}};
  Fabric f;
  f.drag = 0;
  f.gap = 0;
  auto off = solve(p, f, s, d, .01);
  check(off.x[3].z < 0 && crossings(p, off) == 1);
  f.gap = .005;
  f.self_friction = 0;
  auto slick = solve(p, f, s, d, .01);
  f.self_friction = .5;
  auto on = solve(p, f, s, d, .01);
  check(on.self_contacts && !crossings(p, on));
  check(std::abs(on.x[3].z - f.gap) < 1.e-9 && on.x[3].x < slick.x[3].x);
}
void edit() {
  Limb a{{0, 0, .9}, {0, .04, .5}, {0, 0, .1}}, b{{0, -.08, .82}, {0, .16, .46}, {0, 0, .1}};
  Cut cut;
  cut.rows = 10;
  cut.sides = 8;
  auto panel = std::make_shared<Panel>(a, cut);
  auto at = [](int n) { return frame_time({n}, Rate(22)); };
  Controls c{panel, {}, Recording<Limb>({{at(0), a}, {at(5), b}}), {}};
  Playback original(c);
  auto base = original.seek(at(5));
  auto reference = base.get().get<Channel::garment>();
  Simulation skipped(track(c));
  for (int i = 1; i < 5; ++i)
    skipped.advance_to(at(i));
  auto last = skipped.advance_to(at(5));
  check(reference.x == last.get().get<Channel::garment>().x);
  c.pulls.push_back({.6, .15, {1, 0, 0}, Recording<double>({{at(0), 0}, {at(2), 0}, {at(5), 65}})});
  original.seek(at(1));
  auto replay = original.seek(at(5));
  check(replay.get().get<Channel::garment>().x == reference.x);
  original.edit(c);
  auto next = original.seek(at(5));
  auto changed = next.get().get<Channel::garment>();
  check(changed.x != reference.x && changed.x.front() == reference.x.front() && changed.x.back() == reference.x.back());
  Mesh mesh;
  panel->append(mesh, changed, 0);
  check(mesh.vertices.size() == 88 && mesh.faces.size() == 80);
}
} // namespace
int main() {
  elastic();
  rubbing();
  sheets();
  edit();
  std::println("Elasticity, sliding body, self-contact, friction, replay and art direction OK");
}
