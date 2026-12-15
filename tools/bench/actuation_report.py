# SPDX-License-Identifier: AGPL-3.0-only
"""Check the actuator comparison and plot the five cases. Requires Pillow and DejaVu Sans."""
import argparse
import csv
import math
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("table", type=Path)
parser.add_argument("image", type=Path)
args = parser.parse_args()
cases = {mode: [] for mode in ("pose", "nominal", "loaded", "overload", "playback")}
with args.table.open() as stream:
    for row in csv.DictReader(stream):
        mode = row.pop("mode")
        values = {k: float(v) for k, v in row.items() if v != ""}
        if not all(map(math.isfinite, values.values())):
            raise ValueError(f"Nonfinite sample for {mode}")
        cases[mode].append(values)

for mode, rows in cases.items():
    if len(rows) != 240:
        raise ValueError(f"Missing samples for {mode}")
    for i, row in enumerate(rows):
        if abs(row["t"] - i/120) > 1e-12 or row["q"] != cases["pose"][i]["q"]:
            raise ValueError("Clocks or targets differ")
        if mode == "playback" and any(row[key] != cases["nominal"][i][key] for key in ("a0", "a1")):
            raise ValueError("Changed the recorded activations")
        if row["estimated"]:
            for n in ("0", "1"):
                a = row["a" + n]
                if not 0 <= a <= 1 or not row["lower"+n]-1e-10 <= a <= row["upper"+n]+1e-10:
                    raise ValueError("Activation outside its compatible interval")
            expected = sum((row[key]-.06)**2 for key in ("a0", "a1"))
            if abs(expected-row["objective"]) > 1e-10:
                raise ValueError("Incorrect recruitment cost")
    errors = [math.degrees(row["actual"]-row["q"]) for row in rows]
    rms = math.sqrt(sum(x*x for x in errors)/len(errors))
    peak = max(map(abs, errors))
    count = sum(row.get("feasible") == 0 for row in rows)
    print(f"{mode:9} RMS {rms:.4f} deg peak {peak:.4f} deg saturated shortfall {count} samples")
    if mode in ("nominal", "loaded") and (peak > 1 or count):
        raise ValueError("Unexpected tracking error")
    if mode == "overload" and (not count or peak < 30):
        raise ValueError("Missing saturation response")

ink, muted, blue, teal, amber, red = "#19263b", "#435570", "#3359c8", "#0c8478", "#a76b08", "#d34b37"
scale = 2
image = Image.new("RGB", (1480*scale, 1060*scale), "#f2f5fb")
draw = ImageDraw.Draw(image)


def label(x, y, text, size, color=ink, bold=False, anchor="lt"):
    font = ImageFont.truetype("DejaVuSans-Bold.ttf" if bold else "DejaVuSans.ttf", size*scale)
    draw.text((scale*x, scale*y), text, fill=color, font=font, anchor=anchor)


def plot(left, top, width, height, title, low, high, ticks, series, shaded=True):
    def xy(t, y):
        return (round((left+width*t/2)*scale), round((top+height*(high-y)/(high-low))*scale))
    label(left, top-83, title, 26, bold=True)
    draw.rectangle([xy(0, high), xy(2, low)], fill="white")
    if shaded:
        draw.rectangle([xy(.4, high), xy(1.6, low)], fill="#e1e9f8")
    for tick in ticks:
        draw.line([xy(0, tick), xy(2, tick)], fill="#bdcde1", width=2)
        label(left-12, xy(0, tick)[1]/scale, str(tick), 17, muted, anchor="rm")
    for t in (0, .4, 1, 1.6, 2):
        label(left+width*t/2, top+height+14, f"{t:g} s", 17, muted, anchor="mt")
    for i, (name, mode, key, factor, color) in enumerate(series):
        label(left+i*width/len(series), top-41, "● " + name, 19, color, True)
        points = [xy(row["t"], row[key]*factor) for row in cases[mode]]
        if mode == "pose" and key == "q":
            for j in range(0, len(points), 5):
                draw.line(points[j:j+3], fill=color, width=3*scale)
        else:
            draw.line(points, fill=color, width=4*scale, joint="curve")


label(44, 32, "INBETWEEN    /    38      +      SINGLE KNEE", 20, blue, True)
label(41, 72, "Same target, different loads", 44, bold=True)
label(1438, 92, "Shading marks the load interval", 21, muted, anchor="rt")
deg = 180/math.pi
plot(96, 235, 1330, 340, "Knee flexion (degrees)", 0, 100, [0, 30, 60, 90], [
    ("Tracking · 18 N", "loaded", "actual", deg, blue),
    ("Replay · 18 N", "playback", "actual", deg, amber),
    ("Tracking · 70 N", "overload", "actual", deg, red),
    ("Target", "pose", "q", deg, ink)])
plot(96, 746, 610, 201, "Estimated flexor activation (%)", 0, 105, [0, 50, 100], [
    ("0 N", "nominal", "a0", 100, teal), ("18 N", "loaded", "a0", 100, blue),
    ("70 N", "overload", "a0", 100, red)])
plot(815, 746, 610, 201, "Prescribed motion · 0 N (N·m)", -5, 11, [-4, 0, 5, 10], [
    ("Spring + damping", "pose", "passive", 1, teal), ("Required torque", "pose", "prescribed", 1, ink)], shaded=False)
label(43, 1011, "Fixed thigh   •   Synthetic muscle paths   •   Known load at the ankle   •   120 Hz   •   Replay uses the original 0 N drive", 20, muted)
image.resize((1480, 1060), Image.Resampling.LANCZOS).save(args.image)
