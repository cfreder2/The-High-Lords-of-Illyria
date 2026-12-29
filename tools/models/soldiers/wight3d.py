"""The wight's body, made out of the long-haired warrior's: starved to the bone, drowned pale, his hair lank and wet, his
kilt rotted. The skeleton and the weights stay as they are, so every clip a soldier has fits him.

    $BPY -I tools/models/soldiers/wight3d.py [--work WORK] [--look OUT_DIR]     -> WORK/models/wight.blend, wight_color.png

After it: unit.py build wight, export3d.py wight, export3d_atlas.py wight. --look: also a picture from four sides."""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy  # noqa: E402  (first: bmesh comes with it)
import bmesh  # noqa: E402
import numpy as np  # noqa: E402
from mathutils import Matrix, Vector  # noqa: E402

SRC = 'muscular_warrior_38b4a9e1'
SIZE = 2048


def arg(name, default=None):
    return sys.argv[sys.argv.index(name) + 1] if name in sys.argv else default


WORK = os.path.expanduser(arg('--work') or os.environ.get('TRIPO_WORK') or '~/Downloads/tripo_work')


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def noise(P, cell, seed):
    """Value noise of points in space, 0 to 1."""
    q = np.asarray(P, float) / cell
    i = np.floor(q).astype(np.int64)
    f = q - i
    f = f * f * (3 - 2 * f)
    out = np.zeros(len(q))
    for dx in (0, 1):
        for dy in (0, 1):
            for dz in (0, 1):
                h = ((i[:, 0] + dx) * 73856093) ^ ((i[:, 1] + dy) * 19349663) ^ ((i[:, 2] + dz) * 83492791) ^ (seed * 2654435761 & 0x7FFFFFFF)
                h = (h ^ (h >> 13)) * 1274126177 & 0x7FFFFFFF
                w = (f[:, 0] if dx else 1 - f[:, 0]) * (f[:, 1] if dy else 1 - f[:, 1]) * (f[:, 2] if dz else 1 - f[:, 2])
                out += w * ((h ^ (h >> 16)) % 65536) / 65535.0
    return out


def fbm(P, cell, seed):
    return (noise(P, cell, seed) + noise(P, cell / 2, seed + 1) / 2 + noise(P, cell / 4, seed + 2) / 4) / 1.75


def blur(a, n):
    for axis in (0, 1):
        c = np.cumsum(np.pad(a, [(n + 1, n) if k == axis else (0, 0) for k in (0, 1)]), axis)
        a = (np.take(c, range(2 * n + 1, c.shape[axis]), axis) - np.take(c, range(0, c.shape[axis] - 2 * n - 1), axis)) / (2 * n + 1)
    return a


# How far a limb is drawn in to its bone, in its middle and at its ends (the joints stay knobs).
THIN = {'Arm': (0.50, 0.74), 'ForeArm': (0.52, 0.74), 'UpLeg': (0.56, 0.78), 'Leg': (0.62, 0.86), 'Hand': (0.84, 0.84), 'Neck': (0.62, 0.70)}


def ribs(P, lo, hi, trunk):
    """The dark between his ribs, 0 to 1, at places of his own height (0 to 1) and breadth, on his trunk alone."""
    z = (P[:, 2] - lo) / (hi - lo)
    side = np.abs(P[:, 1])
    slope = z * 1.0 + side * 0.50 + 0.006 * noise(P, 0.045, 31)                              # each rib falls away from the breastbone
    wave = (0.5 + 0.5 * np.cos(slope * 2 * math.pi / 0.0235)) ** 1.8 * (0.55 + 0.6 * noise(P, 0.05, 33))
    where = smooth(0.625, 0.655, z) * (1 - smooth(0.775, 0.80, z)) * smooth(0.006, 0.02, side)
    return wave * where * smooth(0.55, 0.95, trunk)


def main():
    bpy.ops.wm.open_mainfile(filepath=os.path.join(WORK, 'models', SRC + '.blend'))
    body = next(o for o in bpy.data.objects if o.type == 'MESH')
    arm = next(o for o in bpy.data.objects if o.type == 'ARMATURE')
    me = body.data
    n = len(me.vertices)
    co = np.empty(n * 3)
    me.vertices.foreach_get('co', co)
    M = np.array(body.matrix_world)
    P = co.reshape(n, 3) @ M[:3, :3].T + M[:3, 3]              # facing +x, z up, about a metre tall
    lo, hi = P[:, 2].min(), P[:, 2].max()
    names = {g.index: g.name.split(':')[-1] for g in body.vertex_groups}
    W = {}
    for v in me.vertices:
        for g in v.groups:
            W.setdefault(names[g.group], []).append((v.index, g.weight))
    A = np.array(arm.matrix_world)
    joint = {b.name.split(':')[-1]: (A[:3, :3] @ np.array(b.head_local) + A[:3, 3], A[:3, :3] @ np.array(b.tail_local) + A[:3, 3]) for b in arm.data.bones}

    trunk = np.zeros(n)
    for b in ('Hips', 'Spine', 'Spine1', 'Spine2', 'LeftShoulder', 'RightShoulder'):
        for i, w in W.get(b, []):
            trunk[i] += w * (0.7 if 'Shoulder' in b else 1)

    # What each corner of it is, by the picture: cloth (the key's blue), hair, skin, leather.
    im = next(i for i in bpy.data.images if i.name == 'Diffuse Texture')
    nodes = body.data.materials[0].node_tree.nodes
    base = next(x for x in nodes if x.type == 'BSDF_PRINCIPLED').inputs['Base Color'].links[0].from_node
    while base.type != 'TEX_IMAGE':
        base = next(i for i in base.inputs if i.is_linked).links[0].from_node
    im = base.image
    im.scale(SIZE, SIZE)
    px = np.empty(SIZE * SIZE * 4, np.float32)
    im.pixels.foreach_get(px)
    px = px.reshape(SIZE, SIZE, 4)
    rgb = px[:, :, :3].astype(float)
    top, low = rgb.max(2), rgb.min(2)
    cloth = (rgb[:, :, 2] > rgb[:, :, 0] * 1.5) & (rgb[:, :, 2] > rgb[:, :, 1] * 1.4) & (top > 0.12)
    uv = np.empty(len(me.loops) * 2)
    me.uv_layers.active.data.foreach_get('uv', uv)
    uv = uv.reshape(-1, 2)
    me.calc_loop_triangles()
    tv = np.array([t.vertices[:] for t in me.loop_triangles])
    tl = np.array([t.loops[:] for t in me.loop_triangles])

    # Every point of the picture's place on his body (as delivered).
    where = np.full((SIZE, SIZE, 4), np.nan)
    P4 = np.column_stack([P, trunk])
    for t in range(len(tv)):
        q = uv[tl[t]] * SIZE - 0.5
        x0, y0 = np.floor(q.min(0)).astype(int) - 1
        x1, y1 = np.ceil(q.max(0)).astype(int) + 1
        x0, y0, x1, y1 = max(x0, 0), max(y0, 0), min(x1, SIZE - 1), min(y1, SIZE - 1)
        if x1 < x0 or y1 < y0:
            continue
        X, Y = np.meshgrid(np.arange(x0, x1 + 1), np.arange(y0, y1 + 1))
        a, b, c = q
        d = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1])
        if abs(d) < 1e-9:
            continue
        u = ((b[1] - c[1]) * (X - c[0]) + (c[0] - b[0]) * (Y - c[1])) / d
        v = ((c[1] - a[1]) * (X - c[0]) + (a[0] - c[0]) * (Y - c[1])) / d
        w = 1 - u - v
        ok = (u > -0.35) & (v > -0.35) & (w > -0.35) & (np.isnan(where[Y, X, 0]) | ((u >= 0) & (v >= 0) & (w >= 0)))
        where[Y[ok], X[ok]] = u[ok][:, None] * P4[tv[t][0]] + v[ok][:, None] * P4[tv[t][1]] + w[ok][:, None] * P4[tv[t][2]]
    seen = ~np.isnan(where[:, :, 0])
    at, onTrunk = where[seen][:, :3], where[seen][:, 3]
    z = (at[:, 2] - lo) / (hi - lo)
    hipz = (joint['Hips'][0][2] - lo) / (hi - lo)

    # --- the picture
    c = rgb[seen]
    lum = c @ np.array([0.30, 0.59, 0.11])
    sat = (c.max(1) - c.min(1)) / np.maximum(c.max(1), 1e-3)
    isCloth = cloth[seen] | ((z > hipz - 0.20) & (z < hipz + 0.055) & (np.abs(at[:, 1]) < 0.17) & (sat < 0.25))
    hair = (~isCloth) & (z > 0.70) & (lum < 0.30) & ((at[:, 0] < 0.035) | (z > 0.955) | (np.abs(at[:, 1]) > 0.05)) & (np.abs(at[:, 1]) < 0.135)
    # (What is hair if most about it is: its light streaks too, which by their own colour are skin.)
    page, there = np.zeros((SIZE, SIZE)), seen.astype(float)
    page[seen] = hair
    for _ in range(2):
        about = blur(page, 7) / np.maximum(blur(there, 7), 1e-6)
        page = np.where(there > 0, about > 0.40, 0).astype(float)
    hair = (page[seen] > 0.5) & (~isCloth) & (z > 0.70) & ((at[:, 0] < 0.045) | (z > 0.955))
    boots = z < 0.215
    cuffs = (np.abs(at[:, 1]) > 0.17) & (lum < 0.24) & (z < 0.68)
    skin = ~(isCloth | hair | boots | cuffs)
    big, fine = fbm(at, 0.09, 3), fbm(at, 0.018, 9)
    vein = 1 - smooth(0.0, 0.055, np.abs(noise(at, 0.05, 21) + 0.35 * noise(at, 0.021, 22) - 0.67))
    out = np.empty_like(c)
    # Skin: the blue-grey of a man a year in cold water, greener where it has gone, black at the ends of him.
    lit = np.clip(0.30 + 0.62 * np.clip(lum, 0.16, 0.8), 0, 1)[:, None]
    pale, gone, black = np.array([0.66, 0.74, 0.74]), np.array([0.40, 0.50, 0.42]), np.array([0.10, 0.12, 0.13])
    s = pale * (1 - smooth(0.46, 0.68, big)[:, None]) + gone * smooth(0.46, 0.68, big)[:, None]
    s = s * lit * 1.25 * (0.84 + 0.32 * fine[:, None])
    s = s * (1 - 0.42 * vein[:, None] * np.array([1.0, 0.86, 0.72]))
    s = s * (1 - 0.60 * ribs(at, lo, hi, onTrunk)[:, None])
    reach = np.linalg.norm(at - np.where(at[:, 1:2] > 0, joint['LeftForeArm'][1], joint['RightForeArm'][1]), axis=1)
    hands = smooth(0.0, 0.11, reach) * (np.abs(at[:, 1]) > 0.19) * (z < 0.56)
    s = s * (1 - 0.8 * hands[:, None]) + black * 0.8 * hands[:, None]
    out[:] = s
    out[hair] = (np.array([0.055, 0.070, 0.060]) * (0.6 + 1.5 * np.minimum(lum, 0.5)[:, None]) * (0.7 + 0.6 * fine[:, None]))[hair]
    # Cloth: whatever its colour was, mud and weed now.
    k = np.clip(0.55 + 1.3 * lum, 0, 1.2)[:, None]
    rag = np.array([0.44, 0.38, 0.29]) * (1 - big[:, None]) + np.array([0.25, 0.33, 0.21]) * big[:, None]
    out[isCloth] = (rag * k * (0.6 + 0.9 * fine[:, None]) * (0.55 + 0.45 * smooth(hipz - 0.22, hipz + 0.02, z))[:, None])[isCloth]
    old = (c * 0.42 + np.array([0.05, 0.07, 0.05]) * 0.8) * (0.6 + 0.8 * fine[:, None])
    out[boots | cuffs] = old[boots | cuffs]
    # His eyes: black pits with a cold light far back in them, and the hollows of his cheeks.
    head = joint['Head'][0]
    front = at[:, 0] > head[0] + 0.02
    for sgn in (-1, 1):
        d = np.hypot((at[:, 1] - EYE[1] * sgn) / 1.15, at[:, 2] - lo - EYE[0] * (hi - lo))
        pit = (1 - smooth(0.007, 0.0165, d)) * front
        out = out * (1 - 0.94 * pit[:, None])
        glow = (1 - smooth(0.0032, 0.0058, d)) * front
        out = out * (1 - glow[:, None]) + np.array([0.86, 1.0, 0.96]) * glow[:, None]
        cheek = np.hypot((at[:, 1] - 0.0235 * sgn) / 0.9, (at[:, 2] - lo - (EYE[0] - 0.034) * (hi - lo)) / 1.5)
        out = out * (1 - 0.6 * (1 - smooth(0.004, 0.017, cheek))[:, None] * front[:, None])
    mouth = np.hypot(at[:, 1] / 2.6, at[:, 2] - lo - (EYE[0] - 0.047) * (hi - lo))
    out = out * (1 - 0.8 * (1 - smooth(0.002, 0.0055, mouth))[:, None] * front[:, None])
    rgb[seen] = np.clip(out, 0, 1)
    px[:, :, :3] = rgb
    new = bpy.data.images.new('wight_color', SIZE, SIZE)
    new.pixels.foreach_set(px.ravel())
    new.filepath_raw = os.path.join(WORK, 'models', 'wight_color.png')
    new.file_format = 'PNG'
    new.save()
    base.image = new

    # A clear piece of his skin, for what he has to be given.
    clear = np.zeros((SIZE, SIZE))
    clear[seen] = skin & (out.sum(1) > 0.75) & (z < 0.62)
    box = np.cumsum(np.cumsum(np.pad(clear, ((1, 0), (1, 0))), 0), 1)
    for side in (160, 120, 80, 48, 24):
        full = box[side:, side:] - box[:-side, side:] - box[side:, :-side] + box[:-side, :-side]
        if full.max() > side * side * 0.985:
            break
    y, x = np.unravel_index(np.argmax(full), full.shape)
    patch = (x / SIZE, y / SIZE, side / SIZE)
    print('skin from', x, y, side)

    # --- the body
    Q = P.copy()
    for limb, (mid, end) in THIN.items():
        for side in ('Left', 'Right') if limb != 'Neck' else ('',):
            a, b = joint[side + limb]
            axis = (b - a) / np.linalg.norm(b - a)
            idx = np.array([i for i, _ in W.get(side + limb, [])], int)
            w = np.array([x for _, x in W.get(side + limb, [])])
            t = (P[idx] - a) @ axis / np.linalg.norm(b - a)
            foot = a + np.clip(t, 0, 1)[:, None] * (b - a)
            r = P[idx] - foot
            r -= (r @ axis)[:, None] * axis
            keep = end + (mid - end) * np.sin(np.pi * np.clip(t, 0, 1)) ** 0.8
            if limb in ('UpLeg', 'Leg'):                       # the boots keep their shape, and the kilt hangs as wide
                h = (P[idx, 2] - lo) / (hi - lo)
                keep = np.where(h < 0.2, 0.92, keep)
            Q[idx] -= r * ((1 - keep) * w)[:, None]
    zz = (P[:, 2] - lo) / (hi - lo)
    spine0 = joint['Spine1'][0][0]
    spine = np.array([joint['Spine1'][0][0], 0.0])
    belly = np.exp(-((zz - (hipz + 0.075)) / 0.045) ** 2)
    chest = smooth(hipz + 0.05, 0.70, zz)
    skinny = trunk * smooth(hipz - 0.02, hipz + 0.05, zz)
    girdle = np.exp(-((zz - (hipz + 0.035)) / 0.05) ** 2) * (np.abs(P[:, 1]) < 0.15) * trunk
    Q[:, 1] -= Q[:, 1] * 0.13 * girdle
    Q[:, 0] -= (Q[:, 0] - spine0) * 0.20 * girdle
    Q[:, 1] -= Q[:, 1] * skinny * (0.17 * chest + 0.36 * belly)
    ahead = np.maximum(P[:, 0] - spine[0], 0)
    Q[:, 0] -= ahead * skinny * (0.20 * chest + 0.62 * belly)
    N = np.empty(n * 3)
    me.vertices.foreach_get('normal', N)
    N = N.reshape(n, 3) @ (M[:3, :3] / np.linalg.norm(M[:3, 0])).T
    Q -= N * (ribs(P, lo, hi, trunk) * 0.0050 * skinny)[:, None]
    # His fingers end in long nails.
    for side in ('Left', 'Right'):
        for f in ('Index', 'Middle', 'Ring', 'Pinky', 'Thumb'):
            key = side + 'Hand' + f + '3'
            if key not in W:
                continue
            a, b = joint[key]
            axis = (b - a) / np.linalg.norm(b - a)
            idx = np.array([i for i, _ in W[key]], int)
            w = np.array([x for _, x in W[key]])
            t = np.maximum((P[idx] - a) @ axis, 0)
            r = P[idx] - a - ((P[idx] - a) @ axis)[:, None] * axis
            far = t / max(t.max(), 1e-6)
            Q[idx] += axis * (t * (0.5 if f == 'Thumb' else 1.5 if side == 'Left' else 0.45) * w)[:, None] - r * (0.8 * far * w)[:, None]
    # His cheeks fallen in.
    hd = np.zeros(n)
    for i, w in W.get('Head', []):
        hd[i] = w
    fall = np.exp(-((zz - (EYE[0] - 0.034)) / 0.014) ** 2) * hd * (P[:, 0] > head[0] + 0.01) * smooth(0.012, 0.03, np.abs(P[:, 1])) * (np.abs(P[:, 1]) < 0.05)
    Q[:, 1] -= Q[:, 1] * 0.30 * fall

    # The kilt's hem in rags: its faces below a torn line are gone, and what is left hangs longer.
    vcloth = np.zeros(n, bool)
    ij = np.clip((uv * SIZE).astype(int), 0, SIZE - 1)
    lv = np.empty(len(me.loops), int)
    me.loops.foreach_get('vertex_index', lv)
    vcloth[lv[cloth[ij[:, 1], ij[:, 0]]]] = True
    hem = P[vcloth, 2].min()
    waist = P[vcloth, 2].max()
    hang = np.clip((waist - P[:, 2]) / (waist - hem), 0, 1) * vcloth
    Q[:, 2] -= hang ** 1.5 * 0.075
    rough = 0.5 + 0.5 * np.sin(np.arctan2(P[:, 1], P[:, 0] - spine[0]) * 11 + 3 * noise(P * [1, 1, 0.2], 0.05, 5))
    torn = vcloth & (hang > 0.52 + 0.46 * (0.55 * rough + 0.45 * noise(P * [1, 1, 0.3], 0.03, 7)))
    I = np.linalg.inv(M)
    me.vertices.foreach_set('co', (Q @ I[:3, :3].T + I[:3, 3]).ravel())
    bm = bmesh.new()
    bm.from_mesh(me)
    bm.faces.ensure_lookup_table()
    dead = [f for f in bm.faces if sum(torn[v.index] for v in f.verts) >= 2]
    print('torn', len(dead), 'of', len(bm.faces))
    bmesh.ops.delete(bm, geom=dead, context='FACES')
    thighs(bm, body, joint, P, Q, I, patch)
    bm.to_mesh(me)
    bm.free()
    me.update()
    body.name = body.name.replace(SRC.split('_')[-1], 'wight')
    out_ = os.path.join(WORK, 'models', 'wight.blend')
    bpy.ops.wm.save_as_mainfile(filepath=out_, compress=True)
    print('wrote', out_)
    if arg('--look'):
        look(arg('--look'), body)


def thighs(bm, body, joint, P, Q, I, patch):
    """His thighs, of which he came with nothing above the hem: seen now through the rags. `patch`: a clear piece of his skin in the
    picture (its corner and its side, of the whole)."""
    layer, uvs = bm.verts.layers.deform.verify(), bm.loops.layers.uv.active
    groups = {g.name.split(':')[-1]: g.index for g in body.vertex_groups}
    around = 12
    for side, sign in (('Left', 1), ('Right', -1)):
        knee, hip = joint[side + 'Leg'][0], joint[side + 'UpLeg'][0]
        own = Q[(P[:, 1] * sign > 0) & (np.abs(P[:, 1]) < 0.16) & (P[:, 2] > 0.27) & (P[:, 2] < 0.30)]  # (bare shin, below the hem)
        mid, wide = np.median(own, 0), (np.percentile(own, 92, 0) - np.percentile(own, 8, 0)) / 2
        rings = []
        for k, up in enumerate((0.0, 0.25, 0.5, 0.75, 1.0)):
            c = np.array([mid[0], mid[1], 0.295]) * (1 - up) + np.array([hip[0], hip[1], hip[2] - 0.01]) * up
            r = wide[:2] * (0.96 + 0.22 * math.sin(up * 2.2))
            ring = []
            for j in range(around):
                t = j * 2 * math.pi / around
                q = c + np.array([math.cos(t) * r[0], math.sin(t) * r[1], 0])
                v = bm.verts.new(Vector(q @ I[:3, :3].T + I[:3, 3]))
                v[layer][groups[side + 'UpLeg']] = 1.0
                ring.append(v)
            rings.append(ring)
        for k in range(4):
            for j in range(around):
                n = (j + 1) % around
                f = bm.faces.new((rings[k][j], rings[k][n], rings[k + 1][n], rings[k + 1][j]))
                f.smooth = True
                for loop, (x, y) in zip(f.loops, ((j, k), (j + 1, k), (j + 1, k + 1), (j, k + 1))):
                    x = abs(x - around / 2) / (around / 2)     # (there and back, so that it has no seam)
                    loop[uvs].uv = (patch[0] + patch[2] * x, patch[1] + patch[2] * y / 4)


EYE = (0.9235, 0.0165)                                         # how high his eyes are (of his height), and how far from his middle


def look(out, body):
    os.makedirs(out, exist_ok=True)
    sc = bpy.context.scene
    for o in list(bpy.data.objects):
        if o.type in ('LIGHT', 'CAMERA'):
            bpy.data.objects.remove(o)
    cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam'))
    sc.collection.objects.link(cam)
    sc.camera = cam
    sc.render.engine = 'CYCLES'
    sc.cycles.samples = 24
    sc.cycles.use_denoising = False
    sc.render.film_transparent = False
    sc.view_settings.view_transform = 'Standard'
    if not sc.world:
        sc.world = bpy.data.worlds.new('w')
    sc.world.use_nodes = True
    bg = sc.world.node_tree.nodes.get('Background') or sc.world.node_tree.nodes.new('ShaderNodeBackground')
    bg.inputs[0].default_value = (0.20, 0.23, 0.27, 1)
    bg.inputs[1].default_value = 1.0
    sun = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN'))
    sun.data.energy = 3.2
    sun.rotation_euler = (math.radians(50), 0, math.radians(60))
    sc.collection.objects.link(sun)
    cam.data.lens = 60
    shots = [('front', 0, 0.50, 2.05), ('quarter', 40, 0.50, 2.05), ('side', 90, 0.5, 2.05), ('back', 180, 0.5, 2.05), ('face', 14, 0.86, 0.60)]
    for name, turn, up, far in shots:
        a = math.radians(turn)
        eye = Vector((math.cos(a) * far, math.sin(a) * far, up + far * 0.08))
        cam.location = eye
        cam.rotation_euler = (Vector((0, 0, up)) - eye).to_track_quat('-Z', 'Y').to_euler()
        sc.render.resolution_x, sc.render.resolution_y = (420, 700) if name != 'face' else (600, 700)
        sc.render.filepath = os.path.join(out, name + '.png')
        bpy.ops.render.render(write_still=True)


if __name__ == '__main__':
    main()
