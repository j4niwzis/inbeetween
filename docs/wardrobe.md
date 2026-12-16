# Inbetween wardrobe study 01

The arm library exports inbetween.cloth and inbetween.wardrobe. Playback::seek uses
the existing Simulation driver at 132 Hz. Seeking backwards and Playback::edit
discard the current solver and re-fit the garment. Forward playback keeps only
the current simulation and the snapshots owned by readers. There is no vertex
animation file. Panel::append supplies the current Mesh to the native rasterizer.

## Review status

Experimental only. The four isolated panels fail the body contact check. Do
not use this fit as a costume. On the v6 right leg at frame 435, binding 4
at the upper rim targets a point 10.126 mm inside the clipped limb proxy.
The zero inverse mass prevents contact projection from moving it. The left leg
also has embedded face samples despite clear vertices. The pattern uses rings
with fixed ends and two-hop distance springs for bending. These tests do not
establish the behaviour of a sewn garment.

Use the study with --audit in place of --metrics to write CSV to stdout.
It samples all 427 instants from 397 through 468 at 132 Hz. The substep
is measured in sixths of the output frame. Vertex depth includes bindings.
Surface depth samples edge midpoints and triangle centroids separately.
Both measure intrusion into clipped proxies in mm without a clearance margin.
These are sampled lower bounds. Zero does not certify continuous contact.

## Reproduce the study

Run from the Inbetween main checkout with the native prerequisites in README.md.

```sh
cmake --build build/desktop --target wardrobe_study cloth_test simulation_test
ctest --test-dir build/desktop -R '^(cloth|simulation)$' --output-on-failure
dir=examples/wardrobe
build/desktop/wardrobe_study "$dir/Lleg.txt" "$dir/leg.txt" 0 2>leg.csv |
  ffmpeg -f rawvideo -pix_fmt rgba -s 960x640 -framerate 22 -i - -pix_fmt yuv420p leg.mp4
```

Append --metrics after the yaw angle to skip pixel output. Rleg and Lleg use leg.txt,
Rarm and Larm use sleeve.txt. loose.txt is a second fit of Lleg. The study's time
origin is frame 397. Each rig row holds the frame number and three XYZ joint centers
in metres, Z up. The recording permits sparse keys with linear interpolation.
The two bound end rings use the transported limb frame. The interior starts in an
open fitting pose and advances under gravity and contact through a short preroll.

## Editable pattern file

1. Axial intervals, sides, fraction along the upper segment where fabric starts,
   fraction along the lower segment where it ends.
2. Radii at the top, middle and cuff in metres.
3. Body proxy radii at the top, joint, lower bulge and distal end in metres.
4. Fractional allowance, mass per area in kg/m², extra length over the outer bend.
5. Warp, weft, diagonal and two-hop bending spring compliance in m/N. Larger is softer.
6. Drag per second, body friction, self friction, layer clearance in metres, iterations.
7. Center and width of a Gaussian band along the panel (0 to 1), then XYZ pull axis.
8. Remaining rows are frame and acceleration in m/s². Set acceleration to zero to
   release the pull. The C++ controls accept several bands. The CLI reads one.

The solver projects XPBD lengths, moving clipped capsules and frictional contacts
between closest points on nonincident triangles. The normals and barycentric
coordinates are frozen within one substep. This is a discrete contact solver.
Rapid motion or a bad initial shape can still cross. Bend is a two-hop approximation.
The study uses simplified body proxies and runs panels individually. It has no
torso, seam assembly, contacts between separate garments or editor widgets yet.

CSV projection counts are accumulated correction operations during the last solver
tick of each sampled frame. Crossings counts nonincident triangle pairs at a
distance below 1 nm on the displayed surface. It does not certify intermediate
substeps, adjacent faces or body clearance. Stretch is the ratio of current to
rest length for warp and weft. Peak endpoints are zero-based mesh indices.
