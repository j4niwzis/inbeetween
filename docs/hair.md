# Rooted hair guides

Import `inbetween.hair_action` for desktop ensemble scenes. The solver in
`inbetween.hair` also works as a standalone simulation track. The example
in [tests/hair.cc](../tests/hair.cc) uses a single motion curve for both
the performance and the boundaries.

```cpp
constexpr auto story =
    scene(clip, cuts<View>(perspective(0, {0, 2, 0}, {}, .5)),
          perform<pose>(character<Actor>(clip, eyelids(0, 2, 0, 1),
                                       garment<Jacket>(simulation(96), folds()))),
          locks<Part::fringe, style, motion>(clip, simulation(240)));
```

- `style()` returns an `ib::hair::Groom`. Each lock has a distinct scalp
  anchor at its first point, at least two subsequent points in skull
  space (metres), a width direction, and two positive section radii.
  Distribute points roughly uniformly. The width direction must have
  a component perpendicular to the first edge.
- `motion(ib::SceneTime)` returns a world-space `Boundary` at absolute scene
  time. Provide the rigid skull, capsule proxies for the head and clothing,
  air velocity (m/s) and gravity (m/s²). A sphere has coincident capsule
  endpoints. Keep the entire bind guide clear of the proxies by its width.
  Both callbacks must be deterministic. Share the performer's rig sampling
  function with the boundary callback so skipped display frames still get
  intermediate poses. Keep the hair interval inside the performance.
- Read `player.get<Part::fringe>().locks` after evaluation. It is empty
  outside the interval. Each lock has one section per guide point.
  Sample `section.point(cos(a), sin(a))` around a ring, or use
  `section.point(±1, 0)` for a ribbon. Connect equal angles on neighboring
  rings. The width axis follows the curve by parallel transport.
- The player retains a solver across forward reads and replays from the
  initial state on a backward seek. Use a step rate divisible by the
  frame rate. At 240 Hz both 24 and 60 fps land on the same timeline.
  Allow settling time before the shot when gravity changes the bind shape.

The solver integrates gravity and drag relative to air. Position projections
restore root tangent, discrete curvature, edge lengths and capsule clearance
on each step. Root and bend are dimensionless per-iteration gains in [0, 1].
Keep step frequency, iterations and guide resolution fixed when tuning them.
Drag is in inverse seconds. The root is fixed to the skull at every step.

Set `Groom::self_contact` to separate different locks. Binding rejects
overlapping guide capsules, including overlaps away from the roots.
During a step the solver sweeps the segment bounds along X, filters
the other axes, then moves both guides according to the closest points
and their free endpoints. Pinned roots never move. With the default
`false` there is no pair pass. `Groom::contact_iterations` (default 0)
adds root-to-tip length and contact passes after the curvature solves
to reduce residual stretch under load.

Contacts use constant guide radii. They do not test rendered triangles
or a lock against itself. Very fast collisions can tunnel. Obstacle
motion must leave pinned roots clear. Contacts with clothing are one-way.
Existing illustration meshes need explicit groom binding and a surface
consumer. The legacy actor path is unchanged.

Build `hair_test` and run `ctest -R '^hair$'`. The test checks a drop,
turn, reversal and stop, compares states at shared timestamps, and measures
root drift, tip lag, settling, stretch and head/shoulder clearances. It
also checks still air, wind, invalid binds, camera switches and backward seeks.
