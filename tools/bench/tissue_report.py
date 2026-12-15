# SPDX-License-Identifier: AGPL-3.0-only
"""Compare the three runs and draw equal-scale material sections with NumPy and Pillow."""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("directory", type=Path)
args = parser.parse_args()
samples = {name: np.loadtxt(args.directory / (name + ".dat")) for name in ("interactive", "preview", "final")}
reference = samples["final"]
for name, data in samples.items():
    if data.shape != (120, 1407) or not np.isfinite(data).all() or not np.array_equal(data[:, 0], np.arange(1, 121)):
        raise ValueError(f"Bad sample file for {name}")
    delta = (data[:, 21:-99] - reference[:, 21:-99]).reshape(-1, 3)
    distance = np.linalg.norm(delta, axis=1) * 1000
    peak = np.max(abs(data), axis=0)
    print(f"{name}  skin RMS / max {np.mean(distance**2)**.5:.4f} / {distance.max():.4f} mm"
          f"  force {peak[5]:.6g} N  last sweep {peak[6]*1000:.4g} mm")
    print(f"  volume drift {peak[1]*100:.3f} / {peak[2]*100:.3f} %"
          f"  min ratios {data[:, 3].min():.4f} / {data[:, 4].min():.4f}"
          f"  penetration {peak[8]:.3g} m  pin drift {peak[9]:.3g} m  inverted {peak[14]:.0f}")
    if peak[14] or peak[8] > 1e-6 or peak[9] > 1e-10 or min(data[:, 3:5].flat) <= 0:
        raise ValueError(f"Failed tissue check in {name}")

scale = 2
ink, muted, muscle, fat, skin, calf = "#19263b", "#455879", "#e7aa9c", "#ffe4a5", "#9d3e2d", "#8db4d9"
image = Image.new("RGB", (1480*scale, 845*scale), "#f1f5fa")
draw = ImageDraw.Draw(image)


def label(x, y, text, size, color=ink, bold=False):
    font = ImageFont.truetype("DejaVuSans-Bold.ttf" if bold else "DejaVuSans.ttf", scale*size)
    draw.text((scale*x, scale*y), text, fill=color, font=font)


def panel(col, index, name):
    sample = reference[index-1]
    outer = sample[21:-99].reshape(33, 13, 3)[:, 6] * 1000
    inner = sample[-99:].reshape(33, 3) * 1000
    left = 32 + col*476
    label(left, 159, name, 25, bold=True)
    label(left, 196, f"STEP {index:03d}     /     MAX SLIP {sample[7]*1000:.2f} mm", 17, muted)
    im = Image.new("RGB", (452*scale, 480*scale), "white")
    pen = ImageDraw.Draw(im)

    def xy(p):
        return (round((-p[0]-42)*13*scale), round((106-p[1])*13*scale))

    def path(seq):
        return list(map(xy, seq))

    pen.polygon(path([[-14, inner[0, 1]], *inner, [-14, 218]]), fill=muscle)
    pen.polygon(path([*inner, *outer[::-1]]), fill=fat)
    # Intersect the actual cylindrical calf with the centre plane of the patch.
    origin, axis = sample[15:18]*1000, -sample[18:21]
    normal = np.array([-axis[1], axis[0], 0])
    cap = [origin + u*axis + v*normal for u, v in ((0, -42), (290, -42), (290, 42), (0, 42))]
    pen.polygon(path(cap), fill=calf)
    for j in range(0, 10):
        pen.line(path([inner[j], outer[j]]), fill="#a8803a", width=2)
    for points, color in ((inner, ink), (outer, skin)):
        pen.line(path(points), fill=color, width=4*scale)
        for pos in path(points[:10]):
            pen.ellipse((pos[0]-8, pos[1]-8, pos[0]+8, pos[1]+8), fill=color)
    for sy in range(0, 413, 15):
        pen.line([(338*scale, sy*scale), (338*scale, (sy+8)*scale)], fill=muted, width=3)
    pen.line([(20*scale, 452*scale), (85*scale, 452*scale)], fill=ink, width=6)
    image.paste(im, (left*scale, 230*scale))
    label(left+98, 669, "5 mm", 18)
    label(left, 724, f"Muscle volume   {(sample[1]*100):+.2f}%     Fat   {(sample[2]*100):+.2f}%", 19, muted)


label(32, 22, "INBETWEEN    /    37      +      LOCAL TISSUE STUDY", 19, "#375eb2", True)
label(29, 55, "Back of the thigh", 44, bold=True)
for i, (color, name) in enumerate(((muscle, "Muscle"), (ink, "Fascia"), (fat, "Fat"), (skin, "Skin"), (calf, "Calf"))):
    x = 611 + i*169
    draw.rectangle((x*scale, 77*scale, (x+21)*scale, 98*scale), fill=color)
    label(x+31, 74, name, 20, bold=True)
panel(0, 20, "Passive stretch")
panel(1, 60, "Active contraction")
panel(2, 120, "Contact at 120°")
label(32, 784, "Central material strip   •   Dashes mark the resting skin   •   Slip is the peak across the full patch   •   Synthetic rig", 21)
image.resize((1480, 845), Image.Resampling.LANCZOS).save(args.directory / "tissue.png")
