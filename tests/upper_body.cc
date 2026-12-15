// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.upper_body;
namespace {
using namespace ib;
using namespace ib::upper_body;
void check(bool valid, std::source_location at = std::source_location::current()) {
  if (!valid)
    throw std::runtime_error(std::format("Upper body check failed at {}", at.line()));
}
void rejects(auto f) {
  try {
    f();
  } catch (const std::invalid_argument&) {
    return;
  }
  throw std::runtime_error("Expected a binding error");
}
void valid(const geo::Pose<geo::Proxy>& pose) {
  const auto& p = pose.positions();
  const auto& triangles = pose.rest().geometry().triangles;
  for (auto i : triangles.indices()) {
    auto [a, b, c] = triangles[i].vertices;
    check(norm(cross(p[b].xyz - p[a].xyz, p[c].xyz - p[a].xyz)) > 1.e-10);
  }
}
} // namespace
int main() {
  rig::Dimensions d{{.38, .41}, .16, .45, .25, .23, .24, .29, .098, .018};
  auto h = rig::human(d, {.36}), old = rig::human(d);
  Surface top({11, 1}, h);
  Collar collar({12, 1}, top, .004);
  geo::Pose<geo::Proxy> skin(top.rest()), band(collar.rest());
  auto q = h.rig.rest();
  auto run = [&] {
    auto f = h.rig.forward(q);
    top.update(h, f, skin);
    collar.update(skin, band);
    valid(skin);
    valid(band);
    return f;
  };
  auto bind = run();
  auto rest = [&](unsigned j, unsigned i) { return top.rest().geometry().positions[Surface::index(j, i)].xyz; };
  auto at = [&](unsigned j, unsigned i) { return skin.positions()[Surface::index(j, i)].xyz; };
  for (auto i : skin.positions().indices())
    check(norm(skin.positions()[i].xyz - top.rest().geometry().positions[i].xyz) < 1.e-10);
  check(std::abs(norm(band.positions()[Collar::index(0, 30)].xyz - at(27, 32)) - .004) < 1.e-10);
  q[h.right.raise.index] = {1.7};
  run();
  check(at(16, 16).y > rest(16, 16).y + .01);
  check(norm(at(16, 48) - rest(16, 48)) < 1.e-10);
  for (int i = -30; i <= 30; ++i) {
    double a = i / 30.;
    q[h.nod.index] = {a * .65};
    q[h.turn_head.index] = {a * .71};
    q[h.lean.index] = {a * .19};
    auto f = run();
    auto prior = old.rig.forward(q);
    for (auto axis : {rig::x, rig::y, rig::z})
      check(norm(f[h.head].rotate(axis) - prior[old.head].rotate(axis)) < 1.e-10);
    if (i)
      check(norm(f[h.head].origin - prior[old.head].origin) > 1.e-6);
    for (unsigned c = 0; c < Surface::sides; ++c) {
      check(norm(at(0, c) - rest(0, c)) < 1.e-10);
      check(norm(at(60, c) - f[h.head].apply(bind[h.head].inverse().apply(rest(60, c)))) < 1.e-10);
    }
  }
  rejects([&] { rig::human(d, {1.01}); });
  rejects([&] { Surface invalid({11, 2}, h, {-.01}); });
  rejects([&] { Collar invalid({12, 2}, top, 0); });
  rejects([&] { collar.update(band, skin); });
  d.socket_height += .01;
  rejects([&] { top.update(rig::human(d), bind, skin); });
}
