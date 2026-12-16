"""Refine the jacket independently of skinning. Coordinates are in the rest garment."""

import numpy as np
from scipy.sparse import coo_matrix
from scipy.spatial import cKDTree


def unit(v):
    return v / np.maximum(1e-10, np.linalg.norm(v, axis=1, keepdims=True))


def refine(base, faces, uv):
    n = len(base)
    pts = base[faces].mean(1)
    pick = (pts[:, 2] > 122) & (pts[:, 2] < 322) & (abs(pts[:, 0]) > 33)
    # Share every midpoint, including at a UV cut. Split adjacent
    # triangles on only their marked edges to avoid hanging vertices.
    edges = np.stack((faces, np.roll(faces, -1, 1)), 2)
    u, inverse = np.unique(np.sort(edges.reshape(-1, 2), 1), axis=0, return_inverse=True)
    split = np.zeros(len(u), bool)
    inv = inverse.reshape(-1, 3)
    split[inv[pick]] = True
    a, b = u[split].T
    mid = np.full(len(u), -1)
    mid[split] = np.arange(len(a)) + n
    data = np.column_stack((faces, mid[inv]))
    tex = np.concatenate((uv, 0.5 * (uv + np.roll(uv, -1, 1))), 1)
    flags = (data[:, 3:] >= 0) @ np.array([1, 2, 4])
    pieces = []
    coords = []
    for mask in range(8):
        rot = 0
        while mask not in (0, 1, 3, 7):
            rot += 1
            mask = (mask >> 1) | ((mask & 1) << 2)
        code = ((mask << rot) | (mask >> (3 - rot))) & 7
        idx = np.where(flags == code)[0]
        if len(idx) == 0:
            continue
        pattern = {
            0: [[0, 1, 2]],
            1: [[0, 3, 2], [3, 1, 2]],
            3: [[0, 3, 2], [3, 4, 2], [3, 1, 4]],
            7: [[0, 3, 5], [3, 1, 4], [5, 4, 2], [3, 4, 5]],
        }[mask]
        ids = np.asarray(pattern)
        ids = ids // 3 * 3 + (ids + rot) % 3
        pieces.append(data[idx][:, ids].reshape(-1, 3))
        coords.append(tex[idx][:, ids].reshape(-1, 3, 2))
    return (
        np.vstack([base, (base[a] + base[b]) * 0.5]),
        np.vstack(pieces),
        np.vstack(coords),
        (a, b),
    )


def bell(t):
    return np.exp(-t * t)


def cut(points, controls, width):
    # The tangent to the cut and the garment normal define its signed cross section.
    a, b, c = np.array(controls, dtype=float)
    t = np.linspace(0, 1, 160)[:, None]
    path = a * (1 - t) ** 2 + 2 * b * t * (1 - t) + c * t * t
    r, j = cKDTree(path).query(points)
    side = unit(np.cross(np.gradient(path, axis=0), [0, 1, 0]))
    x = np.sum((points - path[j]) * side[j], axis=1) / width
    m = np.sin(np.pi * t[j, 0]) ** 0.8
    return m * bell(r / (width * 2.35)) * (0.75 * bell((x + 0.93) / 0.94) - bell(x / 0.65))


class Jacket:
    def __init__(self, body, tri, nverts, template):
        count = len(tri)
        material = template[:count, 3]
        pick = (material == 0) & (body[tri, 2].mean(1) > 90) & (body[tri, 2].mean(1) < 337)
        group = tri[pick]
        uv = template[:count, 4:].reshape(-1, 3, 2)[pick]
        self.keep = np.where(~pick)[0]
        self.body_count = int(pick.sum())
        p = np.zeros((nverts, 3))
        p[: len(body)] = body
        self.layers = []
        for _ in range(2):
            p, group, uv, pair = refine(p, group, uv)
            self.layers.append(pair)
        assert group.min() >= 0 and group.max() < len(p)
        self.faces = group
        self.rest = p
        self.template = np.column_stack([group, np.zeros(len(group)), uv.reshape(-1, 6)])
        pts = p.copy()
        pts[:, 0] = abs(pts[:, 0])
        x, y, z = pts.T
        # The armscye wraps around the sleeve head, then dives under the arm.
        seam = x - (91 + 0.19 * (z - 225) + 0.0015 * (z - 225) ** 2)
        armhole = bell((z - 254) / 39) * bell((y + 1) / 31)
        seam_shape = armhole * (
            -2.6 * bell(seam / 2.95) + 2.35 * bell((seam - 6) / 6.7) + 1.4 * bell((seam + 8) / 7.6)
        )
        flutes = np.zeros(len(p))
        for controls, width, depth in [
            ([[110, -23, 294], [97, -4, 273], [82, 9, 204]], 6.5, 4.7),
            ([[116, -22, 278], [105, 9, 249], [96, 5, 183]], 7.4, 4.1),
            ([[118, -24, 272], [108, -5, 238], [124, -29, 187]], 6.3, 3.8),
            ([[124, -28, 248], [117, -14, 219], [103, 0, 168]], 7, 3.6),
            ([[104, -25, 293], [76, -16, 297], [50, -11, 310]], 6, 3.4),
            ([[98, -12, 288], [90, 7, 271], [80, 21, 254]], 4.8, 2.7),
            ([[94, -2, 270], [82, 15, 243], [85, 22, 207]], 6, 3.6),
            ([[84, 18, 231], [76, 43, 207], [47, 73, 198]], 6.3, 4.5),
            ([[89, 14, 205], [75, 46, 186], [49, 69, 166]], 7, 3.4),
            ([[74, 28, 271], [58, 40, 265], [46, 37, 278]], 4, 2.2),
            ([[63, 51, 260], [48, 57, 246], [30, 57, 247]], 4.1, 2.5),
        ]:
            flutes += depth * cut(pts, controls, width)
        self.left = p[:, 0] < 0
        self.seam = seam_shape
        self.folds = flutes
        i, j = group.ravel(), np.roll(group, -1, 1).ravel()
        M = coo_matrix((np.ones(len(i)), (i, j)), shape=(len(p), len(p))).tocsr()
        self.avg = M.multiply((1 / np.maximum(1, M.sum(axis=1).A.ravel()))[:, None]).tocsr()
        # Smooth hand-off at both ends of a patch.
        self.blend = (
            np.clip((z - 126) / 34, 0, 1)
            * np.clip((322 - z) / 17, 0, 1)
            * np.clip((x - 36) / 22, 0, 1)
        )
        self.blend *= np.clip((y + 61) / 17, 0, 1)

    def skin(self, points, tri, pose):
        # Skinning and IK remain the only sources of motion. Compression
        # through the shoulder changes the width of the fold's shadow.
        gain = []
        for (ids, pos, S, E, W, *_), hand in pose:
            flex = 1 - np.dot(E - S, W - E) / (np.linalg.norm(E - S) * np.linalg.norm(W - E))
            gain.append(0.84 + 0.28 * flex)
        base = points
        for a, b in self.layers:
            base = np.vstack([base, (base[a] + base[b]) * 0.5])
        tri = np.vstack([tri[self.keep], self.faces, tri[len(self.keep) + self.body_count :]])
        i, j, k = self.faces.T
        N = np.cross(base[j] - base[i], base[k] - base[i])
        normals = unit(
            np.stack(
                [sum(np.bincount(ids, t, minlength=len(base)) for ids in (i, j, k)) for t in N.T], 1
            )
        )
        normals = unit(self.avg @ normals + normals)
        depth = self.seam + self.folds * np.where(self.left, gain[0], gain[1])
        base += normals * (depth * self.blend)[:, None]
        return base, tri
