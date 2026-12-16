# SPDX-License-Identifier: AGPL-3.0-only
"""Per-sample contact limits for the sewn study renderer."""

import ctypes as ct

import numpy as np


def load_kernel(path):
    fun = ct.CDLL(str(path)).restrict_surface
    I, P = ct.c_int, ct.c_void_p
    fun.argtypes = [I, P, P, P, P, I, P, P, P, P, P, P, I, ct.c_double]
    fun.restype = I
    return fun


def positions(x):
    v = np.ascontiguousarray(x, dtype="d")
    if v.ndim != 2 or v.shape[1] != 3 or not np.isfinite(v).all():
        raise ValueError("Expected finite 3D points")
    return v


def triangles(t, n):
    t = np.asarray(t)
    if t.ndim != 2 or t.shape[1] < 3 or not 0 < len(t) < 2**29:
        raise ValueError("Expected a nonempty triangle list")
    ids = t[:, :3]
    if not ((ids >= 0) & (ids < min(n, 2**31)) & (ids == np.floor(ids))).all():
        raise ValueError("Invalid vertex index")
    return np.ascontiguousarray(ids, dtype="i")


def boxes(x, g, f):
    a = x[f]
    b = g[f]
    return np.stack((np.minimum(a, b).min(1), np.maximum(a, b).max(1)), 1)


def tree(bounds):
    # Morton order is only used to cull nonoverlapping swept boxes.
    n = len(bounds)
    size = 1 << (n - 1).bit_length()
    c = bounds.mean(1)
    q = ((c - c.min(0)) * 1023 / np.maximum(np.ptp(c, axis=0), 1e-10)).astype("i")
    key = np.zeros(n, "i")
    for i in range(10):
        for j in range(3):
            key |= ((q[:, j] >> i) & 1) << (3 * i + j)
    ids = np.full(size, -1, "i")
    ids[:n] = np.argsort(key)
    box = np.empty((2 * size, 2, 3), "d")
    box[size:] = bounds[ids]
    k = size // 2
    while k:
        v = box[2 * k : 4 * k : 2]
        w = box[2 * k + 1 : 4 * k : 2]
        box[k : 2 * k, 0] = np.minimum(v[:, 0], w[:, 0])
        box[k : 2 * k, 1] = np.maximum(v[:, 1], w[:, 1])
        k //= 2
    return box, ids


def project(kernel, x, goal, faces, obstacles, avg, clearance=0.00065):
    x = positions(x)
    goal = positions(goal)
    if goal.shape != x.shape or not np.isfinite(clearance) or clearance < 0:
        raise ValueError("Invalid target or clearance")
    f = triangles(faces, len(x))
    bounds = boxes(x, goal, f)
    weights = np.ones(len(x))
    hits = []

    def address(a):
        return a.ctypes.data

    for v, t in [*obstacles, (None, None)]:
        same = v is None
        if same:
            y, b, end, bb = x, f, goal, bounds
        else:
            y = positions(v)
            end = y
            b = triangles(t, len(y))
            bb = boxes(y, y, b)
        hierarchy, ids = tree(bb)
        hits.append(
            kernel(
                len(f),
                *map(address, (x, goal, f, bounds)),
                len(ids),
                *map(address, (y, end, b, hierarchy, ids, weights)),
                same,
                clearance,
            )
        )
    # Spread the limits across neighbouring vertices on the garment.
    # This operation can only shorten the already safe displacement.
    for _ in range(5):
        weights = np.minimum(weights, avg @ weights)
    if not np.isfinite(weights).all() or np.any(weights < 0):
        raise ValueError("Invalid neighbourhood weights")
    return x + (goal - x) * weights[:, None], weights, hits


def self_pairs(kernel, x, faces):
    v = positions(x)
    f = triangles(faces, len(x))
    bounds = boxes(v, v, f)
    hierarchy, ids = tree(bounds)
    weights = np.ones(len(v))

    def address(a):
        return a.ctypes.data

    return kernel(
        len(f),
        *map(address, (v, v, f, bounds)),
        len(ids),
        *map(address, (v, v, f, hierarchy, ids, weights)),
        1,
        0.0,
    )


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=1, keepdims=True), 1.0e-12)


def fair_surface(kernel, x, goal, n, t, part, op, *, steps=8, blur=14, bias=0.006):
    """Filter the display copy in metres. The physical mesh remains untouched."""
    x = positions(x)
    goal = positions(goal).copy()
    n = positions(n)
    if x.shape != goal.shape or n.shape != x.shape or op.shape != (len(x), len(x)):
        raise ValueError("Incompatible mesh arrays")
    if steps < 1 or blur < 0 or not np.isfinite(bias) or bias < 0:
        raise ValueError("Invalid filter settings")
    for _ in range(blur):
        goal = 0.27 * goal + 0.73 * (op @ goal)
    # Counter shrinkage of convex surfaces using the broad normal.
    big = unit(op @ n)
    for _ in range(13):
        big = unit(0.25 * big + 0.75 * (op @ big))
    retreat = ((x - goal) * big).sum(1)
    for _ in range(7):
        retreat = op @ retreat
    goal += big * np.clip(0.85 * retreat, 0, bias)[:, None]
    # Limit displacements on separate layers without reference to a camera.
    q = x.copy()
    for i in range(steps):
        target = q + (goal - q) / (steps - i)
        q, _, _ = project(kernel, q, target, t, part, op, clearance=0.00065)
    return q


def render_layers(kernel, style, raw, layers, prepare):
    """Adapt the streamed Lines renderer's (positions, normals, faces, ...) layers."""
    x, normals, faces, tags, ridges, field = layers[2]
    op = style.leg.avg
    obstacles = [(layer[0], layer[2]) for layer in (layers[1], layers[0])]
    q = fair_surface(
        kernel, x, style.leg.transform @ raw, normals, faces, obstacles, op
    )
    normals = prepare(q, faces, 0, -1)[1]
    for _ in range(5):
        normals = unit(0.18 * normals + 0.82 * (op @ normals))
    updated = list(layers)
    updated[2] = (
        q,
        np.ascontiguousarray(normals, dtype="f"),
        faces,
        tags,
        ridges,
        field,
    )
    return updated
