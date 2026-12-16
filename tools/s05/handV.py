import numpy as np
from math import *

V = np.array


def unit(a):
    return a / np.maximum(np.linalg.norm(a, axis=-1, keepdims=True), 1e-10)


def smooth(t):
    t = np.clip(t, 0, 1)
    return t * t * (3 - 2 * t)


def L(a, b, t):
    return np.array(a) * (1 - t) + np.array(b) * t


cache = {}


def tube(n, r, flip):
    k = n, r, flip
    if k not in cache:
        i = np.arange(n * r).reshape(n, r)[:-1].reshape(-1)
        j = i + (i % r != r - 1) * r + 1 - r
        tri = np.stack([i, j, i + r, j, j + r, i + r], axis=1).reshape(-1, 3)
        cache[k] = tri[:, ::-1] if flip else tri
    return cache[k]


def seam(a, b):
    # Connect two positively oriented cycles, preserving vertex order.
    n, m = len(a), len(b)
    i = j = 0
    f = []
    while i < n or j < m:
        if (i + 0.5) * m <= (j + 0.5) * n:
            f.append([a[i % n], a[(i + 1) % n], b[j % m]])
            i += 1
        else:
            f.append([a[i % n], b[(j + 1) % m], b[j % m]])
            j += 1
    return V(f)


class Hand:
    def __init__(self, right):
        self.ref = 1 if right else -1
        self.vs = []
        self.ts = []
        self.tags = []
        self.tips = []
        self.n = 0
        self.coords = []

    def digit(self, start, lengths, radius, angles, spread, roll, thumb=False):
        first = self.n
        a, b, c = lengths
        length = a + b + c
        # The first rings blend a metacarpal into the proximal phalanx.
        d = np.unique(
            np.r_[
                -5.0,
                -2.0,
                0,
                3,
                6,
                9,
                0.63 * a,
                a - 4,
                a - 2,
                a,
                a + 2,
                a + 4,
                a + b - 5,
                a + b - 2,
                a + b,
                a + b + 2,
                a + b + 4,
                length - 10,
                length - 7,
                length - 5,
                length - 3,
                length - 1.6,
                length - 0.7,
                length - 0.2,
            ]
        )
        X, Y, Z = np.eye(3)
        if thumb:
            Z = unit(V([0.40, -0.215, 0.894]))
            X = unit(np.cross([0.76, 0.66, 0], Z))
            Y = np.cross(Z, X)
        t = radians(spread)
        Z, X = cos(t) * Z + sin(t) * X, cos(t) * X - sin(t) * Z
        t = radians(roll)
        X, Y = X * cos(t) + Y * sin(t), Y * cos(t) - X * sin(t)
        flex = np.deg2rad(
            angles[0] * smooth((d + 5) / 13)
            + angles[1] * smooth((d - a + 7) / 14)
            + angles[2] * smooth((d - a - b + 6) / 12)
        )
        tangent = np.cos(flex[:, None]) * Z - np.sin(flex[:, None]) * Y
        dorsal = np.sin(flex[:, None]) * Z + np.cos(flex[:, None]) * Y
        center = (
            V(start)
            - 5 * Z
            + np.vstack(
                (
                    np.zeros(3),
                    np.cumsum(unit(tangent[1:] + tangent[:-1]) * np.diff(d)[:, None], axis=0),
                )
            )
        )
        self.tips.append(center[-1] + 0.2 * tangent[-1])
        ring = 2 * pi * np.arange(20) / 20
        co, si = np.cos(ring), np.sin(ring)
        r = radius * np.interp(
            d,
            [
                -5,
                0,
                9,
                0.68 * a,
                a,
                a + 5,
                a + b - 5,
                a + b,
                a + b + 4,
                length - 5,
                length - 3,
                length - 1.6,
                length - 0.7,
                length - 0.2,
            ],
            [
                1.01,
                1.04,
                0.93,
                0.852,
                0.93,
                0.817,
                0.746,
                0.795,
                0.752,
                0.72,
                0.625,
                0.513,
                0.394,
                0.227,
            ],
        )
        # Flatter on the nail side. The pads remain full toward the fingertips.
        depth = 0.995 + 0.125 * np.exp(-(((d - length + 7) / 6) ** 2))
        co = np.sign(co) * abs(co) ** 0.88
        si = np.where(si > 0, 1 - (1 - si) ** 1.17, si * 1.065)
        xyz = center[:, None, :] + r[:, None, None] * (
            co[None, :, None] * X + (depth[:, None] * si[None, :])[:, :, None] * dorsal[:, None, :]
        )
        self.vs.extend([xyz.reshape(-1, 3), self.tips[-1][None, :]])
        self.ts.append(tube(len(d), 20, False) + first)
        self.n += 20 * len(d)
        tail = np.arange(self.n - 20, self.n)
        self.ts.append(np.stack((tail, np.roll(tail, -1), np.full(20, self.n)), 1))
        self.n += 1
        # Intrinsic coordinates. A nail is a region of the finger surface.
        angle = np.angle(np.exp(1j * (ring - pi / 2)))
        self.coords.extend(
            [
                np.stack(np.broadcast_arrays(angle[None, :], (length - d)[:, None]), 2).reshape(
                    -1, 2
                ),
                np.zeros((1, 2)),
            ]
        )
        joint = 0.4 * np.exp(-(((d - a) / 2.4) ** 2)) + 0.32 * np.exp(-(((d - a - b) / 1.9) ** 2))
        self.tags.append(np.r_[1 + np.repeat(joint, 20), 1])
        return first

    def build(self, bends, splays, thumb):
        tx = 2 * pi * np.arange(40) / 40
        cs, sn = np.cos(tx), np.sin(tx)
        palm = []
        ridges = []
        levels = [
            (-18, 20, 13),
            (-7, 21, 13),
            (0, 21, 13),
            (9, 20.8, 13),
            (16, 22, 13),
            (24, 23, 13.3),
            (32, 24, 13.6),
            (40, 25, 13.5),
            (48, 26.8, 12.8),
            (54, 28.5, 12.4),
            (60, 29.4, 11.8),
            (65, 30.2, 10.7),
            (68, 30.5, 9.3),
        ]
        for z, rx, ry in levels:
            t = smooth((z + 2) / 53)
            x = rx * np.sign(cs) * abs(cs) ** (1 - 0.48 * t)
            y = ry * np.sign(sn) * abs(sn) ** (1 - 0.43 * t) - t * 0.0052 * x * x
            a = z + (x * 0.152 - 0.003 * x * x) * smooth((z - 35) / 31)
            u = x[:, None] - np.array([22.4, 7.1, -8.25, -21.6]) * min(1, 0.44 + 0.009 * z)
            tendon = np.exp(-((u / 3.15) ** 2)).sum(1)
            knuckle = np.exp(-((u / 5.0) ** 2)).sum(1) * np.exp(-(((z - 65) / 6.7) ** 2))
            ridge = np.maximum(sn, 0) ** 0.46 * smooth(z / 42) * (1.26 * tendon + 2.35 * knuckle)
            y += ridge - 1.9 * np.exp(-(((x - 11) / 13) ** 2)) * np.minimum(sn, 0) ** 2 * t
            palm.append(np.array([x, y, a]).T)
            ridges.append(ridge)
        self.vs.append(np.vstack(palm))
        self.n = len(levels) * 40
        self.tags.append(1 + np.hstack(ridges) * 0.21)
        self.coords.append(np.tile([0, 95], (self.n, 1)))
        tri = tube(len(levels), 40, False)
        # Leave the thumb socket open in the wall of the palm.
        z = np.repeat(np.arange(len(levels) - 1), 80)
        x = np.tile(np.repeat(np.arange(40), 2), len(levels) - 1)
        self.ts.append(tri[~((z >= 4) & (z < 8) & ((x >= 36) | (x < 2)))])
        last = self.n - 40
        roots = []
        for i, (start, lengths, r) in enumerate(
            [
                ([22.2, 1.3, 77], [33, 21, 17], 7.65),
                ([7.22, 2.1, 78], [36, 22, 18], 7.96),
                ([-8.35, 1.25, 74], [31, 21, 17], 7.38),
                ([-22, -1.7, 69], [25, 15, 15], 6.42),
            ]
        ):
            roots.append(self.digit(start, lengths, r, bends[i], splays[i], [3, -2, -7, -13][i]))
        # Six quads bridge each finger web. Sew the outside of all four
        # roots into the same row of knuckles.
        for r, l in zip(roots, roots[1:]):
            for k in range(7, 13):
                i, j = r + k, l + (10 - k) % 20
                h = l + (9 - k) % 20
                self.ts.append(V([[j, i + 1, i], [h, i + 1, j]]))
        loop = [roots[0] + k for k in range(8)]
        for r in roots[1:3]:
            loop.extend(r + k for k in range(3, 8))
        loop.extend(roots[3] + k for k in range(3, 18))
        for r in reversed(roots[1:3]):
            loop.extend(r + k for k in range(13, 18))
        loop.extend(roots[0] + k for k in range(13, 20))
        self.ts.append(seam(last + np.arange(40), loop))
        th = self.digit([28, -6, 39], [19, 17, 15], 8.32, thumb[:3], thumb[3], thumb[4] - 32, True)
        hole = (
            [4 * 40 + i % 40 for i in range(-4, 2)]
            + [z * 40 + 2 for z in range(4, 8)]
            + [8 * 40 + i % 40 for i in range(2, -4, -1)]
            + [z * 40 + 36 for z in range(8, 4, -1)]
        )
        p = np.vstack(self.vs)
        offset = min(
            range(20), key=lambda j: np.square(p[hole] - p[th + (np.arange(20) + j) % 20]).sum()
        )
        self.ts.append(seam(hole, th + (np.arange(20) + offset) % 20))
        self.tri = np.vstack(self.ts)
        # Relax the interdigital webs without smoothing the nail or IP joints.
        source = self.tri.ravel()
        dest = np.roll(self.tri, -1, 1).ravel()
        weight = np.bincount(source, minlength=len(p))
        blend = np.zeros(len(p))
        blend[last : last + 40] = 0.37
        blend[hole] = 0.36
        for r in roots + [th]:
            blend[r : r + 40] = np.repeat([0.54, 0.26], 20)
        ix = blend > 0
        for _ in range(4):
            q = np.stack([np.bincount(source, v[dest], minlength=len(p)) for v in p.T], 1)
            p[ix] += blend[ix, None] * (q[ix] / weight[ix, None] - p[ix])
        self.points = p
        return self

    def world(self, wrist, axes, fore):
        v = self.points
        h = smooth((16 - v[:, 2]) / 33)
        pts = wrist + v @ axes.T + h[:, None] * v[:, 2:3] * (unit(fore) - axes[:, 2])
        return pts, self.tri[:, :: self.ref], np.hstack(self.tags), np.vstack(self.coords)
