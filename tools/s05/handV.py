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


class Hand:
    def __init__(self, right):
        self.right = right
        self.ref = 1 if right else -1
        self.vs = []
        self.ts = []
        self.tags = []
        self.n = 0
        self.tips = []

    def add(self, rings, tag, face=1):
        a, b, _ = rings.shape
        self.ts.append(tube(a, b, face < 0) + self.n)
        self.vs.append(rings.reshape(-1, 3))
        self.tags.append(np.broadcast_to(np.array(tag), (a, b)).ravel())
        self.n += a * b

    def digit(self, start, lengths, rad, bends, splay, tilt=0, thumb=False):
        # x toward thumb, y dorsal, z distal
        xx = V([1.0, 0, 0])
        yy = V([0, 1.0, 0])
        zz = V([0, 0, 1.0])
        if thumb:
            zz = unit(V([0.43, -0.38, 0.83]))
            xx = unit(np.cross([0.7, 0.73, 0], zz))
            yy = unit(np.cross(zz, xx))
        ra = radians(splay)
        zz, xx = cos(ra) * zz + sin(ra) * xx, cos(ra) * xx - sin(ra) * zz
        roll = radians(tilt)
        xx, yy = xx * cos(roll) + yy * sin(roll), yy * cos(roll) - xx * sin(roll)
        l1, l2, l3 = lengths
        ln = sum(lengths)
        d = np.r_[
            -12.0,
            -7.0,
            -4.0,
            0.0,
            4.0,
            9.0,
            l1 * 0.62,
            l1 - 5,
            l1 - 2,
            l1,
            l1 + 2,
            l1 + 5,
            l1 + l2 - 5,
            l1 + l2 - 2,
            l1 + l2,
            l1 + l2 + 2,
            l1 + l2 + 4,
            ln - 10,
            ln - 7,
            ln - 5,
            ln - 3,
            ln - 1.6,
            ln - 0.6,
            ln - 0.13,
            ln,
        ]
        d = np.unique(np.round(d, 3))
        aa = np.deg2rad(
            bends[0] * smooth((d + 10) / 16)
            + bends[1] * smooth((d - l1 + 6) / 12)
            + bends[2] * smooth((d - l1 - l2 + 5) / 10)
        )
        ds = np.cos(aa[:, None]) * zz - np.sin(aa[:, None]) * yy
        normal = np.cos(aa[:, None]) * yy + np.sin(aa[:, None]) * zz
        center = (
            start
            + np.vstack(
                [np.zeros(3), np.cumsum(unit(ds[1:] + ds[:-1]) * np.diff(d)[:, None], axis=0)]
            )
            - 12 * zz
        )
        knots = [
            -12,
            -6,
            0,
            7,
            l1 * 0.68,
            l1,
            l1 + 5,
            l1 + l2 - 5,
            l1 + l2,
            l1 + l2 + 5,
            ln - 5,
            ln - 3,
            ln - 1.6,
            ln - 0.6,
            ln - 0.13,
            ln,
        ]
        rr = rad * np.interp(
            d,
            knots,
            [
                0.46,
                1.15,
                1.11,
                1,
                0.895,
                0.91,
                0.85,
                0.77,
                0.785,
                0.715,
                0.68,
                0.58,
                0.45,
                0.31,
                0.14,
                0.02,
            ],
        )
        self.tips.append(center[-1])
        ang = np.arange(20) * pi / 10
        co = np.cos(ang)
        si = np.sin(ang)

        def surface(t):
            return center[:, None, :] + rr[:, None, None] * (
                xx * co[None, :, None]
                + normal[:, None, :]
                * (
                    np.minimum(si, 0.91)[None, :, None]
                    * (1.055 + 0.08 * np.maximum(-si, 0))[None, :, None]
                    + t
                )
            )

        tag = (
            1.0
            + 0.11 * np.exp(-(((d - l1) / 3.3) ** 2))
            + 0.09 * np.exp(-(((d - l1 - l2) / 2.3) ** 2))
            + 0.13 * smooth((d - ln + 15) / 14)
        )
        self.add(surface(0), tag[:, None])
        # nail follows the distal phalanx
        h = np.linspace(-1, 1, 12)[:, None]
        u = np.linspace(-1, 1, 13)[None, :]
        v = ln - 7.9 + 5.25 * h * (1 - 0.18 * u**4)
        q = 0.514 * u * (1 - 0.20 * h**4)
        nn = normal[-1]
        axis = ds[-1]
        scale = np.interp(v, d, rr)
        c = np.stack([np.interp(v, d, center[:, k]) for k in range(3)], axis=-1)
        ns = c + scale[:, :, None] * (
            q[:, :, None] * xx + (1.042 - 0.41 * q * q + 0.024 * (1 - h * h))[:, :, None] * nn
        )
        self.add(ns, 2 + 0.25 * (h > 0.72) - 0.16 * ((h < -0.8) | (abs(u) > 0.90)), -1)

    def build(self, bends, splays, thumb, fan=1):
        ang = np.arange(40) * 2 * pi / 40
        co = np.cos(ang)
        si = np.sin(ang)
        palm = []
        for z, rx, ry, cx, cy in [
            (-18, 20, 13, 0, 0),
            (-7, 21.5, 14, 0, 0),
            (0, 21, 13.7, 0, 0),
            (9, 21.3, 14, 0, 0),
            (18, 23, 14, 0, 0),
            (29, 27, 15, 0.8, -1),
            (41, 30, 15.4, 1, -1.2),
            (54, 31, 14, 0, -0.8),
            (63, 31.8, 12, 0, -0.5),
            (70, 31.5, 10, 0, -0.2),
            (75, 30, 7.5, 0, -0.8),
            (78, 27, 4.5, 0, -1),
            (80, 20, 2, 0, -1),
            (81, 1, 0.2, 0, -1),
        ]:
            t = smooth((z - 5) / 48)

            def curve(a, q):
                return np.sign(a) * abs(a) ** q

            x = cx + rx * curve(co, 1 - 0.42 * t)
            y = cy + ry * curve(si, 1 - 0.31 * t)
            y -= t * (0.0056 * x * x - 0.85)
            a = z + t * (0.118 * x - 0.004 * x * x) * smooth((z - 33) / 32)
            y += (
                np.maximum(si, 0)
                * smooth((z - 12) / 46)
                * (
                    np.exp(-(((x[:, None] - np.array([-22, -8.6, 7, 22.7])) / 5.5) ** 2)).sum(1)
                    * 1.8
                    - 1
                )
            )
            palm.append(np.array([x, y, a]).T)
        self.add(V(palm), 1.0)
        for i, (start, lens, r) in enumerate(
            [
                ([22.7, -1, 71], [32, 20, 17], 7.85),
                ([7.0, 0.65, 73], [35, 22, 18], 8.0),
                ([-8.6, -0.4, 70], [32, 21, 17], 7.48),
                ([-22.4, -3.0, 64], [25, 15, 15], 6.35),
            ]
        ):
            self.digit(V(start), lens, r, bends[i], splays[i], [4, 0, -5, -11][i])
        self.digit(V([18, -6, 25]), [23, 19, 17], 9.6, thumb[:3], thumb[3], thumb[4] - 32, True)
        return self

    def world(self, wrist, axes, fore):
        v = np.vstack(self.vs)
        ff = unit(fore)
        local = v @ axes.T
        # curve the base of the palm into the wrist
        h = smooth((16 - v[:, 2]) / 33)
        local += h[:, None] * (v[:, 2:3] * (ff - axes[:, 2]))
        pts = wrist + local
        ang = 2 * pi * np.arange(36) / 36
        ex = unit(axes[:, 0] - ff * np.dot(axes[:, 0], ff))
        ey = self.ref * np.cross(ff, ex)
        sec = np.cos(ang)[:, None] * ex + np.sin(ang)[:, None] * ey
        cuff = [
            (-88, 44),
            (-73, 47),
            (-57, 44),
            (-46, 38),
            (-44, 36),
            (-42, 37),
            (-39, 38),
            (-23, 36),
            (-10, 34),
            (-9, 33),
            (-7, 34),
            (-5, 33),
            (-4, 30),
            (-6, 26),
            (-13, 24),
            (-24, 22),
            (-26, 1),
        ]
        self.vs = [pts]
        self.add(
            V([wrist + z * ff + rad * sec for z, rad in cuff]),
            np.array([3, 3, 3, 3, 4, 4, 3, 3, 3, 4, 3, 3, 3, 4, 4, 4, 4])[:, None],
        )
        v = np.vstack(self.vs)
        tr = np.vstack(self.ts)[:, :: self.ref]
        tags = np.hstack(self.tags)
        return v, tr, tags
