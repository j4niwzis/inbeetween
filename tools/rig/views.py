# SPDX-License-Identifier: AGPL-3.0-only
"""Inspect synthetic joint paths and rigid proxy overlap. Requires NumPy and Pillow."""
import argparse
import math
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

RADIUS = (.058, .042)
INK, BLUE, ORANGE, MINT = "#202d44", "#385dd1", "#e56633", "#12897f"


def overlap(frames, lengths, step):
    # Sample the entire tibial capsule once in its own frame.
    a, b = lengths
    r, s = RADIUS
    grid = np.mgrid[-s:s:step, -b-s:s:step, -s:s:step].reshape(3, -1).T + .5 * step
    u, v, w = grid.T
    samples = grid[u*u + (v - v.clip(-b, 0))**2 + w*w <= s*s]
    results = []
    for thigh, shin, _, _ in frames:
        p = (samples @ shin[1:] + shin[0] - thigh[0]) @ thigh[1:].T
        u, v, w = p.T
        results.append(np.count_nonzero(u*u + (v - v.clip(-a, 0))**2 + w*w <= r*r) * step**3)
    return np.array(results)


def inspect(scene):
    lengths = scene[0, :2]
    frames = scene[:, 4:].reshape(-1, 4, 4, 3)
    if np.max(np.abs(np.linalg.det(frames[:, :, 1:]) - 1)) > 1e-10:
        raise ValueError("Body volume drift")
    total = sum(math.pi*r*r*(length + 4*r/3) for length, r in zip(lengths, RADIUS))
    coarse, fine = (overlap(frames, lengths, step) for step in (.004, .002))
    print("Lengths", lengths, "overlap in ml", (fine[[0, 20, 40]]*1e6).round(1),
          "max grid difference in ml", round(max(abs(fine-coarse))*1e6, 2),
          "union change in %", round(100*(fine[0]-fine[-1])/(total-fine[0]), 3))
    return frames


def label(pos, text, size, color=INK, bold=False):
    font = ImageFont.truetype("DejaVuSans-Bold.ttf" if bold else "DejaVuSans.ttf", size)
    draw.text(pos, text, fill=color, font=font)


def panel(scene, frames, left, top, angle):
    scale = 492
    axis = np.array([math.cos(angle), 0, -math.sin(angle)])
    def xy(p):
        return (round(left+218+scale*(p @ axis)), round(top+488-scale*p[1]))

    def dot(p, r, color):
        a, b = xy(p)
        draw.ellipse((a-r, b-r, a+r, b+r), fill=color)

    draw.rounded_rectangle((left, top, left+455, top+515), 18, fill="white")
    for height in range(5):
        h = top+488-round(.2*height*scale)
        draw.line((left+22, h, left+433, h), fill="#e1e6ee" if height else "#96a4b9", width=2)
    for idx, fill in ((0, "#edf1f8"), (20, "#dce4f2"), (40, "#aec0dc")):
        thigh, shin, cap, foot = frames[idx]
        for body, length, radius in zip((thigh, shin), scene[0, :2], RADIUS):
            start, end = body[0], body[0] - body[2]*length
            r = round(scale*radius)
            draw.line((xy(start), xy(end)), fill=fill, width=r*2)
            dot(start, r, fill)
            dot(end, r, fill)
            draw.line((xy(start), xy(end)), fill=INK if idx == 40 else "#93a5c1", width=3)
    ankle = frames[-1, 3, 0]
    a, b = xy(ankle)
    width = max(.08, scene[0, 2]*math.cos(angle))
    pivot = max(.04, .25*width)
    draw.rounded_rectangle((a-round(pivot*scale), b-8, a+round((width-pivot)*scale), top+488),
                           10, fill=INK)
    for index, color in ((0, BLUE), (1, MINT), (2, ORANGE)):
        path = frames[:, index, 0]
        draw.line([xy(p) for p in path], fill=color, width=4)
        for p in path[::10]:
            dot(p, 5, color)
        dot(path[-1], 10, "white")
        dot(path[-1], 7, color)
    dot(ankle, 5, "white")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("sweep", type=Path)
    cli.add_argument("output", type=Path)
    args = cli.parse_args()
    scenes = np.loadtxt(args.sweep).reshape(2, 41, 52)
    image = Image.new("RGB", (1480, 1330), "#f1f4f9")
    draw = ImageDraw.Draw(image)
    label((38, 24), "INBETWEEN    /    36     +     SYNTHETIC RIG", 19, BLUE, True)
    label((36, 57), "Knee flexion    0°  →  120°", 44, bold=True)
    for col, (name, color) in enumerate((("Hip", BLUE), ("Tibia", MINT), ("Patella", ORANGE))):
        label((940+col*161, 73), "●  " + name, 23, color, True)
    for i, scene in enumerate(scenes):
        frames = inspect(scene)
        for j, (name, angle) in enumerate((("SIDE", 0), ("OBLIQUE", 45), ("FRONT", 90))):
            left, top = 36+j*476, 161+i*551
            panel(scene, frames, left, top, math.radians(angle))
            label((left+17, top+15), name, 17, bold=True)
            label((left+17, top+42), "%.0f / %.0f mm" % tuple(scene[0, :2]*1000), 16)
    label((36, 1253), "Femur / tibia lengths     •     Solid paths sampled every 3°     •     Rigid capsules at 0°, 60° and 120°", 22)
    label((36, 1290), "Foot held flat by moving the root. The foot symbol marks the support. No skin or muscle deformation.", 18)
    image.save(args.output)
