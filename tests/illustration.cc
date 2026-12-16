// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.illustration;

namespace {
using namespace ib::illustration;
using namespace ib::drape;
void check(bool valid, std::source_location at = std::source_location::current()) {
  if (!valid)
    throw std::runtime_error(std::format("Illustration check failed at {}", at.line()));
}
void rejected(auto operation) {
  try {
    operation();
  } catch (const std::exception&) {
    return;
  }
  check(false);
}
Surface panels() {
  Surface s;
  for (int p = 0; p < 4; p++) {
    int offset = int(s.points.size());
    for (int i = 0; i < 36; i++)
      for (int j = 0; j <= 2; j++)
        s.points.push_back({p * .4 + .08 * j, 0., 1. - .025 * i});
    for (int i = 0; i < 35; i++)
      for (int j = 0; j < 2; j++) {
        int a = offset + i * 3 + j, b = a + 1, c = a + 3, d = c + 1;
        auto add = [&](Face f) {
          if (p == 1 || p == 2)
            std::swap(f.id[1], f.id[2]);
          s.faces.push_back(f);
        };
        if (i % 2) {
          add({a, b, d});
          add({a, d, c});
        } else {
          add({a, b, c});
          add({b, d, c});
        }
      }
  }
  return s;
}
} // namespace
int main() {
  auto raw = panels();
  Surface obstacle{{{0, 2, 0}, {1, 2, 0}, {0, 2, 1}}, {{0, 1, 2}}};
  Drape cloth(raw);
  Patterns guides;
  for (int i = 0; i < 3; i++)
    guides[i].push_back({10, -4, 25, -4, 0, 1, -2. * (i + 1)});
  Legs legs{{{{-.1, 0, 1}, {-.1, 0, .5}, {-.1, 0, 0}}, {{.1, 0, 1}, {.1, 0, .5}, {.1, .1, .9}}}};
  std::vector<Chart> uv = {{-1, 17.5, 0, -1}, {1, 17.5, 0, -1}};
  auto folds = evaluate(uv, guides, legs, 1);
  check(folds[1].height < folds[0].height && folds[0].height < 0);
  auto a = cloth.evaluate(raw, obstacle, obstacle, legs, guides, {.cuff_strength = 0});
  check(a.cloth.faces.size() == 16 * raw.faces.size());
  check(a.material.size() == 37 * a.cloth.faces.size() && a.material[10] == -2);
  check(a.self == 0 && a.lower == 0 && a.upper == 0);
  check(std::ranges::min(a.displacement) < -.001);
  auto b = cloth.evaluate(raw, obstacle, obstacle, legs, guides, {.strength = 0});
  check(std::ranges::all_of(b.displacement, [](double h) { return std::abs(h) < 1.e-12; }));
  auto repeat = cloth.evaluate(raw, obstacle, obstacle, legs, guides, {.cuff_strength = 0});
  check(a.displacement == repeat.displacement && a.material == repeat.material);
  auto broken = raw;
  std::swap(broken.faces[0], broken.faces[1]);
  rejected([&] { cloth.evaluate(broken, obstacle, obstacle, legs, guides); });
  guides[1][0].mm = 1;
  rejected([&] { evaluate(uv, guides, legs, 1); });
  std::istringstream bad("IBSUIT01");
  rejected([&] { load_take(bad); });
  std::istringstream empty;
  rejected([&] { read_sample(empty); });
  // A moving triangle must stop short of a static obstacle.
  Surface plane{{{0, 0, 0}, {1, 0, 0}, {0, 0, 1}}, {{0, 1, 2}}};
  Graph graph(3, plane.faces);
  Obstacle wall(obstacle);
  Contacts contact{graph, plane.faces, wall, wall, .001};
  auto goal = plane.points;
  for (auto& v : goal)
    v.y = 3;
  auto q = contact.project(plane.points, goal);
  check(q[0].y > 1.9 && q[0].y < 2);
  std::println("Illustration checks passed");
}
