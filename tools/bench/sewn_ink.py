# SPDX-License-Identifier: AGPL-3.0-only
"""Lines face records from the native stroke tracer, with metre coordinates."""

import ctypes as ct

import numpy as np
from sewn_surface import positions, triangles


def load_ink(path):
    fun = ct.CDLL(str(path)).fold_strokes
    I, P = ct.c_int, ct.c_void_p
    fun.argtypes = [I] + [P] * 7 + [I, P, P, I, P, P]
    fun.restype = I
    return fun


def draw_folds(
    kernel, graph, x, normals, direction, curv, f, visibility, ridge, key, previous=None
):
    """Use symmetric CSR cloth adjacency with no explicit zeros. Reset on cuts."""
    x, normals, direction = map(positions, (x, normals, direction))
    n = len(x)
    if not 0 < n < 2**31 or x.shape != normals.shape or x.shape != direction.shape:
        raise ValueError("Inconsistent vertex fields")
    if graph.format != "csr" or graph.shape != (n, n) or graph.nnz >= 2**31:
        raise ValueError("Expected square CSR adjacency")
    graph.check_format(full_check=True)
    row, edges = (
        np.ascontiguousarray(a, dtype="i") for a in (graph.indptr, graph.indices)
    )
    curv, key = (np.ascontiguousarray(a, dtype="d") for a in (curv, key))
    if (
        curv.shape != (n,)
        or key.shape != (3,)
        or not (np.isfinite(curv).all() and np.isfinite(key).all())
    ):
        raise ValueError("Invalid curvature or light")
    prev = (
        np.empty((0, 8))
        if previous is None
        else np.ascontiguousarray(previous, dtype="d")
    )
    if (
        prev.ndim != 2
        or prev.shape[1] != 8
        or len(prev) > n
        or not np.isfinite(prev).all()
    ):
        raise ValueError("Invalid history")
    ids = prev[:, 0]
    if not ((ids >= 0) & (ids < n) & (ids == np.floor(ids))).all() or len(
        np.unique(ids)
    ) != len(ids):
        raise ValueError("Invalid stroke anchors")
    tri = triangles(f, n)
    out = np.empty((n, 8))
    paint = np.zeros((len(f), 37), np.float32)
    paint[:, :10] = f[:, :10]
    paint[:, 4:10:2] = visibility[tri]
    paint[:, 5:10:2] = 0.50 * ridge[tri]
    count = kernel(
        n,
        *(a.ctypes.data for a in (row, edges, x, normals, direction, curv, key)),
        len(prev),
        prev.ctypes.data,
        out.ctypes.data,
        len(f),
        tri.ctypes.data,
        paint.ctypes.data,
    )
    if count < 0:
        raise RuntimeError("Stroke tracing failed")
    return paint, out[:count].copy()
