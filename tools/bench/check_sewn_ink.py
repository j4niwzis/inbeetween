# SPDX-License-Identifier: AGPL-3.0-only
"""Stroke tracing with short marks, coincident panels and changing curvature."""

import sys
import unittest

import numpy as np
from scipy import sparse
from sewn_ink import draw_folds, load_ink


class Folds(unittest.TestCase):
    def setUp(self):
        line = sparse.diags([1.0, 1.0], [-1, 1], shape=(17, 17), format="csr")
        self.graph = sparse.block_diag([line, line], format="csr")
        z = np.zeros(34)
        self.x = np.column_stack([np.tile(np.linspace(-0.08, 0.08, 17), 2), z, z])
        self.normal = np.tile([0.0, 0.0, 1.0], (34, 1))
        self.direction = np.tile([0.0, 1.0, 0.0], (34, 1))
        self.curv = z.copy()
        self.curv[8] = 15.0
        self.f = np.zeros((3, 10))
        self.f[:, :3] = [[6, 7, 8], [12, 13, 14], [23, 24, 25]]
        self.f[:, 3] = 10

    def frame(self, prev=None):
        return draw_folds(
            kernel,
            self.graph,
            self.x,
            self.normal,
            self.direction,
            self.curv,
            self.f,
            np.ones(34),
            np.zeros(34),
            [1, 1, 1],
            prev,
        )

    def test_isolated_marks(self):
        self.x *= 0.1
        paint, _ = self.frame()
        self.assertFalse(paint[:, 10:].any())

    def test_panels(self):
        paint, _ = self.frame()
        self.assertEqual(paint.shape, (3, 37))
        self.assertTrue(paint[0, 10:].any())
        self.assertTrue(paint[1, 10:].any())
        self.assertFalse(paint[2, 10:].any())

    def test_turned_away(self):
        self.normal[9] *= -1
        paint, _ = self.frame()
        self.assertTrue(paint[0, 10:].any())
        self.assertFalse(paint[1, 10:].any())

    def test_history(self):
        a, prev = self.frame()
        self.direction *= -1
        b, history = self.frame(prev)
        np.testing.assert_allclose(a, b)
        self.curv[8] = 0.0
        for _ in range(4):
            c, history = self.frame(history)
        self.assertEqual(len(history), 0)
        self.assertFalse(c[:, 10:].any())

    def test_invalid_indices(self):
        _, prev = self.frame()
        with self.assertRaises(ValueError):
            self.frame(np.vstack([prev, prev]))
        prev[0, 0] = 34
        with self.assertRaises(ValueError):
            self.frame(prev)
        self.f[0, 0] = -1
        with self.assertRaises(ValueError):
            self.frame()


if __name__ == "__main__":
    kernel = load_ink(sys.argv.pop(1))
    unittest.main()
