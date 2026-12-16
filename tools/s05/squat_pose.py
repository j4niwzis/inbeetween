"""S04 action controls. Both shots share the face, hands, upper garment and surface ink."""

import numpy as np
import rig
from handV import Hand, L, smooth, unit
from piv4 import frame
from scipy import sparse
from scipy.spatial import cKDTree
from scipy.spatial.transform import Rotation
from shot import idx


def phase(k):
    return smooth((k - 397) / 32)


class Squat:
    pitch = 3

    def __init__(self):
        self.keys = np.load(rig.D / "s04.npy").astype(float)
        if self.keys.shape != (72, 323, 3, 4) or not np.isfinite(self.keys).all():
            raise ValueError(f"Unexpected S04 action {self.keys.shape}")

    def choose(self, a, k, side, only=True):
        B = a[0, :, :3].T
        W = a[276 if side else 249, :, 3] * 1000
        if side:
            h = smooth((k - 399) / 19)
            W += np.array([65.0, -54.0, -20.0]) * (1 - h)
            W += B @ np.array([52, 43, -5]) * h
            ax = B @ frame(
                L([-0.74, 0.41, 0.60], [-0.39, 0.69, 0.66], h),
                L([0.62, 0.80, 0.14], [0.89, 0.51, 0.04], h),
                1,
            )
            hand = Hand(side).build(
                [[38, 60, 30], [48, 67, 38], [54, 67, 39], [58, 72, 38]],
                [5, 2, -3, -6],
                [8, 18, 24, -6, 35],
            )
            W += B @ np.array([-114.0, -22.0, 49.0]) * phase(k)
            ax = (
                B
                @ Rotation.from_euler("z", 22 * phase(k), degrees=True).as_matrix()
                @ B.T
                @ ax
            )
        else:
            h = smooth((k - 397) / 22)
            W += B @ np.array([0, 41, 0]) * h
            ax = B @ frame([0.15, 0.12 - 0.17 * h, -1], [-0.83, 0.56, 0.05], -1)
            hand = Hand(side).build(
                [[2, 8, 7], [5, 11, 8], [11, 19, 10], [14, 26, 13]],
                [7, 2, -3, -11],
                [6, 10, 8, 2, 30],
            )
            tip = (B.T @ (W + ax @ hand.tips[1]) + a[0, :, 3] * 1000)[2]
            W += B[:, 2] * (-0.45 - tip) * smooth((k - 421) / 6)
        return W, (hand, ax)

    def lift(self, a, k, side):
        if side:
            B = a[0, :, :3]
            return (
                B.T
                @ Rotation.from_euler("y", -20 * phase(k), degrees=True).as_matrix()
                @ B
            )

    def pole(self, a, k, side, pole):
        if side:
            base = np.array([-185.0, -142.0, 126.0]) + np.array(
                [120.0, -260.0, -72.0]
            ) * (1 - smooth((k - 397) / 22))
            return L(
                unit(base),
                a[0, :, :3].T @ unit(np.array([0.25, -1.0, -0.20])),
                phase(k),
            )
        return L(pole, [-66.0, -130.0, -164.0], smooth((k - 397) / 21))

    def neck(self, ms, rot, bones, trunk, obj):
        base = ms[3] @ np.r_[bones[4], 1.0]
        trunk = Rotation.from_matrix(trunk)
        bend = Rotation.from_rotvec(
            (trunk.inv() * Rotation.from_matrix(rot)).as_rotvec() * 0.32
        )
        neck = (trunk * Rotation.from_euler("x", -14, degrees=True) * bend).as_matrix()
        obj(4, base, neck * 1.57)
        obj(5, ms[4] @ np.r_[bones[5], 1.0], rot @ np.diag([1.48, 1.47, 1.51]))

    def hem(self, pts, p, w, a):
        B = a[0, :, :3]
        up = unit(B @ a[207, :, 2])
        pelvis = unit(0.32 * up + [0, 0, 0.68])
        mix = smooth((188 - p[:, 2]) / 128) * np.clip(w[:, :4].sum(1), 0, 1)
        ids = np.where(mix > 0.001)[0]
        axis = np.cross(up, pelvis)
        theta = np.arctan2(np.linalg.norm(axis), up @ pelvis)
        h = a[207, :, 3] * 1000
        rot = Rotation.from_rotvec((B.T @ unit(axis)) * theta * mix[ids, None])
        pts[ids] = h + rot.apply(pts[ids] - h)

        # Adjust the waist before adaptive refinement so every midpoint follows the seam.
        if self.pants is not None:
            v = pts * 0.001 @ B.T + a[0, :, 3]
            v = fit_waist(
                v, rig.triangles, p, w, self.pants, B @ a[207, :, 3] + a[0, :, 3]
            )
            pts[:] = ((v - a[0, :, 3]) @ B) * 1000

    def action(self, k):
        if not 397 <= k <= 468:
            raise ValueError("S04 keys cover 397..468")
        a = self.keys[k - 397].copy()
        B = a[0, :, :3]
        a[1, :, :3] = (
            B.T
            @ Rotation.from_euler("x", -5 * phase(k), degrees=True).as_matrix()
            @ B
            @ a[1, :, :3]
            * 1.055
        )
        return a

    def render(self, k, pants=None):
        self.pants = pants
        a = self.action(k)
        B = a[0, :, :3]
        v, ms, tri, _, _ = rig.deform(k, a, self)
        if not np.array_equal(tri, idx):
            raise ValueError("S04 and S05 surface anchors no longer correspond")
        head = B @ ms[5]
        head[:, 3] += a[0, :, 3] * 1000
        return v[:, :3].astype(float) @ B.T + a[0, :, 3], v[:, 6], head


def fit_waist(v, f, p, w, pants, center):
    # Support planes of the garment used only for the lower edge of the jacket.
    ids = np.unique(f[f[:, 3] == 0, :3].astype(int).ravel())
    ids = ids[ids < len(p)]
    ids = ids[(p[ids, 2] < 202) & (w[ids, :4].sum(1) > 0.38)]
    ref = v[ids].astype(float)
    az = np.arange(48) * np.pi / 24
    az, el = np.meshgrid(az, np.linspace(-0.25, 1.56, 16))
    dirs = np.stack(
        [np.cos(az) * np.cos(el), np.sin(az) * np.cos(el), np.sin(el)], -1
    ).reshape(-1, 3)
    pts = pants
    hull = np.max(pts @ dirs.T, axis=0) + 0.009
    # Restrict the projection to directions that exit the waist outwards.
    outward = unit(ref - center)
    score = ref @ dirs.T - hull
    # Average a fan of admissible separating directions instead of snapping.
    bias = score + 0.020 * (outward @ dirs.T)
    weights = np.exp((bias - bias.max(1, keepdims=True)) / 0.016)
    N = unit(weights @ dirs)
    lower = np.max(pts @ N.T, axis=0) + 0.0065 - (N * ref).sum(1)
    # Couple duplicated texture seams as well as neighboring vertices.
    tree = cKDTree(ref)
    graph = tree.sparse_distance_matrix(tree, 0.035, output_type="coo_matrix")
    graph.data = np.exp(-0.5 * (graph.data / 0.014) ** 2)
    op = graph.tocsr()
    op = sparse.diags(1 / op.sum(axis=1).A.ravel()) @ op
    ramp = np.clip((196 - p[ids, 2]) / 80, 0, 1)[:, None]
    delta = np.zeros_like(ref)
    for _ in range(80):
        delta = 0.996 * ramp * (op @ delta)
        depth = lower - (delta * N).sum(1)
        delta += np.maximum(0, depth[:, None]) * (1.0 * ramp) * N
    vnew = v.copy()
    vnew[ids] += delta
    tri = f[f[:, 3] == 0, :3].astype(int)
    edges = np.stack((tri.ravel(), np.roll(tri, 1, 1).ravel()), 1)
    e = edges[np.isin(edges, ids).any(1)]
    # Relax along actual garment edges, while preserving the half-space constraints.
    # Projective solve with dual residuals for both edge lengths and contact.
    # Each row of G maps the moving vertices to an oriented edge vector.
    from scipy.sparse.linalg import splu

    active = np.flatnonzero(ramp[:, 0] > 0)
    moving = ids[active]
    uv = np.unique(np.sort(e, axis=1), axis=0)
    rest = np.linalg.norm(v[uv[:, 0]] - v[uv[:, 1]], axis=1)
    mask = (rest > 1.0e-6) & np.any(np.isin(uv, moving), axis=1)
    uv = uv[mask]
    rest = rest[mask]
    E = v[uv[:, 1]] - v[uv[:, 0]]
    m = len(E)
    G = sparse.csr_matrix(
        (np.tile([-1.0, 1.0], m), (np.repeat(np.arange(m), 2), uv.ravel())),
        shape=(m, len(v)),
    )[:, moving]
    weight = np.clip(0.006 / rest, 0.35, 4.0)
    GT = (G.T @ sparse.diags(weight)).tocsr()
    nn = N[active]
    extent = lower[active, None]
    retain = 0.0009 + 0.005 * (1 - ramp[active, 0]) ** 2
    prior = delta[active]
    X = prior.copy()
    stiffness = 0.20
    lu = splu((GT @ G + sparse.diags(retain + stiffness)).tocsc())
    U = np.zeros_like(E)
    V = np.zeros_like(X)

    def project(Y):
        return Y + nn * np.maximum(0, extent - (Y * nn).sum(1, keepdims=True))

    for step in range(110):
        d = G @ X + E + U
        norm = np.maximum(1.0e-12, np.linalg.norm(d, axis=1))
        Z = d * (np.clip(norm, 0.945 * rest, 1.05 * rest) / norm)[:, None] - E
        Y = project(X + V)
        X = lu.solve(GT @ (Z - U) + stiffness * (Y - V) + retain[:, None] * prior)
        U += G @ X - Z
        V += X - Y
    vnew[moving] = v[moving] + project(X)
    return vnew
