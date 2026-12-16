"""Render p09 and p10. RGB24 on stdout. One drawing per exposure."""

import sys
import ctypes as ct
import cv2
import numpy as np
from shot import background, geom, lib, ptr
import strokes
from sockets import anchor


def poses(n):
    # At 24fps, the head and hand have individual short runs on ones.
    held = n if 8 <= n < 54 or 110 <= n < 130 or 152 <= n < 164 else n - n % 2
    k = 541 + round(held * 22 / 24)
    if n < 70:
        k = min(k, 604)
    else:
        k = max(k, 605)
    gaze = np.interp(
        held,
        [0, 18, 24, 55, 60, 98, 104, 144, 149, 215],
        [-0.065, -0.065, -0.032, -0.032, -0.012, -0.012, 0.011, 0.011, -0.014, -0.014],
    )
    lid = np.interp(
        held,
        [0, 20, 28, 40, 68, 70, 102, 108, 124, 165, 208],
        [0.23, 0.21, 0.09, 0, 0, 0, 0, 0.16, 0.03, 0.03, 0.08],
    )
    return k, gaze, lid


def eyes(k, head, focal, gaze, lid):
    # Mirror horizontal motion on the paired face regions. Project the iris
    # centers from the same head transform and surface used by the skin.
    def sample(sign, u, v):
        x, y, z = head @ anchor(sign, u, v)
        return np.array([960 - focal * x / z, 540 + focal * y / z])

    width = np.linalg.norm(sample(1, 0.5, 0.5) - sample(-1, 0.5, 0.5))
    a, b = (0.531, 0.594) if k < 605 else (0.559, 0.658)
    centers = [sample(1, a + gaze, 0.526 + lid * 0.18), sample(-1, b - gaze, 0.52 + lid * 0.18)]
    aspect = (0.94, 0.99) if k < 605 else (0.99, 0.87)
    return np.array(
        [[*c, width * 0.125 * aspect[i], width * 0.131] for i, c in enumerate(centers)], "f"
    )


def paint(params, base, lines):
    k, gaze, lid = params
    g, v, ms, focal = geom(k, 1920)
    im = base.copy()
    patch = eyes(k, ms[5], focal, gaze, lid)
    lib.paint(1920, 1080, ptr(g), ptr(im), ptr(patch), ct.c_float(lid))
    lib.draw(1920, 1080, ptr(v), ptr(g), ptr(im), len(lines), ptr(lines))
    return cv2.resize(im, (1280, 720), interpolation=cv2.INTER_AREA)


def stock():
    y, x = np.ogrid[-1:1:720j, -1:1:1280j]
    grain = np.random.default_rng(42).normal(0, 1.52, (720, 1280))
    return (grain - 6 * (x * x + y * y) ** 2 + 1).astype(np.int16)


def rain(n, paper):
    rng = np.random.default_rng(813)
    screen = np.zeros((720, 1280), np.uint8)
    for i in range(450):
        x, y, v = rng.random(3)
        speed = 16 + 77 * v * v
        x = int((x * 1360 + n * speed * 0.078) % 1360) - 45
        y = int((y * 850 + n * speed) % 850) - 105
        length = int(speed * 0.57)
        cv2.line(
            screen, (x, y), (x + int(length * 0.085), y + length), int(7 + v * 21), 1, cv2.LINE_AA
        )
    return cv2.add(paper, screen, dtype=cv2.CV_16S)


def run():
    lines = strokes.prepare()
    paper = stock()
    last = None
    for n in range(216):
        params = poses(n)
        if n in (0, 70):
            base = background(1920, 1080, params[0])
        if params != last:
            im = paint(params, base, lines)
            last = params
        out = cv2.add(im, cv2.merge([rain(n, paper)] * 3), dtype=cv2.CV_8U)
        sys.stdout.buffer.write(out.tobytes())
        if n % 24 == 0:
            print(n, params, file=sys.stderr, flush=True)


if __name__ == "__main__":
    run()
