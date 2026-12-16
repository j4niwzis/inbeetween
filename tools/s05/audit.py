"""Audit mesh connectivity and inspect the two visible pupils at every exposure."""

import numpy as np
from film import poses, eyes
from shot import geom, tt
import rig


def check_hand():
    v, _, tri, _, _ = rig.render(541)
    h = tri[(tri >= len(rig.p)).all(1) & (v[tri, 6] < 2.7).all(1)]
    pairs = np.column_stack([h.ravel(), np.roll(h, -1, 1).ravel()])
    assert len(np.unique(pairs, axis=0)) == len(pairs)
    edges, count = np.unique(np.sort(pairs, axis=1), axis=0, return_counts=True)
    assert count.max() == 2
    rings = edges[count == 1]
    # The only boundaries must be two 40-vertex wrist rings at the cuffs.
    assert len(rings) == 80 and np.all(np.unique(rings, return_counts=True)[1] == 2)
    assert len(np.unique(h)) - len(edges) + len(h) == 2
    print("Hand winding and wrist rings OK")


def inspect():
    assert not np.isin(tt[:, 3], [1, 2]).any()
    check_hand()
    rows = []
    for k, gaze, lid in dict.fromkeys(poses(n) for n in range(216)):
        g, v, m, F = geom(k, 640)
        patch = eyes(k, m[5], F * 3, gaze, lid)
        ids = g[:, :, 1].view("i")
        y, x = (patch[:, 1::-1] / 3).astype(int).T
        hits = ids[y, x]
        rows.append([k, *hits, (ids == 4).sum(), (ids == 5).sum()])
    a = np.asarray(rows)
    print("Distinct poses", len(a), "Minimum visible eye areas", a[:, 3:].min(0))
    print("Occluded centers", a[(a[:, 1] != 4) | (a[:, 2] != 5), :3][:12])
    assert (a[:, 3:] > 0).all()
    assert (a[:, 1] == 4).all() and (a[:, 2] == 5).all()


if __name__ == "__main__":
    inspect()
