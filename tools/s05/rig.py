"""Evaluate the two close-ups from rest skin weights and live joint transforms."""

from pathlib import Path
import numpy as np
from sockets import sculpt
from functools import lru_cache
from tailoring import Jacket
from chain4 import setup, solve, cuff

D = Path(__file__).resolve().parent / "assets"
with np.load(D / "s05.npz", allow_pickle=False) as model:
    p, w, tr, bones, motion, triangles = [
        np.ascontiguousarray(model[t], dtype=np.int64 if t == "tr" else np.float64)
        for t in ("p", "w", "tr", "bones", "motion", "triangles")
    ]
if (
    p.shape != (30769, 3)
    or w.shape != (len(p), 22)
    or bones.shape != (22, 3)
    or motion.shape != (198, 3878)
):
    raise ValueError("Expected the S05 model and motion for 541..738")
if tr.ndim != 2 or tr.shape[1] != 3 or tr.min() < 0 or tr.max() >= len(p):
    raise ValueError("Check rest triangles")
sculpt(p)
act = motion[:, 2:].reshape(198, -1, 3, 4).astype(float)
# preserve the original articulated gestures below the cuffs
x, y, z = p.T
hands = ((w[:, 9] + w[:, 13] > 0.35) & (z < -32)) | ((w[:, 9] + w[:, 13] > 0.7) & (z < -26))
hands |= (z < -14) & ((w[:, 8] + w[:, 9] + w[:, 12] + w[:, 13]) > 0.68)
keep = ~hands[tr].any(1)
tr = tr[keep]
# Drop both former eye shells and their triangles before constructing normals.
body = triangles[: len(tr)]
if (
    body.shape != (len(tr), 10)
    or not np.array_equal(body[:, :3], tr)
    or not np.isin(body[:, 3], [0, 1, 2, 3]).all()
):
    raise ValueError("Surface topology does not match the rig")
use = ~np.isin(body[:, 3], [1, 2])
triangles = body[use]
tr = tr[use]
w /= np.maximum(1e-8, w.sum(1, keepdims=True))
features = np.einsum("ij,ik->ijk", w, np.column_stack([p, np.ones(len(p))])).reshape(len(p), -1)
src = tr.reshape(-1)
dest = np.roll(tr, 1, 1).reshape(-1)
num = np.bincount(src, minlength=len(p)) + np.bincount(dest, minlength=len(p))
mask = (z < 262) & (num >= 4) & ((z > 0) | (z < -130))

loops = setup(p, w, tr)


@lru_cache(maxsize=1)
def jacket_for(nverts):
    return Jacket(p, tr, nverts, triangles)


def smoothstep(t):
    t = np.clip(t, 0, 1)
    return t * t * (3 - 2 * t)


def render(f):
    if not 541 <= f <= 738:
        raise ValueError("Frame outside p09/p10")
    return deform(f, act[f - 541])


def controls(f, a, action=None, joints_only=False):
    """Same rest topology and material coordinates across shots."""

    P = lambda i: a[i, :, 3] * 1e3
    R = lambda i: a[i, :, :3] * 1e3
    ms = np.empty((22, 3, 4))

    def obj(i, pos, rot, rest=None):
        if rest is None:
            rest = bones[i]
        ms[i, :, :3] = rot
        ms[i, :, 3] = pos - rot @ rest

    def limb(i, j, d, e, r, scale):
        q = r.copy() * scale
        delta = bones[j] - bones[i]
        q[:, 2] = (e - d - q[:, :2] @ delta[:2]) / delta[2]
        obj(i, d, q)

    for j in [0, 1, 2, 3, 6, 10]:
        obj(j, P(207), R(207) @ np.diag([1.76, 1.58, 1.55]), [0, -15, -45])
    h = P(1) + R(1) @ [0, 0, 0]
    a0 = np.deg2rad(action.pitch if action else (5 if f <= 604 else 0))
    c, s = np.cos(a0), np.sin(a0)
    rot = R(1) @ np.array([[1, 0, 0], [0, c, -s], [0, s, c]])
    if action:
        action.neck(ms, rot, bones, R(207), obj)
    else:
        obj(5, h, rot @ np.diag([1.48, 1.47, 1.51]), [0, -21, 397])
        pos = P(207) + R(207) @ [0, 0, 495]
        limb(4, 5, pos, h + R(1) @ [0, 10, -103], R(207), 1.57)
    hh = []
    for side in [0, 1]:
        hh.append(solve(a, f, side, bones, p, w, ms, action, joints_only))
        j = 7 + 4 * side
        k = 241 + 27 * side
        j += 7
        k -= 13
        limb(j, j + 1, P(k), P(k + 1), R(k), 1.94)
        foot = P(k + 7) + R(k + 7) @ [0, 0, 104]
        limb(j + 1, j + 2, P(k + 1), foot, R(k + 1), 1.92)
        obj(j + 2, foot, R(k + 7) @ np.diag([1.86, 1.95, 1.87]))
        ms[j + 3] = ms[j + 2]
    return ms, rot, hh


def deform(f, a, action=None):
    ms, rot, hh = controls(f, a, action)
    pts = features @ ms.transpose(0, 2, 1).reshape(-1, 3)
    # Move only free hair and outer tips. Ramp out at the roots.
    wind = np.sin(f * 0.129) + 0.29 * np.sin(0.217 * f + 0.5)
    tip = (
        smoothstep((np.abs(x) - 43) / 18)
        * smoothstep((431 - z) / 81)
        * smoothstep((z - 267) / 40)
        * (w[:, 5] > 0.4)
    )
    tip[np.arange(len(z)) >= 25373] = 0
    pts += tip[:, None] * (rot[:, 0] * 3.1 * wind + rot[:, 1] * 1.3 * np.sin(f * 0.133))
    # open the long fringe over the inner corner of the eye
    delta = (
        np.clip((y - 44) / 9, 0, 1)
        * np.clip((455 - z) / 48, 0, 1)
        * np.clip((z - 379) / 11, 0, 1)
        * np.clip((46 - abs(x)) / 14, 0, 1)
    )
    delta[(w[:, 5] < 0.6) | (np.arange(len(p)) >= 25373)] = 0
    pts += delta[:, None] * rot[:, 2] * 7.5
    for pose, _ in hh:
        ids, pos, S, E, W, xx, yy, zz = pose
        pts[ids] = pos

    for it in range(3):
        avg = np.array(
            [
                np.bincount(src, weights=pt[dest], minlength=len(p))
                + np.bincount(dest, weights=pt[src], minlength=len(p))
                for pt in pts.T
            ]
        ).T
        pts[mask] += 0.54 * (avg[mask] / num[mask, None] - pts[mask])
    outtr = [tr]
    coords = [np.tile([0, 95], (len(p), 1))]
    tone = [z.copy()]
    for loop in loops:
        tone[0][loop] = 3.0
    for side, (pose, hand) in enumerate(hh):
        v, t, tag, local = cuff(side, hand, pose, pts, loops[side], len(pts))
        outtr.append(t)
        coords.append(local)
        tone.append(tag)
        pts = np.vstack((pts, v))
    TT = np.vstack(outtr)
    if action:
        action.hem(pts, p, w, a)
    raw_n = len(pts)
    jacket = jacket_for(raw_n)
    pts, TT = jacket.skin(pts, TT, hh)
    more = len(pts) - raw_n
    tone.append(jacket.rest[raw_n:, 2])
    coords.append(np.zeros((more, 2)))
    vn = np.zeros_like(pts)
    T = pts[TT]
    fn = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0])
    fn /= np.maximum(np.linalg.norm(fn, axis=1, keepdims=True), 0.00001)
    for i in range(3):
        for j in range(3):
            vn[:, i] += np.bincount(TT[:, j], weights=fn[:, i], minlength=len(pts))
    vn /= np.maximum(np.linalg.norm(vn, axis=1, keepdims=True), 0.00001)
    assert np.isfinite(pts).all()
    return (
        np.column_stack((pts * 0.001, vn, np.hstack(tone))).astype("f"),
        ms,
        TT,
        np.vstack(coords),
        jacket,
    )
