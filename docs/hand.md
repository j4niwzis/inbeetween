# Articulated hands

Import `inbetween.hand` to attach a detailed hand to a wrist transform.
The compact `Limb::digits` controls remain available for existing motion
tracks. The detailed pose takes precedence when you skin a mesh from its
returned transforms.

```cpp
import inbetween.hand;

auto pinch(ib::rig::Rigid wrist, double curl) {
  namespace h = ib::hand;
  constexpr auto model = h::standard();
  auto goal = h::open();
  goal[0] = {.18, .1, curl, 1.1, .6};
  goal[4] = {.82, .75, .5, .15, .12};
  return h::advance(model, h::open(), goal, wrist, h::Side::left, .0001);
}
```

All positions, lengths and gaps are in metres. Angles are in radians.
Orient the palm frame with +Y along the fingers and +Z out of the back
of the hand. The right side mirrors socket X, spread and axial twist.
The model is a configurable animation fixture. Supply a calibrated
`Model` when a character has different proportions or motion limits.

The array order is index, middle, ring, little and thumb. Each chain has
three fixed lengths. The thumb starts at its metacarpal and uses wider
spread and twist limits for opposition. Flexion angles are relative to the
preceding bone. Bind local geometry along the +Y axis of each bone.
Use `result.skeleton[i].bones[j]` to transform a section and
`joint(0)` through `joint(3)` to read the four endpoints.

## Collision policy

* `project` clamps angles. `evaluate` requires in-range angles and reports
  the closest capsule pair, including a negative gap for overlap.
* `advance` requires a clear starting pose and projects the goal. It advances
  along the line in angle space using a conservative displacement bound.
  The palm moves rigidly, so it cannot change the internal gap.
* A fraction below one means the path stopped early. Keep the returned pose
  or choose a different target. The solver stops the whole hand together
  and can stop conservatively near contact or at its iteration limit.
* Contact covers all digit pairs and non-neighbouring bones of one digit.
  The two bones sharing a joint overlap by design. The palm, props and
  rendered skin require separate checks. Capsule clearance alone cannot
  certify an arbitrary skin.

Build `hand_test` and run `ctest -R '^hand$'` to exercise the module.
