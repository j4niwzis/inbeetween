import numpy as np
from scipy.spatial.transform import Rotation
from handV import unit, smooth, tube
from piv4 import choose

pi = np.pi


def arc(a, b):
    a = unit(a)
    b = unit(b)
    v = np.cross(a, b)
    return Rotation.from_rotvec(unit(v) * np.arctan2(np.linalg.norm(v), a @ b)).as_matrix()


def join(i, j):
    a, b = len(i), len(j)
    out = []
    u = v = 0
    while u < a or v < b:
        if (u + 1) * b <= (v + 1) * a:
            out.append([i[u % a], i[(u + 1) % a], j[v % b]])
            u += 1
        else:
            out.append([i[u % a], j[(v + 1) % b], j[v % b]])
            v += 1
    return np.array(out)


def setup(p, w, tr):
    edges = np.sort(np.vstack([tr[:, [i, i - 1]] for i in range(3)]), axis=1)
    e, n = np.unique(edges, axis=0, return_counts=True)
    boundary = e[n == 1]
    loops = []
    for j in [7, 11]:
        ed = boundary[(w[boundary[:, 0], j : j + 3].sum(1) > 0.25) & (p[boundary[:, 0], 2] < 5)]
        ids = np.unique(ed)
        q = p[ids] - p[ids].mean(0)
        first = ids[np.argmin(abs(np.arctan2(-q[:, 1], q[:, 0])))]
        loop = [first]
        for k in range(len(ids) - 1):
            near = ed[(ed == loop[-1]).any(1)].ravel()
            nxt = list(set(near) - set(loop))
            loop.append(min(nxt, key=lambda i: p[i, 1]))
        assert [min(loop[-1], first), max(loop[-1], first)] in ed.tolist()
        loops.append(np.array(loop))
    return loops


def solve(a, frame, side, bones, p, w, ms, action=None, joints_only=False):
    P = lambda i: a[i, :, 3] * 1e3
    R = lambda i: a[i, :, :3] * 1e3
    j = 7 + 4 * side
    k = 241 + 27 * side
    pick = action.choose if action else choose
    W, (hand, ax) = pick(a, frame, side, only=True)
    B = R(207)
    S0 = ms[j - 1] @ np.r_[bones[j], 1]
    S = S0 + 0.32 * (P(k) - S0)
    # The shoulder girdle follows a reaching hand. Keep the two links rigid.
    L1, L2 = 310.0, 278.0
    S += unit(W - S) * max(0.0, np.linalg.norm(W - S) - (L1 + L2 - 3))
    C = ms[j - 1] @ np.r_[bones[j - 1], 1]
    pre = S
    lift = action.lift(a, frame, side) if action else None
    if lift is not None:
        S = C + lift @ (pre - C)
    d = np.linalg.norm(W - S)
    u = unit(W - S)
    pole = P(k + 1) - P(k) - 0.5 * (W - P(k))
    if action:
        pole = action.pole(a, frame, side, pole)
    pole = unit(pole - u * (pole @ u))
    t = (L1**2 - L2**2 + d * d) / (2 * d)
    E = S + u * t + pole * np.sqrt(max(0, L1**2 - t * t))
    v1 = bones[j + 1] - bones[j]
    v2 = bones[j + 2] - bones[j + 1]
    r1 = arc(B @ v1, E - S) @ B
    r2 = arc(r1 @ v2, W - E) @ r1
    for b, Q, L, V, T in [(j, r1, L1, v1, S), (j + 1, r2, L2, v2, E)]:
        F = Q @ (1.75 * np.eye(3) + (L / np.linalg.norm(V) - 1.75) * np.outer(unit(V), unit(V)))
        ms[b, :, :3] = F
        ms[b, :, 3] = T - F @ bones[b]
    ms[j + 2] = ms[j + 1]
    ms[j - 1, :, :3] += np.outer(pre - S0, unit(bones[j] - bones[j - 1])) / np.linalg.norm(
        bones[j] - bones[j - 1]
    )
    if lift is not None:
        ms[j - 1, :, :3] = lift @ ms[j - 1, :, :3]
    ms[j - 1, :, 3] = C - ms[j - 1, :, :3] @ bones[j - 1]
    # Rotate sections around the hinge; avoid blending opposed sleeve rotations.
    ids = np.where((w[:, j : j + 3].sum(1) > 0.79) & (p[:, 2] < 164) & (p[:, 2] > -20))[0]
    local = p[ids] - bones[j + 1]
    frac = smooth((45 - local[:, 2]) / 90)
    J = Rotation.from_matrix(r2 @ r1.T).as_rotvec()
    if joints_only:
        return S, E, W, r1 @ r2.T, J, r2[:, 0], ax
    base = local @ ms[j, :, :3].T
    end = local @ ms[j + 1, :, :3].T
    adj = (end @ r2) @ r1.T
    pos = E + Rotation.from_rotvec(J * frac[:, None]).apply(
        base * (1 - frac[:, None]) + adj * frac[:, None]
    )
    # Basis around the forearm, independent of palm pronation
    z = unit(W - E)
    x = unit(r2[:, 0] - z * (z @ r2[:, 0]))
    y = np.cross(z, x)
    return (ids, pos, S, E, W, x, y, z), hand.world(W, ax, W - E)


def cuff(side, hand, pose, verts, loop, start):
    ids, pos, S, E, W, x, y, z = pose
    v, tri, tag, coords = hand
    # palm and fingers use the actual IK elbow direction
    nv = len(v)
    v = v[:nv].copy()
    tri = tri[tri.max(1) < nv]
    tag = tag[:nv]
    ref = 1 if side else -1
    dst = v[:40].copy()
    ph = np.arange(40) * 2 * pi / 40
    # Guide the wrist into the cuff without twisting the visible palm.
    v[:40] = W - 19 * z + 20 * np.cos(ph)[:, None] * x + 14 * ref * np.sin(ph)[:, None] * y
    ex = unit((dst[0] - dst[20]) - z * ((dst[0] - dst[20]) @ z))
    twist = np.arctan2(ex @ y, ex @ x)
    v[:40] = (
        W
        - 19 * z
        + 20 * np.cos(ph)[:, None] * ex
        + 14 * ref * np.sin(ph)[:, None] * np.cross(z, ex)
    )
    # Turn actual jacket boundary into the seam line, with a short taper.
    ang = np.arange(len(loop)) * 2 * pi / len(loop)
    verts[loop] = W - 60 * z + 43 * np.cos(ang)[:, None] * x + 44 * np.sin(ang)[:, None] * y
    rings = []
    tones = []
    for dis, rad, col, rot in [
        (-52, 42, 3, 0),
        (-46, 38, 3, 0),
        (-44, 36, 3.8, 0),
        (-42, 37, 3.4, 0),
        (-39, 38, 3, 0),
        (-23, 36, 3, 0),
        (-10, 34, 3, 0),
        (-9, 33, 3.7, 0),
        (-7, 34, 3, 0),
        (-5, 33, 3, 0),
        (-4, 30, 3, 0),
        (-6, 26, 4, 0),
        (-10, 25, 4, 0.12),
        (-14, 24, 4, 0.32),
        (-17, 23, 4, 0.55),
        (-19, 22, 4, 0.8),
        (-20, 21, 4, 1),
    ]:
        ang = np.arange(36) * 2 * pi / 36 + twist * rot
        rings.append(W + dis * z + rad * (np.cos(ang)[:, None] * x + np.sin(ang)[:, None] * y))
        tones.extend([col] * 36)
    base = start + nv
    alltri = np.vstack(
        (
            tri + start,
            tube(len(rings), 36, False) + base,
            join(loop, base + np.arange(36)),
            join(base + 36 * (len(rings) - 1) + np.arange(36), start + np.arange(40) * ref % 40),
        )
    )
    return (
        np.vstack([v, *rings]),
        alltri,
        np.r_[tag, tones],
        np.vstack([coords, np.tile([0, 95], (len(tones), 1))]),
    )
