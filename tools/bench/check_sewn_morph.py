# SPDX-License-Identifier: AGPL-3.0-only
import sys
import numpy as np
from sewn_morph import evaluate, load_morph

fun = load_morph(sys.argv[1])
uv = np.array([[-1, 16, 1, 0], [1, 16, 1, 0], [1, 2, 1, 0], [1, 25, 1, 0]])
guides = np.array([[12, 0, 20, 0, 0, .6, -10]])
straight = [[0, 0, 1], [0, 0, .5], [0, 0, 0]]
bent = [[0, 0, 1], [0, 0, .5], [0, .1, .95]]
half = [[0, 0, 1], [0, 0, .5], [0, .5, .5]]
assert not evaluate(fun, uv, guides, [straight, straight]).any()
assert not evaluate(fun, uv, guides, [bent, bent], strength=0).any()
a = evaluate(fun, uv, guides, [straight, bent])
assert not a[0].any() and not a[2].any() and a[1, 0] == 1
assert -.010 <= a[1, 1] < -.007 and a[3, 1] == 0
np.testing.assert_allclose(evaluate(fun, uv, guides, [straight, bent], strength=.5), .5 * a)
np.testing.assert_allclose(evaluate(fun, uv, guides, [straight, half], 60., 120.), .5 * a)
for bad in [[0, 0, 0, 0, 0, 1, 3], [0, 0, 2, 0, 0, 0, 3]]:
    try:
        evaluate(fun, uv, [bad], [bent, bent])
    except ValueError:
        continue
    raise AssertionError("Invalid guide accepted")
print("Straight, asymmetric and intermediate poses, strength, waist mask and invalid guides OK")

from sewn_morph import cuff_target, shade, chart
from scipy.sparse import eye

x = np.zeros((4, 3))
joints = np.array([straight, bent], dtype=float)
joints[1, :, 0] += .2
np.testing.assert_equal(cuff_target(x, uv, joints, a, amount=0)[:2], 0)
faces = np.zeros((1, 10), dtype="f")
faces[0, :3] = [0, 1, 2]
layer = x, x, faces, None, None, None
result = shade(sys.argv[1], eye(4), [None, None, layer], uv, a, guides)
assert result[2][2].shape == (1, 37)
assert np.isfinite(result[2][2]).all()
try:
    chart(faces, len(x), eye(4))
except ValueError:
    pass
else:
    raise AssertionError("Invalid panel accepted")

# The cuff follows a lifted foot even when the whole actor moves in Z.
rim = np.array([[-1., 35., 0., 1.], [1., 35., 0., 1.]])
pose = np.array([straight, straight], dtype=float)
pose[0, :, 0], pose[1, :, 0] = -.12, .12
rim_x = pose[:, 2] + [0., .14, -.035]
on = np.array([[1., 0., 0.], [1., 0., 0.]])
move = cuff_target(rim_x, rim, pose, on)
assert (move[:, 1] < 0).all() and (move[:, 2] > 0).all()
lift = np.array([[[0., 0., .076]], [[0., 0., .022]]])
np.testing.assert_allclose(move, cuff_target(rim_x + lift[:, 0], rim, pose + lift, on))
np.testing.assert_allclose(cuff_target(rim_x, rim, pose, on, amount=0), 0)
np.testing.assert_allclose(cuff_target(rim_x, rim, pose, 0 * on), 0)
print("Independent ankle lifts and disabled cuff OK")

# The staged pattern must not lose all relief on a straight leg or at the
# former 72-degree trigger. Each leg addresses its own panel coordinates.
from pathlib import Path
from sewn_morph import graded_folds, shade_pair

pattern = Path(__file__).resolve().parents[2] / "examples/sewn"
stages = np.stack([np.loadtxt(pattern / (f + ".fold")) for f in ("standing","half","squat")])
surface, cuff, ink, guides = graded_folds(fun, uv, stages, [straight, bent])
np.testing.assert_allclose(guides[0], stages[0])
np.testing.assert_allclose(guides[1], stages[2])
np.testing.assert_allclose(ink[:2,0], [1.,1.])
assert 0 < cuff[0,0] < surface[0,0] < 1 and surface[1,0] == 1
assert not ink[2].any()
for angle in (42,72,96,153):
    a,b = np.radians([angle-.001,angle+.001])
    legs = [[[0,0,1],[0,0,0],[0,np.sin(t),-np.cos(t)]] for t in (a,b)]
    g = graded_folds(fun, uv, stages, legs)
    np.testing.assert_allclose(g[3][0],g[3][1],atol=.0005)
    assert np.all(g[2][:2,0] == 1)
for mat in graded_folds(fun,uv,stages,[straight,bent],strength=0)[:3]:
    assert not mat.any()
faces_before = faces.copy()
output = shade_pair(sys.argv[1], eye(4), [None,None,layer], uv, ink, guides)
np.testing.assert_array_equal(faces,faces_before)
np.testing.assert_allclose(output[2][2][0,4:10:2], uv[:3,1])
print("Standing, half, deep, independent leg timing, continuous guides and seam UV OK")

# The S04 geometry mode mixes displacement fields in fixed material
# coordinates. It must not move the endpoint of a guide across the panel.
from sewn_morph import relief_material

def anchored_pose(angle):
    t = np.radians(angle)
    leg = [[0, 0, 1], [0, 0, 0], [0, np.sin(t), -np.cos(t)]]
    return graded_folds(fun, uv, stages, [leg,leg], anchored=True)[0][:,1:]

for start, stop in ((42,96),(96,153)):
    np.testing.assert_allclose(anchored_pose((start+stop)/2),
                               .5*(anchored_pose(start)+anchored_pose(stop)),atol=1.e-12)
# Fully blocked motion has no ink, even if the guide itself is deep.
out = relief_material(eye(4,format="csr"), [None,None,layer], uv, np.zeros(4))
assert (out[2][2][:,10]==-2).all() and not out[2][2][:,11:].any()
out = relief_material(eye(4,format="csr"), [None,None,layer], uv, np.array([-.005,.005,0.,0.]))
assert out[2][2][0,11] > 0 and out[2][2][0,15] > 0
print("Fixed material coordinates, unachieved relief and signed crease response OK")
