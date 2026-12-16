"""Repack the S05 slice of the existing 22-joint actor and timeline exports."""

import argparse
from pathlib import Path
import numpy as np
from PIL import Image

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("character", type=Path)
parser.add_argument("motion", type=Path)
args = parser.parse_args()
out = Path(__file__).resolve().parent / "assets"
out.mkdir(exist_ok=True)
motion = np.memmap(args.motion, "<f4", mode="r").reshape(1680, 3878)[540:738]
tris = np.fromfile(args.character / "tris", "<f4").reshape(73120, 10)
rgb = np.fromfile(args.character / "tex0", np.uint8).reshape(4096, 4096, 3)
with np.load(args.character / "model.npz", allow_pickle=False) as m:
    np.savez_compressed(
        out / "s05.npz",
        p=m["p"],
        w=m["w"],
        bones=m["bones"],
        tr=m["tr"].astype("i"),
        motion=motion,
        triangles=tris,
    )
Image.fromarray(rgb).save(out / "color.png", compress_level=3)
