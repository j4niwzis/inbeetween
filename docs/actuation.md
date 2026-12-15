# Driving a joint under load

[Stage 7](animation.md#stage-7) begins with a single free coordinate on a fixed hierarchy. The [study](../tools/bench/actuation.cc) compares the same knee target with a prescribed pose, recorded drive and tracking controller. It writes one row per sample. The report plots the passive response, required moment, motion and estimated activation.

## Reproduce

```sh
cmake --build build/desktop --target actuation_test actuation_study
ctest --test-dir build/desktop -R '^actuation$' --output-on-failure
build/desktop/actuation_study > build/actuation.csv
python3 tools/bench/actuation_report.py build/actuation.csv build/actuation.png
```

The native and WebAssembly tests need no external models. The optional plot uses Pillow and DejaVu Sans. Its checks include identical clocks, targets and replayed drives, activation intervals, objective values and the response to overload.

## Contract

- `Prescribe` evaluates inverse dynamics at an authored angle, speed and acceleration. The caller supplies the next sample. The required moment includes the effort needed to overcome passive forces and external loads. This mode does not estimate muscle activity.
- `Activate` integrates the response to bounded actuator inputs. Out-of-range author inputs fail validation. No target controller runs.
- `Track` combines the desired acceleration with position and speed feedback. The preferred activations guide force sharing. Only the moment delivered by the bounded actuators enters the motion update. The residual is diagnostic.
- `Response` keeps the request, evaluated state, authored drive, load balance, tracking correction, recruitment estimate, applied moment, acceleration, stop impulse and next state distinct. The controller reads the current load without delay.

All other controls and the root remain fixed. Points use the [rig conventions](articulation.md). For world position x(q), primes below denote derivatives with respect to the free angle q in radians. The rig differentiates joint curves, translations and successive local rotations along each point's parent chain. At a Hermite knot the second derivative uses the incoming interval except at the first knot.

```
I = Irotor + Σ m |x′|²
bias = Σ m (x′ · x″) q̇²
gravity = Σ m (x′ · g)
external = Σ x′ · F
passive = −k (q − qneutral) − d q̇
required = I q̈ + bias − gravity − external − passive
tracking correction = I [kp (qtarget − q) + kd (q̇target − q̇)]
```

Positions use metres, masses kg, forces N, inertia kg·m² and moments N·m. The forward update advances speed before angle with the supplied rational timestep. Reaching a stop removes outward velocity, reporting a separate N·m·s impulse. Acceleration describes the free step before that impulse. A stationary load point cannot supply missing nonzero moment. At any other chosen point `missing_force` returns the minimum-norm equivalent force along x′. This is a virtual-work diagnostic, not a measured force or a load applied to the simulation.

## Recruitment

Each synthetic actuator has a maximum tension, positive cost weight and activation interval within [0, 1]. Its signed arm in metres is fixed or equals −dL/dq for a path of moving landmarks. A shortening route contributes positive moment. Collapsed path segments fail explicitly.

For gains gᵢ = armᵢ × maximum tensionᵢ the attainable moment interval follows from the per-channel minima and maxima of gᵢaᵢ. Clamp the requested moment to that interval and expose the difference. Among drives producing the attainable goal, minimize Σ wᵢ(aᵢ − preferredᵢ)². A scalar multiplier search solves the bounded problem by clipping preferredᵢ + multiplier × gᵢ / wᵢ. The independent intervals in `compatible` show how far each channel can vary while the others compensate. Their extrema generally cannot all occur simultaneously. They refer to the achieved goal even when the request was infeasible. A unique minimum-cost estimate can still have multiple physically compatible drives.

For example, channels with gains +4 and −4 N·m can deliver 2 N·m with (0.5, 0) or (0.8, 0.3). The tests check both possibilities, weighted sharing, saturation, zero-arm channels, fixed controls and negative torque. A separate 2 kg point mass at 0.5 m with 0.1 kg·m² rotor inertia has 0.6 kg·m² total inertia. At horizontal extension, 3 rad/s² against gravity and a downward 2 N force requires 12.61 N·m. The test also checks the analytic constant-torque velocity, discrete position, a translating socket's bias and the derivatives of a path via the moving patella against finite differences at 21 angles.

## Two-second knee study

The [synthetic control rig](../src/human.cc) uses a 420 mm femur and 390 mm tibia. The right leg hangs from a fixed thigh. The 3 kg shin and 0.85 kg foot are point masses plus a 0.04 kg·m² rotor. The spring has 1.6 N·m/rad stiffness, 0.2 rad neutral angle and 0.65 N·m·s/rad damping. The [local patch](tissue.md) supplies its passive tendon force at the tibial insertion. Only that force is transferred from the patch. The two independent active routes have 235 N and 370 N maximum tension, unit weights, [0, 1] bounds and 0.06 preferred activation each. The extensor runs via the patella.

The target is 1.6 sin⁴(πt/2) rad. The 240 samples cover [0, 2) s at 120 Hz. Downward force at the ankle acts on [0.4, 1.6) s. Position and speed gains are 100 s⁻² and 20 s⁻¹. Errors compare the target and actual angle before each update. Replay uses exactly the two activation sequences computed by unloaded tracking.

| Drive | Added load | RMS angle error | Worst error | Infeasible samples |
| --- | ---: | ---: | ---: | ---: |
| Prescribed | 0 N | fixed | fixed | no recruitment |
| Tracking | 0 N | 0.304° | 0.609° | 0 |
| Tracking | 18 N | 0.304° | 0.609° | 0 |
| Recorded drive | 18 N | 34.941° | 75.163° | no recruitment |
| Tracking | 70 N | 33.938° | 76.866° | 100 |

At one second the controller estimates 29.86% flexor activation unloaded and 62.80% at 18 N. The controller knows the applied load exactly, which explains the equal tracking errors until saturation. Both runs admit other activation combinations on all 240 samples. At 70 N the peak unserved moment reaches 46.15 N·m. The largest equivalent missing ankle force is 117.11 N and includes the feedback request. These are synthetic fixture results.

The CSV uses radians, seconds and SI mechanical units. The load column is the magnitude of the added downward force. The external moment already includes the tendon column. The passive column combines the spring and damper. Missing estimate fields are empty. The two activation columns hold estimates in tracking and supplied drives in playback.

Follow-ups cover [multibody dynamics and moving support](https://github.com/j4niwzis/inbeetween/issues/78), [physiological actuator calibration and tissue feedback](https://github.com/j4niwzis/inbeetween/issues/79) and [unknown loads and time-coupled recruitment](https://github.com/j4niwzis/inbeetween/issues/80). The editor's original sleeve loop remains unchanged.
