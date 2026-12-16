# SPDX-License-Identifier: AGPL-3.0-only
"""Regression checks for per-region bend reporting."""

import unittest

from sewn_report import FOLD_REGIONS, fold_counts


def tick(**over):
    row = {zone + "_over": "0" for pair in FOLD_REGIONS.values() for zone in pair}
    row.update({name + "_over": str(n) for name, n in over.items()})
    return dict(row, tick="0", over_limit=str(sum(over.values())))


class RegionalBends(unittest.TestCase):
    def test_simultaneous(self):
        rows = [
            tick(knee_back=2, knee_front=1, shin=1),
            tick(cuff_front=3),
            tick(lap=1),
            tick(),
        ]
        self.assertEqual(
            fold_counts(rows),
            {
                "hip_over_ticks": 1,
                "thigh_over_ticks": 0,
                "knee_over_ticks": 1,
                "lower_leg_over_ticks": 1,
                "cuff_over_ticks": 1,
            },
        )

    def test_invalid_counts(self):
        for row in [tick(lap=-1), dict(tick(seat=1), over_limit="0")]:
            with self.assertRaises(ValueError):
                fold_counts([row])


if __name__ == "__main__":
    unittest.main()
