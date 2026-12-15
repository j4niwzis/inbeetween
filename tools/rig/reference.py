# SPDX-License-Identifier: AGPL-3.0-only
"""Run the offline OpenSim 4.6 comparison with the pinned 2023 atlas input."""
import argparse
import hashlib
import math
import os
from pathlib import Path
import subprocess
import xml.etree.ElementTree as ET

# OpenSim updates the library search path on import. Preserve the native tool environment.
TOOL_ENV = os.environ.copy()
import opensim as osim

DIGEST = "8f30d0b64750b87eb7f705907862590535212b4afd7e919faa3fd7d1683d22ec"
JOINTS = ("walker_knee_r", "patellofemoral_r", "ankle_r", "subtalar_r", "mtp_r")
BODIES = ("tibia_r", "patella_r", "talus_r", "calcn_r", "toes_r")


def numbers(element, name):
    return list(map(float, element.findtext(name).split()))


def evaluate(path):
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != DIGEST:
        raise ValueError("Expected the pinned RajagopalLaiUhlrich2023 model")
    xml = ET.fromstring(data)
    osim.Logger.setLevelString("error")
    model = osim.Model(str(path))
    state = model.initSystem()
    coords = model.getCoordinateSet()
    locks = [coords.get(i).getName() for i in range(coords.getSize()) if coords.get(i).getLocked(state)]
    print("OpenSim", osim.GetVersion(), "locked", *locks, flush=True)
    records = []
    domain = [coords.get("knee_angle_r").getRangeMin(), coords.get("knee_angle_r").getRangeMax()]
    for name in JOINTS:
        joint = xml.find(f".//JointSet/objects/*[@name='{name}']")
        for key in ("socket_parent_frame", "socket_child_frame"):
            frame = joint.find(f"frames/PhysicalOffsetFrame[@name='{joint.findtext(key)}']")
            records.append(numbers(frame, "translation") + numbers(frame, "orientation"))
        if joint.tag == "PinJoint":
            coord = coords.get(joint.find("coordinates/Coordinate").get("name"))
            records.append([coord.getRangeMin(), coord.getRangeMax(), coord.getDefaultValue(), int(coord.getLocked(state))])
            continue
        custom = osim.CustomJoint.safeDownCast(model.getJointSet().get(name))
        spatial = custom.getSpatialTransform()
        for axis in joint.findall("SpatialTransform/TransformAxis"):
            func = list(axis)[-1]
            record = numbers(axis, "axis")
            if func.tag == "SimmSpline":
                knots = numbers(func, "x")
                domain = [max(domain[0], knots[0]), min(domain[1], knots[-1])]
                spline = getattr(spatial, "get_" + axis.get("name"))().getFunction()
                record.append(-len(knots))
                for q, value in zip(knots, numbers(func, "y"), strict=True):
                    record.extend([q, value, spline.calcDerivative([0], osim.Vector(1, q))])
            elif func.tag in ("LinearFunction", "PolynomialFunction", "Constant"):
                coeff = numbers(func, "value" if func.tag == "Constant" else "coefficients")
                record.extend([len(coeff), *coeff])
            else:
                raise ValueError(func.tag)
            records.append(record)
    yield domain
    yield from records
    for degree in range(0, 121, 3):
        q = math.radians(degree)
        ankle = math.radians(degree / 4)
        coords.get("knee_angle_r").setValue(state, q, False)
        coords.get("knee_angle_r_beta").setValue(state, q, False)
        coords.get("ankle_angle_r").setValue(state, ankle, False)
        model.assemble(state)
        model.realizePosition(state)
        for key, expected in (("knee_angle_r", q), ("knee_angle_r_beta", q), ("ankle_angle_r", ankle)):
            if abs(coords.get(key).getValue(state) - expected) > 1e-8:
                raise ValueError(f"Assembly changed {key}")
        yield [q, ankle]
        for body in BODIES:
            frame = model.getBodySet().get(body).findTransformBetween(state, model.getBodySet().get("femur_r"))
            yield [frame.p().get(i) for i in range(3)] + [frame.R().get(i, j) for j in range(3) for i in range(3)]


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("executable", type=Path)
    cli.add_argument("model", type=Path)
    args = cli.parse_args()
    payload = "".join(" ".join(map(str, row)) + "\n" for row in evaluate(args.model.resolve()))
    subprocess.run([args.executable.resolve()], input=payload, text=True, check=True, env=TOOL_ENV)
