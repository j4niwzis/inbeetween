// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.direction;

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
// Compare with all independent pairs in original face order. Include tied
// spatial keys, shared corners, coincident surfaces and partial displacements.
void check_self_contacts() {
  using namespace ib::surface;
  std::mt19937 rng(189);
  std::uniform_real_distribution<double> offset(-.9, .9);
  for (int count : {1, 2, 3, 5, 8, 15, 16, 17, 33, 65}) {
    Points x, goal;
    Faces faces;
    for (int i = 0; i < count; ++i) {
      auto a = int(x.size());
      double z = i < 2 ? 0 : offset(rng);
      double u = i < 2 ? 0 : offset(rng);
      x.insert(x.end(), {{u, 0, z}, {u + .7, 0, z}, {u, .6, z}});
      faces.push_back({i % 5 == 4 ? a - 3 : a, a + 1, a + 2});
    }
    for (auto p : x)
      goal.push_back({p.x + offset(rng), p.y, p.z + offset(rng)});
    Tree tree(x, goal, faces);
    for (double clearance : {0., .00065}) {
      Scalars expected(x.size(), .91), actual = expected;
      int hits = 0;
      for (int i = 0; i < count; ++i)
        for (int j = i + 1; j < count; ++j) {
          bool adjacent = false;
          for (int a : faces[i].id)
            for (int b : faces[j].id)
              adjacent |= a == b;
          if (adjacent)
            continue;
          double fraction =
              allowed(Tri({x.data(), goal.data()}, faces[i]), Tri({x.data(), goal.data()}, faces[j]), clearance);
          if (fraction < 1) {
            ++hits;
            for (auto f : {faces[i], faces[j]})
              for (int k : f.id)
                expected[k] = std::min(expected[k], fraction);
          }
        }
      int found =
          restrict_surface(count, x.data(), goal.data(), faces.data(), tree.query.data(), tree.size, x.data(),
                           goal.data(), faces.data(), tree.boxes.data(), tree.ids.data(), actual.data(), 1, clearance);
      check(hits == found && expected == actual);
    }
  }
}
namespace shot_test {
using namespace ib::direction;
struct Actor {};
struct Pants {};
struct Wide {};
struct Front {};
inline constexpr auto shot = scene(character<Actor>(animation(7, 8, 22), eyelids(7, 8, .1, .2),
                                                    garment<Pants>(simulation(132), folds({.cuff_strength = 0}))),
                                   camera<Wide>(Degrees{47}), camera<Front>(Degrees{92}));
inline constexpr auto plan = compile<shot>();
inline constexpr auto single = select<Front>(shot);
inline constexpr auto pan = scene(shot.subject, camera<Wide>(orbit(7, 11, Degrees{-10}, Degrees{170})));
static_assert(compile<pan>().camera_at<Wide>(6).azimuth == -10);
static_assert(compile<pan>().camera_at<Wide>(9).azimuth == 80);
static_assert(compile<pan>().camera_at<Wide>(12).azimuth == 170);
static_assert(compile<single>().views == 1 && single.view<Front>().azimuth == 92);
static_assert(plan.views == 2 && plan.eyelid.folded == 2 && plan.eyelid.live == 1);
static_assert(ib::expr::Executor<plan.eyelid>::run({7}) == .1);
static_assert(ib::expr::Executor<plan.eyelid>::run({8}) == .2);

struct Feed {
  int& reads;
  Fit data;
  Fit read(int) {
    ++reads;
    return data;
  }
};
Take actor() {
  Take take{};
  take.first = 7;
  take.track.resize(2);
  for (auto& action : take.track) {
    Transform identity{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}};
    action.world = action.trunk = action.joints[0] = action.joints[5] = identity;
  }
  auto& m = take.model;
  m.bind = {{-100, 0, 1100}, {100, 0, 1100}, {0, 0, 1500}};
  m.weights.resize(3);
  for (auto& row : m.weights)
    row[0] = 1;
  for (auto& hand : m.hands)
    hand.resize(40);
  auto size = 3 + 2 * (40 + 17 * 36);
  m.rest.resize(size);
  m.tone.resize(size);
  m.flutes.resize(size);
  m.triangles.push_back({0, 1, 2, 5, {}});
  return take;
}
void exercise(const Surface& raw, const Surface& obstacle, const Legs& legs, const Patterns& guides) {
  int reads = 0;
  auto player = plan.bind(actor(), Feed{reads, {{obstacle, raw, {}}, legs}}, guides);
  static_assert(plan.layout<Feed>().level.size() == 9);
  using Solo = decltype(compile<single>().bind(actor(), std::declval<Feed>(), guides));
  static_assert(Solo::layout.level.size() == 8);
  check(reads == 0);
  rejected([&] { player.evaluate(6); });
  player.evaluate(7);
  auto first = player.pixels<Wide>();
  check(first != player.pixels<Front>());
  player.evaluate(7);
  check(player.revision<Image<Wide>{}>() == 1 && reads == 1);
  player.camera<Wide>().azimuth = 20;
  player.evaluate(7);
  check(player.pixels<Wide>() != first);
  check(player.revision<Image<Wide>{}>() == 2 && player.revision<Image<Front>{}>() == 1);
  check(player.revision<Stage::pose>() == 1 && player.revision<Stage::actor>() == 1);
  check(player.revision<Stage::cloth>() == 1 && player.revision<Stage::garment>() == 1 &&
        player.revision<Stage::lighting>() == 1);
  player.style.strength = 0;
  player.evaluate(7);
  check(reads == 1 && player.revision<Stage::actor>() == 1 && player.revision<Stage::garment>() == 2);
  check(player.revision<Stage::lighting>() == 2 && player.revision<Image<Front>{}>() == 2);
  check(std::ranges::all_of(player.garment().displacement, [](double v) { return std::abs(v) < 1.e-12; }));
  player.style.strength = -1;
  rejected([&] { player.evaluate(7); });
  rejected([&] { player.pixels<Wide>(); });
  player.style.strength = 1;
  player.camera<Wide>() = shot.view<Wide>();
  player.evaluate(7);
  check(reads == 1 && player.pixels<Wide>() == first);
  auto original = player.garment().displacement;
  player.evaluate(8);
  check(reads == 2 && player.garment().displacement == original);
  auto changed = guides;
  for (auto& stage : changed)
    stage.front().mm *= .5;
  player.patterns(changed);
  player.evaluate(8);
  check(reads == 2 && player.garment().displacement != original);
  player.patterns(guides);
  player.evaluate(8);
  check(reads == 2 && player.garment().displacement == original);
}
} // namespace shot_test
} // namespace
int main() {
  check_self_contacts();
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
  shot_test::exercise(raw, obstacle, legs, guides);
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
