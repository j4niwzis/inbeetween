// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.tissue;
import inbetween.collision;

namespace {
using namespace ib::tissue;
void check(bool valid, std::source_location at = std::source_location::current()) {
  if (!valid)
    throw std::runtime_error(std::format("Tissue check failed at {}", at.line()));
}
void rejects(auto f) {
  try {
    f();
  } catch (const std::logic_error&) {
    return;
  }
  throw std::runtime_error("Expected tissue rejection");
}
void capsule() {
  using namespace ib::collision;
  Triangle t{{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}};
  Capsule c{{.3, .3, .05}, {.3, .3, .3}, .1};
  auto hit = distance(t, c);
  check(std::abs(hit.gap + .05) < 1.e-12);
  check(ib::geo::norm(hit.a.point - Vector{.3, .3, 0}) < 1.e-12);
  c.start.z = -.1;
  check(std::abs(distance(t, c).gap + .1) < 1.e-12);
  c = {{.2, -1, .12}, {.2, 0, .12}, .1};
  check(std::abs(distance(t, c).gap - .02) < 1.e-12);
  c.radius = -1;
  rejects([&] { distance(t, c); });
}
void derivative(const Patch& patch, State s, const Loading& drive) {
  auto potential = patch.evaluate(s, drive);
  auto a = s, b = s;
  // A fiber at its slack threshold has different second derivatives on
  // either side. Its centred slope error can decay linearly in the step.
  for (double step : {1.e-8, 1.e-9}) {
    double analytic = 0;
    for (std::size_t i = 0; i < s.muscle.size(); ++i) {
      Vector direction{std::cos(.7 * i), std::sin(.4 * i), std::cos(.1 * i)};
      analytic += ib::geo::dot(direction, potential.gradient[i]);
      a.muscle[i] = s.muscle[i] + direction * step;
      b.muscle[i] = s.muscle[i] - direction * step;
    }
    double numerical = (patch.evaluate(a, drive).joules - patch.evaluate(b, drive).joules) / (2 * step);
    check(std::abs(numerical - analytic) < 2.e-7 * (1 + std::abs(analytic)));
  }
}
void exercise() {
  auto h = ib::rig::human({{.42, .39}});
  auto pose = h.rig.rest();
  Patch patch({Quality::interactive});
  auto s = patch.initial();
  auto before = s;
  auto route = 0.;
  for (int i = 1; i <= 120; i++) {
    auto stretch = std::clamp(std::min(i, 40 - i) / 20., 0., 1.) * .06;
    auto active = std::clamp(std::min(i - 40, 80 - i) / 20., 0., 1.) * .9;
    pose[h.right.knee.index] = {std::clamp((i - 80) / 40., 0., 1.) * 2 * std::numbers::pi / 3};
    auto d = load(h, h.rig.forward(pose), h.right, stretch, active);
    auto r = patch.advance(s, d);
    if (i == 20 || i == 60 || i == 120)
      derivative(patch, s, d);
    check(!r.muscle.inverted && !r.fat.inverted && r.attachment_error < 1.e-12);
    check(std::abs(r.muscle.change()) < .015 && std::abs(r.fat.change()) < .04);
    check(r.penetration < 1.e-6 && r.boundary_error < 1.e-9);
    if (i == 20) {
      check(r.fiber_stretch > 1.015 && r.tension > 0);
      route = r.route_length;
    }
    if (i == 60)
      check(r.fiber_stretch < .99 && r.slip > .001);
    if (i == 120)
      check(r.compression > .001 && r.fat.minimum_ratio < .9 && std::abs(r.route_length - route) > .005);
  }
  auto saved = s;
  auto bad = Loading{};
  bad.activation = 2;
  rejects([&] { patch.advance(s, bad); });
  check(s == saved);
  auto flipped = before;
  flipped.muscle[0].x += .09;
  auto copy = flipped;
  rejects([&] { patch.advance(flipped, {}); });
  check(flipped == copy);
  for (auto profile : {Quality::preview, Quality::final}) {
    Patch p({profile});
    auto state = p.initial();
    auto report = p.advance(state, {});
    check(report.muscle.minimum_ratio > .9 && report.fat.minimum_ratio > .9);
    rejects([&] { p.advance(s, {}); });
    rejects([&] { p.surface(s, .5, .5); });
  }
}
void edits() {
  using namespace ib;
  Model key{Quality::interactive};
  std::vector<Loading> inputs(6);
  for (auto& d : inputs)
    d.activation = .3;
  Study history(key, inputs, {250000, 0, 2, {}});
  SceneTime t{Rational(4, 120)};
  auto first = history.seek(t);
  check(first.replayed == 4);
  auto& s = std::get<0>(first.snapshot.get().values);
  auto saved = s;
  auto a = history.patch().render(s, 8, 4);
  auto b = history.patch().render(s, 24, 12);
  check(a.triangles.size() == 64 && b.triangles.size() == 576 && s == saved);
  for (unsigned j = 0; j <= 8; j++)
    for (unsigned k = 0; k <= 4; k++)
      check(a.vertices[j * 5 + k] == b.vertices[3 * j * 13 + 3 * k]);
  history.configure(key);
  auto cached = history.seek(t);
  check(cached.source == RestoreSource::memory && cached.replayed == 0);
  check(std::get<0>(cached.snapshot.get().values) == saved);
  auto later = history.seek({Rational(5, 120)});
  auto expected = saved;
  history.patch().advance(expected, inputs[4]);
  check(std::get<0>(later.snapshot.get().values) == expected);
  for (int edit = 0; edit < 4; edit++) {
    if (edit == 0)
      key.material.shear *= 1.1;
    if (edit == 1)
      key.region.width *= .95;
    if (edit == 2)
      ++key.solver_revision;
    if (edit == 3)
      ++key.rest_revision;
    history.configure(key);
    auto fresh = history.seek(t);
    check(fresh.source == RestoreSource::initial && fresh.replayed == 4);
    rejects([&] { history.patch().advance(saved, {}); });
  }
}
} // namespace
int main() {
  capsule();
  exercise();
  edits();
  std::cout << "Passive stretch, contraction, attachment, compression, sliding, rollback and history OK\n";
}
