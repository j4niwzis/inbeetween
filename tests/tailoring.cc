// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.trousers;

namespace {
using namespace ib;
using namespace ib::sew;
void check(bool valid, std::source_location at = std::source_location::current()) {
  if (!valid)
    throw std::runtime_error(std::format("Tailoring check failed at {}", at.line()));
}
void angle_gradient() {
  Fold edge{{0, 1, 2, 3}, 1, false};
  Points x{{.1, .2, .3}, {1., .4, .28}, {.12, .84, .05}, {.33, -.57, .82}};
  auto a = dihedral(x, edge);
  for (unsigned i = 0; i < 4; i++)
    for (auto dir : {Vector{1, 0, 0}, Vector{0, 1, 0}, Vector{0, 0, 1}}) {
      auto l = x, r = x;
      l[i] = l[i] - dir * 1.e-6;
      r[i] = r[i] + dir * 1.e-6;
      auto fd = (dihedral(r, edge).radians - dihedral(l, edge).radians) / 2.e-6;
      check(std::abs(fd - dot(dir, a.gradient[i])) < 1.e-7);
    }
}
void paper() {
  auto t = element({0, 1, 2}, {UV{1, .5}, UV{3, 2}, UV{2, 4}}, 0);
  Points x{{0, 1, .5}, {0, 3, 2}, {0, 2, 4}};
  check(norm(interpolate(x, t.face, t.u) - Vector{0, 1, 0}) < 1.e-10);
  check(norm(interpolate(x, t.face, t.v) - Vector{0, 0, 1}) < 1.e-10);
  Assembly a{x, {t}};
  a.finish(.4);
  check(std::abs(3 / a.surface.inverse_mass[0] - .4 * t.area) < 1.e-10);
  auto state = cloth::State{x, Points(3)};
  auto s = step(a, Textile{}, state, {}, {}, .01);
  for (int i = 0; i < 3; i++)
    check(norm(s.x[i] - x[i] - Vector{0, 0, -.000981}) < 1.e-10);
  a.elements.push_back(element({1, 0, 3}, {UV{.25, .25}, UV{0, 0}, UV{0, 1}}, 1));
  a.fitting.push_back({0, 0, 2});
  bool rejected = false;
  try {
    a.finish(.4);
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  check(rejected);
}
void body() {
  Points x{{-.2, -.2, 0}, {.2, -.2, 0}, {0, .2, 0}};
  Assembly a{x, {element({0, 1, 2}, {UV{-.2, -.2}, UV{.2, -.2}, UV{0, .2}}, 0)}};
  a.finish(.4);
  Drive d{{Ball{{0, 0, -.04}, .05}}, {}};
  check(std::abs(min_gap(x, a, d, .03) + .01) < 1.e-10);
  auto old = x;
  check(separate(x, old, a.surface.inverse_mass, {{0, 1, 2}, 0}, d, d, Textile{}));
  check(min_gap(x, a, d, .03) > .001);
}
void constrained_refinement() {
  // A displaced triangle must relieve its stretch while sliding over a sphere.
  Points x{{-.12, -.1, 0}, {.12, -.1, 0}, {0, .15, 0}};
  Assembly a{x, {element({0, 1, 2}, {UV{-.1, -.1}, UV{.1, -.1}, UV{0, .1}}, 0)}};
  a.finish(.32);
  Drive d{{Ball{{0, 0, -.045}, .05}}, {}};
  Textile m;
  m.passes = 1;
  cloth::State old{x, Points(3)};
  auto before = step(a, m, old, d, d, 1. / 132);
  m.refinement = 16;
  auto after = step(a, m, old, d, d, 1. / 132);
  check(min_gap(after.x, a, d, .01) > .0019);
  auto strain = [&](const cloth::State& state) {
    auto& t = a.elements.front();
    return std::max(norm(interpolate(state.x, t.face, t.u)), norm(interpolate(state.x, t.face, t.v)));
  };
  check(strain(after) <= strain(before) + 1.e-8 && strain(after) < 1.036);
  check(step(a, m, old, d, d, 1. / 132).x == after.x);
}
void grading() {
  using namespace ib::trousers;
  auto pattern = [](std::string options) {
    std::istringstream input("0.33 2600 3500 140 0.00018 0.00165 0.13 0.15 5 26 "
                             "0.132 0.093 0.137 60 0.028 " +
                             options +
                             " 0 0.193 0.000 0.007 -0.075 "
                             "5 0.293 -0.024 0.003 -0.036 "
                             "9 0.318 -0.030 0 0 "
                             "22 0.234 0.000 0 0 "
                             "35 0.167 0.040 0 0");
    return sew_panels(read(input), Pose{});
  };
  auto base = pattern("");
  auto fitted = pattern("fit .038 .040 .018 refine 48");
  check(base.design.material.refinement == 0 && fitted.design.material.refinement == 48);
  check(fitted.cloth.fitting == base.cloth.fitting);
  std::set<unsigned> panels;
  for (auto& t : fitted.cloth.elements)
    panels.insert(t.panel);
  check(panels.size() == 8);
  auto drive0 = drive(fitted, fitted.start);
  auto fine = pattern("fit .038 .040 .018 refine 48 mesh 12");
  auto tension = [](const Drive& d) {
    double sum = 0;
    for (auto b : d.supports)
      sum += b.stiffness;
    return sum;
  };
  check(fine.hems[0].size() == 24 && fine.hems[1].size() == 24);
  check(std::abs(tension(drive0) - tension(drive(fine, fine.start))) < 1.e-9);
  std::set<unsigned> unique;
  for (auto& hem : fitted.hems) {
    check(hem.size() == 2 * base_columns);
    for (auto i : hem) {
      check(unique.insert(i).second);
      check(std::ranges::none_of(drive0.supports, [i](Anchor b) { return b.id == i; }));
    }
  }
  for (unsigned i = 0; i < fitted.cloth.elements.size(); ++i) {
    auto& t = fitted.cloth.elements[i];
    for (int k = 0; k < 3; ++k)
      if (unique.contains(t.face[k]))
        check(std::abs(t.paper[k].y - base.cloth.elements[i].paper[k].y - .078) < 1.e-10);
  }
  for (auto str : {"fit -.02 0 0", "fit 0 0 .1", "mesh 0", "mesh 33", "refine -1", "fit 0 .02 0 refine -2"}) {
    bool caught = false;
    try {
      pattern(str);
    } catch (const std::invalid_argument&) {
      caught = true;
    }
    check(caught);
  }
}
void assembled() {
  using namespace ib::trousers;
  std::istringstream input("0.33 2600 3500 140 0.00018 0.00165 0.13 0.15 5 26 "
                           "0.132 0.093 0.137 60 0.028 "
                           "0 0.179 0.000 0.007 -0.075 "
                           "9 0.318 -0.030 0 0 "
                           "22 0.234 0.000 0 0 "
                           "35 0.167 0.040 0 0");
  auto suit = sew_panels(read(input), Pose{});
  auto& a = suit.cloth;
  std::map<std::pair<unsigned, unsigned>, int> uses;
  std::set<unsigned> pieces;
  for (auto& t : a.elements) {
    pieces.insert(t.panel);
    for (int i = 0; i < 3; i++)
      ++uses[std::minmax(t.face[i], t.face[(i + 1) % 3])];
  }
  check(pieces.size() == 6);
  // One connected surface with three boundary circles has Euler number -1.
  check(a.fitting.size() + a.elements.size() + 1 == uses.size());
  std::map<unsigned, std::vector<unsigned>> rim;
  for (auto [e, count] : uses)
    if (count == 1) {
      rim[e.first].push_back(e.second);
      rim[e.second].push_back(e.first);
    }
  std::set<unsigned> visited;
  unsigned loops = 0;
  for (auto& [seed, neighbors] : rim)
    if (!visited.contains(seed)) {
      ++loops;
      auto i = seed, prev = seed;
      do {
        auto& adj = rim.at(i);
        check(adj.size() == 2 && visited.insert(i).second);
        auto next = adj[0] == prev ? adj[1] : adj[0];
        prev = i;
        i = next;
      } while (i != seed);
    }
  check(loops == 3);
  check(std::ranges::all_of(a.surface.inverse_mass, [](double w) { return w > 0; }));
  auto n = transport({1, 0, 0}, {1, 0, 0}, {0, 1, 0});
  check(norm(n - Vector{0, 1, 0}) < 1.e-10);
}
} // namespace
int main() {
  assembled();
  grading();
  constrained_refinement();
  angle_gradient();
  paper();
  body();
  std::println("Grading, free hems, yoke, dihedral finite differences, paper metric, free fall, seam rejection and "
               "interior contact OK");
}
