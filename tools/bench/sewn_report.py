# SPDX-License-Identifier: AGPL-3.0-only
"""Summarize Inbetween sewn audits. No geometry caches are required."""
import argparse
import csv
import math
import sys
from pathlib import Path


def summarize(path):
    with path.open(newline="") as stream:
        samples = list(csv.DictReader(stream))
    if len(samples) != 427:
        raise ValueError(f"{path} has {len(samples)} samples, expected 427")
    for tick, sample in enumerate(samples):
        if int(sample["tick"]) != tick or int(sample["frame"]) != 397 + tick // 6:
            raise ValueError(f"{path} is out of sequence at {tick}")
        if not all(math.isfinite(float(x)) for x in sample.values()):
            raise ValueError(f"{path} has a nonfinite value at {tick}")
    name = path.parent.name if path.stem == "physics" else path.stem
    for label, rows in (("all", samples), ("435", samples[228:229])):
        def peak(field):
            return max(float(row[field]) for row in rows)
        worst = max(rows, key=lambda row: float(row["max_fold_deg"]))
        yield {
            "cut": name,
            "window": label,
            "crossing_ticks": sum(int(row["crossings"]) > 0 for row in rows),
            "min_gap_mm": min(float(row["gap_mm"]) for row in rows),
            "max_stretch_pct": round(100 * (peak("max_ratio") - 1), 3),
            "max_fold_deg": peak("max_fold_deg"),
            "worst_fold_tick": worst["tick"],
            "max_over_limit": int(peak("over_limit")),
            "ticks_over_limit": sum(int(row["over_limit"]) > 0 for row in rows),
        }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("audits", type=Path, nargs="+")
    reports = [r for p in parser.parse_args().audits for r in summarize(p)]
    writer = csv.DictWriter(sys.stdout, reports[0].keys())
    writer.writeheader()
    writer.writerows(reports)
