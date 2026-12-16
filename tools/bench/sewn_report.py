# SPDX-License-Identifier: AGPL-3.0-only
"""Summarize Inbetween sewn audits. No geometry caches are required."""
import argparse
import csv
import math
import sys
from pathlib import Path


def peak_location(sample, divisions):
    """Match the panel and row numbering in sewn.cc."""
    face = int(sample["face"])
    if not 6 <= divisions <= 32 or not 0 <= face < 4 * 35 * 2 * divisions:
        raise ValueError(f"Invalid panel resolution or triangle index {divisions}, {face}")
    panel, row = divmod(face // (2 * divisions), 35)
    region = sum(row >= start for start in (9, 19, 24, 31))
    zone = ("hip", "thigh", "knee", "lower_leg", "cuff")[region]
    side = "front" if panel % 2 else "back"
    return f"{zone}_{side}"


FOLD_REGIONS = {
    "hip": ("seat", "lap"),
    "thigh": ("thigh_back", "thigh_front"),
    "knee": ("knee_back", "knee_front"),
    "lower_leg": ("calf", "shin"),
    "cuff": ("cuff_back", "cuff_front"),
}


def fold_counts(rows):
    """Count each affected region once per tick, including simultaneous folds."""
    counts = dict.fromkeys(FOLD_REGIONS, 0)
    for row in rows:
        total = 0
        for region, zones in FOLD_REGIONS.items():
            a, b = (int(row[z + "_over"]) for z in zones)
            if min(a, b) < 0:
                raise ValueError(f"Negative fold count at tick {row['tick']}")
            total += a + b
            counts[region] += a + b > 0
        if total != int(row["over_limit"]):
            raise ValueError(f"Inconsistent fold count at tick {row['tick']}")
    return {f"{region}_over_ticks": ticks for region, ticks in counts.items()}


def summarize(path, divisions=None, regions=False):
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
        def peak(field, window=rows):
            return max(float(row[field]) for row in window)
        worst = max(rows, key=lambda row: float(row["max_fold_deg"]))
        report = {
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
        if divisions is not None:
            largest = max(rows, key=lambda row: float(row["max_ratio"]))
            report.update(
                zero_gap_ticks=sum(float(row["gap_mm"]) <= 0 for row in rows),
                peak_tick=largest["tick"],
                peak_zone=peak_location(largest, divisions),
                peak_axis="warp" if float(largest["warp"]) >= float(largest["weft"]) else "weft",
                front_knee_peak_ticks=sum(peak_location(row, divisions) == "knee_front" for row in rows),
            )
        if regions:
            report.update(fold_counts(rows))
        yield report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("audits", type=Path, nargs="+")
    parser.add_argument("--divisions", type=int, help="panel resolution for stretch diagnostics")
    parser.add_argument("--regions", action="store_true", help="count ticks above the bend limit per region")
    args = parser.parse_args()
    reports = [r for p in args.audits for r in summarize(p, args.divisions, args.regions)]
    writer = csv.DictWriter(sys.stdout, reports[0].keys())
    writer.writeheader()
    writer.writerows(reports)
