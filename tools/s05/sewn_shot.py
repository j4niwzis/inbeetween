"""Orthographic review of the animated actor against the live sewn stream."""

import csv
import ctypes as ct
import sys
from pathlib import Path

import numpy as np
import rig
import strokes
from handV import smooth, unit
from PIL import Image
from scipy import sparse
from shot import idx, lib, ptr, rest, tex, tt
from sockets import anchor
from squat_pose import Squat

root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root / "tools/bench"))
import sewn_morph as morph
import sewn_surface as surf

lib.project_depth.restype = None


def readmesh(stream):
    def take(n):
        buf = stream.read(4 * n)
        if len(buf) != 4 * n:
            raise EOFError("Incomplete sewn stream")
        return np.frombuffer(buf, dtype="f")

    n, m = map(int, take(2))
    if not (0 < n < 1000000 and 0 < m < 2000000):
        raise ValueError("Invalid vertex or face count")
    xyz = take(n * 3).reshape(n, 3)
    faces = np.zeros((m, 10), "f")
    faces[:, :4] = take(4 * m).reshape(m, 4)
    surf.triangles(faces, n)
    faces[:, 3] += 5
    return xyz, faces


def prepare(x, f, passes=0, sign=1):
    tri = surf.triangles(f, len(x))
    a, b, c = x[tri].transpose(1, 0, 2)
    normals = unit(np.cross(b - a, c - a)) * sign
    vn = np.stack(
        [
            sum(np.bincount(j, weights=w, minlength=len(x)) for j in tri.T)
            for w in normals.T
        ],
        1,
    )
    return x, unit(vn), f, np.zeros(len(x)), None, None


def graph(f, n):
    a = f.reshape(-1)
    b = np.roll(f, -1, axis=1).reshape(-1)
    g = sparse.csr_matrix((np.ones(len(a)), (a, b)), shape=(n, n))
    g = g + g.T
    g.data[:] = 1.0
    return g


def refine(t, n):
    f = t[:, :3].astype(int)
    sides = np.stack([f, np.roll(f, -1, axis=1)], -1).reshape(-1, 2)
    ends, index, cnt = np.unique(
        np.sort(sides, axis=1), axis=0, return_inverse=True, return_counts=True
    )
    index = index.ravel()
    adj = graph(f, n)
    r, c = adj.nonzero()
    a, b = ends.T
    border = cnt == 1
    rows = np.r_[a[border], b[border]]
    cols = np.r_[b[border], a[border]]
    val = np.bincount(r, minlength=n)
    k = np.where(val == 3, 3.0 / 16, 0.375 / np.maximum(val, 1))
    k[rows] = 0
    diag = 1 - k * val
    diag[rows] = 0.75
    same = sparse.csr_matrix(
        (
            np.r_[diag, k[r], np.full(len(rows), 0.125)],
            (np.r_[np.arange(n), r, rows], np.r_[np.arange(n), c, cols]),
        ),
        shape=(n, n),
    )
    i = np.arange(len(ends))
    mid = sparse.csr_matrix(
        (
            np.r_[
                np.tile(np.where(border, 0.5, 0.375), 2),
                np.where(border[index], 0, 0.125),
            ],
            (np.r_[i, i, index], np.r_[a, b, np.roll(f, 1, axis=1).ravel()]),
        ),
        shape=(len(i), n),
    )
    a, b, c = f.T
    ab, bc, ca = (index.reshape(-1, 3) + n).T
    tri = np.vstack(
        [
            np.column_stack(r)
            for r in [(a, ab, ca), (ab, b, bc), (ca, bc, c), (ab, bc, ca)]
        ]
    )
    out = np.zeros((len(tri), 10), "f")
    out[:, :3] = tri
    out[:, 3] = np.tile(t[:, 3], 4)
    linear = sparse.csr_matrix(
        (np.full(2 * len(i), 0.5), (np.r_[i, i], ends.T.ravel())), shape=(len(i), n)
    )
    return (
        sparse.vstack((same, mid)).tocsr(),
        out,
        sparse.vstack((sparse.eye(n), linear)).tocsr(),
    )


class Drape:
    def __init__(self, t, n, levels, sign):
        self.sign = sign
        self.transform = sparse.eye(n, format="csr")
        self.linear = self.transform
        for i in range(levels):
            S, t, L = refine(t, self.transform.shape[0])
            self.transform = S @ self.transform
            self.linear = L @ self.linear
        self.t = t
        self.g = graph(t[:, :3].astype(int), self.transform.shape[0])
        self.avg = (
            sparse.diags(1.0 / np.maximum(1, self.g.sum(axis=1).A.ravel())) @ self.g
        )


def cross_check(layers):
    from scipy.spatial import cKDTree

    def tri(l):
        x, _, t, *_ = l
        return x[t[:, :3].astype(int)].astype("d")

    a = tri(layers[0])
    b = tri(layers[2])
    keep = a.min(axis=1)[:, 2] < b[:, :, 2].max()
    a = a[keep]
    ma = a.mean(1)
    mb = b.mean(1)
    ra = np.linalg.norm(a - ma[:, None, :], axis=-1).max(1)
    rb = np.linalg.norm(b - mb[:, None, :], axis=-1).max(1)
    coo = cKDTree(ma).sparse_distance_matrix(
        cKDTree(mb), ra.max() + rb.max(), output_type="coo_matrix"
    )
    i, j = coo.row, coo.col
    valid = coo.data < ra[i] + rb[j]
    a, b = a[i[valid]], b[j[valid]]

    def dot(u, v):
        return np.sum(u * v, axis=1)

    def hits(a, b):
        e = b[:, 1] - b[:, 0]
        f = b[:, 2] - b[:, 0]
        for j in range(3):
            start = a[:, j]
            ray = a[:, (j + 1) % 3] - start
            p = np.cross(ray, f)
            det = dot(e, p)
            ok = np.abs(det) > 1.0e-14
            scale = 1.0 / np.where(ok, det, 1.0)
            t = start - b[:, 0]
            u = dot(t, p) * scale
            q = np.cross(t, e)
            v = dot(ray, q) * scale
            d = dot(f, q) * scale
            ok &= (u > 0) & (v > 0) & (u + v < 1) & (d > 0) & (d < 1)
            yield ok, (start + d[:, None] * ray)

    pairs = np.zeros(len(a), bool)
    pts = []
    for ok, p in (*hits(a, b), *hits(b, a)):
        pairs |= ok
        pts.extend(p[ok])
    return int(pairs.sum()), np.array(pts).reshape(-1, 3)


def exposure(new, op):
    x = new[2][0]
    xyz = np.array(x)
    amb = unit(np.array([0.56, 0.18, 0.96]))
    ctr = 0.5 * (xyz.min(0) + xyz.max(0))
    scale = 860.0
    occ = 0.0
    size = 1536
    zbuf = np.empty((size, size), dtype="f")
    for j in range(7):
        az = j * 2.39996323
        axis = unit(
            amb
            + 0.46
            * np.sqrt(j / 6)
            * (np.cos(az) * np.array([0, 1, 0]) + np.sin(az) * np.array([1, 0, -0.55]))
        )
        u = unit(np.cross(axis, [0.0, 0.0, 1.0]))
        m = np.stack([u * scale, np.cross(axis, u) * scale, axis], 1)
        zbuf.fill(-10)
        for ii, (p, _, tri, _, _, _) in enumerate(new):
            pts = np.ascontiguousarray(
                (p - ctr) @ m + [size * 0.5, size * 0.5, 0], dtype="f"
            )
            if ii == 2:
                sample = pts
            lib.project_depth(size, ptr(zbuf), ptr(pts), ptr(tri), len(tri))
        ij = np.clip(sample[:, :2].astype(int), 0, size - 1)
        dep = zbuf[ij[:, 1], ij[:, 0]]
        occ = occ + np.clip((dep - sample[:, 2] - 0.003) * 110, 0, 1) / 7
    a = 1 - occ
    for _ in range(33):
        a = op @ a
    return a


class Scene:
    def __init__(self, path, limit, cloth):
        self.kernel = surf.load_kernel(limit)
        self.path = path
        self.fun = morph.load_morph(path)
        self.native = morph.draw_kernel(path)
        self.actor = Squat()
        # The lower suit replaces the original skinned legs. Preserve the
        # model's vertex numbering for every attached stroke.
        old = np.fromfile(rig.D / "upper.bin", "f").reshape(-1, 10)
        keep = {tuple(t) for t in old[old[:, 3] == 0, :3].astype(int)}
        used = np.array(
            [
                mat != 0 or max(t) >= len(rig.p) or tuple(t) in keep
                for t, mat in zip(idx, tt[:, 3])
            ]
        )
        self.faces = np.ascontiguousarray(tt[used], dtype="f")
        self.lines = strokes.prepare()
        self.lines = self.lines.copy()
        self.lines[:, [6, 18]] *= 0.61
        self.lines[:, [11, 23]] = np.minimum(1.0, self.lines[:, [11, 23]] * 1.35)
        self.leg = Drape(cloth[1], len(cloth[0]), 2, -1)
        self.raw = cloth[1]
        self.uv = morph.chart(cloth[1], len(cloth[0]), self.leg.transform)
        examples = root / "examples"
        self.guides = np.stack(
            [
                np.loadtxt(examples / "sewn" / f"{name}.fold")
                for name in ("standing", "half", "squat")
            ]
        )
        self.joints = np.stack(
            [
                np.loadtxt(examples / "wardrobe" / f"{side}leg.txt")[:, 1:]
                for side in "LR"
            ],
            1,
        ).reshape(72, 2, 3, 3)

    def geometry(self, k, body, cloth):
        if not np.array_equal(self.raw, cloth[1]):
            raise ValueError("Panel order changed")
        v, tags, head = self.actor.render(k, cloth[0])
        actor = list(prepare(v, self.faces))
        actor[3] = tags
        leg = self.leg
        # The linear subdivision has the same topology as its smooth goal.
        leg_layer = list(prepare(leg.linear @ cloth[0], leg.t, 0, -1))
        n = prepare(leg.transform @ cloth[0], leg.t, 0, -1)[1]
        for _ in range(5):
            n = unit(0.18 * n + 0.82 * (leg.avg @ n))
        leg_layer[1] = n
        layers = [tuple(actor), prepare(*body), tuple(leg_layer)]
        fixed = surf.render_layers(self.kernel, self, cloth[0], layers, prepare)
        joints = self.joints[k - 397]
        surface, cuff, ink, patterns = morph.graded_folds(
            self.fun, self.uv, self.guides, joints
        )
        correction = morph.cuff_target(fixed[2][0], self.uv, joints, cuff)
        new = morph.sculpt(
            self.kernel,
            leg.avg,
            fixed,
            surface,
            prepare,
            steps=10,
            correction=correction,
        )
        q, n, t = new[2][:3]
        counts = [
            surf.self_pairs(self.kernel, q, t),
            cross_check([new[1], None, new[2]])[0],
            cross_check(new)[0],
        ]
        art = morph.shade_pair(self.path, leg.avg, new, self.uv, ink, patterns)
        x, n, t, _, r, field = art[2]
        art[2] = x, n, t, exposure(new, leg.avg), r, field
        return art, head, counts

    def draw(self, art, head, angle, k, portrait=False):
        yaw = np.deg2rad(angle)
        eye = unit(np.array([np.cos(yaw), np.sin(yaw), 0.13]))
        rt = unit(np.array([-eye[1], eye[0], 0]))
        up = np.cross(eye, rt)
        B = np.stack([rt, -up, eye], 1)
        top = art[0][0][:, 2].max()
        centre = np.array([0, 0.075, top * 0.49])
        sc = 1350 / (top + 0.089)
        w, h = 1520, 1600
        if portrait:
            centre = head @ np.array([0, 5, 344, 1]) * 0.001
            sc = 3150.0
        y, x = np.ogrid[:h, :w]
        wash = (
            5 * ((x - 760) / 760) ** 2
            + 8 * y / h
            - 6 * np.exp(-(((y / h - 0.74) / 0.17) ** 2))
        )
        pix = np.uint8(np.array([247.0, 246.0, 242.0]) - wash[:, :, None])
        if not portrait:
            pts = art[1][0]
            for side in [-1, 1]:
                sole = pts[(pts[:, 0] * side > 0) & (pts[:, 2] < 0.052)]
                if not len(sole):
                    continue
                q = sole.mean(0)
                q[2] = 0
                u, v, _ = (q - centre) @ B
                d = ((x - w / 2) / sc - u) ** 2 / 0.12**2 + (
                    (y - h / 2) / sc - v
                ) ** 2 / 0.021**2
                pix = np.uint8(pix * (1 - 0.28 * np.exp(-d))[:, :, None])

        def project(p):
            z = (p - centre) @ B
            z[..., :2] = z[..., :2] * sc + [w / 2, h / 2]
            z[..., 2] = 3 - z[..., 2]
            return z

        g = np.zeros((h, w, 15), "f")
        for i in (1, 0):
            p, n, f, tag, _, _ = art[i]
            if i == 1:
                f = f.copy()
                f[:, 3] = 5
            v = np.ascontiguousarray(
                np.column_stack([project(p), n @ np.stack([rt, up, eye], 1), tag]), "f"
            )
            if not np.isfinite(v).all():
                raise ValueError("Non-finite actor projection")
            lib.raster(w, h, len(f), ptr(v), ptr(rest), ptr(f), ptr(tex), ptr(g))

        def locate(sign, u, v):
            return project(head @ anchor(sign, u, v) * 0.001)[:2]

        distance = np.linalg.norm(locate(1, 0.5, 0.5) - locate(-1, 0.5, 0.5))
        radius = max(0.8, distance * 0.122)
        lid = 0.10 + 0.10 * smooth((k - 397) / 26)
        pupils = np.array(
            [
                [*locate(sign, 0.53, 0.55 + lid * 0.18), radius, radius]
                for sign in [1, -1]
            ],
            "f",
        )
        lib.paint(w, h, ptr(g), ptr(pix), ptr(pupils), ct.c_float(lid))
        lib.draw(w, h, ptr(v), ptr(g), ptr(pix), len(self.lines), ptr(self.lines))
        depth = np.where(g[:, :, 0] > 0, 3 - g[:, :, 0], -100.0).astype("f")
        tag = np.full((h, w), 255, "B")
        p, n, f, light, _, _ = art[2]
        pos = project(p)
        pos[:, 2] = 3 - pos[:, 2]
        vert = np.ascontiguousarray(
            np.column_stack(
                [
                    pos,
                    n @ unit(np.array([1.0, 0.25, 0.8])),
                    np.maximum(0, 1 - abs(n @ eye) * 2.5),
                    light,
                ]
            ),
            "f",
        )
        self.native(w, h, ptr(pix), ptr(depth), ptr(vert), ptr(f), len(f), ptr(tag))
        # Ink only the visible side of the garment boundary.
        line = np.zeros_like(tag, dtype=bool)
        for axis in (0, 1):
            for d in (-1, 1):
                line |= np.roll(depth, d, axis) < depth - 0.014
        pix[line & (tag != 255)] = [9, 11, 22]
        return Image.fromarray(pix).resize((760, 800), Image.Resampling.LANCZOS)


def main():
    import argparse

    parser = argparse.ArgumentParser()
    parser.add_argument("morph", type=Path)
    parser.add_argument("limit", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--frame", type=int, choices=range(397, 469))
    args = parser.parse_args()
    args.out.mkdir(exist_ok=True, parents=True)
    stream = sys.stdin.buffer
    scene = None
    with open(args.out / "check.csv", "w") as log:
        writer = csv.writer(log)
        writer.writerow(["frame", "self", "lower", "upper"])
        for k in [args.frame] if args.frame else range(397, 469):
            body, cloth = readmesh(stream), readmesh(stream)
            if scene is None:
                scene = Scene(args.morph, args.limit, cloth)
            art, head, counts = scene.geometry(k, body, cloth)
            writer.writerow([k, *counts])
            log.flush()
            pair = Image.new("RGB", (1408, 800))
            for j, ang in enumerate((47, 92)):
                im = scene.draw(art, head, ang, k).crop((28, 0, 732, 800))
                pair.paste(im, (704 * j, 0))
            if args.frame or k in (
                397,
                405,
                410,
                416,
                420,
                423,
                431,
                435,
                443,
                445,
                468,
            ):
                pair.save(args.out / f"p{k}.png")
                scene.draw(art, head, 47, k, True).save(args.out / f"close{k}.png")
            if not args.frame:
                sys.stdout.buffer.write(pair.tobytes())


if __name__ == "__main__":
    main()
