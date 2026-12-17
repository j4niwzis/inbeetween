# Inbetween

Inbetween is a C++26 animation editor built with Skiff. The current example is a 96-frame elbow flexion study at 24 fps. The desktop and WebAssembly front ends share the editor model and a CPU rasterizer.

See the [character animation architecture](docs/animation.md) for the design and verification plan. [Roadmap #25](https://github.com/j4niwzis/inbeetween/issues/25) tracks the work and its dependencies.

See [directing an ensemble](docs/ensemble.md) for the C++26 scene API, perspective cuts, character entrances and prop interactions.

## Try the editor

For a four-second camera move, drag the viewport to the starting angle, click **360° loop**, then **Play**. The editor places four linear camera keys a quarter turn apart. This preset is only available on an empty camera track.

1. Pause and move the frame slider. Drag the viewport or adjust **Yaw** and **Pitch** to select the camera track. Moving **Elbow** selects the joint track. The two track buttons also select a track without changing the pose.
2. Click **Set key** to record the selected track. Changing an angle previews the edit until you seek or play. **Replace** updates a key and keeps its outgoing curve.
3. At a key, click the button beside **To next key** to cycle between **Smooth** (ease in and out), **Linear** (constant rate) and **Hold** (jump at the next key). The last key connects back to the first. Yaw follows the shortest arc, including across ±180°. Use intermediate keys to author a longer turn.
4. Diamonds above the timeline mark elbow keys. Squares below it mark camera keys. **Prev key** and **Next key** wrap within the selected track. **Remove** and **Clear track** affect only that track.
5. **Orbit** is a temporary inspection mode. **Reset** sets the view to yaw 0° and pitch 8°. Neither command overwrites keys. Seeking or restarting playback restores the keyed camera. With no camera keys the current view stays free. With no elbow keys the default flexion loop plays.

Click the viewport for keyboard control. Space toggles playback and arrows step one frame. **Bones**, **Mesh** and **Outline** toggle overlays. Keys are session-local and disappear when you close the editor. The CLI still exports the original sample.

## Build

CME fetches the pinned Eigen 3.4.0 headers. The projection and contraction implementations include Eigen privately. Projection evaluates screen X, screen Y, depth and directional light together. The public scene and mesh types are independent of Eigen.

Use Git, Ninja, CMake 4.3.4 or newer and a C++26 toolchain with `import std`. Use Clang 23 or newer (23.1.4 or newer with libstdc++). Use matching versions of Clang, clang-scan-deps and the standard library modules. Start with a new build directory when changing toolchains.

[cmake-everywhere](https://github.com/j4niwzis/cmake-everywhere) resolves the C++ dependencies. Its default AUTO policy checks eligible installed packages first. The first configure may need network access. The project keeps the bootstrap scripts in `cmake/` and dependency revisions in `cme-lock.json`. Check `cme-report.txt` in the build directory for the chosen packages.

### Desktop on Linux

```sh
cmake -S . -B build/desktop -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_CXX_FLAGS=-stdlib=libc++
cmake --build build/desktop --target inbetween render core_test expression_test timeline_test simulation_test history_test bake_demo bake_test frame_test tensor_test arena_test topology_test collision_test exchange_test constraints_test differentiation_test atlas_test human_test hand_test tissue_test actuation_test motion_test profile_test upper_body_test skinning_test -j 2
ctest --test-dir build/desktop --output-on-failure
./build/desktop/inbetween
```

Skiff opens an SDL3 window and draws with Skia. Pass a font directory as the first argument to override the Linux default of `/usr/share/fonts`. The scene test drives Skiff's input router without opening a window. It covers playback, camera drag, keyboard focus, sliders, keys and orbit.

### Browser

Activate the Emscripten SDK. The build uses emcmake, Python 3 and Node.js. The tested toolchain is Emscripten 7.0.5 with Clang 24, CMake 4.3.4 and Node 22.

```sh
bash tools/build-web.sh
```

The default build targets WebAssembly SIMD. For older runtimes run `bash tools/build-web.sh -DINBETWEEN_WASM_SIMD=OFF`. CMake remembers the option until you switch it back on.

Open `build/Inbetween-02.html` in a browser with JavaScript and WebAssembly enabled. The file runs offline. The script builds one target at a time by default. Set `JOBS` to change parallelism.

The following npm packages are only needed for the browser test. The test runs the compiled application in jsdom with a canvas implementation and a controlled clock.

```sh
npm ci --ignore-scripts
node tests/web.cjs
```

### Raw RGBA export

```sh
cmake --build build/desktop --target render
./build/desktop/render 24 90 45 8 1 > frame.rgba
```

Arguments are the zero-based frame number, bend, yaw, pitch in degrees and the display mask. The mask bits are 1 for outlines, 2 for bones and 4 for mesh edges. The output is 960×640 RGBA. With no arguments the command writes the full sample loop. Use `bash tools/movie.sh` with FFmpeg, libx264, drawtext and DejaVu Sans for the comparison clip.

## Evaluation

[Frame planning and snapshots](docs/frame.md) describes the executor used by the sample, its cache policies, the block update API and the native benchmark. An optional [output budget](docs/frame.md#output-budget) limits node output storage by dropping optional caches and batching rows. The editor runs the graph on one thread by default. Independent tasks can use a persistent worker team in native builds.

The sample declares each operation once. Its parameters specify the inputs. For example, two clips can have the same pose type and still have distinct identities.

```cpp
template<auto A, auto B, auto W>
SamplePose blend(From<A, SamplePose> a, From<B, SamplePose> b, From<W, float> weight) {
  return {std::lerp(a.value.angle, b.value.angle, weight.value)};
}
```

See [the core test](tests/core.cc) for a complete example. A node either returns a value or writes into its first argument to reuse an output buffer. The compiler checks writers, types and cycles. Each renderer owns one pipeline. A camera move updates projection and pixels while keeping the previous mesh. The frame reference stays valid until the renderer changes its output or is destroyed. Two renderers currently compute separate meshes.

The default bend now comes from a [compile-time expression](src/bend.cc). Its runtime
inputs are frame and strength. See [the benchmark](tools/bench/README.md) for the
builder API, performance comparison and limitations.

## Named tensor axes

```cpp
import inbetween.tensor;
using namespace ib::tensor;

struct Vertex : Axis<> {};
struct Bone : Axis<> {};
struct Row : Axis<4> {};
struct Col : Axis<4> {};

auto skin(const Tensor<float, Vertex, Bone>& weights,
          const Tensor<float, Bone, Row, Col>& matrices,
          const Tensor<float, Vertex, Col>& rest) {
  auto blended = contract<Vertex, Row, Col>(weights, matrices);
  auto posed = contract<Vertex, Row>(blended, rest);
  static_assert(decltype(posed)::kernel == Kernel::apply_four);
  return posed.evaluate();
}
```

Axis types identify dimensions. The constructor takes only dynamic extents in declaration order, then optional row-major values. For example, `Tensor<float, Vertex, Col> p({2}, {1,2,3,1, 4,5,6,1})` has shape 2 by 4. A rank-zero tensor has one element.

The template arguments of `einsum` name the output axes in order. Other axes are summed. In a product each summed axis must occur in at least two inputs. Use a unary contraction to reduce a single input. Missing axes broadcast with zero stride. Matching axes require equal extents, even for an extent of one. Duplicate axes within an operand or output are rejected. There is no implicit diagonal or scalar conversion.

The compiler selects Eigen for contiguous row-major float products of the form `[M,K] × [K,...] → [M,...]`. Other contractions use a strided loop. The single call `einsum<Vertex, Row>(weights, matrices, rest)` avoids the blended buffer and uses that generic loop. Each call owns its output. The [skinning test](tests/tensor.cc) compares both paths with an independent reference. The editor still uses the procedural arm.

### Lazy contractions

`contract` uses the same axis rules and returns an expression. Calling `.evaluate()` produces an owning tensor. Named tensors are borrowed and must outlive evaluation. The tree owns temporary tensors and nested expressions. Copying a named expression also copies any tensors it owns. Move that expression to transfer ownership. Repeated evaluation reads the latest input values. Materialize a shared result once with `.evaluate()` or `einsum` when you want to reuse it across consumers.

The compile-time scheduler considers a binary operation and its left child together. It streams the child when the consumer's loop order matches all child output axes exactly. This keeps the child reduction inside the consumer loop. A permutation or an extra broadcast axis falls back to evaluating the children first. The scheduler works on pairs within an expression tree. It does not merge separate frame graph nodes or cache common subexpressions.

- `Kernel::stream` computes one intermediate scalar at a time.
- `Kernel::apply_four` uses Eigen for float `[V,B] × [B,R,C] → [V,R,C]` followed by `[V,R,C] × [V,C] → [V,R]`, with static R = C = 4. Each vertex needs one local 4×4 accumulator. Floating-point rounding can differ from a full Eigen matrix product.
- `Kernel::product` and `Kernel::strided` execute individual contractions.

Build the native `fusion_bench` target to compare eager, lazy and direct contraction on identical inputs. The [benchmark](tools/bench/fusion.cc) rotates execution order and checks all output coordinates outside the timed section. It includes the output allocation. Each eliminated float matrix saves 64 bytes of intermediate tensor payload per vertex, or 32 KiB per block in `frame_bench`. Tensor storage remains outside the frame output budget.

To profile the [small consumer](tools/bench/tensor.cc), compile it with the module paths and flags of the tensor test and add `-ftime-trace -ftime-trace-granularity=0`. Keep module compilation separate. Trace categories can overlap, so measure elapsed time without tracing as well.

## Scene time

```cpp
import inbetween.time;
import inbetween.bend;
using namespace ib;

constexpr auto now = frame_time({22}, Rate(22));
constexpr TimeMap slow{{}, Rational(1, 2)};
constexpr auto local = slow(now);
static_assert(step_at_or_before(local, Rate(120)).value == 60);
constexpr float angle_at_half_second = bend::evaluate_at(local, authored_rate, 1.f);
```

The example loop has 96 authored samples at 24 Hz. Its duration stays four seconds when viewed at another rate. The bend graph takes the requested scene instant and the authored rate as typed inputs. The editor still displays and edits whole frames at 24 fps. Its clock counts elapsed time across a delayed callback. A pause resets the fractional remainder. A presentation skip is independent of the number of physical steps.

`Rational` stores a reduced signed 64-bit numerator and a positive 64-bit denominator. Arithmetic uses Clang's double-width integer extension. An invalid rate or denominator throws `std::invalid_argument`. An unrepresentable reduced result throws `std::overflow_error`. Map absolute indices to time and use floor for the preceding step, including negative offsets.

Use `Exact<fn>::sample(t)` for a pure evaluator. A `Recording<T>` takes increasing `Timed<T>` keys. Select `Hold{}` or `Interpolate<linear>{}` and specify `Outside::reject` or `Outside::clamp` at each lookup. `Interpolate<degrees>` follows the shortest arc for a scalar angle. The old value holds up to a cut and the new key wins at the cut. For a stateful driver, mapping the time of a recording preserves the original integration. Mapping the input before integration changes its effect over time. See [timeline tests](tests/timeline.cc).

### Fixed-step groups

```cpp
import inbetween.simulation;
using namespace ib;

enum class Id { origin, probe };
double move(Step step, Previous<Id::origin, double>) {
  return step.time.seconds.value();
}
double track(Step step, Previous<Id::probe, double> prior, Held<Id::origin, double> target) {
  return prior.value + step.seconds_per_step.value() * (target.value - prior.value);
}

void run() {
  Simulation sim(Group<Id::probe, track>{Rate(360), 0.},
                 Group<Id::origin, move>{Rate(120), 0.});
  auto snapshot = sim.advance_to(frame_time({22}, Rate(22)));
  auto position = snapshot.get().get<Id::probe>();
}
```

All groups start with their specified value at zero. Each request runs all events up to and including the target. The returned state carries the last event time. `Previous` is the group's own prior value. `Held` supplies the latest upstream value and its actual timestamp. On a shared boundary the existing compile-time graph orders producers before consumers. An unresolved cycle fails compilation. An exact driver or an interpolated recording can be sampled inside the update function.

Updates are serialized. Readers may keep an immutable snapshot across updates. All groups due at one instant publish together or none do. Earlier successful instants stay published on failure. Keep callbacks free of external side effects and use value semantics or immutable shared blocks for large states. Each instant currently copies the state tuple into a draft. The scheduler advances forward only. Use a history for reverse reads. The [moving anchor test](tests/simulation.cc) runs independently from the editor sample.

### Branching and replay

`make_history<Codec>(budget, groups...)` wraps a fixed-step simulation. Pass a `HistoryBudget` with RAM bytes, disk bytes, the number of committed instants between checkpoints and a new scratch directory when disk storage is enabled. The directory's parent must exist. Use zero disk bytes for memory-only operation. A zero period is invalid.

- `seek(t)` returns a pinned snapshot, the source of the restored state, its time and the number of replayed instants. Reverse reads restore the latest compatible checkpoint at or before the target, then advance forward. A miss starts from the initial state.
- A `Driver` takes immutable controls and declares how far ahead it samples them in scene seconds. A fork replaces one driver's controls. For a value edit on a piecewise linear track, pass `InputChange::key(times, i)` to include the segment preceding the key. For a moved key or a wider filter, pass the earliest affected sample across both versions. The driver horizon is subtracted automatically. Invalidating too late will reuse stale results.
- Hold the old history to undo. A camera-only edit can reuse the same history unless the camera drives the solver. All groups inside one history share an invalidation boundary. Give independent systems separate histories when they need separate retention.
- The codec declares an integer `schema`, writes every group value in declaration order and reads the same typed tuple. Include velocities, solver multipliers, event cursors and random stream positions. Signal an incompatible record with `std::invalid_argument`. The library also stores group rates, step counters, branch, simulation time and publication revision. See the [complete two-rate example and eviction tests](tests/history.cc).

Checkpoints use FIFO retention across the family of branches. RAM and disk limits count serialized payload bytes. They exclude the index, allocation overhead, temporary buffers and pinned solver states. Read `usage()` for live payload totals, rejected entries and failed writes. Disk reads verify size and checksum against the live index. Damaged records are discarded. The cache owns its scratch files for one session and releases them with the last history. It cannot reopen them after process exit. In a default WebAssembly build this filesystem is virtual.

### Bake once and render two views

A bake stores sampled geometry and contacts. It is independent of the camera and contains no resumable solver state. The [sleeve example](src/bake_study.cc) drives an elbow spring at 240 Hz from a 120 Hz target. It samples the existing procedural sleeve at 24 fps. Build the native `bake_demo` target, then run these commands from the repository root.

```sh
build/desktop/bake_demo create build/arm.ibb
build/desktop/bake_demo verify build/arm.ibb
build/desktop/bake_demo play build/arm.ibb > build/views.rgba
```

The first command dispatches independent sampling requests to four workers. Each request still advances its own simulation serially. The second runs a cold single-worker reference in reverse request order, checks byte equality and reports preview errors. The last process loads only the recorded mesh and emits alternating profile and orbit views as 960 × 640 RGBA frames. Render an MP4 directly with `tools/bake-views.sh` (FFmpeg with drawtext, DejaVu Sans and libx264). It runs all three commands and accepts optional executable, bake and output paths.

**Compatibility.** A producer supplies a `bake::Key` with build, platform, backend, floating-point profile, solver and topology revisions, ordered input IDs and revisions, length unit, quality, sample rate, start time, local map and count. The demo hashes its own executable. Use the same binary for all three commands. The v1 manifest fixes time in seconds and geometry in binary32. Loading requires an exact key. The archive uses little-endian fields and a checksum for accidental damage. Installation reads back an exclusively staged file before renaming it over the destination. A stale `.pending` file blocks a new write. The writer does not promise power-loss durability.

**Comparison.** Strict verification compares every encoded byte within a matching execution profile. Preview comparison requires matching discrete fields, time and event identity. It reports maximum absolute component errors for positions, normals and contact points. The demo rounds preview positions to 1/16 mm and accepts up to 1/32 mm per coordinate. Normals and contact points must match exactly. The demonstration has no physical collisions. The [archive tests](tests/bake.cc) include synthetic events.

**Current scope.** One fixed mesh uses vertex and face indices as stable identities. Slots must keep their meaning across all samples. The on-disk face table is shared. In memory each sample owns a mesh. Files and decoded mesh arrays are each capped at 256 MiB. Temporary buffers, events and simultaneous copies add to peak memory. See [the roadmap](https://github.com/j4niwzis/inbeetween/issues/25) for streaming, automatic provenance and multi-object playback.

## Geometry

The [character profile](docs/profile.md) fits one rig across fixed cameras and verifies the neck attachment. Run `profile_test` with synthetic observations and surface rings.
The [upper body](docs/upper_body.md) adds two neck pivots, independent shoulders and a collar clearance gauge. Run `upper_body_test`.
The [skinning module](docs/skinning.md) supports linear and dual quaternion deformation of fitted meshes. Run `skinning_test`.

The [reach study](docs/motion.md) compares planted, premature and load-shifted heel rises. Run `motion_test` for the boundary, support and replay checks.

The [actuation study](docs/actuation.md) compares prescribed poses, recorded drive and tracking under changing loads. Run `actuation_test` for the mechanical and recruitment checks.

The [tissue study](docs/tissue.md) compares passive stretch, fiber activation and calf contact on three local meshes. Run `tissue_test` for deformation and replay checks.

The [joint guide](docs/articulation.md) covers the bilateral human fixture, pose limits, foot support, bounded inverse kinematics and the optional OpenSim comparison. Run `human_test` for the portable checks.

The [atlas study](docs/atlas.md) compares lower-limb frames, muscle paths and two segment lengths. Run `atlas_test` without any external data.

The [geometry guide](docs/geometry.md) describes the simulation mesh, coordinate conversions, deformation and force transfer. It includes a two-resolution memory benchmark. Run `topology_test` to exercise the bindings and all 96 poses of the original sleeve.

The [contact query guide](docs/contacts.md) describes swept surface tests, closest points, plane contacts and the lifetime of a contact ID. Run `collision_test` for the analytic cases and an exhaustive comparison on the sleeve. The editor still uses the original motion.

## Solver exchange

The [solver exchange guide](docs/exchange.md) shows how to combine independent solvers in one simulation group. Run `exchange_test` to check influence, impulse balance, convergence and rollback. The examples use translating points and a prescribed track.

See [pose priorities and friction](docs/constraints.md) for a two-link example, exact contact intervals and conflict reports. Run `constraints_test` to check the geometric solution and the friction response. These fixtures run separately from the editor.

## Differentiation

The [differentiation guide](docs/differentiation.md) covers parameter directions, transposed derivatives, mapped time and user operations. Run `differentiation_test` for the two-link wrist fit, named contractions, finite differences and memory checks.

## Source layout

| Module | Responsibility |
| --- | --- |
| `inbetween.constraints` | Two-link pose priorities, timed anchors, support and typed diagnostics |
| `inbetween.exchange` | Coupled solver groups, boundary impulses, work and convergence reports |
| `inbetween.distance` | Triangle witnesses, plane distance and continuous contact tests |
| `inbetween.collision` | Swept bounds, ordered contact batches and persistent support |
| `inbetween.motion` | Locked windows, time-scaled trajectory costs, reaction loads and support margins |
| `inbetween.reach` | Bilateral crouch, asymmetric reach, pressure adjustment and measurements |
| `inbetween.actuation` | Single-coordinate dynamics, muscle paths, bounded recruitment and tracking |
| `inbetween.tissue` | Tetrahedral muscle, tendon routing, compliant outer layer, skin sampling and replay |
| `inbetween.articulation` | Rigid sockets, coupled axes, bounded poses, support and point IK |
| `inbetween.profile` | Calibrated landmarks, bounded profile fitting, reversible edits and neck skinning |
| `inbetween.upper_body` | Continuous upper torso, distributed neck pitch and collar gauge |
| `inbetween.skinning` | Fitted bind frames and sparse linear or dual quaternion deformation |
| `inbetween.human` | Bilateral control rig from segment lengths and synthetic motion laws |
| `inbetween.hair` | [Rooted locks](docs/hair.md), guide dynamics, capsule contact and transported sections. Desktop scene adapter in `inbetween.hair_action` |
| `inbetween.hand` | [Articulated hands](docs/hand.md), bounded joint motion and capsule contact |
| `inbetween.atlas` | Rigid landmark registration and local attachment coordinates for changing leg proportions |
| `inbetween.topology` | Typed indices, asset frames, immutable rest geometry and independent poses |
| `inbetween.binding` | Surface and volume attachments with reciprocal load transfer |
| `inbetween.ring_surface` | Conversion of the procedural quad sample to a triangle proxy |
| `inbetween.differentiation` | Tensor derivative recording, directional and adjoint products, time and event handling |
| `inbetween.tensor` | Typed axes, broadcasting and tensor contractions |
| `inbetween.expression`, `inbetween.bend` | Constant folding, dead code removal and the default bend expression |
| `inbetween.snapshot` | Versioned inputs, transactional edits and shared blocks |
| `inbetween.frame`, `inbetween.lifetime`, `inbetween.arena`, `inbetween.workers` | Incremental scheduling, aligned output storage, cache selection and worker dispatch |
| `inbetween.graph` | Typed input ports, dependency checks and cached evaluation |
| `inbetween.bake`, `inbetween.archive` | Ordered surface capture, strict archives and preview error reports |
| `inbetween.history`, `inbetween.checkpoint` | Branches, bounded checkpoint storage and replay |
| `inbetween.simulation` | Independent fixed steps and atomic publication of simultaneous updates |
| `inbetween.timeline` | Exact sample times, rate conversion, local maps and recorded tracks |
| `inbetween.math`, `inbetween.time` | Vector operations, sample phase and the presentation clock |
| `inbetween.geometry`, `inbetween.skeleton` | Mesh construction and the two-bone sample chain |
| `inbetween.garment` | Procedural sleeve, palm and fingers |
| `inbetween.raster` | Camera projection, shading and per-renderer buffers |
| `inbetween.arm` | The sample pipeline and default motion |
| `inbetween.cli` | Argument validation and streaming RGBA export |
| `inbetween.editor` | Editor commands, keyframes and cyclic interpolation |
| `inbetween.controls` | Control values and timeline overlays |
| `inbetween.scene` | Native Skiff widgets and viewport interaction |
| `inbetween.page` | Shared UI tree, model bindings and playback clock |
| `inbetween.test.scene` | Desktop input and playback checks |

The sleeve uses an analytic surface with prescribed creases. The sample rig places the elbow at the origin and adjusts framing with the pose. See [GitHub Issues](https://github.com/j4niwzis/inbeetween/issues) for known limitations, reproduction steps and acceptance tests.

## Contributing

Write code, documentation, issues and commit messages in English. Follow the [Inbetween and mux style guide](CODE_STYLE.md). Use named modules, keep platform APIs at the boundary, and format C++ with clang-format. Link changes to the relevant issue and describe how to verify the result.

## License

[GNU Affero General Public License v3.0](LICENSE).
