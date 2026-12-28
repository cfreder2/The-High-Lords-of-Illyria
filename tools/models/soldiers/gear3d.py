"""What Tripo's gear gets wrong, put right as unit.py takes it up: a spear with the shaft of a fence post and the head of a mace,
a shield with a stone hand carved on its back and nothing to hold it by."""
import math

import bmesh
import bpy
import numpy as np
from mathutils import Vector


def _co(me):
    co = np.empty(len(me.vertices) * 3)
    me.vertices.foreach_get('co', co)
    return co.reshape(-1, 3)


def _put(me, co):
    me.vertices.foreach_set('co', co.reshape(-1))
    me.update()


def spear(me, long, shaft=0.018, head=0.42, wide=0.046, thick=0.013, socket=0.735, blade=0.828):
    """The delivered spear (standing, any size) made `long` metres: a round shaft `shaft` thick from its middle, and a leaf blade
    with its socket `head` long. socket, blade: where those begin in the delivered model, as shares of its length."""
    co = _co(me)
    lo, hi = co.min(0), co.max(0)
    f = (co[:, 2] - lo[2]) / (hi[2] - lo[2])
    low = f < 0.35                                      # (the shaft below the carving on it: its middle line)
    mid = (co[low, :2].min(0) + co[low, :2].max(0)) / 2
    d = co[:, :2] - mid
    r = np.maximum(np.linalg.norm(d, axis=1), 1e-9)
    broad = 0 if hi[0] - lo[0] >= hi[1] - lo[1] else 1
    out = np.empty_like(co)
    # The shaft, a little finer to its ends; the socket swells from it and narrows to the blade.
    on = f < blade
    R = shaft * (1.0 - 0.10 * np.abs(f / socket - 0.45))
    s = np.clip((f - socket) / (blade - socket), 0, 1)
    R = np.where(f < socket, R, shaft * (1.30 - 0.38 * s))
    ring = np.minimum(1.0, r / np.percentile(r[low], 40))
    out[on, :2] = (d / r[:, None] * (R * ring)[:, None])[on]
    # The blade: the head's own outline, narrowed, and beaten flat.
    b = ~on
    most = np.abs(d[b]).max(0)
    out[b, broad] = d[b, broad] / most[broad] * wide
    out[b, 1 - broad] = d[b, 1 - broad] / most[1 - broad] * thick
    out[:, 2] = np.where(f < socket, f / socket * (long - head), long - head + (f - socket) / (1 - socket) * head)
    _put(me, out)
    me.shade_smooth()


def plain_back(me, front, reach=0.62, board=None):
    """A shield (y up in its own mesh, its middle at 0) made round if it is nearly so, and what is carved on its back planed off to the board."""
    co = _co(me)
    dims = co.max(0) - co.min(0)
    D = int(np.argmin(dims))
    flat = [i for i in range(3) if i != D]
    if dims[flat].max() < 1.12 * dims[flat].min():
        for i in flat:
            co[:, i] *= dims[flat].max() / dims[i]
    r = np.hypot(co[:, flat[0]], co[:, flat[1]])
    R = r.max()
    ring = (r > 0.62 * R) & (r < 0.80 * R)
    back = np.percentile(co[ring, D] * front, 6)
    carved = (r < reach * R) & (co[:, D] * front < back)
    co[carved, D] = back * front
    _put(me, co)
    # What was the carving's picture is the board's: one plain spot of it, from between the middle and the rim.
    uv = me.uv_layers.active.data
    spot = next((uv[l].uv.copy() for f in me.polygons for l in f.loop_indices
                 if ring[me.loops[l].vertex_index] and f.normal[D] * front < -0.9 and abs(co[me.loops[l].vertex_index, D] * front - back) < 0.02 * R), None)
    if spot is not None:
        for f in me.polygons:
            if any(carved[v] for v in f.vertices):
                for l in f.loop_indices:
                    uv[l].uv = spot
    print('  shield: %d carved vertices planed off its back' % carved.sum(), flush=True)


def _plain_uv(ob, want):
    """The spot of the thing's own picture that is nearest to a colour, and even about it."""
    img = max((n.image for m in ob.data.materials if m for n in m.node_tree.nodes if n.type == 'TEX_IMAGE' and n.image
               and n.image.colorspace_settings.name == 'sRGB'), key=lambda i: i.size[0], default=None)
    if img is None:
        return (0.5, 0.5)
    w, h = img.size
    px = np.empty(w * h * 4, np.float32)
    img.pixels.foreach_get(px)
    px = px.reshape(h, w, 4)[..., :3]
    n = max(1, w // 128)
    px = px[:h // n * n, :w // n * n].reshape(h // n, n, w // n, n, 3)
    mean, dev = px.mean((1, 3)), px.std((1, 3)).sum(2)
    bad = np.linalg.norm(mean - np.array(want), axis=2) + 1.0 * dev
    bad[mean[..., 2] > 0.9 * mean[..., 0]] += 4       # (not the side's cloth, nor cold iron)
    bad[mean.sum(2) < 0.06] = 9                       # (the black between the islands)
    y, x = np.unravel_index(int(np.argmin(bad)), bad.shape)
    print('  straps coloured %s from the shield\'s picture' % np.round(mean[y, x], 2), flush=True)
    return ((x + 0.5) * n / w, (y + 0.5) * n / h)


def _tube(bm, rings, faces):
    rows = [[bm.verts.new(p) for p in ring] for ring in rings]
    for a, b in zip(rows, rows[1:]):
        for i in range(len(a)):
            j = (i + 1) % len(a)
            faces.append(bm.faces.new((a[i], a[j], b[j], b[i])))
    faces.append(bm.faces.new(rows[0][::-1]))
    faces.append(bm.faces.new(rows[-1]))


def straps(rig, ob, leather=(0.30, 0.19, 0.11)):
    """Two leather bands round the forearm and a bar in the fist, joined to the shield's mesh. Made last: they are round the arm, not through it."""
    a = rig.shield_arm
    along, out, up, thick = a['along'], a['out'], a['up'], a['thick']
    into = ob.matrix_world.inverted()
    uv = _plain_uv(ob, leather)
    bm = bmesh.new()
    bm.from_mesh(ob.data)
    layer = bm.loops.layers.uv.active
    faces = []
    slab = thick + 0.012                                  # the bands go this far out, into the board
    for t in (0.34, 0.74):
        c = a['elbow'] + along * (a['long'] * t)
        g = rig.sleeve_round(c, along, out, up)
        rings = []
        n = 12
        for k in range(n + 1):
            th = math.pi * k / n
            e = up * math.cos(th) - out * math.sin(th)     # from one side, round the inside of the arm, to the other
            p = c + up * (math.cos(th) * (g[0] + 0.007)) - out * (math.sin(th) * (g[1] + 0.007))
            rings.append((p, e))
        first, last = rings[0], rings[-1]
        rings = [(first[0] + out * slab, first[1])] + rings + [(last[0] + out * slab, last[1])]
        w = along * 0.021
        _tube(bm, [[into @ q for q in (p - w, p + w, p + w + e * 0.006, p - w + e * 0.006)] for p, e in rings], faces)
    # The bar: through the fist along the knuckles, its ends turned out to the board.
    kn = rig.knuckles('Left')
    line = (kn[0] - kn[3]).normalized()
    f = a['fist']
    deep = max(0.03, (a['elbow'] + out * slab - f).dot(out))
    half, r = 0.072, 0.012
    path = [f - line * half + out * deep, f - line * half, f + line * half, f + line * half + out * deep]
    side = line.cross(out).normalized()
    for p, q in zip(path, path[1:]):
        d = (q - p).normalized()
        u = side if abs(side.dot(d)) < 0.9 else up
        v = d.cross(u).normalized()
        _tube(bm, [[into @ (m + (u * math.cos(math.tau * k / 7) + v * math.sin(math.tau * k / 7)) * r) for k in range(7)] for m in (p - d * r * 0.7, q + d * r * 0.7)], faces)
    bmesh.ops.recalc_face_normals(bm, faces=faces)
    for face in faces:
        face.smooth = True
        if layer is not None:
            for l in face.loops:
                l[layer].uv = uv
    bm.to_mesh(ob.data)
    bm.free()
    ob.data.update()


__all__ = ['spear', 'plain_back', 'straps']
