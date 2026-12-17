// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.effects;

namespace {
using namespace ib::direction;
struct Hero {};
struct Coat {};
enum class Fx { fire, sparks };
enum class ViewId { wide };
int pose(FrameTime k) {
  return k.value;
}
Emitter hand(FrameTime k, OnStage<Hero, int> actor) {
  return {{double(actor.value.value()), 0, 0}, {0, 2, 0}, k.value == 9 ? 0. : 1.};
}
constexpr auto story = scene(
    animation(0, 20, 24), cuts<ViewId>(perspective(0, {0, 0, 4}, {}, 2)),
    cuts<ViewId>(perspective(0, {3, 0, 0}, {}, 2)), effect<Fx::fire, hand>(animation(5, 14, 24), flame(.4, .12)),
    effect<Fx::sparks, hand>(animation(6, 12, 24), streaks(.6, .18, 2, 4)),
    perform<pose>(character<Hero>(animation(5, 14, 24), eyelids(5, 9, 0, 1), garment<Coat>(simulation(96), folds()))));
void check(bool value, std::source_location at = std::source_location::current()) {
  if (!value)
    throw std::logic_error(std::format("Effect check failed at line {}", at.line()));
}
} // namespace

int main() {
  auto player = compile<story>().bind();
  auto fire = [&]() -> const auto& { return player.get<Fx::fire>(); };
  auto sparks = [&]() -> const auto& { return player.get<Fx::sparks>(); };
  player.evaluate(4);
  check(fire().empty() && sparks().empty());
  player.evaluate(5);
  check(!fire().empty() && sparks().empty());
  player.evaluate(6);
  auto a = fire(), b = sparks();
  check(!b.empty());
  for (auto& f : b)
    for (auto p : {f.a, f.b, f.c})
      check(ib::geo::finite(p) && std::abs(p.x - 6) < .22 && p.y >= 0 && p.y <= .6);
  auto revision = player.revision<Fx::fire>();
  player.evaluate(6, true);
  check(player.revision<Fx::fire>() == revision);
  player.evaluate(7);
  check(fire()[0].a.y != a[0].a.y || fire()[0].c.y != a[0].c.y);
  check(sparks()[0].a.y != b[0].a.y);
  player.evaluate(9);
  check(fire().empty() && sparks().empty());
  player.evaluate(12);
  check(!sparks().empty());
  player.evaluate(14);
  check(!fire().empty() && sparks().empty());
  player.evaluate(15);
  check(fire().empty() && sparks().empty());
  player.evaluate(6);
  check(fire() == a && sparks() == b);
  std::println("Effect checks passed");
}
