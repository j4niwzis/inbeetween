from pathlib import Path
import numpy as np, ctypes as ct, cv2
from PIL import Image
import rig

cv2.setNumThreads(1)
lib = ct.CDLL(str(Path(__file__).resolve().parent / "ink.so"))


def ptr(a):
    return ct.c_void_p(a.ctypes.data)


tex = np.ascontiguousarray(Image.open(rig.D / "color.png").convert("RGB"), np.uint8)


# Only the actor uses a fixed texture atlas. Build hand triangles and
# intrinsic phalanx coordinates once, independently of the camera.
def topology():
    verts, _, tri, coords, jacket = rig.render(541)
    actor = np.vstack([rig.triangles[jacket.keep], jacket.template])
    body = len(actor)
    assert np.array_equal(actor[:, :3], tri[:body])
    hand = np.zeros((len(tri) - body, 10), np.float32)
    hand[:, :3] = tri[body:]
    hand[:, 3] = 4
    hand[:, 4:] = coords[tri[body:]].reshape(-1, 6)
    return np.vstack([np.asarray(actor, dtype="f"), hand]), len(verts), jacket


tt, vertex_count, jacket = topology()
rest = np.ascontiguousarray(jacket.rest, dtype="f")
lens = rig.motion[:, 0]
if tex.shape != (4096, 4096, 3) or tt.shape[1] != 10 or not np.isfinite(tt).all():
    raise ValueError("Invalid texture or topology")
idx = tt[:, :3]
if (
    idx.min() < 0
    or idx.max() >= vertex_count
    or not np.isin(tt[:, 3], [0, 3, 4]).all()
    or idx[tt[:, 3] != 4].max() >= len(rest)
    or not np.array_equal(idx, idx.astype(int))
):
    raise ValueError("Bad triangle index")
max_index = int(idx.max())
for function in (lib.paint, lib.draw, lib.raster):
    function.restype = None


def background(w, h, k):
    rng = np.random.default_rng(128 if k < 605 else 150)
    y = np.linspace(0, 1, h)[:, None, None]
    im = np.repeat(
        (np.array([44, 68, 88]) + np.sin(y * 3.35) * [111, 104, 96] + y * [16, 10, 9]).astype(
            "uint8"
        ),
        w,
        1,
    )
    for z in range(3):
        x = -90
        while x < w:
            size = int(rng.uniform(0.035, 0.135) * w)
            top = int((rng.uniform(0.24, 0.54) + z * 0.155 - 0.34 * abs(x / w - 0.53)) * h)
            c = (
                np.array([113, 137, 156]) - z * np.array([27, 25, 24]) + rng.integers(-15, 15)
            ).tolist()
            b = x + int(size * 0.89)
            cv2.rectangle(im, (x, top), (b, h), c, -1)
            cv2.rectangle(
                im,
                (x + int(0.1 * size), top - int(h * 0.04)),
                (b - int(0.23 * size), top + 10),
                c,
                -1,
            )
            for a in range(10):
                i, j = rng.integers(x, b), rng.integers(top, h)
                cv2.rectangle(im, (i, j), (i + 6, j + 7), (243, 206, 160), -1)
            x += size
    im = cv2.GaussianBlur(im, (0, 0), w * 0.0058)
    haze = np.exp(-(((y - 0.7) * 4.2) ** 2)) * 0.61
    return (im * (1 - haze) + np.array([166, 158, 153]) * haze).astype("uint8")


def geom(f, w=1920):
    h = 9 * w // 16
    v, ms, tri, _, _ = rig.render(f)
    if not np.array_equal(tri, idx):
        raise ValueError("Topology changed during shot")
    F = float(lens[f - 541]) * w / 36
    v[:, 2] *= -1
    v[:, 0] = w * 0.5 + F * v[:, 0] / v[:, 2]
    v[:, 1] = h * 0.5 - F * v[:, 1] / v[:, 2]
    g = np.zeros((h, w, 15), "f")
    if (
        not np.isfinite(v).all()
        or len(v) <= max_index
        or v.shape[1] != 7
        or not v.flags.c_contiguous
    ):
        raise ValueError("Check rig output")
    lib.raster(w, h, len(tt), ptr(v), ptr(rest), ptr(tt), ptr(tex), ptr(g))
    return g, v, ms, F
