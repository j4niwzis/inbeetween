"""Small deterministic render and timeline tests. Run alongside the shot assets."""

import numpy as np
from film import poses, background, paint, rain, stock, strokes
from shot import geom, vertex_count

keys = [poses(i) for i in range(216)]
frames = [k for k, gaze, lid in keys]
assert frames[0] == 541 and frames[-1] <= 738
assert frames == sorted(frames)
assert max(frames[:70]) <= 604 and min(frames[70:]) == 605
assert keys[4] == keys[5] and keys[28] != keys[29]
lines = strokes.prepare()
assert len(lines) and lines.shape[1] == 24 and np.isfinite(lines).all()
for end in (0, 12):
    assert np.allclose(lines[:, end + 3 : end + 6].sum(axis=1), 1.0, atol=1e-5)
    assert lines[:, end : end + 3].min() >= 0 and lines[:, end : end + 3].max() < vertex_count
for i in (0, 32, 69, 70, 190, 215):
    g, v, _, _ = geom(frames[i], 640)
    ids = g[:, :, 1].view("i")
    assert set((1, 2, 3, 6, 7)).issubset(np.unique(ids)), i
    assert np.isfinite(v).all() and (g[:, :, 0][ids > 0] > 0).all()
paper = stock()
assert not np.array_equal(rain(4, paper), rain(5, paper))
base = background(1920, 1080, 541)
im = paint(keys[44], base, lines)
assert im.shape == (720, 1280, 3) and im.dtype == np.uint8
paint(keys[190], background(1920, 1080, 719), lines)
assert np.array_equal(im, paint(keys[44], base, lines))
print(f"OK. 216 frames, {len(set(keys))} distinct exposures, {len(lines)} brush segments.")
