"""Convert the authored NPZ model and local action to rest data and joint tracks.

No simulated cloth, posed vertices, camera or rendered pixels are stored.
"""
import sys
import numpy as np
import rig
import strokes
from squat_pose import Squat
from shot import tex, tt, idx, jacket


def write(out):
    def array(a, kind="<f8"):
        np.ascontiguousarray(a, dtype=kind).tofile(out)

    def table(a, kind="<f8"):
        array([len(a)], "<u4")
        array(a, kind)

    actor = Squat()
    out.write(b"IBSUIT01")
    table(rig.p)
    array(rig.w)
    array(rig.bones)
    table(rig.tr, "<i4")
    table(rig.triangles[rig.triangles[:, 3] == 0, :3], "<i4")
    a = actor.action(397)
    for side in range(2):
        table(rig.loops[side], "<i4")
        _, (hand, _) = actor.choose(a, 397, side)
        table(hand.points)
    for pair in jacket.layers:
        table(np.column_stack(pair), "<i4")
    table(jacket.faces, "<i4")
    table(jacket.rest, "<f4")
    array(np.column_stack((jacket.seam, jacket.folds, jacket.blend)))
    _, tone, _ = actor.render(397)
    array(tone, "<f4")
    old = np.fromfile(rig.D / "upper.bin", "f").reshape(-1, 10)
    keep = {tuple(t) for t in old[old[:, 3] == 0, :3].astype(int)}
    used = [m != 0 or max(t) >= len(rig.p) or tuple(t) in keep for t, m in zip(idx, tt[:, 3])]
    table(tt[used], "<f4")
    lines = strokes.prepare().copy()
    lines[:, [6, 18]] *= 0.61
    lines[:, [11, 23]] = np.minimum(1.0, lines[:, [11, 23]] * 1.35)
    table(lines.reshape(-1, 12), "<f4")
    array(tex, "u1")
    array([397, len(actor.keys)], "<u4")
    for k in range(397, 397 + len(actor.keys)):
        a = actor.action(k)
        transforms, head, arms = rig.controls(k, a, actor, joints_only=True)
        array(a[0])
        array(a[207])
        array(head)
        array(transforms)
        for arm in arms:
            for field in arm:
                array(field)


if __name__ == "__main__":
    with open(sys.argv[1], "wb") as stream:
        write(stream)
