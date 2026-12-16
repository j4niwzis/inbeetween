"""Regression checks for the live S04 rig and S05 surface anchors."""

import numpy as np
from shot import idx, tt
from sockets import anchor
from squat_pose import Squat

stage = Squat()
keys = stage.keys.copy()
hands = np.unique(idx[tt[:, 3] == 4].astype(int))
first = stage.render(397)
for k in (405, 410, 416, 421, 435, 443, 468, 397):
    xyz, tag, head = stage.render(k)
    assert np.isfinite(xyz).all() and len(xyz) == len(tag)
    assert np.min(xyz[hands, 2]) > -0.005
    distance = np.linalg.norm(head @ (anchor(1, 0.5, 0.5) - anchor(-1, 0.5, 0.5)))
    assert 52 < distance < 115
    if k == 397:
        for a, b in zip(first, (xyz, tag, head)):
            np.testing.assert_array_equal(a, b)
np.testing.assert_array_equal(stage.keys, keys)
print("S04 actor, shared S05 topology, eye spacing, hand clearance and seeking OK")
