# Character animation architecture

**Design and verification plan** · [Roadmap #25](https://github.com/j4niwzis/inbeetween/issues/25) · [Work breakdown](#work-breakdown) · [Reference inputs](#reference-inputs)

Inbetween should produce a shot that an artist can draw over frame by frame. In the rain crouch the actor lowers her weight, reaches the water and looks up. The motion, contact events and cloth state must survive a camera change, a seek and an edit to a different branch. The visible drawing can change with the view.

The first deliverable is much smaller. Drive one moving anchor and two dependent systems on separate clocks. Prove that a cold run, a seek and a branch edit give the expected states. This isolates timing errors before anatomy, contacts or rendering can hide them.

## Baseline and scope

This plan is based on [main at d42aa73](https://github.com/j4niwzis/inbeetween/tree/d42aa73). It describes a target architecture. The following snapshots contain additional work on feature branches. Check their integration status before using an API from them.

| Existing evidence | Reuse | Still to prove |
| --- | --- | --- |
| [Frame planning](https://github.com/j4niwzis/inbeetween/blob/25ca08e/docs/frame.md) | Typed ports, immutable snapshots, invalidation, worker barriers, output arena | State across time, recovery, branch history and disk budgets |
| [Tensor operations](https://github.com/j4niwzis/inbeetween/blob/6a2651c/src/tensor.cc) | Named axes, lazy contractions, CPU kernels | Differentiation, solver exchange and sensitivity to time |
| [Camera and elbow tracks](https://github.com/j4niwzis/inbeetween/blob/fec8c96/ui/editor.cc) | Key interpolation, orbit and pose inspection | Simulation clocks and replay independent of the display |
| [Crouch study #24](https://github.com/j4niwzis/inbeetween/issues/24) | A two-link comparison and visible failure cases | Anatomical joint motion, force balance, continuous body deformation and contact |

The study uses authored trajectories. Passing a length check does not validate balance. A clean profile does not validate a shoulder under rotation. Keep the study available as a comparison while replacing one subsystem at a time.

## Scene contract

The author describes scenes in C++26 using typed identifiers, ports and combinators. Preserve the authored tree for inspection. Lower it to a flat dependency representation with explicit state, clocks, axis identities, ownership, units and read intervals. Resolve static structure at compile time. Keep runtime inputs lazy. A user operation declares its reads, determinism and derivative support. An undeclared dependency invalidates the scheduler's assumptions.

Use named modules and the [project style guide](../CODE_STYLE.md). Skiff hosts the editor. The same evaluation rules apply to editor, tests and offline output. CPU execution comes first. Keep bulk fields in arrays with explicit layouts so a future device backend can consume them. A device backend is outside the initial scope.

A scene snapshot holds authored inputs. A simulation checkpoint holds what the solver needs to continue. A bake holds what consumers need to sample. These have different validity rules. A frame index alone identifies none of them.

```mermaid
flowchart TD
  A[Authored scene and revision] --> T[Clock maps and input samples]
  T --> G[Scheduled solver groups]
  H[Committed state at prior tick] --> G
  G --> S[Committed state at next tick]
  S --> C[Resumable checkpoint]
  C --> H
  S --> B[Geometry and event bake]
  B --> D[View-dependent drawing guides]
  V[Camera and light] --> D
  D --> F[Frame and review layers]
```

A feedback edge in this diagram crosses a committed tick. A same-step cycle requires an explicit coupled solve. Camera and lighting edits normally invalidate only view products. If an artist makes a camera part of a fitting objective, declare that dependency in the solve.

## Work breakdown

The stage numbers group capabilities. After the [motion study](motion.md) in #39, fit the character profile in [#43](https://github.com/j4niwzis/inbeetween/issues/43). Use that profile for garments and hair (#40 and #41), then drawing guides (#42) and the rain shot (#44). Recheck balance with the fitted proportions before choosing the support timing. Keep the approved head as a private source and verify the neck under motion (#84).

Independent issues can proceed once their listed prerequisites are available. Each linked issue contains acceptance checks. Related prototypes and editor tasks are comparison points. GitHub tracks the blocking edges separately.

| Stage | Work item | Blocked by |
| --- | --- | --- |
| [1. Time and simulation history](#stage-1) | [#26](https://github.com/j4niwzis/inbeetween/issues/26) Separate scene, simulation and presentation time | Independent |
| [1. Time and simulation history](#stage-1) | [#27](https://github.com/j4niwzis/inbeetween/issues/27) Schedule stateful systems on independent fixed steps | [#26](https://github.com/j4niwzis/inbeetween/issues/26) |
| [1. Time and simulation history](#stage-1) | [#28](https://github.com/j4niwzis/inbeetween/issues/28) Branch simulation history and restore complete checkpoints | [#27](https://github.com/j4niwzis/inbeetween/issues/27) |
| [1. Time and simulation history](#stage-1) | [#29](https://github.com/j4niwzis/inbeetween/issues/29) Verify deterministic replay and version simulation bakes | [#28](https://github.com/j4niwzis/inbeetween/issues/28) |
| [2. Geometry and collision queries](#stage-2) | [#30](https://github.com/j4niwzis/inbeetween/issues/30) Define rest geometry, typed attributes and surface bindings | Independent |
| [2. Geometry and collision queries](#stage-2) | [#31](https://github.com/j4niwzis/inbeetween/issues/31) Provide stable collision queries and persistent contact identities | [#30](https://github.com/j4niwzis/inbeetween/issues/30), [#27](https://github.com/j4niwzis/inbeetween/issues/27) |
| [3. Constraints and solver exchange](#stage-3) | [#32](https://github.com/j4niwzis/inbeetween/issues/32) Coordinate independent solvers and shared contact groups | [#27](https://github.com/j4niwzis/inbeetween/issues/27), [#31](https://github.com/j4niwzis/inbeetween/issues/31) |
| [3. Constraints and solver exchange](#stage-3) | [#33](https://github.com/j4niwzis/inbeetween/issues/33) Resolve priorities and diagnose infeasible pose constraints | [#32](https://github.com/j4niwzis/inbeetween/issues/32) |
| [4. Differentiable expressions](#stage-4) | [#34](https://github.com/j4niwzis/inbeetween/issues/34) Differentiate typed tensor residuals and validate derivatives | [#30](https://github.com/j4niwzis/inbeetween/issues/30) |
| [5. Anatomy and articulation](#stage-5) | [#35](https://github.com/j4niwzis/inbeetween/issues/35) Register an anatomical atlas and document asset provenance | [#30](https://github.com/j4niwzis/inbeetween/issues/30) |
| [5. Anatomy and articulation](#stage-5) | [#36](https://github.com/j4niwzis/inbeetween/issues/36) Model coupled joint motion and a parameterized human hierarchy | [#35](https://github.com/j4niwzis/inbeetween/issues/35), [#33](https://github.com/j4niwzis/inbeetween/issues/33) |
| [6. Volumetric deformation](#stage-6) | [#37](https://github.com/j4niwzis/inbeetween/issues/37) Bind muscle, tendon, fascia, fat and sliding skin to the rig | [#36](https://github.com/j4niwzis/inbeetween/issues/36), [#32](https://github.com/j4niwzis/inbeetween/issues/32), [#34](https://github.com/j4niwzis/inbeetween/issues/34) |
| [7. Motion and balance](#stage-7) | [#38](https://github.com/j4niwzis/inbeetween/issues/38) Support pose-driven, muscle-driven and mixed actuation | [#37](https://github.com/j4niwzis/inbeetween/issues/37), [#33](https://github.com/j4niwzis/inbeetween/issues/33) |
| [7. Motion and balance](#stage-7) | [#39](https://github.com/j4niwzis/inbeetween/issues/39) Solve balance and contact timing across a motion interval | [#36](https://github.com/j4niwzis/inbeetween/issues/36), [#34](https://github.com/j4niwzis/inbeetween/issues/34), [#29](https://github.com/j4niwzis/inbeetween/issues/29) |
| [8. Garments and hair](#stage-8) | [#40](https://github.com/j4niwzis/inbeetween/issues/40) Simulate a continuous jacket and trousers through deep flexion | [#37](https://github.com/j4niwzis/inbeetween/issues/37), [#39](https://github.com/j4niwzis/inbeetween/issues/39) |
| [8. Garments and hair](#stage-8) | [#41](https://github.com/j4niwzis/inbeetween/issues/41) Simulate rooted hair guides with deformable locks | [#37](https://github.com/j4niwzis/inbeetween/issues/37), [#39](https://github.com/j4niwzis/inbeetween/issues/39) |
| [9. Art direction](#stage-9) | [#42](https://github.com/j4niwzis/inbeetween/issues/42) Turn physical folds and contact events into stable drawing guides | [#40](https://github.com/j4niwzis/inbeetween/issues/40), [#41](https://github.com/j4niwzis/inbeetween/issues/41) |
| [10. Sayeon and the rain shot](#stage-10) | [#43](https://github.com/j4niwzis/inbeetween/issues/43) Fit Sayeon’s proportions across the approved reference views | [#36](https://github.com/j4niwzis/inbeetween/issues/36), [#34](https://github.com/j4niwzis/inbeetween/issues/34) |
| [10. Sayeon and the rain shot](#stage-10) | [#44](https://github.com/j4niwzis/inbeetween/issues/44) Validate the rain crouch as a reproducible multi-view shot | [#43](https://github.com/j4niwzis/inbeetween/issues/43), [#38](https://github.com/j4niwzis/inbeetween/issues/38), [#42](https://github.com/j4niwzis/inbeetween/issues/42) |

<a name="stage-1"></a>
## 1. Time and simulation history

**Clocks.** Presentation chooses when to request a frame. Scene time identifies the requested instant. Each simulation group has its own monotonically advancing step index and fixed rate. Use a typed, exact representation for rates and sample times. The integer tick frequency remains an implementation choice. A candidate of 720,000 ticks per second cannot represent every 22 fps boundary. Keep rational mapping or an equivalent remainder scheme. Derive time from an absolute index, define rounding at conversion boundaries and test overflow.

A one-second interval from zero advances a 120 Hz group 120 times, starting from committed state zero. At a shared boundary publish inputs before their consumers read them. At intermediate instants the author chooses how to sample each edge.

| Policy | Input contract | Example |
| --- | --- | --- |
| Exact | Pure evaluator defined at the requested time | A keyed joint pose |
| Hold | Last committed value at or before the instant | A discrete switch |
| Interpolate | Bracketing values and any required tangents | Translation with Hermite slopes or orientation on a quaternion arc |

A future endpoint is a real dependency. Never read uncommitted state from a reciprocal solver. Require an explicit boundary policy for the first sample, the end of a clip, discontinuities and missing brackets. Do not interpolate across a cut by default.

**Local time.** Offset, scale, freeze and reverse compose on typed timeline inputs. Slowing a bake reuses its trajectory. Slowing a driver changes accelerations and requires resimulation. A reverse read restores an earlier checkpoint and advances forward as needed. For a frozen world and a moving character, define whether frozen geometry is a one-way collider. Reject reciprocal feedback between incompatible clocks until the author supplies a common group map.

**Step transaction.** Read one immutable scene revision and prior committed state. Prepare inputs, predict, solve, validate and publish the next state exactly once. Failure or cancellation must leave the preceding state readable. A presentation stall can reduce display updates. It cannot change the sequence of physical steps in an offline request.

**History.** Index checkpoints by subsystem or coupled group, input lineage, tick, clock map, solver and schema versions, quality, topology and numeric execution profile. In-memory pointer identity is insufficient on disk. Save all state required to resume, including velocities, multipliers, contact history, random counters and pending events. Check content integrity before promotion. Reject stale entries and replay from a compatible predecessor.

Use periodic checkpoints with budget-aware retention. Keep nearby states in memory, spill resumable points to disk and recompute gaps. Immutable branches share valid prefixes. Track pinned bytes, arena size, solver allocations, history and disk use separately. Report peak process memory. The frame output budget covers only part of this cost.

**Example edit.** A shoulder key at frame 423 can change the curve starting at the previous key. A solver with look-ahead can read that change even earlier. Walk the declared sample intervals back to the earliest affected solve. Fork there and invalidate downstream states, including all members of a mutual contact group. Independent trousers retain their history. A hair edit that changes jacket contact may invalidate the trousers through the jacket.

**Reproducibility.** Strict runs on the same build, backend, platform and floating-point settings use stable contact ordering, deterministic reductions and randomness keyed by object, event and step. Compare serialized fields without padding across worker counts and seek paths. Preview may use stated error tolerances. Record the profile in both checkpoints and bakes. A bake contains time samples, topology and stable IDs, transforms or surface positions and contact events. It must support camera-only playback without a solver. Only a complete checkpoint can resume physics.

<a name="stage-2"></a>
## 2. Geometry and collision queries

Give each asset a rest topology, an explicit unit conversion and a local frame. Use metres, seconds, kilograms and radians in the solver. Record handedness, forward and up axes at import. Type indices by domain. A render vertex, a tetrahedron and a collision feature may share an integer without referring to the same thing.

Bind the render surface to the rest volume with element IDs and local coordinates. Transfer a contact back to the driving mesh through the same map, preserving the total force and moment for a rigid motion. A topology edit must supply a validated remap or invalidate the binding. Keep rest data immutable during posing.

Refit a bounding volume hierarchy for moving vertices. Rebuild when topology changes. Use swept bounds and continuous tests for fast contacts. Return both features, the first time of contact, witness points and a signed gap with a documented normal convention. Preserve persistent IDs through nearby triangles where support is continuous. Reset stale impulses when the normal or contact patch changes discontinuously. Test a fingertip crossing the plane between steps and cloth edges sliding past one another.

<a name="stage-3"></a>
## 3. Constraints and solver exchange

The scheduler owns time, publication and rollback. Each solver owns its numerical state. A solver declares its inputs, outputs, sample times, state schema and convergence criteria. During a step it predicts a candidate, exchanges boundary quantities, applies corrections and reports residuals. Only a validated group commits.

| Interaction | Example | Rule |
| --- | --- | --- |
| One-way | An authored torso drives hair roots | Read a sampled boundary. No reaction flows upstream. |
| Mutual | A loaded foot and a compliant surface | Exchange equal and opposite impulses in the same frame and iterate to a common tolerance. |
| Directed artistic influence | Reduce a sleeve's pull on a wrist | Record the weight and the nonphysical work separately. |

Find cycles in same-step dependencies. A mutually coupled component needs compatible steps or an explicit synchronization scheme. Reject an unresolved cycle with the participating ports. A deliberate lag is a stateful edge with an initial condition. Track whether each exchanged quantity is a force or an impulse so substeps cannot multiply the load.

**Priorities.** Separate required constraints, unilateral contact, compliant goals and style preferences. For a frictionless contact use nonnegative gap and normal impulse with complementarity. Apply friction on the tangent plane. Normalize tolerances by units. Enforce higher tiers first and blend weights within a tier. Report the offending time interval, IDs, physical residuals and any relaxed goals if a pose is infeasible.

In the crouch, planting the fingertips while the shoulder is still descending can force the elbow to bounce. Give first contact a window. Solve pelvis, spine, clavicle, arm and fingers together. If the artist pins an impossible contact time and pose, expose that conflict. Never stretch a bone to close the gap.

<a name="stage-4"></a>
## 4. Differentiable expressions

Keep time derivatives distinct from parameter sensitivities. Velocity is the derivative of position along the trajectory. The sensitivity of that position to a femur length is a different query with different units. Preserve named tensor axes, sample times and parameter dependencies through lowering and fusion.

Expose Jacobian-vector and transposed-Jacobian-vector products where supported. Start with small smooth residuals and compare with central differences over a range of step sizes. Validate the adjoint inner-product identity. An opaque user operation may provide a derivative rule or declare a limit on differentiation. Report the exact operation on an unsupported path. At contact switches, cuts and active-set changes define a one-sided or piecewise policy and mark the event. An unavailable derivative must never silently become zero.

<a name="stage-5"></a>
## 5. Anatomy and articulation

Register a small pelvis-to-foot chain first. Store source landmarks, rest frames, attachment coordinates and fit uncertainty. Calibrate scale and pose independently. Separate shared anatomical structure from a character's dimensions, limits, preferred posture and artistic deviations. A change to proportions requires rebuilding affected rest bindings, mass properties and collision proxies.

Evaluate a joint as a rigid transform `T(q)` between parent and child attachment frames. One independent coordinate may drive several rotations and translations. Document transform order, signs, coordinate ranges, pose-dependent limits and any dependent coordinates. Check forward and inverse solutions against reference samples throughout flexion. Inspect the patella path, tibia rotation and ankle motion at depth. A fixed hinge is useful as a controlled comparison.

Extend the same contract to pelvis, spine, shoulder girdle, forearm and digits. Test clavicle and scapula travel while raising the hand. Test forearm twist separately from elbow flexion. Record whether each foot is planted, rolling or lifted and where it bears load. Heel lift depends on the pose and the character.

<a name="stage-6"></a>
## 6. Volumetric deformation

Use independently resolved bone surfaces, muscle and tendon attachments, fascial interfaces, fat volumes and a sliding skin surface. Embed fibers and attachment sites in rest coordinates. Start with one bent leg and a small set of annotated cross-sections. Validate attachment travel, surface slip, volume error, element orientation and contact before adding the rest of the body.

Allow local finite element solves and extended position-based dynamics to share boundary samples through the group protocol. Specify the material, compliance, mesh resolution, timestep and iteration budget for each comparison. Test passive stretch before active contraction. Track inverted elements and penetration depth even when the presentation surface hides them.

Use three declared quality profiles. Interactive posing uses coarse proxies, preview adds compliant tissue and contacts, and a reference run refines the volume and convergence budget. Keep the same anatomical coordinates and report deviations between profiles. Measure time, peak resident memory and checkpoint bytes on the target CPU host before promising an interactive rate.

<a name="stage-7"></a>
## 7. Motion and balance

An animator can prescribe motion, supply activations or mix both with tracking targets. Keep the requested pose, the simulated response and any corrective forces inspectable. Given a trajectory, inertial properties and external loads, inverse dynamics estimates net joint moments. Multiple muscle combinations can produce the same moment. Report the recruitment objective, bounds and unexplained residuals.

Offer both single-time posing and interval solves. An interval carries initial and terminal conditions, contact phases and an explicit look-ahead. Penalize tracking error, speed, acceleration and jerk with time-scaled terms so display rate cannot change the objective. Compare motion at window boundaries. A local edit may change anticipation before the edited key.

For a first balance check, visualize support patches and projected center of mass. For a moving subject, also account for acceleration, contact forces, friction and angular momentum. Compare planted and rising heels under identical reach goals. Report support transitions, toe drift and the force residual. A finger skimming water supplies no floor support unless a separate solid contact exists.

<a name="stage-8"></a>
## 8. Garments and hair

**Garments.** Define rest panels, grain, seams, ease, cuffs and material response. Join the sleeve to the jacket through shared geometry or a constrained seam. Test the underarm with the arm both raised and lowered. Inspect how surplus cloth slides toward the cuff and redistributes around the elbow and hem. Track strain, curvature and friction where the thigh pushes the jacket upward. Repeating ridges tied to joint angle are a regression.

**Hair.** Distribute roots across the scalp and drive them with world-space motion. Model bend, inertia, damping, relative airflow and contact against the head and jacket. Deform each lock along its length with transported frames. Measure root error, tip motion relative to the skull and settling after a sudden stop. Test descent and reversal without wind before adding rain or gusts.

<a name="stage-9"></a>
## 9. Art direction

A physical crease has surface support, direction, width and strength. A stroke has projected width, taper, visibility and lifetime. Keep both identities so an artist can trace a mark to its support. Let foreshortening, occlusion and light merge or suppress strokes. Use stable feature matching and explicit hysteresis to avoid flicker. If stroke selection carries history, store it per view and replay it on a seek. Never feed that history back into the cloth.

Output aligned color, depth, normals, object and surface IDs, motion, crease support, lines and shadow masks. Measure stroke drift after reprojection. Inspect narrow creases and palette continuity across export batches. Keep intentional drawing overrides separate and reversible.

An impact carries an event ID, source, time and world-space point. Place expanding rings on the water surface and depth-test them against fingers and clothing. A second camera must see the same impact at the same instant.

<a name="stage-10"></a>
## 10. Sayeon and the rain shot

Use the [shared profile and socket checks](profile.md) to fit proportions to authorized landmarks across available views. Solve camera parameters separately and reserve a view or pose for validation. Mark occluded points and uncertain depths. Preserve one rest skeleton across all cameras. Review jaw projection from the neck, shoulder position, arm reach, hip width and leg proportions. Keep reference images outside the public repository.

| Phase | Motion to review | Evidence |
| --- | --- | --- |
| Descent | Weight shifts, arm lowers and hair trails the head | Foot contacts, joint trajectories, shoulder silhouette and root-relative tip traces |
| First touch | Fingers arrive in sequence as the body settles | Contact times, wrist clearance, elbow velocity and water event IDs |
| Gaze lift | Head lifts, hair settles and the hand stays near the water | Neck length, contact drift, cloth slip and adjacent-frame overlays |

Play one bake from profile, front, three-quarter and an orbit through 180 degrees. Also orbit a frozen pose to isolate view effects. Sample at 22 and 24 fps. Compare states at matching physical times, including endpoints requested explicitly outside half-open export ranges. For example, 72 frames at 22 fps span a playback interval of 36/11 seconds. The final sampled frame is at 71/22 seconds. Record the convention in the export manifest.

For each run include revision, asset hashes, units, clock maps, solver settings, numeric profile, contact ordering, tolerances, hardware, runtime and peak memory. Define measurement tolerances before evaluating a fixture. Review silhouettes and motion at speed alongside the residuals. Record unresolved defects even if all numeric checks pass.

## Reference inputs

These are candidates for comparison and design. This plan bundles no external assets. Before importing a file record its exact revision, checksum, attribution, terms, units, transformations and redistribution decision. Use synthetic fixtures for public tests wherever reuse is unresolved.

- [BodyParts3D downloads](https://dbarchive.biosciencedbc.jp/en/bodyparts3d/download.html) and [terms](https://dbarchive.biosciencedbc.jp/en/bodyparts3d/lic.html), plus [Z-Anatomy licensing](https://github.com/Z-Anatomy/Models-of-human-anatomy/blob/master/License.txt), are starting points for the landmark and surface inventory. Check each release independently.
- The [OpenSim Rajagopal model](https://github.com/opensim-org/opensim-models/blob/d9b05d470b1a481c222372c85b75772faf8f7792/Models/Rajagopal/RajagopalLaiUhlrich2023.osim) and [CustomJoint implementation](https://github.com/opensim-org/opensim-core/blob/main/OpenSim/Simulation/SimbodyEngine/CustomJoint.cpp) illustrate coordinate-dependent transforms. Inspect the knee and patella together. Review locked foot coordinates before using a model to study heel rise.
- [MuJoCo simulation](https://mujoco.readthedocs.io/en/stable/programming/simulation.html) provides a comparison for state restoration and stepping. [Wētā Tissue](https://www-ext.wetafx.co.nz/research-and-tech/technology/tissue) and [SideFX Otis](https://www.sidefx.com/docs/houdini/muscles/muscle_otismuscletissuesim.html) inform the separation of anatomical and presentation representations.
- [ForcePose](https://github.com/MichiganCOG/ForcePose) and a [recorded bodyweight squat trial](https://github.com/basgoncalves/powerlifing_model/tree/main/simulations/Athlete_03/25_03_31/Squat_bw_01) are candidates for checking motion and load estimates. Align marker and force clocks, frames and units before comparison. The asymmetric reach in the rain shot needs its own validation.
