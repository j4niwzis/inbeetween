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
