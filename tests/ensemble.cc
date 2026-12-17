// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.direction;

namespace {
using namespace ib::direction;
struct Host {};
struct Guest {};
struct Coat {};
enum class Object { lever, grip };
enum class Mark { hand };
using Lever = ib::From<Object::lever, double>;
int calls{};
double lever(FrameTime k) { return k.value * .25; }
double reach(FrameTime k, Lever angle) { return k.value + angle.value; }
int arrive(FrameTime k) {
  ++calls;
  return k.value;
}
double press(FrameTime, OnStage<Guest, int> guest, Lever angle) { return guest.value.value() - angle.value; }

consteval auto blocking() {
  auto coat = garment<Coat>(simulation(96), folds());
  auto blink = eyelids(15, 17, 0, 1);
  // Start late and deliberately declare the grip before its dependencies.
  return scene(animation(12, 24, 24),
               cuts<Mark>(perspective(12, {0, 0, 3}, {}, 2, {0, 0, 6}),
                          follow(16, Mark::hand, {1, 0, 0}, .3), aim_at(21, Mark::hand, {0, 1, 1}, 1)),
               cuts<Mark>(perspective(14, {-1, 0, 0}, {}, 4)),
               interaction<Object::grip, press>(animation(17, 18, 24)),
               perform<reach>(character<Host>(animation(12, 24, 24), blink, coat)),
               perform<arrive>(character<Guest>(animation(16, 20, 24), blink, coat)), prop<Object::lever, lever>());
}
constexpr auto story = blocking();
constexpr auto plan = compile<story>();
constexpr auto single = scene(story.clip, story.main, std::get<1>(story.parts), prop<Object::lever, lever>());
static_assert(plan.layout.level.size() == 5);

void check(bool value, std::source_location at = std::source_location::current()) {
  if (!value)
    throw std::logic_error(std::format("Scene check failed at line {}", at.line()));
}
} // namespace

int main() {
  auto player = plan.bind();
  auto locate = [](Mark) { return ib::geo::Vector{2, 0, 1}; };
  player.evaluate(13, true);
  check(player.camera().resolve(locate).pos.z == 3.25 && !player.actor<Guest>() && calls == 0);
  player.evaluate(16);
  check(player.actor<Guest>() == 16 && !player.get<Object::grip>() && player.camera().resolve(locate).pos.x == 3);
  player.evaluate(18);
  check(player.get<Object::grip>() == 13.5 && player.actor<Host>() == 22.5);
  auto version = player.revision<Cast<Host>{}>();
  player.evaluate(18, true);
  check(player.camera().lens.span == 4 && calls == 2 && player.revision<Cast<Host>{}>() == version);
  player.evaluate(21);
  auto camera = player.camera().resolve(locate);
  check(camera.pos.y == 1 && camera.target.x == 2 && !player.actor<Guest>() && !player.get<Object::grip>());
  player.evaluate(17);
  check(player.get<Object::grip>() == 12.75 && calls == 3);
  for (int k : {11, 25}) {
    try {
      player.evaluate(k);
      check(false);
    } catch (const std::out_of_range&) {
    }
  }
  auto one = compile<single>().bind();
  one.evaluate(24);
  check(one.actor<Host>() == 30);
  std::println("Ensemble checks passed");
}
