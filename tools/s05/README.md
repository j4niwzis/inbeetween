# Inbetween · S05 ink study

This standalone CPU renderer reproduces the S05 glasses gesture, shots p09 and p10. Run it from this directory on Linux with a C++ compiler, Python 3.11 and FFmpeg with libx264. The private scene bundle contains the two files in `assets/`. They are excluded from Git. The render is silent.

```sh
python3 -m pip install -r requirements.txt
c++ -std=c++20 -O3 -ffast-math -march=native -fPIC -shared ink.cpp -o ink.so
export OPENBLAS_NUM_THREADS=1
python3 check.py
python3 audit.py
bash render.sh S05.mp4
```

The check seeks between shots and verifies that a drawing is independent of the previous drawing. It also checks triangle anchors, the cut, the motion of the rain and the visible materials. The film is 216 frames at 24 fps with 144 distinct combinations of pose, gaze and eyelid height. Identical exposures hold the same drawing. The rain runs every frame. The cut is at output frame 70 counting from zero.

## Editing the scene

* `film.py` controls exposure, eye direction, upper lids, grain and rain. The two camera positions change at source frame 605. The source shot runs at 22 fps.
* `rig.py` evaluates skinning, cuff seams, wind and hair clearance. `chain4.py` solves arm reach. `piv4.py` sets the hand orientation and gesture. `handV.py` builds the finger joints, tips and nails.
* `strokes.py` specifies Bézier control points in four artist views at 1280 × 720, source frames 541, 549, 715 and 719. Guides are cast onto the posed mesh once per run. Each accepted point stores the triangle and three barycentric weights. Reposition the guides if the model or camera framing changes.
* `ink.cpp` rasterizes depth, normals, texture, rest position and material. It shades the visible surface with stepped tones, ink, local shadows and hatching. The final brush pass tests surface depth and material to occlude strokes. Recompile after changing this file.
* `shot.py` sets the projection and generates a soft city backdrop. Character passes render at 1920 × 1080 and resolve to 1280 × 720.

## Inputs and boundaries

`assets/color.png` is the 4096 × 4096 RGB albedo. `assets/s05.npz` contains rest positions, weights, bind joints, rest triangles, indexed render triangles with UVs, and 198 rows of camera and transform data from the timeline. No video or vertex animation cache is read. To repack from the same model export, pass the character directory containing model.npz, tris and tex0 plus the full motion.bin to `python3 pack.py CHARACTER MOTION`.

The stroke guides, face shading and finger controls are specific to this model and these two views. The folds use the skinned jacket and authored strokes. The standalone study does not run the garment dynamics solver or change the editor viewport.

## S05 v3

The original asset bundle remains compatible. At load time the renderer removes both raised eye shells from the index buffer. The original grid centers were 11.7 and 10.0 mm ahead of the visible face along local Y, after scaling. The raw texture contains the earlier eye marks. The eye region now overrides that material on the sculpted facial surface. See sockets.py for the rest shape, ink.cpp for the aperture, and film.py for the paired iris anchors. The iris projection and hand-drawn accents target the two source cameras.

The hand is a connected surface from each wrist to its five fingertips. Nails and joint accents use intrinsic finger coordinates. The jacket is locally refined twice. Its modelled folds use rest-space paths, current surface normals and an elbow-dependent relief amplitude. These are art-directed folds, with no collision or friction solve in this shot.

The audit checks edge winding and wrist openings, then tests both pupil centers against visible eye-region IDs for every distinct exposure at 640 × 360. Hair deliberately covering an eye in a new shot would require updating this shot-specific check.

## S04 full figure

The orthographic review uses the same rig.deform, hand surface, eye sockets, shoulder relief, stroke anchors and ink.cpp as S05. Squat supplies the action, neck and wrist controls. Only cloth reaches the renderer on stdin. The original actor legs are omitted. The lower body and footwear come from the live sewn stream. The S04 gaze and lid follow the descent independently of S05's gesture timing.

In addition to the S05 assets, place the S04 rig.npy local action in assets/s04.npy (72 × 323 × 3 × 4) and the upper.bin triangle table from the same actor in assets/upper.bin (10 float32 fields per triangle). The latter selects the upper suit by triangle IDs. Build ink.so as above, including the project_depth function. At the repository root run

```sh
python3 -B tools/s05/check_squat.py
bash tools/s05/sewn_review.sh OUT SEWN_EXECUTABLE FOOTWEAR_TXT MORPH_SO SURFACE_LIMIT_SO
```

The two native libraries are built from tools/bench/sewn_morph.cc and tools/bench/surface_limit.cc. The review produces a 22 fps dual view, stills, the physical solver log and per-frame intersection counts. The upper count includes sleeves, hands and torso. It only measures their contact with the trousers. For a single input pair of body and cloth surfaces, use sewn_shot.py with --frame K. Input comes in the same binary format as sewn --stream.

The rows of examples/sewn/standing.fold, half.fold and squat.fold correspond by index. Zero depth switches off an individual crease. Keep the same sign for its nonzero depths. Each knee blends three height fields at fixed points on the cloth between 42°, 96° and 153°. The material reads the signed displacements after collision checks. The silhouette adjustment and hem support have separate strengths. No per-frame vertex motion is stored. The static stroke anchors come from the two close-up views, so the back of the hair and jacket have fewer marks.

## Native full-figure review

The native target exposes the same suit and material to a C++ scene author.
Build `illustration_review`, `illustration_test` and `sewn_study` in the
desktop build. Run `ctest --test-dir build/desktop -R '^illustration$'`.
The test uses synthetic panels and requires no actor assets.

Import the four private inputs described above once. The importer uses the
original Python rig to retarget joint keys, construct the two rest hands and
attach strokes to the rest topology. It needs the reference `ink.so` and
the packages in requirements.txt. The resulting local file contains a
texture, bind mesh, weights, rest-space detail, anchors and joint controls.
It contains no per-frame mesh samples. Reimport after changing the source
rig, retargeting or stroke guides. The binary reader targets little-endian
machines with 32-bit floats and 64-bit doubles.

Run from the repository root with the desktop executables in `build/desktop`.

```sh
c++ -std=c++20 -O3 -fPIC -shared tools/s05/ink.cpp -o tools/s05/ink.so
OPENBLAS_NUM_THREADS=1 python3 -B tools/s05/import_squat.py build/suit.ib
bash tools/s05/native_review.sh build/preview build/desktop/sewn_study \
    "$FOOTWEAR_TXT" build/desktop/illustration_review build/suit.ib
```

The last command needs only the two C++ executables, the data and FFmpeg.
It writes a dual view, physics.csv and check.csv. For a single frame, pass
the frame number as the second argument to illustration_review and feed
exactly that frame's body and cloth on standard input. Output is packed
RGB24, 1408 by 800. The stream contains no time stamps. The caller must
match each sample to the correct joint keys. The full sequence starts at
397 and advances by one frame per pair of meshes.

### Compile the shot

The desktop library exports `inbetween.direction` and the live solver adaptor
`inbetween.sewn_action`. The S04 example uses both. This is the authoring
entry point for this shot. It supports one actor, one four-panel trouser
assembly and one or more typed cameras.

```cpp
import std;
import inbetween.sewn_action;

using namespace ib::direction;
struct Sayeon {};
struct Trousers {};
struct ThreeQuarter {};
struct Front {};

consteval auto squat() {
  return scene(
    character<Sayeon>(
      animation(397, 468, 22),
      eyelids(397, 423, .10, .20),
      garment<Trousers>(simulation(132), folds({.cuff_radius = .079, .cuff_lift = .010}))),
    camera<ThreeQuarter>(Degrees{47}),
    camera<Front>(Degrees{92}));
}

inline constexpr auto shot = squat();
inline constexpr auto plan = compile<shot>();
inline constexpr auto solo = select<Front>(shot);
static_assert(plan.layout<SewnAction>().level.size() == 8);
static_assert(compile<solo>().layout<SewnAction>().level.size() == 7);
```

The shot keeps its typed authoring tree. The feed type completes the graph at
compile time. Every named camera adds one output node. Selecting a subset
omits the other outputs entirely. A moving camera can use
`camera<Front>(orbit(397, 468, Degrees{0}, Degrees{180}))`. Its editable
azimuth sets the starting angle. The expression builder folds the timing
constants. Model data, garment coordinates, the solver and pixels stay live.

The following function uses the declarations above. Its streams contain the
same data as the command below. `bind` takes ownership of the model, feed
and guides. The first request settles the garment and advances the solver
from the start of the clip. Backward requests replay from that initial
state. Only the current fit and graph results are cached.

```cpp
void review(std::istream& suit, std::istream& left, std::istream& right,
            std::istream& axes, std::istream& cut, std::istream& shoes) {
  auto player = plan.bind(ib::illustration::load_take(suit),
                          SewnAction(shot, left, right, axes, cut, &shoes),
                          ib::illustration::load_patterns("examples/sewn"));
  player.evaluate(435);
  auto before = player.revision<Stage::cloth>();
  player.camera<ThreeQuarter>().azimuth = 55;
  player.evaluate(435);
  if (player.revision<Stage::cloth>() != before)
    throw std::logic_error("Unexpected solver update");
  const auto& pixels = player.pixels<ThreeQuarter>();
}
```

Pixel and garment references are borrowed until the next evaluation. An
unchanged request reuses all retained outputs. An edit to the fold guides
or style recomputes the display surface, illumination and pixels. A pose
override affects the upper actor and its contacts. Leg motion is owned by
the solver feed. Changing the cut or the physical motion requires a new
binding. The graph plans output slots, excluding heap storage owned by
meshes and image vectors.

The first solver sample supplies the chart for the retained fold basis.
The player prepares three relief fields and blends them using the current
leg angles. Replacing the guides or editing their strength rebuilds the
fields. Cuff and camera edits reuse them. No pose trajectory is cached.

The display contact pass visits each unordered pair of cloth triangles
at most once in spatial order, preserving face order for the separating axis test.
The final self and body checks share one tree for the finished surface.

Run from the repository root after importing the suit. This path runs the
solver and the renderer in one process. It emits packed RGB24 on stdout
and the contact report on stderr. Append a frame number after the footwear
file for a single image. The original forward-only stream mode remains
available for comparison and for detailed physics audits.

```sh
build/desktop/illustration_review build/suit.ib --live \
    examples/sewn/relaxed52.txt "$FOOTWEAR_TXT" 2>build/contacts.csv |
  ffmpeg -f rawvideo -pix_fmt rgb24 -s 1408x800 -r 22 -i - \
    -c:v libx264 -pix_fmt yuv420p build/squat.mp4
```

### Low-level surface and camera API

Link the native `arm` library. The following code draws two views of one
pose. The leg pose and solver sample may also come directly from the
application. Distances are in metres in world space. Bind coordinates
and elbow controls use millimetres. Guide depths use millimetres.

```cpp
import std;
import inbetween.illustration;

auto views(std::istream& source, std::istream& solver) {
  using namespace ib::illustration;
  auto take = load_take(source);
  auto legs = load_legs("examples/wardrobe", take.first, int(take.track.size()));
  auto sample = read_sample(solver);
  Scene scene(std::move(take), sample, load_patterns("examples/sewn"));
  scene.style.cuff_radius = .079;
  scene.patterns[2][0].mm *= .85;
  auto pose = scene.action(397);
  auto frame = scene.evaluate(pose, 397, sample, legs.front(), .10);
  return std::array{scene.draw(frame, {47}), scene.draw(frame, {92})};
}
```

Keep one Scene while panel order is unchanged. Evaluation returns the
posed actor, garment mesh, accepted relief, normals, lighting and contact
counts. Drawing reuses these data at any azimuth. Each view is a 760 by
800 RGB image. The full example in review.cc crops 28 columns per edge.
For a different character use the lower-level `ib::drape::Drape` API with
your own posed upper and lower surfaces. Its panel chart currently expects
four ordered 35-row trouser panels. The S04 actor adaptor assumes this
particular 22-joint model and its sleeve loops. The separate S05 film
timeline, rain, close-up cameras and gesture authoring remain in Python.
