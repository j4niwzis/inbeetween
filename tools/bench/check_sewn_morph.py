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
