# Inbetween · Sewn trousers

This is an isolated costume study on the v6 joint tracks. The clip has 72
display samples and 427 evaluation times at 132 Hz including time zero.
The straight cut uses four pieces. The shaped fronts use six pieces. A back yoke brings this to eight. All pieces are solved together. The default body uses moving balls. The skin option uses triangulated sections and footwear. The belt uses a
partial torso tilt to estimate pelvic tilt. Replace this estimate with a
measured pelvic frame when one becomes available.

## Native target

Use the main Inbetween checkout and its native toolchain. In the directory
containing CMakeLists.txt, after configuring the project, run

```sh
cmake --build build/desktop --target sewn_study tailoring_test
ctest --test-dir build/desktop -R '^tailoring$' --output-on-failure
build/desktop/sewn_study examples/sewn/curved.txt --compare 2>audit.csv |
  ffmpeg -f rawvideo -s 960x640 -r 44 -pix_fmt rgba -i - -vf tile=2x1 -pix_fmt yuv420p -crf 15 study.mp4
```

Omit --compare for the metrics pass. Each pair of images in compare mode
shows the same state with the same world light. Frame 435 is inspected over
88 more pairs without stepping the simulator. The remaining source samples
then resume. The output contains no mesh animation. Edit the inputs and
restart the study for a new fit. For the simulation API build a new Control
and a fresh Simulation from track(control) whenever inputs change.

## Fit inspection

Run from the root of the Inbetween tree. Set the same pose and camera
for both cuts. The fit view displays the collision balls in teal and
derives the orthographic framing from the animated joints. The sphere
centres and radii come from the same drive as the simulation. The mesh
and motion are fully generated from the pattern, material and joint inputs.

```sh
for cut in curved fitted; do
  build/desktop/sewn_study examples/sewn/$cut.txt --fit 2>$cut.csv |
    ffmpeg -f rawvideo -s 960x640 -r 22 -pix_fmt rgba -i - -vf crop=800:640:80:0 -pix_fmt yuv420p -crf 12 $cut.mp4
done
```

This produces 160 frames, including a 4 s orbit of a single state at
tick 228. The orbit is a diagnostic camera move. It adds no physics ticks.
The first 39 frames end at source frame 435. The remaining 33 source
frames resume after the orbit.

## Full leg and footwear contact

Use the `skin` directive after the optional pattern directives, as in
`examples/sewn/sayeon.txt`. It substitutes closed triangle surfaces for the
ball array. The lower body consists of overlapping articulated sections
for the pelvis, thigh, patella and calf. These sections are a fitted
mannequin. They are regenerated from joint frames, with compression across
the knee bend and at the heel. The fitting pose opens the fork later so
the panels start clear of the seat. The original captured joint motion
and paper lengths are unchanged.

```sh
build/desktop/sewn_study examples/sewn/sayeon.txt --fit 2>fit.csv |
  ffmpeg -f rawvideo -s 960x640 -r 22 -pix_fmt rgba -i - -pix_fmt yuv420p -crf 13 fit.mp4
build/desktop/sewn_study examples/sewn/sayeon.txt --audit boots.txt 2>boots.csv
```

### Automatic fold lines

Use `--ink` in place of `--fit` for the same preview with lines in cloth valleys.

```sh
cmake --build build/desktop --target sewn_study folds_test
ctest --test-dir build/desktop -R '^folds$' --output-on-failure
build/desktop/sewn_study examples/sewn/sayeon.txt --ink 2>ink.csv |
  ffmpeg -f rawvideo -s 960x640 -r 22 -pix_fmt rgba -i - -pix_fmt yuv420p -crf 13 ink.mp4
```

`inbetween.folds` fits the local change of the outward normal on the deformed
one-ring of each vertex. It smooths curvature along the fold, then looks
for maxima across it. Each triangle aligns the signs of its principal
directions before interpolating the profile. The result gives ink, shadow
and highlight weights. No frame number, camera, garment landmarks or UVs
enter the fit. Changing the view only changes projection and visibility.

The native preview uses the simulation mesh. Other renderers may supply
a finer sampling surface for normals while retaining the original
triangles for depth. Use metres for the positions. The thresholds in
`folds::style` assume metre units and smoothing over neighbouring samples.
Coarse triangulation and abrupt changes of surface curvature can split
a stroke. This pass leaves the solver state and the stream format intact.

### Shoe meshes

By default the study builds closed shoes from sections. An optional text
file after the mode replaces them with custom meshes. Supply left and right
in order. Each starts with vertex and face counts, followed by XYZ triples
in ankle-local metres and zero-based triangle triples. X points to the
character's right, Y forward and Z up. Close the boot opening before import.
The same indexed geometry is used for rendering and contact. Character art
and the original model are not required to run the default example.

Contact queries bound blocks of triangles, then compare individual
triangle pairs including face interiors and edge pairs. The two
barycentric witnesses transfer local surface motion to the friction
constraint. Corresponding body indices must stay stable across steps.
The `gap_mm` field measures the minimum unsigned distance between cloth
and body surfaces in this mode. A surface intersection gives zero. This
test does not detect complete containment or rule out tunneling between
samples. The `crossings` column still refers to cloth against itself.

For a separate character renderer, `--stream` sends two surfaces per
display sample through stdout, first skin then fabric, with diagnostics on
stderr. Pipe directly to the renderer. The camera orbit belongs to the
renderer and does not advance physics. Each surface contains two counts
(vertices, faces), three coordinates per vertex and four values per face
(three indices and a region). All fields use native 32-bit floats. Regions
0 through 6 are pelvis, thigh, calf, knee, shoe, trousers and trim. The
stream contains no upper body. The caller supplies its own upper-body rig
and is responsible for jacket contacts.

## Inputs

* examples/wardrobe/Lleg.txt and Rleg.txt specify frame, hip, knee and ankle
  coordinates (metres, Z up). examples/sewn/pose.txt gives the torso up
  vector and the forward direction of each foot for the corresponding frame.
* Pattern line 1 gives density, crosswise and lengthwise membrane stiffness,
  shear stiffness and bending rigidity in SI units. The filename identifies
  a design preset. The constants have not been measured on a physical sample.
* Line 2 gives the contact skin in metres, coefficients of body and cloth
  friction, damping rate and iteration budget. Line 3 gives the belt radii,
  rise in metres, elastic support stiffness in N/m and the depth of each
  knee arc in metres. The three input files denim, curved15 and curved use
  0, 15 and 28 mm per arc. Both arcs have equal length. Front pieces meet
  at row 21. The elastic parameters are identical across the three fits.
* Optional directives follow line 3 in the order shown here.
  Omitting them preserves the original solver and cut settings.
  * `fit .038 .040 .018` adds 38 mm between crotch and knee and 40 mm
    from knee to hem. The last number adds a curved back yoke at row 5.
    Each half has 18 mm of depth perpendicular to its seam chord. Mirroring
    across the sloping chord preserves the length of every matched edge.
    The extra cloth is part of the planar rest metric. The free ends start
    in the same dressing position and gather during settling.
  * `knee .018` cuts the rear panels at row 21. Each cut edge has
    18 mm of intake at its midpoint. Joining them removes 36 mm along
    the centre of the back while retaining both side seam lengths.
    Values from 0 to .05 m are supported. Zero leaves the back uncut.
  * `dart .012` removes 12 mm from each half of the transverse knee
    seam at its two ends. This shortens both the side seam and inseam by
    24 mm along the grain. The intake varies quadratically to zero at
    the centre of each front and rear panel. The change tapers to zero
    six rows above and below row 21. The paired cut edges are mirrored
    and need horizontal chords (zero front and back offset at row 21).
    Use 0 to 0.030 m after `knee` and before `coupled` or `refine`.
    Zero is the default. The hem and initial fitting positions stay fixed
    in the pattern. The simulated hem remains free.
  * `refine 96` adds 96 alternating sweeps of the principal stretch and
    compression limits, self contacts, body contacts and friction after the
    elastic iterations. Contact features refresh every eight sweeps.
    The cost rises with this budget. Check residuals in the CSV.
  * `grain 1.65 1.5 .065` selects directional bending, seam reinforcement
    and progressive resistance. The first number scales rigidity for
    bending across a hinge perpendicular to the lengthwise grain.
    The second multiplies rigidity at a stitched panel boundary.
    Both multipliers must be positive. The last number is a nonnegative
    cubic coefficient in inverse radians squared. The default is
    `grain 1 2 0`. Place this option after `coupled` or `refine`.
  * `mesh 8` specifies the number of segments across one panel, between
    6 and 32. Each hem has twice this count. Per-node belt stiffness is
    scaled inversely so total stiffness stays constant. This changes
    the simulated geometry and the face indices.
  * `lattice` offsets interior samples by a quarter cell in alternate
    rows and reverses the diagonals by row. Regular interior vertices
    have six neighbours. Panel boundaries, belt, hems and curved seam
    samples stay in place. This changes contact trajectories.
  * `skin` selects the triangulated mannequin.
* Remaining lines are row, width, outer edge offset and center rise offsets
  for front and back, in metres except row index. Positive offsets point
  down the paper. Inner leg edges must match below the crotch. Every edge
  used by two triangles is checked for winding and equal length on paper.
  Sewing uses common spatial indices with separate material coordinates.
  No hem vertex has infinite mass. The rendered trim is a material region.
* The strain model uses two columns of the deformation gradient, shear and
  signed dihedral angles. The additional extension and collapse projections
  are iterative. Their targets are not bounds on residual strain.
* Lighting normals use three rounds of normal-weighted neighborhood averaging
  in object space. Material boundaries, topology, camera and the positions
  supplied to collision detection are unchanged.

## Reading the audit

In ball mode gap_mm measures closest triangle-to-ball clearance capped at 10 mm.
p95 and max_ratio summarize the larger of warp and weft stretch ratios per
face. min_area is the minimum area ratio. abs_cos approaches one when the
two threads approach collinearity. face is the triangle with peak extension.
crossings counts nonincident triangle pairs within 1 nm. The distance test
uses all triangles at each reported instant. It does not certify continuous
collision freedom between ticks or validate the character beneath the proxies.

The warp and weft columns give the length ratios on the worst triangle
at each tick. The two sets of hem values give minimum, arithmetic mean
and maximum over the unique vertices of each free edge, in mm. Each
coordinate is a signed projection from the ankle along the shin toward
the knee. This measures edge position relative to the joint. Shoe fit
still requires the actual boot geometry.

The regional columns split both legs into front and back bands. In
zero-based paper rows the bands are 0–8 (seat and lap), 9–18 (thigh),
19–23 (knee), 24–30 (calf and shin), 31–34 (cuff). A shared edge belongs
to the first face in sewing order. Each `_over` count uses the same limit
as `over_limit`. The ten counts sum to that total. Each `_turn_m` sums
the absolute dihedral angle in radians times the current edge length in
metres. This includes the underlying limb curvature and hidden surfaces.
Inspect the image as well as the counts before accepting a fit.

## Coupled refinement experiment

After the optional fit and knee lines, use `coupled 192 0.70` in place of
`refine 96`. The two arguments set the iteration count and the lower
target for the smallest principal stretch. The coupled pass revisits
dihedral angles alongside strain and clearance. Coulomb friction acts
during the main dynamics passes. Stabilization projects normal contact
only. Fitting starts with stationary relaxation until the pose moves.
The extra angle projections and contact refreshes increase runtime.

The max_fold_deg and over_limit columns report the maximum absolute fold angle in degrees
and the number of internal edges above 2.35 radians. These are residuals.
Finite projection passes can leave folds above target or temporarily miss
the clearance margin when the closest contact changes.

Use `examples/sewn/coupled.txt` to study the original hem with a lower
compression target (0.60). Check min_area for excessive local collapse.
`examples/sewn/cuff-fit.txt` uses 0.70 and widens the last three rows,
increasing the free edge circumference from 334 to 396 mm. For an isolated
cut comparison set the ratio to 0.70 in both runs. Both cuts use skin.
Neither preset is a final costume.

## Visual references

[Wandance production breakdown](https://cgworld.jp/article/animecg136-wandance02.html)
shows smoothing the normal field for clothing shadows.
[Detective Conan production report](https://cgworld.jp/feature/202003-actf-01tms.html)
describes the jacket video and inspection from different angles.
[Vigilantes cut breakdown](https://cgworld.jp/article/322-ani-vigilante03.html)
discusses planning orbiting camera shots with 3DCG.
[Junichi Hayama on fabric](https://genkosha.pictures/illustration/1803094493)
describes the material-dependent placement of wrinkles.

## Cut and lattice controls

Use the same motion, footwear, rate and camera when comparing these
experimental patterns. Start with `examples/sewn/cuff-fit.txt`.

* `lattice.txt` changes the triangulation with the same number of
  triangles. The paper outline, material and hem circumference match
  the control. Check for new ridges along the thigh during descent.
* `knee.txt` adds a 30 mm arc on each rear cut edge with the original
  triangulation. Check clearance as well as fold counts. Shortening
  the fabric may make dressing harder.
* `knee18.txt` combines an 18 mm arc with a narrower thigh and reduced
  thigh and front knee allowances. The shin allowance and cuff width
  match the control. This is a combined fit study.

At 132 Hz, compare ticks 0, 114 and 228 for frames 397, 416 and 435.
Filtering on frame number alone can mix in the five following substeps.
For the orbit hold tick 228 while changing only the camera.

## Directional bending study

The direction comes from each adjacent paper triangle. For an edge of
length L and crosswise component dx the warp weight is (dx/L)². Average
both sides of a seam and interpolate between the two flexural rigidities.
For a signed angle θ, use C = θ + h θ³ with gradient (1 + 3h θ²) ∇θ.
All angles share the same flat rest target. This changes resistance
without imposing any preferred locations for creases. The separate
unilateral angle limit and contact constraints still apply.

Compare knee18.txt against knee24.txt to isolate the rear intake. Compare
knee24.txt against grain.txt to isolate the material law. The shaped.txt
trial additionally changes thigh width, cuff, length, yoke, damping and
friction. Treat its results as a combined trial. Check all 427 samples
for peak strain, clearance, crossings and excessive hinge angles. Record
tick 228 separately. Run with the same footwear in all four cases.

Use seat10.txt and shin65.txt with knee18.txt to isolate yoke depth and
lower-leg allowance. The rise.txt trial starts from grain.txt and raises
the front paper coordinate at the centre waist by 30 mm in the downward
pattern axis, tapering to zero at the crotch and side seams. This shortens
the front rise without pinning a vertex or modifying the collision body.
The soft.txt trial also changes the bending parameters and adds 10 mm of
lower-leg allowance. These are exploratory patterns.

Run `python3 tools/bench/sewn_report.py run1/physics.csv run2/physics.csv`
to compare complete runs. The tool also reports the separate snapshot
at tick 228. It rejects missing ticks and nonfinite measurement values.

## Width and front knee length

Use rise.txt as the common control. The new cuts keep the same material,
waist, hem, footwear and pose. They are experiments, not approved fits.

* ease40.txt and ease80.txt add 40 and 80 mm to the circumference of
  each leg at rows 12 through 18. Both panels gain half the increase.
  The outside edge takes 70% of the added panel width. The allowance
  tapers in both directions. Check clearance during dressing and descent.
* arc36.txt keeps the original width. Increasing each front knee arc
  from 28 to 36 mm adds 16 mm lengthwise at the centre of the kneecap.
  The endpoints of the arcs stay fixed.

Use `--divisions 8` with sewn_report.py to locate the peak yarn stretch
and count the steps on which the front knee carries the peak. Use the
actual mesh division count if a cut specifies one. Rows 19 through 23
are the knee region, in the same order as fold_zones in sewn.cc.
The reported peak is a single triangle per step. A peak in one region
does not measure the mean strain elsewhere. Check zero clearance ticks
separately from cloth self-crossings.

## Contact limits for the optional streamed renderer

The Lines study uses a coarse physical mesh, a linearly subdivided
copy and a Loop target with the same fine vertex indices. Previously
only shading used the Loop mesh. The linear copy still gave the
silhouette of the coarse triangles. Moving directly to the Loop target
also cuts through the mannequin in deep flexion.

Build the display filter on Linux and run its small NumPy tests from
the repository root. The solver itself does not depend on this library.

```sh
clang++ -std=c++26 -O3 -fPIC -x c++-module --precompile tools/bench/surface_limit.cc -o /tmp/surface_limit.pcm
clang++ -std=c++26 -O3 -shared -fPIC /tmp/surface_limit.pcm -o /tmp/surface_limit.so
python3 -B tools/bench/check_surface.py /tmp/surface_limit.so
```

In the local scene driver, put tools/bench on the module search path.
Load the kernel once. After the jacket update and before shading, use

```python
from sewn_surface import load_kernel, render_layers
kernel = load_kernel("/tmp/surface_limit.so")
# Inside the frame loop, fixed contains the current jacket, body and trousers.
fixed = render_layers(kernel, style, layers[2][0], fixed, prepare)
```

Use the returned trouser positions for curvature as well as projection.
The adapter assumes outward normals, a row-normalized mesh adjacency
operator and the Lines scene convention for triangle winding. Other
renderers can call fair_surface directly. All coordinates use metres.
Only the rendered copy changes. The physical solver, time sampling and
camera require no new inputs.

Each pass preserves a separating axis between initially disjoint triangles
whose swept boxes overlap. The filter reduces nearby displacements to
soften transitions between free and constrained regions. It skips faces
sharing a vertex. The clearance parameter is a local margin, not a global
distance guarantee. This filter cannot untangle existing intersections,
including folds between neighbouring coarse triangles that only become
detectable after subdivision. Compare self_pairs on both fine surfaces
and separately inspect garment contact, silhouettes and temporal stability.

### Localizing excess bend

Run `python3 tools/bench/sewn_report.py --regions --divisions 8 physics.csv`
for an eight-division panel. The five additional columns count ticks above the
hinge limit by region. Both panels and both legs count once per region per tick.
A single tick can affect several regions. The global count is their union.
The hip group includes the seat and lap. Rows 19–23 belong to the knee even
when that material slides down the shin. The stretch peak and the bend limit
are independent. Check the visible contour during descent and at full flexion
even when every hinge is within tolerance.

Use `short-thigh.txt` as a control for `straight-hem.txt`. Both use the
ease80 width through row 31 and 7 mm of added thigh length. The straight
hem keeps the width and offset of row 31 down to the free edge. This changes
the opening from 396 to 434 mm. For an independent check of the front knee
arc, change the last value on line 3 from 0.028 to 0.008 in a copy of each
pattern. Compare the lateral contour at frames 416 and 423 as well as boot
coverage at 435. These are experimental cuts.

### Contact profile and fold strokes

The optional `skin rounded` profile deforms each ring on the thigh and
calf as contact closes. It leaves 9 mm on each side of the separating
plane for fabric. This is a body proxy parameter, separate from the
solver clearance. Blend from the original profile between projected radii
of 10 and 30 mm. Lateral expansion compensates for some of the compression
and is capped at 12%. The approximation does not conserve volume exactly.

For a matched study, use `examples/sewn/rounded.txt` and change only
`skin rounded` to `skin` in the control. Both use a 24 mm side intake
and eight divisions per panel. For the dense control insert `mesh 12`
ahead of `skin` after the grain settings. Inspect the silhouette midway
through descent. Fewer hinge violations can coexist with sharper outlines.

The optional native stroke tracer consumes the current shaded mesh in the
Lines study renderer. Build it on Linux with the desktop toolchain.

```sh
cmake --build build/desktop --target sewn_ink
python3 -B tools/bench/check_sewn_ink.py build/desktop/libsewn_ink.so
```

With tools/bench on the Python path, load the shared object once and
initialize history to None at each cut or change of vertex indexing.

```python
from sewn_ink import load_ink, draw_folds

ink = load_ink("build/desktop/libsewn_ink.so")
history = None
# Once per sample, before rendering any camera views
faces, history = draw_folds(ink, graph, xyz, normals, direction, curvature,
                            base_faces, visibility, ridge, key_light, history)
```

Supply symmetric CSR adjacency, metre positions, unit normals, unit
principal directions and smoothed signed curvature in inverse metres.
The last two scalar fields are per-vertex visibility and ridge intensity.
Each input face has three vertex indices, a material id and six shading
fields. A 37-float output record adds up to three strokes, each with a
longitudinal coordinate, transverse coordinate and cutoff at each corner.
Use the same records throughout a camera orbit. History holds a vertex
index, opacity and two tangent directions per mark. The solver receives
no drawing data and stores no vertex animation.

Search along cloth edges up to 240 mm. Retain the connected portion
around each anchor and fade in strokes between 35 and 85 mm of visible
core span. Interpolate the corner triplets as u, v and cutoff.
The shadow boundary uses the following expression.

```cpp
float room = min(1.f + 1.48f*u, 1.f - u) - max(0.f, cutoff);
float slope = v + .11f - .18f*u*u;
float edge = min(room - slope, room + 5.f*slope);
```

Positive edge values are inside the shadow. Filtering affects internal
marks only. Judge the outside silhouette separately.

### Spreading compressed sections

Use `examples/sewn/spread.txt` as a matched control for `rounded.txt`.
The additional `spread` keyword after `skin rounded` changes the collision
surface only. The knee, ankle, hip, paper pattern, clearance and material
parameters are identical. Distribute more of the contact correction as
motion away from the contact plane, reduce the compression of each ring
and widen the orthogonal axis by at most 15%. Blend to the original
rounded profile at the patella over 115 mm and at the opposite attachment
over the last 32% of each segment. This leaves the ends inside the pelvis
and boot in their previous positions.

For a diagnostic, integrate the oriented tetrahedra of each closed limb
shell separately and compare its absolute volume to the first sample.
Adjacent shells overlap at joints. These ratios describe proxy deformation
and do not estimate the volume of a person. Across the 72 supplied poses
the minimum ratios for left thigh, left calf, right thigh and right calf were
94%, 94%, 91% and 93% respectively. The original rounded profile gave 81%,
77%, 73% and 72%. Check waistband strain, contact and silhouettes as well
as the volume ratios when fitting a different pose sequence.

### Stroke support

The tracer reduces the reach of a tangent-plane stroke as curvature
weakens or its principal direction changes. The absolute dot product
makes the taper insensitive to the sign of a principal direction.
For the overall size, measure relief across the fold with two weighted
samples centred 29 mm to either side of the anchor. Only vertices within
58 mm along the connected cloth can contribute. Average the two offsets
along the anchor normal to reduce sensitivity to a local slope. Attenuate
shallow marks with a smooth transition between 1.5 and 7.5 mm of depth.
When one side is missing, keep the directional taper alone.

For a render comparison on a single sample, zero the last 27 floats of
each copied face record to disable tapered marks. To inspect just the marks
against a constant tone, use constant facing, full visibility, zero ridge
intensity, zero valley and zero curvature shading fields on the trousers.
Keep the world-space stroke data from the original sample in this pass.

### Wide trouser comparison

Compare `wide59.txt`, `wide53.txt` and `wide52.txt` in `examples/sewn/` to isolate the
effect of taper below the knee. All three use the same material, knee darts,
body contacts and panel widths through row 22. The flat pattern measures
66 cm around the thigh at row 12 and 63.7 cm around the knee at row 21.
The narrower cuts take equal amounts from both edges of each panel,
reaching 53 cm and 52 cm around the hem at rows 34–35. The control measures 59 cm.

Run all three through the same dressing step with separated inseams. Compare
frames 416, 423 and 435 at 92°, 47° and 10° for lateral bulges below the
knee, heel clearance and fabric resting on the shoe. Inspect crossings
during descent as well as at the final pose. These are experimental cuts.

### Editable crouch study

Build tools/bench/sewn_morph.cc as a shared library as for sewn_ink.cc.
Run python3 tools/bench/check_sewn_morph.py path/to/morph.so.
Use examples/sewn/relaxed52.txt for the 63 / 60.7 / 52 cm pattern.
Load examples/sewn/squat.fold using NumPy loadtxt with ndmin=2.

Each guide describes two points (row, u), bow, width, and signed depth in
millimetres. Rows run from waist 0 to hem 35. Around each leg u runs from
0 at the outer seam to +8 across the front and -8 across the back.
Bow and width are in row units. A negative depth makes a valley with a
raised lip and a tapered ink mark. Positive depth raises the cloth.
Each knee drives the blend from 72 to 153 degrees of flexion.

Call sewn_morph.render_morph after contact-limited fairing with the original
panel triangles, refined layers, hip/knee/ankle positions (left then right,
Z up, metres), guides, Lines prepare and a callback returning vertex
visibility for the sculpted garment. The trousers layer uses 37 floats per
triangle. Pass it to draw_kernel(path) with width, height, RGB, depth,
projected vertices (x, y, depth, light, rim, visibility), face records,
face count and material buffer before drawing outlines. RGB and material
are bytes. Other buffers are contiguous float32.

This preview changes the display surface only. Contacts limit each
displacement. The solver evolves the original sewn cloth. Rendered stretch
must be evaluated separately. The 435 turntable tests one pose.

### S04 relief pass

The full figure in tools/s05/sewn_shot.py uses graded_folds with anchored=True.
The three samples of each leg are fields on the same pattern. Changing
the bend blends the fields at each material point. Set a depth to zero
to let that fold open. The old guide interpolation remains available
for the single-pose study.

relief_surface fits the broad shape and cuff first, then applies the
crease and lip in three contact-limited steps. relief_material reads the
actual signed motion relative to that fit. Triangle records use -2 in
slot 10, followed by three values each for trough, crest and the two
components of the material slope. These replace all three ink slots.
The side seam and turned edge still use panel coordinates. Rebuild the
native morph library together with the Python adapter.

This is an editable correction to the displayed mesh. It does not feed
back into the simulation. Contact checks alone do not measure display
strain or guarantee temporal continuity.
