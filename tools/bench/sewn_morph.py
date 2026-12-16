# SPDX-License-Identifier: AGPL-3.0-only
"""Pose-space layer for the contact-limited sewn surface."""
import ctypes as ct

import numpy as np
from sewn_surface import positions, project, triangles, unit


def load_morph(path):
    fun = ct.CDLL(str(path)).sewn_morph
    i, p, d = ct.c_int, ct.c_void_p, ct.c_double
    fun.argtypes = [i, p, i, p, p, d, d, d, p]
    fun.restype = i
    return fun


def chart(faces, count, transform):
    # Reconstruct the streamed panel order, before refinement. Interpolate
    # the periodic coordinate as a unit vector across the inner seam.
    tri = triangles(faces, count)
    if len(tri) % 280 or transform.shape[1] != count:
        raise ValueError("Expected four 35-row trouser panels")
    cols = len(tri) // 280
    cells = tri.reshape(-1, 2, 3).copy()
    panel, cell = np.divmod(np.arange(len(cells)), cols * 35)
    row, col = np.divmod(cell, cols)
    side = np.where(panel >= 2, 1, -1)
    front = np.where(panel % 2, 1, -1)
    flip = side * front < 0
    cells[flip] = cells[flip][:, :, [0, 2, 1]]
    # Triangles share either diagonal. Record the four unambiguous corners.
    diagonal = cells[:, 0, 0] == cells[:, 1, 0]
    ids = np.stack((cells[:, 0, 0], cells[:, 0, 1],
                    cells[:, 1, 2], cells[:, 1, 1]), axis=1)
    if not (np.array_equal(cells[:, 0, 2], np.where(diagonal, ids[:, 3], ids[:, 2]))
            and np.array_equal(cells[:, 1, 0], np.where(diagonal, ids[:, 0], ids[:, 1]))):
        raise ValueError("Unsupported panel winding")
    phase = (col[:, None] + [0, 1, 0, 1]) * front[:, None] * np.pi / cols
    data = np.full((count, 4), np.nan)
    data[ids, 0] = side[:, None]
    data[ids, 1] = row[:, None] + [0, 0, 1, 1]
    data[ids, 2] = np.cos(phase)
    data[ids, 3] = np.sin(phase)
    if not np.isfinite(data).all():
        raise ValueError("Missing panel vertices")
    return np.ascontiguousarray(transform @ data, dtype="d")


def evaluate(fun, uv, guides, joints, start=72., end=153., strength=1.):
    """Joints ordered left/right, hip/knee/ankle. Positions use metres."""
    uv, guides, joints = [np.ascontiguousarray(v, dtype="d") for v in (uv, guides, joints)]
    if (uv.ndim != 2 or uv.shape[1] != 4 or guides.ndim != 2 or guides.shape[1] != 7
            or joints.shape != (2, 3, 3) or not all(np.isfinite(v).all() for v in (uv, guides, joints))):
        raise ValueError("Invalid pose, chart or fold guides")
    bones = np.diff(joints, axis=1)
    if (np.linalg.norm(bones, axis=2) < 1.e-8).any():
        raise ValueError("Zero length leg segment")
    a, b = unit(bones.reshape(-1, 3)).reshape(2, 2, 3).transpose(1, 0, 2)
    angles = np.degrees(np.arccos(np.clip(np.sum(a * b, axis=1), -1, 1)))
    return _sample(fun, uv, guides, angles, start, end, strength)


def _sample(fun, uv, guides, angles, start, end, strength):
    out = np.empty((len(uv), 3))
    if fun(len(uv), uv.ctypes.data, len(guides), guides.ctypes.data, angles.ctypes.data,
           start, end, strength, out.ctypes.data):
        raise ValueError("Invalid fold or driver")
    return out


def sculpt(kernel, op, layers, effect, prepare, steps=8, correction=None):
    x, n, faces, tags, ridges, field = layers[2]
    x = positions(x)
    w, offset, _ = effect.T
    if not w.any():
        return layers
    # Relax short ripples on the underlying garment before applying relief.
    smooth = x
    for _ in range(50):
        smooth = op @ smooth
    broad = n
    for _ in range(16):
        broad = op @ broad
    broad = unit(broad)
    change = smooth - x
    change += broad * np.clip(-np.sum(change * broad, axis=1), 0, .008)[:, None]
    goal = x + .82 * w[:, None] * change + offset[:, None] * broad
    if correction is not None:
        goal += positions(correction)
    obstacles = [(v[0], v[2]) for v in (layers[1], layers[0], *layers[3:])]
    q = x
    for i in range(steps):
        delta = (goal - q) / (steps - i)
        relax = q - x
        for _ in range(6):
            relax = op @ relax
        target = q + delta + .78 * w[:, None] * (relax - (q - x))
        if i >= steps - 2:
            for _ in range(7):
                target = target + .68 * w[:, None] * (op @ target - target)
        _, weights, _ = project(kernel, q, target, faces, obstacles, op)
        for _ in range(9):
            weights = np.minimum(weights, op @ weights)
        q = q + weights[:, None] * (target - q)
    # Redistribute steep displacement gradients from a blocked vertex
    # to the free side, checking the complete motion again each time.
    for _ in range(4):
        soft = q
        for _ in range(5):
            soft = op @ soft
        target = q + .82 * w[:, None] * (soft - q)
        q, _, _ = project(kernel, q, target, faces, obstacles, op)
    normals = prepare(q, faces, 0, -1)[1]
    for _ in range(3):
        normals = unit(.18 * normals + .82 * (op @ normals))
    result = list(layers)
    result[2] = q, np.ascontiguousarray(normals, dtype="f"), faces, tags, ridges, field
    return result


def cuff_target(x, uv, joints, effect, radius=.079, lift=.010, amount=.26):
    """Pose-local hem ellipse. Radius and lift in metres, amount in [0,1]."""
    x = positions(x)
    joints = np.asarray(joints, dtype="d")
    if joints.shape != (2, 3, 3) or not np.isfinite(joints).all():
        raise ValueError("Expected two hip, knee and ankle triplets")
    if not (0 < radius < .3 and -.1 <= lift <= .2 and 0 <= amount <= 1):
        raise ValueError("Invalid cuff dimensions")
    side, row, c, s = uv.T
    i = (side > 0).astype(int)
    shin = unit(joints[:, 1] - joints[:, 2])
    lateral = joints[1, 0] - joints[0, 0]
    vertical = np.array([0., 0., 1.])
    lateral -= vertical * lateral[2]
    if np.linalg.norm(lateral) < 1.e-6:
        raise ValueError("Degenerate hip axis")
    lateral = lateral / np.linalg.norm(lateral)
    forward = np.cross(vertical, lateral)
    centre = joints[:, 2] + shin * .033 + lift * vertical + .015 * forward
    r = np.clip((row - 25.) / 10., 0, 1)
    w = effect[:, 0] * amount * r * r * (3 - 2 * r)
    u = np.arctan2(s, c)
    outward = side[:, None] * lateral
    rim = np.cos(u)[:, None] * outward + np.sin(u)[:, None] * (1.07 * forward - .18 * vertical)
    target = centre[i] + (35. - row[:, None]) * .026 * shin[i] + radius * rim
    delta = (target - x) * w[:, None]
    # Follow the ankle as the heel lifts. Ease out the excess drop
    # over the instep through the last six rows of the pattern.
    hem = np.clip((row - 29.) / 6., 0, 1)
    ank = joints[i, 2, 2]
    rest = ank + .010 + .012 * np.cos(u) - .009 * np.sin(u)
    rise = np.clip(rest - x[:, 2] - delta[:, 2], 0, .079)
    # Distribute the turn over a continuous patch of cloth. A lift on
    # the rim alone rolls the free edge back onto the adjacent row.
    ankle_rel = x - joints[i, 2]
    reach_f = ankle_rel @ forward
    toe = np.clip((reach_f - .045) / .12, 0, 1)
    toe = toe * toe * (3 - 2 * toe)
    near = np.clip((row - 25.) / 6., 0, 1)
    near = near * near * (3 - 2 * near)
    low = np.clip((.110 - ankle_rel[:, 2]) / .135, 0, 1)
    ease = near * low * low * (3 - 2 * low)
    gain = effect[:, 0] * min(amount / .26, 1.)
    delta += (gain * toe * ease)[:, None] * (.045 * vertical - .068 * forward)
    delta[:, 2] += gain * (1. - toe) * hem * (2 - hem) * rise
    # Tailor the lateral ease around the outside of a flexed knee.
    centreline = joints[i, 1] + np.clip((row - 21.) / 14., 0, 1)[:, None] * (
        joints[i, 2] - joints[i, 1]
    )
    reach = np.sum((x - centreline) * outward, axis=1)
    side_ease = np.exp(-.5 * ((row - 24.) / 5.) ** 2)
    take_in = np.clip(reach - .085, 0, .065) * side_ease * effect[:, 0]
    return delta - .60 * (amount / .26) * take_in[:, None] * outward


def shade(path, op, layers, chart, effect, guides):
    """Apply the same panel guides to the Lines renderer's stroke slots."""
    fun = ct.CDLL(str(path)).sewn_morph_ink
    i, p = ct.c_int, ct.c_void_p
    fun.argtypes = [i, p, p, i, p, i, p, p]
    fun.restype = i
    x, n, f, tags, ridges, field = layers[2]
    uv, effect, guides = [np.ascontiguousarray(v, dtype="d") for v in (chart, effect, guides)]
    if (uv.shape != (len(x), 4) or effect.shape != (len(x), 3) or guides.ndim != 2 or guides.shape[1] != 7
            or not all(np.isfinite(v).all() for v in (uv, effect, guides))):
        raise ValueError("Invalid stroke inputs")
    tri = triangles(f, len(x))
    paint = np.zeros((len(f), 37), np.float32)
    paint[:, :10] = f[:, :10]
    paint[:, 4:10:2] = 1.
    if fun(len(x), uv.ctypes.data, effect.ctypes.data, len(guides), guides.ctypes.data,
           len(f), tri.ctypes.data, paint.ctypes.data):
        raise ValueError("Invalid guide or face for shading")
    smooth = n
    for _ in range(56):
        smooth = op @ smooth
    face = unit(.82 * unit(smooth) + .18 * n)
    result = list(layers)
    result[2] = x, face, paint, tags, ridges, field
    return result


def draw_kernel(path):
    fun = ct.CDLL(str(path)).draw_trousers
    i, p = ct.c_int, ct.c_void_p
    fun.argtypes = [i, i, p, p, p, p, i, p]
    fun.restype = None
    return fun


def render_morph(path, kernel, style, raw_faces, layers, joints, guides, prepare, exposure, strength=1.):
    """Run after fair_surface. Input layers and the physical state stay unchanged."""
    op = style.leg.avg
    uv = chart(raw_faces, style.leg.transform.shape[1], style.leg.transform)
    effect = evaluate(load_morph(path), uv, guides, joints, strength=strength)
    correction = cuff_target(layers[2][0], uv, joints, effect)
    updated = sculpt(kernel, op, layers, effect, prepare, steps=10, correction=correction)
    result = shade(path, op, updated, uv, effect, guides)
    x, n, f, _, ridges, field = result[2]
    light = np.asarray(exposure(updated), dtype="d")
    if light.shape != (len(x),) or not np.isfinite(light).all():
        raise ValueError("Expected per-vertex visibility")
    result[2] = x, n, f, light, ridges, field
    return result


def graded_folds(fun, uv, stages, joints, strength=1., *, anchored=False):
    """Move the same fold across a panel, independently for each knee.

    The light/dark accents have their own exposure. Do not fade the entire
    drawing to zero when the collision-limited adjustment is at rest.
    """
    stages = np.asarray(stages, dtype="d")
    if stages.ndim != 3 or stages.shape[0] != 3 or stages.shape[2] != 7:
        raise ValueError("Expected matched standing, half and deep fold guides")
    if not np.isfinite(stages).all() or not (stages[:,:,5] > 0).all():
        raise ValueError("Bad fold guide")
    if ((stages[:,:,6].min(0) < 0) & (stages[:,:,6].max(0) > 0)).any():
        raise ValueError("Ridges and valleys must keep their orientation")
    # Use the same angle convention as the native displacement kernel.
    joints = np.asarray(joints, dtype="d")
    if joints.shape != (2,3,3) or not np.isfinite(joints).all():
        raise ValueError("Expected two hip, knee and ankle triplets")
    uv = np.ascontiguousarray(uv, dtype="d")
    if uv.ndim != 2 or uv.shape[1] != 4 or not np.isfinite(uv).all():
        raise ValueError("Invalid panel coordinates")
    bones = np.diff(joints, axis=1).reshape(-1,3)
    if (np.linalg.norm(bones, axis=1)<1.e-8).any():
        raise ValueError("Zero length leg segment")
    bones = unit(bones).reshape(2,2,3)
    bend = np.degrees(np.arccos(np.clip(np.sum(bones[:,0]*bones[:,1], axis=1), -1, 1)))
    def ease(t):
        t = np.clip(t, 0., 1.)
        return t*t*(3.-2.*t)

    surface = np.empty((len(uv),3))
    ink = np.empty_like(surface)
    cuff = np.empty_like(surface)
    guides = []
    for side, angle in enumerate(bend):
        mask = (uv[:,0] > 0) == side
        mid = ease((angle-42.)/54.)
        deep = ease((angle-96.)/57.)
        pattern = (1.-mid)*stages[0] + (mid-deep)*stages[1] + deep*stages[2]
        guides.append(pattern)
        # Unit envelope for a resting leg too. Real flexion controls the
        # corresponding guide positions, relief and hem response instead.
        if not mask.any():
            continue
        if anchored:
            # Mix heights at the same material point. Interpolating endpoints
            # would drag a drawn crease across the leg as the joint turns.
            blend = (1.-mid, mid-deep, deep)
            base = sum(
                fraction * _sample(fun, uv[mask], np.ascontiguousarray(stage), np.ones(2), 0., 1., strength)
                for fraction, stage in zip(blend, stages) if fraction > 0
            )
        else:
            base = _sample(fun,uv[mask],np.ascontiguousarray(pattern),np.ones(2),0.,1.,strength)
        ink[mask] = base
        surface[mask] = base
        surface[mask,0] *= .31 + .69*ease((angle-54.)/99.)
        cuff[mask] = base
        cuff[mask,0] *= .16 + .84*ease((angle-55.)/98.)
    return surface, cuff, ink, guides


def shade_pair(path, op, layers, chart, ink, patterns):
    out = shade(path, op, layers, chart, ink, patterns[0])
    other = shade(path, op, layers, chart, ink, patterns[1])
    faces = out[2][2]
    right = chart[faces[:, :3].astype(int), 0].mean(1) > 0
    faces[right] = other[2][2][right]
    # Carry the material-space side seam and hem in unused UV fields.
    points = chart[faces[:, :3].astype(int)]
    faces[:, 4:10:2] = points[:, :, 1]
    faces[:, 5:10:2] = points[:, :, 3]
    return out


def relief_surface(kernel, op, layers, effect, prepare, correction=None):
    """Raise paired ridges after fitting the broad silhouette.

    Limit the new motion against the fitted garment, body and jacket.
    Keep the accepted, signed relief in metres for the material pass.
    """
    base = effect.copy()
    base[:, 1:] = 0
    base[:, 0] = np.sqrt(np.clip(base[:, 0], 0, 1))
    fitted = sculpt(kernel, op, layers, base, prepare, steps=10, correction=correction)
    x, n, faces, tags, ridges, field = fitted[2]
    x = positions(x)
    broad = n
    for _ in range(6):
        broad = op @ broad
    broad = unit(broad)
    # A bent sheet needs room for a crest on the free side, even where
    # the valley runs into a collider. Saturate overlapping amplitudes.
    _, offset, valley = effect.T
    # Narrow the compressed core and keep a broader shoulder on both sides.
    height = .014 * np.tanh((2.72 * offset + .63 * valley) / .014)
    height = .7 * height + .3 * (op @ height)
    target = x + height[:, None] * broad
    obstacles = [(v[0], v[2]) for v in (layers[1], layers[0], *layers[3:])]
    q = x
    for remaining in (3, 2, 1):
        goal = q + (target - q) / remaining
        _, weights, _ = project(kernel, q, goal, faces, obstacles, op)
        for _ in range(4):
            weights = np.minimum(weights, op @ weights)
        q = q + weights[:, None] * (goal - q)
    normals = prepare(q, faces, 0, -1)[1]
    normal = unit(.44 * normals + .56 * (op @ normals))
    updated = list(fitted)
    updated[2] = q, normal, faces, tags, ridges, field
    return updated, np.sum((q-x)*broad, axis=1)


def relief_material(op, layers, uv, accepted):
    """No stroke guides. Derive a trough and a crest from the final mesh."""
    x, n, f, tags, ridges, field = layers[2]
    tri = triangles(f, len(x))
    # Remove the large-scale curvature (especially the cylinder of the shin).
    # All fields below are measured after contacts have limited the displacement.
    wide = n
    smooth = accepted
    for _ in range(13):
        wide = op @ wide
        smooth = op @ smooth
    wide = unit(wide)
    bend = (smooth - accepted) * 1000.
    depth = np.clip(-accepted * 1000., 0, 15)
    hill = np.clip(accepted * 1000., 0, 15)
    trough = .52 * depth + .48 * np.maximum(bend, 0)
    crest = .36 * hill + .64 * np.maximum(-bend, 0)
    # Detect the bottom along the transverse axis of the depression.
    # A finite difference on each material axis is independent of the camera.
    row, c, s = uv[:,1:].T
    i,j = op.nonzero()
    u = np.arctan2(s[j]*c[i]-c[j]*s[i],c[j]*c[i]+s[j]*s[i]) * (8/np.pi)
    v = row[j]-row[i]
    length = np.maximum(1.e-6, u*u+v*v)
    z = (accepted[j]-accepted[i])*1000/length
    slope = np.stack([np.bincount(i, z*d, minlength=len(x)) for d in (u,v)],1)
    slope /= np.maximum(1, np.bincount(i,minlength=len(x)))[:,None]
    slope = .55*slope + .45*(op @ slope)
    paint = np.zeros((len(f), 37), np.float32)
    paint[:, :4] = f[:, :4]
    paint[:, 4:10:2] = uv[tri, 1]
    paint[:, 5:10:2] = uv[tri, 3]
    paint[:, 10] = -2
    paint[:, 11:14] = trough[tri]
    paint[:, 14:17] = crest[tri]
    paint[:, 17:20] = slope[tri,0]
    paint[:, 20:23] = slope[tri,1]
    normal = unit(.58*n + .42*wide)
    out = list(layers)
    out[2] = x, normal, paint, tags, ridges, field
    return out
