# SPDX-License-Identifier: AGPL-3.0-only
"""Pass a compiled surface_limit shared library as the sole argument."""

import sys

import numpy as np
from sewn_surface import fair_surface, load_kernel, project, self_pairs


def check(kernel):
    f = np.array([[0, 1, 2]])
    floor = np.array([[0.0, 0.0, 0.0], [1.0, 0.0, 0.0], [0.0, 1.0, 0.0]])
    x = floor + [0, 0, 0.01]
    start = x.copy()
    goal = floor - [0, 0, 0.01]
    eye = np.eye(3)
    y, w, hits = project(kernel, x, goal, f, [(floor, f)], eye)
    assert hits == [1, 0] and np.all(w < 0.5)
    np.testing.assert_allclose(y[:, 2], 0.00065)
    n = np.tile([0.0, 0.0, 1.0], (3, 1))
    y = fair_surface(kernel, x, goal, n, f, [(floor, f)], eye, bias=0)
    assert np.all(y[:, 2] > 0)
    np.testing.assert_array_equal(x, start)
    free, _, hits = project(kernel, x, goal, f, [], eye)
    np.testing.assert_allclose(free, goal)
    assert hits == [0]
    both = np.vstack([x, goal])
    faces = np.vstack([f, f + 3])
    separated, _, hits = project(
        kernel, both, -both * [0, 0, 1] + both * [1, 1, 0], faces, [], np.eye(6)
    )
    assert hits == [1] and np.all(separated[:3, 2] > separated[3:, 2])
    assert self_pairs(kernel, separated, faces) == 0
    assert self_pairs(kernel, np.vstack([x, x]), faces) == 1
    assert self_pairs(kernel, np.vstack([floor, floor + [0.7, 0.7, 0]]), faces) == 0
    assert (
        self_pairs(
            kernel, np.vstack([floor, [[1.0, 1.0, 0.0]]]), [[0, 1, 2], [1, 3, 2]]
        )
        == 0
    )
    for bad in ([[0, 1, 3]], [[-1, 1, 2]], [[0, 1, 0.5]]):
        try:
            self_pairs(kernel, x, bad)
        except ValueError:
            continue
        raise AssertionError("Invalid vertex accepted")


if __name__ == "__main__":
    check(load_kernel(sys.argv[1]))
    print("Surface checks passed")
