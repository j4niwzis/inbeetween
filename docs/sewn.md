# Inbetween · Sewn trousers

This is an isolated costume study on the v6 joint tracks. The clip has 72
display samples and 427 evaluation times at 132 Hz including time zero.
The straight cut uses four pieces. The shaped fronts use six pieces. A back yoke brings this to eight. All pieces are solved together. The skin is an approximation built from
moving balls, including compression on the inner bend. The belt uses a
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
  * `refine 96` adds 96 alternating sweeps of the principal stretch and
    compression limits, self contacts, body contacts and friction after the
    elastic iterations. Contact features refresh every eight sweeps.
    The cost rises with this budget. Check residuals in the CSV.
  * `mesh 8` specifies the number of segments across one panel, between
    6 and 32. Each hem has twice this count. Per-node belt stiffness is
    scaled inversely so total stiffness stays constant. This changes
    the simulated geometry and the face indices.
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

gap_mm measures closest triangle-to-ball clearance capped at 10 mm.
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

## Visual references

[Wandance production breakdown](https://cgworld.jp/article/animecg136-wandance02.html)
shows smoothing the normal field for clothing shadows.
[Detective Conan production report](https://cgworld.jp/feature/202003-actf-01tms.html)
describes the jacket video and inspection from different angles.
[Vigilantes cut breakdown](https://cgworld.jp/article/322-ani-vigilante03.html)
discusses planning orbiting camera shots with 3DCG.
[Junichi Hayama on fabric](https://genkosha.pictures/illustration/1803094493)
describes the material-dependent placement of wrinkles.
