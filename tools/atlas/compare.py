# SPDX-License-Identifier: AGPL-3.0-only
"""Compare two local, unmodified OpenSim inputs. See docs/atlas.md."""
import argparse
import hashlib
import math
from pathlib import Path
import subprocess
import xml.etree.ElementTree as ET

FILES = {
    "Rajagopal2016.osim": "3f5c5f23e486073f2ad2aa4a4967ffe2fcdd582b1e355512bc54f70c36376bf4",
    "RajagopalLaiUhlrich2023.osim": "8f30d0b64750b87eb7f705907862590535212b4afd7e919faa3fd7d1683d22ec",
}
PARTS = ("pelvis", "femur_r", "tibia_r", "patella_r", "calcn_r")
SOCKETS = {"femur_r": ("hip_r", "walker_knee_r"), "tibia_r": ("walker_knee_r", "ankle_r")}
PATELLA = ("vaslat_r-P3", "vasmed_r-P3", "recfem_r-P4")


def load(path):
    raw = path.read_bytes()
    if hashlib.sha256(raw).hexdigest() != FILES[path.name]:
        raise ValueError(f"Unexpected revision of {path.name}")
    model = ET.fromstring(raw).find("Model")
    if model.findtext("length_units") != "meters":
        raise ValueError("Expected metre inputs")
    return model


def xyz(node, tag):
    point = tuple(map(float, node.findtext(tag).split()))
    if len(point) != 3 or not all(map(math.isfinite, point)):
        raise ValueError(f"Invalid {tag}")
    return point


def unique(entries, body):
    result = {}
    for key, value in entries:
        if key in result:
            raise ValueError(f"Ambiguous {body} {key}")
        result[key] = value
    return result


def extract(model, body):
    frame = "/bodyset/" + body
    part = model.find(f"BodySet/objects/Body[@name='{body}']")
    meshes = unique(((m.findtext("mesh_file"), (m.findtext("socket_frame"), xyz(m, "scale_factors")))
                     for m in part.findall("attached_geometry/Mesh")), body)
    markers = unique(((m.get("name"), xyz(m, "location")) for m in model.findall("MarkerSet/objects/Marker")
                      if m.findtext("socket_parent_frame") == frame), body)
    paths = {}
    for muscle in model.findall("ForceSet/objects/*"):
        for p in muscle.findall("GeometryPath/PathPointSet/objects/*"):
            if p.findtext("socket_parent_frame") != frame:
                continue
            label = p.get("name")
            if p.tag != "PathPoint" or not label.startswith(muscle.get("name") + "-"):
                raise ValueError(f"Unsupported path {body} {label}")
            if label in paths:
                raise ValueError(f"Ambiguous path {body} {label}")
            paths[label] = xyz(p, "location")
    joints = unique(((j.get("name"), (xyz(f, "translation"), xyz(f, "orientation")))
                     for j in model.findall("JointSet/objects/*")
                     for f in j.findall("frames/PhysicalOffsetFrame")
                     if f.findtext("socket_parent") == frame), body)
    if body == "patella_r":
        markers = {key: paths.pop(key) for key in PATELLA}
    return meshes, markers, paths, joints


def compare(models):
    for body in PARTS:
        (ma, a, pa, ja), (mb, b, pb, jb) = (extract(model, body) for model in models)
        if not ma or ma != mb or any(parent != ".." for parent, scale in ma.values()):
            raise ValueError(f"Geometry mismatch {body} {ma} {mb}")
        if a.keys() != b.keys() or ja.keys() != jb.keys():
            raise ValueError(f"Missing labels {body} {a.keys() ^ b.keys()} {ja.keys() ^ jb.keys()}")
        if any(ja[k][1] != jb[k][1] for k in ja):
            raise ValueError(f"Joint orientation mismatch {body}")
        print(body, "geometry", *sorted(ma), "fit", *sorted(a), "joints", *sorted(ja))
        print("  unmatched 2016", sorted(pa.keys() - pb.keys()), "2023", sorted(pb.keys() - pa.keys()))
        yield body
        for left, right in ((a, b), (pa, pb), ({k: v[0] for k, v in ja.items()},
                                             {k: v[0] for k, v in jb.items()})):
            keys = sorted(left.keys() & right.keys())
            yield str(len(keys))
            for key in keys:
                yield " ".join(map(str, (key, *left[key], *right[key])))
        for name in SOCKETS.get(body, ()):
            yield " ".join(map(str, ja[name][0]))


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("report", type=Path)
    cli.add_argument("directory", type=Path)
    args = cli.parse_args()
    models = [load(args.directory / name) for name in FILES]
    payload = "\n".join(compare(models)) + "\n"
    print("No duplicate names in the selected bodies.", flush=True)
    subprocess.run([args.report.resolve()], input=payload, text=True, check=True)
