# A shared character profile

[Stage 10](animation.md#stage-10) · [#43](https://github.com/j4niwzis/inbeetween/issues/43) · [#84](https://github.com/j4niwzis/inbeetween/issues/84)

Build the portable test with a configured desktop tree. The same test runs under WebAssembly. It uses synthetic observations and neck rings. Character drawings and meshes stay outside the repository.

```sh
cmake --build build/desktop --target profile_test -j 2
ctest --test-dir build/desktop -R '^profile$' --output-on-failure
```

## From points to dimensions

Use an orthographic frame with known orientation. Its local X points right on the image and local Y points up. Supply two independent scale marks to `calibrate`. They must agree in direction and be distinct in projection. Scale is pixels per metre. The supplied world baseline sets the absolute size. A drawing by itself cannot recover physical height.

Each view contains its own calibrated camera, base transform, pose and observations. Each observation identifies a body-local point. Record occlusions with a missing pixel. A confidence from zero through one weights a visible observation. Validation views are skipped entirely by the fit. Use `evaluate` to measure the confidence-weighted root mean squared pixel distance and obtain individual errors.

For fixed rotations the projected landmarks depend affinely on translations. The solver samples that map at the reference and once per free dimension, with a 10 mm increment. In metres it minimizes the sum of confidence-weighted squared offsets plus a positive prior weight times the squared parameter change. Coordinate descent on the nine-variable quadratic enforces the supplied limits. Missing directions keep their prior. The sweep limit reports nonconvergence. Limits and input poses must be checked for the subject.

```cpp
auto result = ib::profile::fit(reference, limits, views);
auto change = result.delta();
auto edit = result.with({ib::profile::Measure::shoulders, .30});
auto edited = ib::rig::human(edit.current());
auto restored = ib::rig::human(result.current());
```

An edit specifies an absolute measurement in metres. Only the returned copy receives it. An explicit shoulder width separates the upper arm sockets independently of torso length. The default retains the historic ratio. A pose also has upper arm axial rotation, head nod, turn and lean. Rebuild pose arrays when importing data from an older control layout. Use the same body for every camera.

## Head attachment

The rig uses metres, X forward, Y up, Z right. The private Blender source maps (x, y, z) to (y, z, x) in rig coordinates. Subtract the source head joint before applying the fitted socket. Socket height is measured above the neutral shoulder line. Forward offset is measured from the spine axis. A single head mesh supplies chin, eye, ear and nose offsets for all views.

```cpp
auto socket = frames[human.spine] * human.socket();
ib::profile::NeckPose skin({collar_height, skull_height}, socket, frames[human.head]);
auto world = skin.apply(vertex_in_neutral_socket);
```

The two frames share a pivot. A smooth cubic weight in rest height interpolates identity and the shortest relative quaternion, normalized before rotating a vertex. The lower rim follows the torso, the upper rim follows the skull. Reject detached pivots and ambiguous half turns. The synthetic test projects both rims and their mating caps, checks adjacent samples for collapse and verifies local winding under combined bend, shoulder elevation and head motion.

## Private study

The approved neutral turnaround was verified against its reference archive. The earlier windblown study was discarded. The profile uses a common pose, estimated view angles of 0°, 90° and 47°, and a working scale of 990 pixels per 1.61 m on a 1536 × 1024 sheet. This scale is an artistic assumption. The 180° back view was reserved for checking body proportions. Shoulders, elbows, wrists, hips, knees, ankles and visible facial landmarks were picked manually. Joint centers under clothing are estimates. The back view has no facial measurements.

| View | Visible landmarks | Baseline RMS px | Fitted RMS px |
| --- | ---: | ---: | ---: |
| Front | 16 | 23.84 | 4.40 |
| Profile | 10 | 25.93 | 5.33 |
| Three quarter | 16 | 26.48 | 7.43 |
| Back, excluded | 12 | 27.44 | 4.96 |

The jaw was kept rigid. The chin projects about 6.6 px behind the side mark and 5.8 px below it. The original socket separation was 218 mm. The fitted shoulder distance is 288 mm. The upper arm and forearm changed by +36.5 and +24.3 mm, the femur and shin by −15.3 and −40.1 mm. The fitted socket sits 130 mm above the shoulder line. A second check compared the reopened Blender neck against the C++ blend at 4,802 vertices across 181 samples. The maximum difference was 0.0015 mm or less. This tests coordinate conversion and numerical agreement.

## Transfer to the reach study

The [reach](motion.md) retains the world target and contact time. The direction parameters are art controls in radians, scaled by the descent phase, except for roll bias, a dimensionless ankle correction per radian of heel lift. The study uses an additional −0.06 rad pelvic tilt, 0.45 rad right spread, 1.45 rad left swivel, 0.66 rad nod and 0.45 roll bias. The 5 kg head proxy follows a local offset on the fitted head. The rest of the mass model is still synthetic. These controls were selected manually.

| Support | Pressure margin at 60 / 120 Hz, mm | Minimum arm clearance, mm |
| --- | ---: | ---: |
| Planted | 15.3 / 14.6 | 34.9 |
| Heel rise | 8.8 / 6.8 | 10.8 |

The right hand still needs a collar-relative constraint [#85](https://github.com/j4niwzis/inbeetween/issues/85). Camera uncertainty and a separate posed reference remain in [#86](https://github.com/j4niwzis/inbeetween/issues/86). The diagnostic skeleton has separate head and neck surfaces. Full torso skin, clothing contact and distributed neck motion remain in [#87](https://github.com/j4niwzis/inbeetween/issues/87). The editor and CLI demonstration are unchanged.
