# Directing an ensemble

The desktop module `inbetween.direction` supports a cast, props and perspective
cuts in one `consteval` description. See [the executable example](../tests/ensemble.cc)
for a two-actor scene and [the garment study](../tools/s05/README.md) for the
single-actor orbit renderer.

## Example

A guest arrives on frame 16. The lever moves independently. For frames 17
and 18, a contact operation can read both the guest and the lever.

```cpp
import std;
import inbetween.direction;
using namespace ib::direction;

struct Guest {};
struct Coat {};
enum class Object { lever, grip };
enum class Mark { hand };
using Lever = ib::From<Object::lever, double>;

double lever(FrameTime k) { return k.value * .25; }
int arrive(FrameTime k) { return k.value; }
double press(FrameTime, OnStage<Guest, int> guest, Lever angle) {
  return guest.value.value() - angle.value;
}

consteval auto entrance() {
  auto guest = character<Guest>(animation(16, 20, 24), eyelids(15, 17, 0, 1),
                                garment<Coat>(simulation(96), folds()));
  return scene(animation(12, 24, 24),
               cuts<Mark>(perspective(12, {0, 0, 3}, {}, 2),
                          follow(16, Mark::hand, {1, 0, 0}, .3),
                          perspective(21, {0, 0, 3}, {}, 2)),
               prop<Object::lever, lever>(),
               perform<arrive>(guest),
               interaction<Object::grip, press>(animation(17, 18, 24)));
}
inline constexpr auto story = entrance();
inline constexpr auto plan = compile<story>();

int main() {
  auto player = plan.bind();
  player.evaluate(17);
  auto contact = player.get<Object::grip>().value();
  auto view = player.camera().resolve([](Mark) { return ib::geo::Vector{2, 0, 1}; });
  return contact == 12.75 && view.pos.x == 3 ? 0 : 1;
}
```

## Execution

* Frame numbers are absolute and both endpoints are inclusive. `perform` and
  `interaction` take a function reference whose first port is `FrameTime`.
  Each returns an optional result, empty outside its clip. The graph skips the
  function while the track is inactive. Props use ordinary graph operations.
* `OnStage<Id, T>` reads the result of performing actor `Id`. Every actor
  input of an interaction must cover the entire interaction. The clip, rate,
  cast and camera checks run at compile time. The frame graph resolves typed
  dependencies independently of declaration order.
* A perspective lens uses world-space position and target. Span measures
  vertical extent on the target plane. The two optional vector
  arguments after the frame, position, target and span give velocity of the
  position and target in world units per second, relative to the cut.
  `follow` maintains an offset to a landmark. `aim_at` keeps the camera
  position fixed. The application resolves marks after posing.
* Supply a second `cuts<Mark>(...)` immediately after the main track for a
  preview angle. `evaluate(k, true)` follows the main track until the first
  preview cue. Switching views on a frame leaves actor revisions unchanged.
* `compile` creates the typed plan. Each `bind()` owns a separate cache.
  References to results belong to the player and can change on evaluation.
  The application supplies motion, contact, simulation and rendering code.
  This lets the same description drive geometry checks and image production.

## Flame and flying strokes

Import `inbetween.effects` to add procedural world-space geometry to the same scene.
The [executable example](../tests/effects.cc) binds two effects to a single actor.
An emitter callback takes a frame and typed graph inputs. It returns an origin,
a nonzero axis and a strength from zero to one. For example, inside a scene:

```cpp
effect<Fx::fire, hand>(animation(5, 14, 24), flame(.4, .12)),
effect<Fx::sparks, hand>(animation(6, 12, 24), streaks(.6, .18, 2, 4))
```

Length and radius are in scene units. The optional arguments are frequency in
cycles per second, strand count (1–128), edge and core colors (0xRRGGBB), and
a seed. A flame grows along the axis with a persistent root. Streaks travel in
cycles with tapered tips. They use the current emitter transform, so moving a
hand moves the entire stroke. Neither brush retains a particle history.

After `player.evaluate(frame)`, pass the triangles in `player.get<Fx::fire>()`
to your renderer as two-sided emissive faces. Each face has vertices `a`, `b`,
`c` and an `rgb` color. Depth testing and bloom belong to the renderer. The
mesh is empty outside its inclusive clip or at zero strength. Seeking and
parallel frame batches sample the same phase for the same frame and seed.
