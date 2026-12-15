# Balance through a reach

[Stage 7](animation.md#stage-7) · [Issue #39](https://github.com/j4niwzis/inbeetween/issues/39)

Build the native study in a configured desktop tree. The first command builds the test and the CSV exporter. The exporter writes its summary to standard error. The portable test also runs under WebAssembly.

```sh
cmake --build build/desktop --target motion_test motion_study -j 2
ctest --test-dir build/desktop -R '^motion$' --output-on-failure
build/desktop/motion_study > motion.csv
```

The study uses a synthetic bilateral rig with 420 mm femurs and 390 mm shins. Its left middle finger approaches (0.42, 0, −0.31) m at 2 s and stays there through 3 s. The right arm remains bent. The water supplies zero support. Requesting the same reach at 1 s with the prescribed lower body leaves over 250 mm of point IK residual. The test checks the failure flag and residual. It does not infer a global reachability bound from an IK failure.

## Timing

`motion::pose` gives a hard target priority over a tracking goal. `motion::solve` applies this rule to a window with inclusive contacts and three boundary samples on each side. Each boundary triple comes from position, velocity and acceleration under constant acceleration. Locks must agree exactly. In interval mode the free samples minimize

```
dt Σ ((u − goal)² + 0.0025 |D u|² + 0.00002 |D² u|² + 0.00000012 |D³ u|²)
```

Each D is a forward difference divided by the simulation step in seconds. The common dt cancels in the normal equations. The four lower diagonals suffice for Cholesky after hard targets are eliminated. This solves a scalar phase. Joint trajectories, balance and wrist motion are measured after mapping that phase onto the rig. The single-pose baseline uses the same keys and contact locks without derivative penalties or pressure correction.

At 60 Hz the left wrist gives the following peak norms. The final column measures the change in velocity across the first locked finger sample. The entry and exit compare one-sided velocities against stationary holds. Entry is zero and exit is below 0.000014 m/s in all six runs.

| Stance and solve | Speed m/s | Acceleration m/s² | Jerk m/s³ | Touch Δv m/s |
| --- | ---: | ---: | ---: | ---: |
| Planted, pose | 0.841 | 36.01 | 2176 | 0.2473 |
| Planted, interval | 0.778 | 2.48 | 79 | 0.0218 |
| Early rise, pose | 0.775 | 33.15 | 2002 | 0.2280 |
| Early rise, interval | 0.725 | 2.28 | 73 | 0.0201 |
| Weight shift, pose | 0.775 | 33.01 | 2043 | 0.2506 |
| Weight shift, interval | 0.730 | 2.69 | 80 | 0.0221 |

Each driver declares the full interval as look-ahead. Changing goal 55 can alter sample 49. The test preloads a branch, changes that goal and checks both scalar phase and solved wrist height against a fresh replay after nonmonotone seeks. The old branch remains readable. Only goal edits with the same window and initial state use this fork. Rebuild the driver and history for a new initial state or horizon.

## Balance

The two foot frames undo the mirrored tibial rotation using hip orientation and ankle bank. Ball and toe targets remain fixed in world coordinates during heel rotation. Shoulder spread lets the reaching arm pass beside the thigh. After contact a small additional spine bend moves the shoulder by 7.5 mm. The arm is solved again from the endpoint seed at each sample. The wrist moves up to 4.7 mm in the corrected rise while the fingertip stays within 0.00001 mm of its target.

The CSV uses stance 0 for planted, 1 for early lift and 2 for weight transfer. Distances are in metres. Plot `com` and `cop` against `t` with the area from `rear` to `front` shaded. The projected center of mass is a static indicator. For the dynamic check each moving particle contributes m(a − g) to the force and p × m(a − g) to the moment about the floor origin. This includes orbital angular momentum. For positive vertical force the required pressure point is (Mz/Fy, 0, −Mx/Fy). The margin is the signed minimum distance to a support edge along the two floor axes.

The study distributes positive normal force over the four corners of a level rectangular hull. It adds shear for translation and yaw and caps each tangential force at 0.65 times its normal load. A zero force residual can coexist with a large moment error. A nonzero residual alone does not exclude other load distributions. Both heels rise together. The rear support edge moves from heel to ball once the heel leaves the floor.

The adjusted rise uses a later, slightly lower heel trajectory and three tridiagonal corrections to both ankle angles before contact. These target a forward pressure shift, with two smooth response terms to preserve the endpoint velocities. Each pass linearizes about the ankle line and recomputes the full 3D hierarchy. The final audit uses the actual particle positions. The early rise is retained as a failing control.

| Interval, 60 Hz | Heel lift mm | Minimum dynamic margin mm | Arm clearance mm | Peak residual moment N·m |
| --- | ---: | ---: | ---: | ---: |
| Planted | 0 | 55.8 | 9.84 | < 1e−8 |
| Early rise | 68.6 | −126.1 | 6.09 | 67.1 |
| Weight shift | 58.1 | 7.7 | 3.19 | < 1e−8 |

Ball and toe drift and unintended ground gaps are below 1e−11 m. The interval force residual is below 1e−8 N. At 120 Hz the corrected minimum margin is 6.1 mm. The narrow arm gap uses bare limb capsules. It leaves little room for a sleeve.

## Limits

- [#81](https://github.com/j4niwzis/inbeetween/issues/81) covers authored phase mapping, contact scheduling, simultaneous joint priorities and convergence beyond the prescribed trial.
- [#82](https://github.com/j4niwzis/inbeetween/issues/82) covers synthetic masses, segment spin, contact geometry, load distribution and continuous surface clearance.
- [#83](https://github.com/j4niwzis/inbeetween/issues/83) covers conservative look-ahead, whole-window recomputation and replay of complete overlapping pose windows.

The editor and renderer still show their previous demo. The next comparison uses the fitted character from #43. No private drawings or meshes are required by the study.
