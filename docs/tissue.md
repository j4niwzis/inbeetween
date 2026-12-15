# A deforming patch behind the knee

[Stage 6](animation.md#stage-6) starts with a small synthetic region. This CPU study asks how activation and calf contact change the material coordinates of the visible surface. Only the test patch is simulated. The measurements do not establish anatomical accuracy, a full-body frame rate or convergence of the finest preset.

## Reproduce

The portable test uses no external models. The optional report uses NumPy and Pillow with DejaVu Sans. Each native run gets its own process for the Linux high-water memory reading.

```sh
cmake --build build/desktop --target tissue_test tissue_bench
ctest --test-dir build/desktop -R '^tissue$' --output-on-failure
for profile in interactive preview final
do
  build/desktop/tissue_bench "$profile" "build/$profile.dat"
done
python3 tools/bench/tissue_report.py build
```

The report creates `build/tissue.png` with equal-scale sections at steps 20, 60 and 120. It plots the central strip in material coordinates. The dots sample corresponding points along the interface and the skin. The dashed line marks the resting skin. The printed slip is the maximum across the patch. Raw rows contain the step, two volume changes and minimum ratios, force RMS, final sweep displacement, slip, penetration, attachment drift, fiber stretch, tendon length and tension, muscle compression, inverted count, calf origin and Y axis, 33 × 13 skin positions and 33 interface positions. Lengths use metres, forces use newtons.

## Model

The [rig](articulation.md) drives the right tibia relative to a frame on the distal femur. Local Y points up the thigh and negative X points out through the back. A 44 × 144 × 56 mm block starts 74 mm above the distal socket. The inner face at X = −14 mm follows prescribed attachment positions. The opposite calf is a moving capsule with radius 42 mm and axial length 290 mm.

The muscle uses linear tetrahedra with rest gradients and a longitudinal unit fiber per element. A tensile spring connects the middle of the distal outer edge via a fixed femoral guide to a tibial anchor. The free length is 99% of the initial polyline length. The spring stiffness is 95 N/m. A penalty of 1.5 MN/m³ times sample area starts when the gap to the outer muscle face falls below 65% of resting fat thickness. These authored parameters are test inputs.

For deformation gradient F, determinant J, fiber direction f and activation a, the energy density in Pa is

```
0.5 μ (trace(FᵀF) − 3 − 2 log J) + 0.5 λ (log J)²
+ 0.5 k max(0, |F f| − 1 + 0.12 a)²
μ = 4500    λ = 27000    k = 12500
```

The quasi-static FEM solve uses diagonally scaled descent and energy backtracking from the previous state. A trial with J ≤ 1e−6 is inadmissible. The test compares the analytic gradient against two central differences during passive stretch, activation and contact. A fiber switching from slack to taut can give linear centred-slope error.

The fascial interface samples triangular FEM faces at rest coordinates. A one-way `exchange::Plan` sends these velocities to the base of a separately discretized XPBD layer. Its outer face carries the skin. A 10 mm layer with density 930 kg/m³ has normal and tangential spring stiffnesses of 320 and 19 kN/m³ times sample area. Tangential compliance allows slip relative to fascia. The membrane has 175 N/m edge springs and a volume penalty of 6000 Pa. The fixed 1/120 s prediction retains 82% of velocity. The multiplier update uses compliance divided by squared timestep and resets each step. After vertex projection, up to four passes correct interior triangle contacts with the capsule using the closest barycentric point. Contact is discrete. Penetration checks include the physical skin triangles and volume nodes. The independent render grid only resamples this result.

An invalid update leaves the prior state unchanged. A successful update reports signed tetrahedral volume ratios, total volume change, node force residual, last XPBD sweep displacement before final face correction, attachment drift, sampled velocity mismatch, contact penetration and local YZ slip. Local compression can be much larger than the total volume change.

## CPU measurements

One run per preset, native Clang 22 with libc++ and `-O3`. Steps 1–40 ramp attachment stretch to 6% and back. Steps 41–80 ramp activation to 0.9 and back. Steps 81–120 flex the knee to 120°. The timer covers `Patch::advance` including validation and rollback storage. It excludes rig evaluation, presentation, logging and history. Peak RSS includes the benchmark process. Payload is the serialized tissue state including its model key, excluding the common history envelope.

| Preset | FEM / fat tetrahedra | Descent / sweeps | ms per step | Peak RSS (KiB) | Payload (B) |
| --- | ---: | ---: | ---: | ---: | ---: |
| interactive | 144 / 126 | 14 / 4 | 0.726 | 3928 | 3936 |
| preview | 720 / 360 | 36 / 9 | 7.843 | 4068 | 11016 |
| final | 2880 / 912 | 90 / 18 | 71.864 | 4628 | 30216 |

Residuals below are maxima across steps. Surface errors use Euclidean distances at 51,480 common material samples per preset relative to final. The worst error in each comparison occurs at step 120, row 2 and column 8 counting from zero. The force residual depends on node count.

| Preset | Free node force RMS (N) | Last sweep (mm) | Skin RMS / max (mm) | Peak absolute muscle / fat volume change | Minimum muscle / fat ratio |
| --- | ---: | ---: | ---: | ---: | ---: |
| interactive | 0.05348 | 0.2466 | 0.2085 / 4.5697 | 0.585% / 2.467% | 0.903 / 0.641 |
| preview | 0.01543 | 0.1117 | 0.0921 / 2.6552 | 0.502% / 1.731% | 0.869 / 0.558 |
| final | 0.00403 | 0.0422 | reference | 0.504% / 1.461% | 0.835 / 0.512 |

All three runs had zero inversions, zero prescribed attachment drift and measured penetration below 1e−9 m at sampled instants. In final the mean fiber stretch was 1.0214 at step 20 and 0.9709 at step 60. At step 120 the maximum local slip was 2.64 mm. The most compressed fat tetrahedron retained only 51.2% of its initial volume. This warrants local refinement before using a close-up.

## Replay and scope

`Study` holds an immutable sequence of loads in an Inbetween history. Solver parameters, profile, region and explicit rest and solver revisions identify physical state. Changing any of them starts a new cache family. Presentation resolution stays outside the key. Tests check exact replay, resuming from a checkpoint, render-only edits, same-size structural changes and rollback of an inverted mesh.

The remaining work covers [anatomical attachment and tendon paths](https://github.com/j4niwzis/inbeetween/issues/75), [two-way tissue coupling and separate sliding skin](https://github.com/j4niwzis/inbeetween/issues/76) and [convergence and derivative validation](https://github.com/j4niwzis/inbeetween/issues/77). Comparing a complete deformable knee with both [rigid limb sweeps](https://github.com/j4niwzis/inbeetween/issues/74) remains open.
