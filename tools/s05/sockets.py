"""Rest-space eye design shared by skin sculpt, gaze anchors and profile inspection."""

import numpy as np


def smooth(a, b, t):
    t = np.clip((t - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def face_depth(x, z):
    # A shallow concavity under the brow and a continuous rim at the lower lid.
    s = (x - 25.5) / 14
    dz = z - (397.2 + 0.16 * (x - 26))
    orbit = np.exp(-s * s)
    return (
        39.65
        - 0.0118 * x * x
        + 0.16 * (z - 397)
        + orbit
        * (
            1.85 * np.exp(-((dz / 5.0) ** 2))
            + 1.42 * np.exp(-(((dz - 6.4) / 2.8) ** 2))
            + 0.72 * np.exp(-(((dz + 5.9) / 2.6) ** 2))
        )
    )


def sculpt(p):
    # Recover the skin even where strands overlap it in a frontal view.
    x, y, z = p.T
    x = np.abs(x)
    depth = face_depth(x, z)
    region = (np.arange(len(p)) < 25373) & (x < 46) & (x > 3) & (z > 378) & (z < 419) & (y > 8)
    delta = depth - y
    alpha = (
        smooth(3, 10, x)
        * smooth(46, 39, x)
        * smooth(378, 389, z)
        * smooth(419, 406, z)
        * smooth(-14, -7, delta)
        * smooth(16, 8, delta)
    )
    y[region] += delta[region] * alpha[region]


def anchor(sign, u, v):
    x = 40 - 28.3 * u
    outer = 399.7 - 4.9 * u
    z = outer + (4.55 - 11.9 * v) * np.sin(np.pi * u) ** 0.65
    return np.array([sign * x, face_depth(x, z), z, 1])
