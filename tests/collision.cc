// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.collision;
import inbetween.arm;
import inbetween.garment;
import inbetween.ring_surface;

namespace {
using namespace ib::geo;
using namespace ib::collision;
void check(bool value, std::source_location where = std::source_location::current()) {
  if (!value)
    throw std::runtime_error(std::format("Check failed on line {}", where.line()));
}
void close(double a, double b, double tolerance = 1.e-10,
           std::source_location where = std::source_location::current()) {
  if (!(std::abs(a - b) <= tolerance))
    throw std::runtime_error(std::format("Line {} got {} expected {}", where.line(), a, b));
}
template <class E> void rejects(auto fn) {
  try {
    fn();
  } catch (const E&) {
    return;
  }
  throw std::runtime_error("Expected failure");
}
Triangle shift(Triangle t, Vector delta) {
  for (auto& p : t)
    p = p + delta;
  return t;
}
Triangle tip(double x, double y, double z) {
  return {{{x, y, z}, {x + .003, y, z + .01}, {x, y + .003, z + .01}}};
}
ProxyRest soup(std::uint64_t id, const std::vector<Triangle>& faces, std::uint64_t revision = 1) {
  Geometry<Proxy> g;
  g.positions = Positions<Proxy>(faces.size() * 3);
  for (auto [i, face] : std::views::zip(std::views::iota(0u), faces)) {
    for (auto [j, p] : std::views::zip(std::views::iota(3 * i), face)) {
      g.ids.append({j + 301});
      g.positions.set({j}, {p});
    }
    g.triangles.append({{999 - i}, {{{3 * i}, {3 * i + 1}, {3 * i + 2}}}});
  }
  return ProxyRest({id, revision}, std::move(g));
}
void set(ProxyPose& p, unsigned face, Triangle t) {
  for (auto [i, x] : std::views::zip(p.rest().geometry().triangles[{face}].vertices, t))
    p.set(i, {x});
}
void verify(Witness w, const Triangle& t) {
  Vector x{};
  for (auto [v, k] : std::views::zip(t, w.weights)) {
    check(k >= -1.e-12);
    x = x + v * k;
  }
  close(std::accumulate(w.weights.begin(), w.weights.end(), 0.), 1);
  close(norm(x - w.point), 0);
}
void report(std::string_view name, const Impact& impact) {
  const auto& d = impact.first;
  const auto a = d.a.point, b = d.b.point;
  std::cout << std::format(
      "{} at {:.8f} A ({:.5f}, {:.5f}, {:.5f}) B ({:.5f}, {:.5f}, {:.5f}) end gap {:.6f} m, residual {:.6f} m\n", name,
      impact.time, a.x, a.y, a.z, b.x, b.y, b.z, impact.end.gap, std::max(0., -impact.end.gap));
}
const Triangle thigh{{{-.2, -.2, 0}, {.2, -.2, 0}, {0, .2, 0}}};
const Plane floor_plane{{19, 1}, {0, 0, 1}, 0};
void examples() {
  auto start = tip(0, 0, .036), end = tip(0, 0, -.044);
  ProxyPose hand(soup(1, {start})), moved(hand), leg(soup(2, {thigh}));
  set(moved, 0, end);
  Surface a(hand, moved), b(leg, leg);
  auto crossing = a.against(b, {.004});
  check(crossing.contacts.size() == 1);
  const auto& hit = crossing.contacts.front().impact;
  close(hit.time, .4, 2.e-7);
  close(hit.end.gap, .03);
  close(hit.first.gap, 0, 1.e-8);
  close(hit.first.normal.z, 1);
  verify(hit.first.a, a.motion({0}).at(hit.time));
  verify(hit.first.b, thigh);
  report("Hand / thigh", hit);
  History cache;
  cache.update(crossing, .01);
  check(cache.active().empty());
  auto thin = a.against(b);
  close(thin.contacts.at(0).impact.time, .45, 2.e-7);
  rejects<Unresolved>([&] { a.against(b, {0, 1.e-9, 1}); });
  auto initial = tip(0, 0, .003);
  set(hand, 0, initial);
  set(moved, 0, tip(0, 0, .05));
  a.refit(hand, moved);
  auto away = a.against(b, {.004});
  close(away.contacts.at(0).impact.time, 0);
  close(away.contacts.at(0).impact.first.gap, -.001);
  cache.update(away, .01);
  check(cache.active().empty());

  // A different corner becomes lowest during the step.
  Triangle sole{{{0, 0, .03}, {.12, 0, .04}, {0, .06, .02}}};
  ProxyPose foot(soup(3, {sole})), landed(foot);
  sole[0].z = -.01;
  sole[1].z = -.005;
  sole[2].z = .01;
  set(landed, 0, sole);
  auto ground = Surface(foot, landed).against(floor_plane);
  auto plant = ground.contacts.at(0).impact;
  check(!ground.contacts.front().b);
  close(plant.time, .75);
  close(plant.first.a.point.z, 0);
  close(plant.end.gap, -.01);
  report("Sole / plane", plant);
  auto finger = sweep({start, end}, floor_plane);
  close(finger.value().time, .45);
  rejects<std::invalid_argument>([&] { a.against(Plane{{1, 1}, {0, 0, .5}, 0}); });
  rejects<std::invalid_argument>([&] { a.against(b, {-.01}); });

  Triangle strip{{{-.1, 0, 0}, {.1, 0, 0}, {.1, -.005, 0}}};
  Triangle flap{{{0, -.1, .02}, {0, .1, .02}, {.005, .1, .02}}};
  ProxyPose cloth(soup(4, {strip, flap})), folded(cloth);
  set(folded, 1, shift(flap, {.03, 0, -.04}));
  Surface folds(cloth, folded);
  auto self = folds.against(folds, {.002});
  check(self.contacts.size() == 1);
  auto slide = self.contacts.front().impact;
  close(slide.time, .45, 3.e-7);
  close(slide.end.gap, .018);
  for (auto w : {slide.first.a, slide.first.b})
    check(std::ranges::count_if(w.weights, [](double x) { return x > 0; }) == 2);
  report("Cloth edges", slide);
}
ProxyRest patch() {
  Geometry<Proxy> g;
  g.positions = Positions<Proxy>(4);
  for (auto i : g.positions.indices()) {
    g.ids.append({70 + i.value});
    g.positions.set(i, {{.1 * (i.value % 2), .1 * (i.value / 2), 0}});
  }
  g.triangles.append({{10}, {{{0}, {1}, {2}}}});
  g.triangles.append({{20}, {{{1}, {3}, {2}}}});
  return {{21, 3}, std::move(g)};
}
void persistent() {
  ProxyPose flat(patch()), point(soup(20, {tip(.049, .049, .001)}));
  Surface a(point, point), b(flat, flat);
  check(b.against(b).tested == 0);
  check(!b.closest(b, .5));
  History cache;
  auto update = [&](double x, double z) {
    auto finger = tip(x, x, z);
    if (z < 0) {
      finger[1].z -= .02;
      finger[2].z -= .02;
    }
    set(point, 0, finger);
    a.refit(point, point);
    cache.update(a.against(b, {.0011}), .01);
  };
  auto active = [&] {
    check(cache.active().size() == 1);
    return cache.active().front();
  };
  update(.049, .001);
  check(active().contact.b->face.value == 10);
  auto id = active().id;
  cache.impulse(id, .42);
  update(.051, .001);
  check(active().id == id && active().contact.b->face.value == 20);
  close(active().normal_impulse, .42);
  update(.051, -.001);
  check(active().id != id);
  close(active().normal_impulse, 0);
  id = active().id;
  update(.081, -.001);
  check(active().id != id);
  id = active().id;
  update(.081, .1);
  check(cache.active().empty());
  update(.081, .001);
  check(active().id != id);
  id = active().id;
  ProxyPose remeshed(patch());
  rejects<std::invalid_argument>([&] { b.refit(flat, remeshed); });
  b.refit(remeshed, remeshed);
  update(.081, .001);
  check(active().id != id);
  id = active().id;
  point = ProxyPose(soup(20, {tip(.081, .081, .001), tip(1, 1, 1)}, 2));
  update(.081, .001);
  check(active().id != id);
}
void analytic() {
  Triangle blade{{{0, 0, -.01}, {0, .02, .01}, {.01, 0, -.01}}};
  auto pierced = distance(blade, thigh);
  close(pierced.gap, 0);
  verify(pierced.a, blade);
  verify(pierced.b, thigh);
  auto target = Triangle{{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}};
  // Isolated tangency. Only one vertex touches the origin at t = 1/3.
  Triangle t{{{-1, 1, 0}, {-1, 1, .1}, {-1, .9, .1}}};
  auto touch = sweep({t, shift(t, {3, -3, 0})}, Motion{target, target});
  close(touch.value().time, 1. / 3, 1.e-7);
  auto miss = shift(t, {0, 0, .001});
  check(!sweep({miss, shift(miss, {3, -3, 0})}, Motion{target, target}));
  auto degenerate = t;
  degenerate[1] = degenerate[0];
  rejects<Unresolved>([&] { distance(degenerate, target); });
}
// Move a diagnostic plane through the sample, independently counting
// intersected faces from the two sets of signed vertex heights.
void sleeve() {
  ib::Mesh mesh;
  auto generate = [&](int i) { ib::shape_arm(mesh, ib::solve_pose({i, ib::angle(i)})); };
  generate(0);
  const TopologyKey key{104, 1};
  RingSurface proxy(key, mesh);
  ProxyPose previous(proxy.rest()), current(previous);
  Surface surface(previous, current);
  const auto& g = proxy.rest().geometry();
  auto [lo, hi] =
      std::ranges::minmax(g.positions.indices() | std::views::transform([&](auto i) { return g.positions[i].xyz.y; }));
  std::size_t count = 0, tested = 0;
  for (int f : std::views::iota(0, ib::frames)) {
    generate(f);
    proxy.update(key, mesh, current);
    surface.refit(previous, current);
    Plane plane{{99, 1}, {0, 1, 0}, lo + (hi - lo) * (.001 + .015 * f / ib::frames)};
    auto hits = surface.against(plane);
    std::size_t expected = 0;
    for (auto i : g.triangles.indices()) {
      const auto& tri = g.triangles[i];
      double earliest = 2;
      for (auto v : tri.vertices) {
        const auto a = previous.positions()[v].xyz.y - plane.offset;
        const auto b = current.positions()[v].xyz.y - plane.offset;
        if (a <= 0)
          earliest = 0;
        else if (b <= 0)
          earliest = std::min(earliest, a / (a - b));
      }
      if (earliest > 1)
        continue;
      const auto& hit = hits.contacts.at(expected++);
      check(hit.a.face == tri.id);
      close(hit.impact.time, earliest);
    }
    check(expected == hits.contacts.size());
    count += expected;
    tested += hits.tested;
    std::swap(previous, current);
  }
  std::size_t total = g.triangles.size() * ib::frames;
  check(count > 0 && tested < total);
  std::cout << std::format("Sleeve and plane over {} poses, {} hits, {} of {} candidate faces tested\n", ib::frames,
                           count, tested, total);
}
void exhaustive() {
  std::vector<Triangle> tips, plates;
  for (auto i : std::views::iota(0, 16)) {
    tips.push_back(tip(i, 0, .026));
    plates.push_back(shift(thigh, {double(i), 0, 0}));
  }
  ProxyPose x(soup(40, tips)), y(soup(41, plates)), u(x), v(y);
  Surface a(x, x), b(y, y);
  for (auto k : std::views::iota(0, 5)) {
    for (auto i : std::views::iota(0u, 16u)) {
      const double scale = k == 1 ? -1. : 1.;
      auto p = tip(scale * i, 0, k == 0 ? .002 : .026);
      auto q = shift(thigh, {scale * i, 0, 0});
      set(x, i, p);
      set(y, i, q);
      set(u, i, shift(p, {0, 0, k == 1 ? -.06 : k == 2 ? .04 : k == 3 ? -.022 : k == 4 ? -.03 : 0.}));
      if (k == 4)
        q[2].z += .004 * i;
      set(v, i, q);
    }
    a.refit(x, u);
    b.refit(y, v);
    auto actual = a.against(b, {.004});
    check(actual.tested <= 16);
    check(actual.contacts.size() == (k == 2 ? 0 : 16));
    auto nearest = a.closest(b, .37, .004).value();
    auto best = std::tuple{std::numeric_limits<double>::infinity(), 0u, 0u};
    std::size_t n = 0;
    for (unsigned i = 16; i-- > 0;)
      for (unsigned j = 16; j-- > 0;) {
        auto d = distance(a.motion({i}).at(.37), b.motion({j}).at(.37));
        best = std::min(best, std::tuple{d.gap, 999 - i, 999 - j});
        auto expected = sweep(a.motion({i}), b.motion({j}), {.004});
        if (!expected)
          continue;
        auto& c = actual.contacts.at(n++);
        check(c.a.face.value == 999 - i && c.b->face.value == 999 - j);
        close(c.impact.time, expected->time);
        close(c.impact.end.gap, expected->end.gap);
        verify(c.impact.first.a, a.motion({i}).at(expected->time));
        verify(c.impact.first.b, b.motion({j}).at(expected->time));
      }
    check(n == actual.contacts.size());
    close(nearest.separation.gap, std::get<0>(best) - .004);
    check(nearest.a.face.value == std::get<1>(best) && nearest.b.face.value == std::get<2>(best));
  }
}
} // namespace
int main() {
  examples();
  analytic();
  persistent();
  exhaustive();
  sleeve();
  std::puts("Swept queries, exhaustive pairs, refit, persistence and expiry OK");
}
