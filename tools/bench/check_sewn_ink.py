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
            np.ones(len(self.x)),
            np.zeros(len(self.x)),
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

    def test_taper(self):
        # Same central peak, with a valley extending both ways.
        self.curv[:17] = 9.0
        self.curv[8] = 15.0
        continuous, _ = self.frame()
        self.direction[11:17] = [1.0, 0.0, 0.0]
        turned, _ = self.frame()
        self.curv[11:17] = 0.0
        self.direction[11:17] = [0.0, 1.0, 0.0]
        ended, _ = self.frame()
        # The core remains, but unsupported ends receive a higher cutoff.
        for short in (turned, ended):
            np.testing.assert_array_equal(short[0], continuous[0])
            self.assertTrue(np.all(short[1, 12:19:3] > continuous[1, 12:19:3]))

    def test_depth(self):
        # Identical local directions on three strips connected across a trough.
        line = self.graph[:17, :17]
        self.x = np.tile(self.x[:17], (3, 1))
        self.x[:, 1] = np.repeat([0.0, 0.029, -0.029], 17)
        self.normal = np.tile([0.0, 0.0, 1.0], (51, 1))
        self.direction = np.tile([0.0, 1.0, 0.0], (51, 1))
        self.curv = np.zeros(51)
        self.curv[:17] = 9.0
        self.curv[8] = 15.0
        self.graph = sparse.bmat(
            [
                [line, sparse.eye(17), sparse.eye(17)],
                [sparse.eye(17), line, None],
                [sparse.eye(17), None, line],
            ],
            format="csr",
        )
        shallow, _ = self.frame()
        self.x[17:, 2] = 0.009
        deep, _ = self.frame()
        self.assertGreater(shallow[0, 18], deep[0, 18] + 0.5)
        self.x[:, 2] += 0.1 * self.x[:, 1]
        sloped, _ = self.frame()
        np.testing.assert_allclose(deep[0, 18], sloped[0, 18], atol=1.0e-6)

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
