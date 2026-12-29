"""A rigged unit (unit.py build's blend) as a model the game animates itself: three levels of detail, one skeleton, every
clip baked to bone matrices (game/render/skinned.h reads it, renderer_soldiers.cpp draws it).

    $BPY -I tools/models/soldiers/export3d.py UNIT [--work WORK] [--out game/web/models]      -> OUT/UNIT.bin, WORK/units/UNIT/atlas.json
    python3 tools/models/soldiers/export3d_atlas.py UNIT [--work WORK] [--out ...]            -> OUT/UNIT.webp

UNIT is a config of units/, or "archers" (his own blend, with a bow that bends: archer_scene), "hyena" (hers: hyena_scene) or "catapult" (engine_scene). A mounted man is two skins on
two skeletons, in one file.

What a man holds becomes one bone each; out of a clip, or thrown, it is shrunk to nothing. In a death it is dropped by physics. Space: metres, z up, facing +x, his hips over the origin at a clip's start.

The file, little-endian:
    "ISKN" u32 version=4, u32 bones, u32 frames, u32 clips, u32 lods, f32 height
    clips:  char name[16], u32 first, u32 frames, f32 seconds, u32 loop, f32 stride (metres a loop covers, 0: none; not in version 1),
            f32 lands (seconds in at which the blow lands or the missile leaves, -1: none; from version 4)
    lods:   u32 vertices, u32 indices
    per lod: vertices of 28 bytes (f32 pos[3], s8 normal[4], u16 uv[2], u8 bone[4], u8 weight[4]), then u16 indices, padded to 4
    frames x bones x 12 half floats: each bone's 3x4 matrix by rows, model space to model space
    bones x 16 bytes (from version 3): u8 part of the body (carve.py), u8 the bone that part is cut at, u16 0, f32 that joint at rest[3]
"""
import json
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy  # noqa: E402
import numpy as np  # noqa: E402
from mathutils import Matrix, Vector  # noqa: E402
from mathutils.kdtree import KDTree  # noqa: E402

import unit as U  # noqa: E402
import carve  # noqa: E402
import worn  # noqa: E402
from keyer import B  # noqa: E402

FPS = U.FPS
RATE = 24.0                                   # baked poses a second; the game blends between them
MAX_BONES = 176                               # skinned.h kMaxBones
# Triangles a level: a body (a horse is one too), and each thing held.
LODS = ((7000, 1600), (2400, 420), (700, 90))
NOTHING = Matrix.Diagonal((0, 0, 0, 1))
SETTLE = 40                                   # frames a dropped thing is followed past its clip's end


class Part:
    """One mesh of the unit. rig: the armature whose bones carry it, or None: a thing held, a bone of its own."""

    def __init__(self, ob, rig=None, team=False, big=None, flat=None, drops=False):
        self.ob, self.rig, self.team, self.drops = ob, rig, team, drops
        self.big = rig is not None if big is None else big   # a body: the larger picture, the more triangles
        self.flat = flat                      # a list of plain colours, one a material, instead of a picture
        self.slot = None
        self.rest = None
        self.worn = None                      # what it is worn on, if it is ('head')


def lay_out(parts):
    """A slot of the atlas for each part (x, y, w, h of its colour half): bodies side by side, small things two a column."""
    x = 0
    for p in [p for p in parts if p.big]:
        p.slot, x = (x, 0, 1024, 1024), x + 1024
    small = [p for p in parts if not p.big]
    for i, p in enumerate(small):
        p.slot = (x + i // 2 * 512, i % 2 * 512, 512, 512)
    return x + (len(small) + 1) // 2 * 512, 2048   # colour above, normals below


def lod_mesh(ob, triangles):
    """ob's mesh at rest cut down to so many triangles, its weights and uvs kept: a mesh object of its own."""
    me = ob.data.copy()
    o = bpy.data.objects.new('lod', me)
    bpy.context.scene.collection.objects.link(o)
    for g in ob.vertex_groups:
        o.vertex_groups.new(name=g.name)
    have = sum(len(p.vertices) - 2 for p in me.polygons)
    if have > triangles:
        m = o.modifiers.new('cut', 'DECIMATE')
        m.ratio = triangles / have
        m.use_collapse_triangulate = True
    bpy.context.view_layer.update()
    dg = bpy.context.evaluated_depsgraph_get()
    out = bpy.data.meshes.new_from_object(o.evaluated_get(dg), preserve_all_data_layers=True, depsgraph=dg)
    out.shade_smooth()
    out.calc_loop_triangles()
    bpy.data.objects.remove(o)
    return out


def corners(me, world, slot, atlas, bone_of, rigid, flat):
    """The mesh's corners made vertices (split where uv or normal part): a byte row each, and the triangles."""
    n = len(me.loops)
    vi = np.empty(n, np.int32)
    me.loops.foreach_get('vertex_index', vi)
    co = np.empty(len(me.vertices) * 3)
    me.vertices.foreach_get('co', co)
    W = np.array(world)
    pos = co.reshape(-1, 3) @ W[:3, :3].T + W[:3, 3]
    nor = np.array([c.vector for c in me.corner_normals]) @ np.linalg.inv(W[:3, :3])
    nor /= np.maximum(np.linalg.norm(nor, axis=1, keepdims=True), 1e-9)
    if flat:                                  # no picture: each of its materials a plain square of its slot
        uv = np.empty((n, 2))
        for f in me.polygons:
            uv[f.loop_start:f.loop_start + f.loop_total] = ((f.material_index + 0.5) / flat, 0.5)
    else:
        uv = np.empty(n * 2)
        me.uv_layers.active.data.foreach_get('uv', uv)
        uv = uv.reshape(-1, 2)
    if uv.min() < -0.001 or uv.max() > 1.001:
        print('  WARNING: uvs leave the square', uv.min(), uv.max())
    uv = np.clip(uv, 0, 1)
    x, y, w, h = slot
    at = np.stack([(x + uv[:, 0] * w) / atlas[0], (y + (1 - uv[:, 1]) * h) / atlas[1]], 1)
    bones = np.zeros((len(me.vertices), 4), np.uint8)
    weights = np.zeros((len(me.vertices), 4), np.uint8)
    if rigid is not None:
        bones[:, 0], weights[:, 0] = rigid, 255
    else:
        for v in me.vertices:
            g = sorted(((x.weight, bone_of[x.group]) for x in v.groups if x.group in bone_of and x.weight > 0), reverse=True)[:4]
            total = sum(x[0] for x in g)
            if not g:
                raise SystemExit('a vertex with no bone')
            q = [round(255 * x[0] / total) for x in g]
            q[0] += 255 - sum(q)
            for k, (x, b) in enumerate(zip(q, g)):
                bones[v.index, k], weights[v.index, k] = b[1], x
    row = np.zeros(n, np.dtype([('p', '<f4', 3), ('n', 'i1', 4), ('uv', '<u2', 2), ('b', 'u1', 4), ('w', 'u1', 4)]))
    row['p'] = pos[vi]
    row['n'][:, :3] = np.round(nor * 127)
    row['uv'] = np.round(at * 65535)
    row['b'], row['w'] = bones[vi], weights[vi]
    tri = np.empty(len(me.loop_triangles) * 3, np.int32)
    me.loop_triangles.foreach_get('loops', tri)
    uniq, back = np.unique(row, return_inverse=True)
    return uniq, back.reshape(-1)[tri]


class Model:
    """The parts at rest: their bones numbered, their levels of detail cut."""

    def __init__(self, parts):
        self.parts, self.atlas = parts, lay_out(parts)
        self.bones, of = [], {}               # (armature, bone) of each, then the things held
        for p in parts:
            if p.rig:
                used = {g.group for v in p.ob.data.vertices for g in v.groups if g.weight > 0}
                for g in p.ob.vertex_groups:
                    if g.index in used and g.name in p.rig.pose.bones and (p.rig.name, g.name) not in of:
                        of[p.rig.name, g.name] = len(self.bones)
                        self.bones.append((p.rig, g.name))
        self.rest = [(r.matrix_world @ r.data.bones[n].matrix_local).inverted() for r, n in self.bones]
        held = [p for p in parts if not p.rig]
        self.held = held
        self.count = len(self.bones) + len(held)
        if self.count > MAX_BONES:
            raise SystemExit('%d bones: too many' % self.count)
        for p in parts:
            p.rest = p.ob.matrix_world.copy()
        self.table = carve.table(self, any(p.ob.name == 'mount' for p in parts) and any(p.ob.name == 'body' for p in parts))
        self.lods = []
        for want_big, want_small in LODS:
            rows, tris, n = [], [], 0
            for p in parts:
                me = lod_mesh(p.ob, want_big if p.big else want_small)
                bone_of = {g.index: of[p.rig.name, g.name] for g in p.ob.vertex_groups if (p.rig.name, g.name) in of} if p.rig else None
                rigid = None if p.rig else len(self.bones) + held.index(p)
                r, t = corners(me, p.rest, p.slot, self.atlas, bone_of, rigid, len(p.flat) if p.flat else 0)
                rows.append(r)
                tris.append(t + n)
                n += len(r)
            if n > 65535:
                raise SystemExit('too many vertices')
            self.lods.append((np.concatenate(rows), np.concatenate(tris)))
            print('level %d: %d vertices, %d triangles' % (len(self.lods) - 1, n, len(self.lods[-1][1]) // 3), flush=True)

    def pose(self, instead=None, hidden=()):
        """The bones as the scene now stands. instead: {part: where it has fallen}; hidden: parts not to be seen."""
        rows = [r.matrix_world @ r.pose.bones[n].matrix @ m for (r, n), m in zip(self.bones, self.rest)]
        for p in self.held:
            w = (instead or {}).get(p, p.ob.matrix_world)
            rows.append(Matrix.Translation(w.translation) @ NOTHING if p in hidden else w @ p.rest.inverted())
        return np.array([np.array(m)[:3] for m in rows])


def settle(model, baked, clips, height):
    """The dead come to rest on their bodies, not on a horn, a heel or the corner of a howdah: a fall that ends with the
    body propped off the ground is tipped and let down, as he falls, until the ground takes a little of him. A weapon let
    go lies where it fell."""
    kind = np.dtype([('p', '<f4', 3), ('n', 'i1', 4), ('uv', '<u2', 2), ('b', 'u1', 4), ('w', 'u1', 4)])
    V = np.frombuffer(model.lods[0][0].tobytes(), kind)
    part = np.array([t[0] for t in model.table])
    body = ~np.isin(part, (10, 11, 12, 23, 24))[V['b'][np.arange(len(V)), V['w'].argmax(1)]]
    V = V[body]
    p, w = np.concatenate([V['p'], np.ones((len(V), 1))], 1), V['w'] / 255.0
    turned = part != 23
    baked = np.array(baked, dtype=np.float64)
    shape = baked.shape
    P = baked.reshape(len(baked), model.count, 3, 4)

    def skin(m):
        return sum(np.einsum('nij,nj->ni', m[V['b'][:, i]], p) * w[:, i:i + 1] for i in range(4))

    def tip(a, b):
        ca, sa, cb, sb = math.cos(a), math.sin(a), math.cos(b), math.sin(b)
        return np.array([[cb, 0, sb], [0, 1, 0], [-sb, 0, cb]]) @ np.array([[1, 0, 0], [0, ca, -sa], [0, sa, ca]])

    for name, first, n, _, loop, *_ in clips:
        if loop or not name.startswith('die'):
            continue
        end = skin(P[first + n - 1])
        if np.percentile(end[:, 2], 10) < 0.075 * height:
            continue
        mid = end.mean(0) * (1, 1, 0)
        best = None
        for a in np.radians(np.arange(-30, 31, 3)):
            for b in np.radians(np.arange(-30, 31, 3)):
                z = (end - mid) @ tip(a, b)[2]
                floor = np.percentile(z, 5)
                cost = z.mean() - floor + 0.1 * height * (abs(a) + abs(b))
                if best is None or cost < best[0]:
                    best = (cost, a, b, floor)
        _, a, b, floor = best
        stood, lies = skin(P[first])[:, 2].mean(), end[:, 2].mean()
        for f in range(first, first + n):
            q = skin(P[f])
            k = min(max((stood - q[:, 2].mean()) / max(stood - lies, 1e-3), 0), 1) ** 3
            R, c = tip(a * k, b * k), q.mean(0) * (1, 1, 0)
            m = P[f][turned]
            m[:, :, 3] -= c
            m = R @ m
            m[:, :, 3] += c - np.array([0, 0, floor * k])
            P[f][turned] = m
        print('  %s: tipped %.0f, %.0f degrees and let down %.2f m' % (name, math.degrees(a), math.degrees(b), floor), flush=True)
    return P.reshape(shape)


def landing(name, seconds):
    """When the blow of a clip that does not say lands: half way."""
    return seconds / 2 if name in ('attack', 'throw') else -1.0


def write(unit, work, out, model, baked, clips, height):
    os.makedirs(out, exist_ok=True)
    if unit != 'catapult':
        baked = settle(model, baked, clips, height)
    path = os.path.join(out, unit + '.bin')
    with open(path, 'wb') as fh:
        fh.write(b'ISKN' + struct.pack('<5If', 4, model.count, len(baked), len(clips), len(model.lods), height))
        for name, first, n, seconds, loop, stride, *lands in clips:
            fh.write(struct.pack('<16sIIfIff', name.encode(), first, n, seconds, int(loop), stride, lands[0] if lands else landing(name, seconds)))
        for v, t in model.lods:
            fh.write(struct.pack('<II', len(v), len(t)))
        for v, t in model.lods:
            fh.write(v.tobytes())
            fh.write(t.astype('<u2').tobytes())
            fh.write(b'\0' * (-len(t) * 2 % 4))
        fh.write(np.array(baked, dtype='<f2').tobytes())
        for part, root, joint in model.table:
            fh.write(struct.pack('<BBH3f', part, root, 0, *joint))
    os.makedirs(work, exist_ok=True)
    says = []
    for p in model.parts:
        t = {'slot': p.slot, 'team': p.team, 'hue': 0.62}
        if p.flat:
            t['flat'] = p.flat
        else:
            t.update(pictures(p.ob, work))
        says.append(t)
    with open(os.path.join(work, 'atlas.json'), 'w') as fh:
        json.dump({'size': model.atlas, 'textures': says}, fh, indent=1)
    print('%s: %d bones, %d poses, %.0f KB' % (path, model.count, len(baked), os.path.getsize(path) / 1024), flush=True)


def pictures(ob, work):
    """Where a part's pictures are; those packed in the blend are written out beside the atlas's plan."""
    image = U.base_image(ob)
    if not image.packed_file:
        return {'color': bpy.path.abspath(image.filepath, start=os.path.dirname(bpy.data.filepath))}
    found = {'color': image}
    for m in ob.data.materials:
        for n in m.node_tree.nodes:
            if n.type == 'TEX_IMAGE' and any(l.to_node.type == 'NORMAL_MAP' for l in n.outputs[0].links):
                found['normal'] = n.image
    says = {}
    for k, im in found.items():
        says[k] = os.path.join(work, '%s_%s.png' % (ob.name, k))
        with open(says[k], 'wb') as fh:
            fh.write(im.packed_file.data)
    if 'normal' not in found:
        says['bare'] = True              # (its colours only)
    return says


def faller(ob):
    """What falls when a hand lets go: a rigid twin of ob on the ground, as unit.py's render drops it."""
    s = bpy.context.scene
    if not s.rigidbody_world:
        bpy.ops.rigidbody.world_add()
        bpy.ops.mesh.primitive_plane_add(size=60, location=(0, 0, 0))
        bpy.ops.rigidbody.object_add(type='PASSIVE')
        bpy.context.active_object.rigid_body.friction = 0.9
    o = ob.copy()
    o.data = ob.data.copy()
    for x in list(o.constraints):
        o.constraints.remove(x)
    for x in list(o.modifiers):
        o.modifiers.remove(x)
    o.animation_data_clear()
    o.parent, o.name = None, 'free_' + ob.name
    s.collection.objects.link(o)
    o.rotation_mode = 'QUATERNION'
    bpy.ops.object.select_all(action='DESELECT')
    bpy.context.view_layer.objects.active = o
    o.select_set(True)
    bpy.ops.rigidbody.object_add(type='ACTIVE')
    rb = o.rigid_body
    rb.collision_shape = 'CONVEX_HULL'
    rb.mass, rb.friction, rb.restitution = 1.5, 0.9, 0.15
    rb.linear_damping, rb.angular_damping = 0.35, 0.4
    return o


def let_go(free, held, a, release):
    """free: carried as held (a matrix a frame) until release, then its own; still for its last moments in the hand."""
    free.animation_data_clear()
    for f in range(a, release + 1):
        loc, rot, sca = held[release if f >= release - 2 else f].decompose()
        free.location, free.rotation_quaternion, free.scale = loc, rot, sca
        for path in ('location', 'rotation_quaternion', 'scale'):
            free.keyframe_insert(path, frame=f)
        free.rigid_body.kinematic = f < release
        free.rigid_body.keyframe_insert('kinematic', frame=f)


def topple(ob, path, release, last):
    """A long thing the physics left balanced on its end is laid down: turned about the end it stands on, faster as it goes."""
    P = np.array([v.co for v in ob.data.vertices])
    P = P[:: max(1, len(P) // 400)]
    axis = Vector(np.linalg.svd(P - P.mean(0), full_matrices=False)[2][0])
    span = P @ np.array(axis)
    ends = [Vector(P.mean(0)) + axis * float(x - span.mean()) for x in (span.min(), span.max())]
    a, b = (path[last] @ e for e in ends)
    if a.z > b.z:
        a, b = b, a
    lean = b - a
    rise = math.atan2(lean.z, math.hypot(lean.x, lean.y))
    if math.degrees(rise) < 9:
        return
    flat = Vector((lean.x, lean.y, 0))
    flat = flat.normalized() if flat.length > 0.02 * lean.length else Vector((0, 1, 0))
    about = flat.cross(Vector((0, 0, 1)))              # turning about it takes flat up: so back again
    low0 = min((path[last] @ Vector(p)).z for p in P)
    for f in range(release, last + 1):
        u = min(1.0, (f - release) / (0.75 * (last - release)))
        foot = min((path[f] @ e for e in ends), key=lambda v: v.z)
        m = Matrix.Translation(foot) @ Matrix.Rotation(-rise * u * u, 4, about) @ Matrix.Translation(-foot) @ path[f]
        if u > 0.3:
            m = Matrix.Translation((0, 0, max(0.0, low0 + 0.01) - min((m @ Vector(p)).z for p in P[::4]))) @ m if u >= 0.99 else m
        path[f] = m


def seek(f):
    whole = int(math.floor(f + 1e-6))
    bpy.context.scene.frame_set(whole, subframe=max(0.0, f - whole))


def tripo_scene(cfg):
    """A unit of units/, as unit.py built it."""
    with open(cfg['plan']) as fh:
        plan = json.load(fh)
    bpy.ops.wm.open_mainfile(filepath=cfg['blend'])
    s = bpy.context.scene
    root = bpy.data.objects['rig_root']
    rigs = [o for o in s.objects if o.type == 'ARMATURE']
    arm = next((o for o in rigs if o.get('main')), rigs[0])
    ref = arm.get('ref_bone', B + 'Hips')
    base = root.matrix_world.copy()
    for r in rigs:
        U.assign(r, None)
        for pb in r.pose.bones:
            pb.matrix_basis = Matrix()
    s.frame_set(1)
    bpy.context.view_layer.update()
    parts = []
    for name in ('mount', 'body'):
        o = s.objects.get(name)
        if o:
            parts.append(Part(o, o.parent, team=True))
    says = {}
    for o in [o for o in s.objects if o.type == 'MESH' and 'tripo_item' in o]:
        it = json.loads(o['tripo_item'])
        p = Part(o, team=bool(it.get('team')), drops=it.get('drop', it.get('hold') != 'strap'))
        says[p] = it
        parts.append(p)
    wears = {}
    for o in [o for o in s.objects if o.type == 'MESH' and 'tripo_worn' in o]:
        flat = [[round(c, 4) for c in next(n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED').inputs['Base Color'].default_value[:3]] for m in o.data.materials]
        p = Part(o, flat=flat)
        p.worn = 'head' if 'Head' in json.loads(o['tripo_worn']).get('bone', '') else 'body'
        wears[p] = json.loads(o['tripo_worn'])
        parts.append(p)
    for p in parts:
        if p.rig and cfg.get('carve') and p.ob.name in ('mount', 'body'):
            p.rig['carve_more'] = cfg['carve']
    model = Model(parts)
    flight = None
    if cfg.get('wings'):
        import wings3d
        flyer = next(p for p in parts if p.rig and 'wing0.L' in p.rig.data.bones)
        flight = wings3d.Flight(model, flyer.rig, flyer.ob, cfg['wings'])
    still = {p: p.ob.matrix_basis.copy() for p in wears}

    def sway(clip, u):
        # About its root, in the unit's own frame as it stands at rest.
        for p, it in wears.items():
            p.ob.matrix_basis = still[p] @ worn.swing(it, clip, u)
    twins = {p: faller(p.ob) for p in model.held if p.drops}
    if twins:
        s.rigidbody_world.enabled = False

    def hips():
        return arm.matrix_world @ arm.pose.bones[ref].head

    def goto(f, corr):
        seek(f)
        root.matrix_world = Matrix.Translation(Vector((-corr.x, -corr.y, 0))) @ base
        bpy.context.view_layer.update()

    baked, clips = [], []
    for e in plan:
        act = bpy.data.actions[e['action']]
        U.swing_items(s, e)
        for r in rigs:
            U.assign(r, bpy.data.actions.get(r.get('clip_prefix', '') + e['action']))
        a, b = (int(x) for x in act.frame_range)
        root.matrix_world = base
        s.frame_set(a)
        bpy.context.view_layer.update()
        h0 = hips()
        first = len(baked)
        absent = {p for p, it in says.items() if not U.item_in(it, e['clip'])}
        if e['kind'] == 'death':
            falls = [p for p in twins if p not in absent]
            held, release = {p: {} for p in falls}, None
            if falls:
                s.rigidbody_world.enabled = True
            for f in range(a, b + 1):
                goto(f, h0)
                for p in falls:
                    held[p][f] = p.ob.matrix_world.copy()
                if release is None and ((e.get('drop_at') and f >= e['drop_at']) or (f > a + 3 and hips().z < 0.8 * h0.z)):
                    release = f
            release = release or int(a + (b - a) // 3)
            for p in falls:
                let_go(twins[p], held[p], a, release)
            # The clip ends while a long spear still stands on its end: what falls is followed for longer than the clip, and
            # what is left of the clip shows all of it.
            last = b + SETTLE if falls else b
            fallen = {p: {} for p in falls}
            s.frame_start, s.frame_end = a, last
            if falls:
                cache = s.rigidbody_world.point_cache
                cache.frame_start, cache.frame_end = a, last
                for f in range(a, last + 1):
                    s.frame_set(f)
                    for p in falls:
                        fallen[p][f] = twins[p].matrix_world.copy()
            for p in falls:
                topple(p.ob, fallen[p], release, last)
            for f in range(a, b + 1):
                sway(e['clip'], (f - a) / (b - a))
                goto(f, h0)
                now = None
                if f >= release and falls:
                    at = release + (f - release) * (last - release) / max(1, b - release)
                    i = min(int(at), last - 1)
                    now = {p: fallen[p][i].lerp(fallen[p][i + 1], at - i) for p in falls}
                baked.append(model.pose(now, absent))
            seconds, loop = (b - a) / FPS, False
        else:
            if twins:
                s.rigidbody_world.enabled = False
            loop = e['kind'] in ('loop', 'cycle')
            seconds = e['seconds'] if loop else (b - a) / FPS
            n = max(2, round(seconds * RATE))
            for i in range(n if loop else n + 1):
                f = a + seconds * FPS * i / n
                sway(e['clip'], i / n)
                goto(f, h0)
                # Thrown: gone from the hand until the clip's end, when he takes up another (if he has one).
                gone = {p for p in twins if 'item_gone' in e and f >= 1 + e['item_gone'] * FPS - 1e-6 and (f < b - 0.5 or says[p].get('spent'))}
                baked.append(model.pose(None, absent | gone))
        if flight:
            baked[first:] = list(flight.finish(e['clip'], loop, baked[first:]))
        clips.append((e['clip'], first, len(baked) - first, seconds, loop, e.get('stride', 0.0), e.get('release', e.get('hit', landing(e['clip'], seconds)))))
        print('%-12s %3d poses, %.2f s%s' % (e['clip'], clips[-1][2], seconds, ', loops' if loop else ''), flush=True)
    return cfg['dir'], model, baked, clips, cfg['height_m']


# The archer: clip, action, first and last frame, kind .
ARCHER = [('idle', 4, 80, 'loop'), ('walk', 1, 29, 'loop'), ('run', 1, 16, 'loop'), ('sprint', 1, 16, 'loop'), ('attack', 1, 59, 'shot'), ('flinch', 1, 15, 'still'),
          ('die_back', 1, 37, 'death'), ('die_front', 1, 35, 'death'), ('die_crumple', 1, 37, 'death'), ('die_burn', 1, 54, 'death'),
          ('celebrate', 55, 119, 'loop')]
ARCHER_PACE = 2.4                             # metres a second he goes at in the battle (units.cpp): a jog is made for it
ARCHER_SPRINT = 3.9                           # and flat out (units.cpp runSpeed)
SHOT = 1.45                                   # seconds into his shot the arrow is loosed
ARCHER_SCALE = 1.15                           # drawn over his own size, to stand beside the knights


def archer_jog(arm, body, name, pace):
    """A jog or a run at a pace, made as the men of units/ have theirs (motion.py), the bow easy in his left hand. Its action, and its stride."""
    import fit as fitting
    import keyer
    import motion
    import styles
    for pb in arm.pose.bones:
        pb.rotation_mode = 'QUATERNION'
    rig = keyer.Rig(arm)
    fit = fitting.Fit(rig, body)
    fit.options({'clear': False})
    g = styles.paced('run', styles.RUNNING, pace / fit.S)
    c = styles._stepping(motion.replace(g, elbow=58, out=14), dict(fist={'Right': 45, 'Left': 0}))
    act = motion.bake(rig, fit, name, c['fn'], c['seconds'], FPS, True)
    U.assign(arm, None)
    rig.rest()
    return act, g.stride * fit.S


def archer_scene(work):
    """The archer (docs: his blend is archer_all.blend, --archer): a man, a bow bent by its own bones, an arrow seen only in the shot."""
    blend = os.path.expanduser(U.arg('--archer') or '~/Downloads/archer_parts/work/archer_all.blend')
    bpy.ops.wm.open_mainfile(filepath=blend)
    s, D = bpy.context.scene, bpy.data
    root, bow_rig, bow, string, arrow = (D.objects[n] for n in ('rig_root', 'bow_rig', 'bow', 'string', 'arrow'))
    arm = next(o for o in s.objects if o.type == 'ARMATURE' and o != bow_rig)
    body = next(o for o in s.objects if o.type == 'MESH' and o.parent == arm)
    base = Matrix.Scale(ARCHER_SCALE, 4) @ root.matrix_world.copy()

    def dress(action):
        U.assign(arm, D.actions.get(action))
        U.assign(bow_rig, D.actions.get('bow|' + action) or D.actions['bow|carry'])
        U.assign(arrow, D.actions.get('arrow|' + action) or D.actions['arrow|hidden'])

    dress('idle')
    U.assign(arm, None)
    for pb in arm.pose.bones:
        pb.matrix_basis = Matrix()
    root.matrix_world = base
    s.frame_set(1)
    bpy.context.view_layer.update()
    height = max((body.matrix_world @ v.co).z for v in body.data.vertices) - min((body.matrix_world @ v.co).z for v in body.data.vertices)

    def plain(ob):
        return [[round(c, 4) for c in next(n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED').inputs['Base Color'].default_value[:3]] for m in ob.data.materials]

    for old in ('run', 'bow|run'):            # (what his blend calls a run fits neither pace)
        if D.actions.get(old):
            D.actions[old].name = old + '.was'
    strides = {}
    for name, pace in (('run', ARCHER_PACE), ('sprint', ARCHER_SPRINT)):
        act, strides[name] = archer_jog(arm, body, name + '.made', pace)
        act.name = name

    shaft = Part(arrow, flat=plain(arrow))
    model = Model([Part(body, arm, team=True), Part(bow, bow_rig, big=False), Part(string, bow_rig, big=False, flat=plain(string)), shaft])
    free = faller(bow)
    s.rigidbody_world.enabled = False
    bow_rest = bow_rig.matrix_world.copy()    # the bow's mesh lies in its rig's own space
    of_bow = [i for i, (r, _) in enumerate(model.bones) if r == bow_rig]

    def hips():
        return arm.matrix_world @ arm.pose.bones[B + 'Hips'].head

    def goto(f, corr):
        seek(f)
        root.matrix_world = Matrix.Translation(Vector((-corr.x, -corr.y, 0))) @ base
        bpy.context.view_layer.update()

    def feet():
        root.matrix_world = base
        bpy.context.view_layer.update()
        return (arm.matrix_world @ arm.pose.bones[B + 'LeftFoot'].head + arm.matrix_world @ arm.pose.bones[B + 'RightFoot'].head) / 2

    def bow_now():
        g = bow_rig.pose.bones['grip']
        return bow_rig.matrix_world @ g.matrix @ g.bone.matrix_local.inverted()

    baked, clips = [], []
    for clip, a, b, kind in ARCHER:
        if clip in strides:
            a, b = (int(x) for x in D.actions[clip].frame_range)
        dress('shoot' if kind == 'shot' else clip)
        zero = Vector()
        goto(a, zero)
        h0 = hips()
        goto(b, zero)
        h1 = hips()
        first = len(baked)
        seconds, loop = (b - a) / FPS, kind == 'loop'
        n = round(seconds * RATE)
        release, held = None, {}
        # What he covers in a loop of his own walk; the jog runs on the spot.
        stride = strides[clip] if clip in strides else abs((h1 - h0).x) if clip == 'walk' else 0.0
        if kind == 'death':
            s.rigidbody_world.enabled = True
            for f in range(a, b + 1):
                goto(f, h0)
                held[f] = bow_now()
                if release is None and ((clip == 'die_burn' and f >= 4) or (f > a + 3 and hips().z < 0.8 * h0.z)):
                    release = f
            release = release or int(a + (b - a) // 3)
            let_go(free, held, a, release)
            cache = s.rigidbody_world.point_cache
            cache.frame_start, cache.frame_end = a, b
            s.frame_start, s.frame_end = a, b
        else:
            s.rigidbody_world.enabled = False
        for i in range(n if loop else n + 1):
            f = a + (b - a) * i / n
            seek(f)
            goto(f, h0 + (h1 - h0) * (i / n) if loop else feet() if kind == 'shot' else h0)
            m = model.pose(None, [shaft] if arrow.hide_render else [])
            if release is not None and f >= release - 1e-6:
                m[of_bow] = np.array(free.matrix_world @ bow_rest.inverted())[:3]
            baked.append(m)
        clips.append((clip, first, len(baked) - first, seconds, loop, stride, SHOT if kind == 'shot' else -1.0))
        print('%-12s %3d poses, %.2f s%s' % (clip, clips[-1][2], seconds, ', loops' if loop else ''), flush=True)
    return work, model, baked, clips, height


# The hyena-folk: clip, action, first and last frame, kind, seconds, stride, the frame she drops her sword at.
HYENA = [('idle', 'idle', 1, 87, 'loop', 0, 0), ('walk', 'walk', 1, 1 + 0.9 * FPS, 'loop', 1.08, 0), ('run', 'run', 1, 1 + 0.48 * FPS, 'loop', 2.87, 0),
         ('attack', 'attack', 1, 25, 'still', 0, 0), ('throw', 'throw', 1, 26, 'still', 0, 0), ('pickup', 'tripo_pickup', 33, 65, 'inplace', 0, 0),
         ('flinch', 'flinch', 1, 15, 'still', 0, 0), ('celebrate', 'celebrate', 1, 1 + 1.8 * FPS, 'loop', 0, 0), ('die_back', 'tripo_death', 18, 46, 'death', 0, 0),
         ('die_front', 'die_front', 1, 35, 'death', 0, 0), ('die_crumple', 'die_crumple', 1, 37, 'death', 0, 0), ('die_burn', 'die_burn', 1, 54, 'death', 0, 4)]
PICKUP_SPEED = 1.6                            # her own Tripo clip, hurried


def hyena_scene(work):
    """The hyena-folk (her blend is hyena_all.blend, --hyena; the scripts that make it lie beside it): a body and a scimitar."""
    bpy.ops.wm.open_mainfile(filepath=os.path.expanduser(U.arg('--hyena') or '~/Downloads/hyena_parts/work/hyena_all.blend'))
    s, D = bpy.context.scene, bpy.data
    root, sword = D.objects['rig_root'], D.objects['scimitar']
    arm = next(o for o in s.objects if o.type == 'ARMATURE')
    body = next(o for o in s.objects if o.type == 'MESH' and o.parent == arm and o.parent_type != 'BONE')
    base = root.matrix_world.copy()
    U.assign(arm, None)
    for pb in arm.pose.bones:
        pb.matrix_basis = Matrix()
    s.frame_set(1)
    bpy.context.view_layer.update()
    z = [(body.matrix_world @ v.co).z for v in body.data.vertices]
    # A few of her vertices Tripo gave no bone: each follows the nearest that has one.
    held_by = {g.index for g in body.vertex_groups if g.name in arm.pose.bones}
    share = [[(g.group, g.weight) for g in v.groups if g.group in held_by and g.weight > 0] for v in body.data.vertices]
    near = KDTree(len(share))
    for i, v in enumerate(body.data.vertices):
        if share[i]:
            near.insert(v.co, i)
    near.balance()
    loose = [i for i, g in enumerate(share) if not g]
    for i in loose:
        for g, w in share[near.find(body.data.vertices[i].co)[1]]:
            body.vertex_groups[g].add([i], w, 'REPLACE')
    print('%d loose vertices bound' % len(loose))
    flat = [[round(c, 4) for c in next(n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED').inputs['Base Color'].default_value[:3]] for m in sword.data.materials]
    blade = Part(sword, flat=flat, drops=True)
    model = Model([Part(body, arm, team=True), blade])
    free = faller(sword)
    s.rigidbody_world.enabled = False
    P = arm.pose.bones

    def hips():
        return arm.matrix_world @ P[B + 'Hips'].head

    def goto(f, corr, turned):
        seek(f)
        root.matrix_world = Matrix.Translation(Vector((-corr.x, -corr.y, 0))) @ turned
        bpy.context.view_layer.update()

    baked, clips = [], []
    for clip, action, a, b, kind, stride, drop_at in HYENA:
        U.assign(arm, D.actions[action])
        turned = base
        goto(a, Vector(), base)
        if action == 'tripo_death':           # as Tripo made it she faces elsewhere: turned about her hips to face +x
            d = sum(((arm.matrix_world @ P[B + side + 'ToeBase'].head) - (arm.matrix_world @ P[B + side + 'Foot'].head) for side in ('Left', 'Right')), Vector())
            h = hips()
            turned = Matrix.Translation((h.x, h.y, 0)) @ Matrix.Rotation(-math.atan2(d.y, d.x), 4, 'Z') @ Matrix.Translation((-h.x, -h.y, 0)) @ base
        goto(a, Vector(), turned)
        h0 = hips()
        goto(b, Vector(), turned)
        h1 = hips()
        loop, first = kind == 'loop', len(baked)
        seconds = (b - a) / FPS / (PICKUP_SPEED if clip == 'pickup' else 1)
        release, held = None, {}
        s.rigidbody_world.enabled = kind == 'death'
        if kind == 'death':
            for f in range(a, b + 1):
                goto(f, h0, turned)
                held[f] = sword.matrix_world.copy()
                if release is None and ((drop_at and f >= drop_at) or (f > a + 3 and hips().z < 0.8 * h0.z)):
                    release = f
            release = release or int(a + (b - a) // 3)
            let_go(free, held, a, release)
            cache = s.rigidbody_world.point_cache
            cache.frame_start, cache.frame_end = a, b
            s.frame_start, s.frame_end = a, b
        n = b - a if kind == 'death' else round(seconds * RATE)
        for i in range(n if loop else n + 1):
            f = a + (b - a) * i / n
            goto(f, h0 + (h1 - h0) * (i / n) if loop or kind == 'inplace' else h0, turned)
            baked.append(model.pose({blade: free.matrix_world} if release is not None and f >= release else None))
        clips.append((clip, first, len(baked) - first, seconds, loop, stride, {'attack': 0.40, 'throw': 0.5}.get(clip, -1.0)))
        print('%-12s %3d poses, %.2f s%s' % (clip, clips[-1][2], seconds, ', loops' if loop else ''), flush=True)
    return work, model, baked, clips, max(z) - min(z)


ENGINE_LONG, ENGINE_THROW = 3.3, 1.0          # metres over all; seconds of a throw


def engine_scene(work, top, attack):
    """The catapult: Tripo's siege engine is one fused mesh, cut here by region into a bed, a throwing arm and four wheels, and given a
    boulder. It rolls, throws, is jolted, and falls apart: keyed below, piece by piece."""
    import bmesh

    def load(name):
        with bpy.data.libraries.load(os.path.join(top, 'models', name + '.blend'), link=False) as (src, dst):
            dst.objects = [n for n in src.objects if n.startswith('tripo_node')]
        ob = dst.objects[0]
        bpy.context.scene.collection.objects.link(ob)
        bpy.context.view_layer.update()
        ob.data.transform(ob.matrix_world)
        ob.parent, ob.matrix_world = None, Matrix()
        return ob
    for o in list(bpy.data.objects):
        bpy.data.objects.remove(o)
    ob = load('medieval_siege_engine_e9870eb2')
    me = ob.data
    PIVOT = Vector((0, 0.20, 0.43))           # in the model's own space: its length along y, the cup at -y
    AXLES = [(sx, sy * 0.331) for sy in (1, -1) for sx in (1, -1)]

    def piece(c):
        for k, (sx, y) in enumerate(AXLES):
            if c.x * sx > 0.107 and math.hypot(c.y - y, c.z - 0.09) < 0.098:
                return 2 + k
        beam = 0.245 + 0.533 * (c.y + 0.2)    # the arm's middle line
        if abs(c.x) < 0.047 and -0.30 < c.y < 0.135 and abs(c.z - beam) < 0.052:
            return 1
        if c.y < -0.255 and c.z > 0.160 and math.hypot(c.x, c.y + 0.357) < 0.104:
            return 1
        return 0
    names = ['bed', 'arm', 'wheel0', 'wheel1', 'wheel2', 'wheel3']
    bm = bmesh.new()
    bm.from_mesh(me)
    label = bm.faces.layers.int.new('piece')  # (made first: a new layer moves the faces)
    uv = bm.loops.layers.uv.active
    for f in bm.faces:
        f[label] = piece(f.calc_center_median())
    seams = [e for e in bm.edges if len({f[label] for f in e.link_faces}) > 1]
    bmesh.ops.split_edges(bm, edges=seams)
    # The cuts closed: a lid on each, coloured as the wood beside it.
    ends = [e for e in bm.edges if e.is_boundary]
    lids = bmesh.ops.holes_fill(bm, edges=ends, sides=0)['faces']
    for f in lids:
        side = next(l2 for e in f.edges for l2 in e.link_loops if l2.face not in lids)
        f[label] = side.face[label]
        for l in f.loops:
            l[uv].uv = side[uv].uv
    # The arm carried on into its housing, to the pivot it turns on.
    wood = next(f for f in bm.faces if f[label] == 1 and -0.1 < f.calc_center_median().y < 0.0)
    shade = wood.loops[0][uv].uv.copy()
    d = Vector((0, 1, 0.533)).normalized()
    ring = []
    for at in (PIVOT - d * 0.12, PIVOT + d * 0.01):
        ring.append([bm.verts.new(at + Vector((math.cos(a) * 0.026, 0, 0)) + d.cross(Vector((1, 0, 0))) * math.sin(a) * 0.026) for a in (k * math.pi / 4 for k in range(8))])
    for k in range(8):
        f = bm.faces.new((ring[0][k], ring[0][(k + 1) % 8], ring[1][(k + 1) % 8], ring[1][k]))
        f[label] = 1
        for l in f.loops:
            l[uv].uv = shade
    stub = [f for f in bm.faces if all(v in ring[0] + ring[1] for v in f.verts)]
    mid = PIVOT - d * 0.055
    if (stub[0].calc_center_median() - mid).dot((bmesh.ops.recalc_face_normals(bm, faces=stub), stub[0].normal)[1]) < 0:
        bmesh.ops.reverse_faces(bm, faces=stub)
    bm.verts.index_update()
    owner = [0] * len(bm.verts)
    for f in bm.faces:
        for v in f.verts:
            owner[v.index] = f[label]
    bm.to_mesh(me)
    bm.free()
    for k, name in enumerate(names):
        ob.vertex_groups.new(name=name).add([i for i, o in enumerate(owner) if o == k], 1.0, 'REPLACE')
        print('  %-7s %d vertices' % (name, owner.count(k)))
    # Metres, its throw toward +x.
    size = ENGINE_LONG / 0.98
    turn = Matrix.Rotation(-math.pi / 2, 4, 'Z') @ Matrix.Scale(size, 4)
    me.transform(turn)
    at = {'bed': turn @ Vector((0, 0, 0.12)), 'arm': turn @ PIVOT}
    for k, (sx, y) in enumerate(AXLES):
        at['wheel%d' % k] = turn @ Vector((sx * 0.12, y, 0.09))
    radius = 0.09 * size
    ad = bpy.data.armatures.new('engine')
    arm = bpy.data.objects.new('engine', ad)
    bpy.context.scene.collection.objects.link(arm)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='EDIT')
    for n in names:
        e = ad.edit_bones.new(n)
        e.head, e.tail = at[n], at[n] + Vector((0, 0, 0.2))
    bpy.ops.object.mode_set(mode='OBJECT')
    ob.parent = arm
    stone = load('rock_boulder_3ad2fde4')
    co = [v.co.copy() for v in stone.data.vertices]
    lo, hi = (Vector([f(c[i] for c in co) for i in range(3)]) for f in (min, max))
    cup = turn @ Vector((0, -0.357, 0.235))
    stone.data.transform(Matrix.Translation(cup) @ Matrix.Scale(0.155 * size / max(hi - lo), 4) @ Matrix.Translation(-(lo + hi) / 2))
    bpy.context.view_layer.update()
    model = Model([Part(ob, arm, team=True), Part(stone)])
    order = [n for _, n in model.bones]

    def about(p, axis, deg):
        return Matrix.Translation(p) @ Matrix.Rotation(math.radians(deg), 4, axis) @ Matrix.Translation(-p)

    def stand(roll=0.0, lift=0.0, bed=Matrix(), hide=False, ruin=0.0):
        m = {'bed': bed, 'arm': bed @ about(at['arm'], 'Y', lift)}
        for k in range(4):
            m['wheel%d' % k] = about(at['wheel%d' % k], 'Y', roll)
        rock = m['arm'].copy()
        if ruin > 0:
            # The wheels off and flat on the ground, the bed down on its belly and canted, the arm slumped, the stone rolled out.
            fall = min(1.0, ruin / 0.55) ** 2
            slack = ease(min(1.0, max(0.0, (ruin - 0.15) / 0.75)))
            m['bed'] = Matrix.Translation((0, 0, -0.062 * size * fall)) @ about(at['bed'], 'X', 7 * fall) @ about(at['bed'], 'Y', -5 * fall)
            m['arm'] = m['bed'] @ about(at['arm'], 'Z', 13 * slack) @ about(at['arm'], 'Y', 16 * math.sin(math.pi * min(1.0, ruin * 1.6)))
            for k, (sx, y) in enumerate(AXLES):
                w = at['wheel%d' % k]
                out = -sx                     # (the model's +x is now -y)
                go = Vector((0.10 * (1 if y > 0 else -1) * (1 + 0.6 * (k % 2)), out * (0.34 + 0.12 * (k % 3)), 0)) * slack
                down = Vector((0, 0, -(radius - 0.022 * size) * slack ** 2))
                m['wheel%d' % k] = Matrix.Translation(go + down) @ about(w, 'X', -out * (84 + 4 * (k % 2)) * slack)
            u = ease(min(1.0, ruin / 0.8))
            half = 0.077 * size
            rock = Matrix.Translation((-0.55 * u, 0.40 * u, (half - cup.z) * min(1.0, ruin / 0.45) ** 2)) @ about(cup, 'Y', -170 * u)
        rows = [m[n] for n in order]
        rows.append(Matrix.Translation(cup) @ NOTHING if hide else rock)
        return np.array([np.array(x)[:3] for x in rows])

    def ease(x):
        return x * x * (3 - 2 * x)

    def throw(u):
        """Loosed at a fifth of the clip; up and against the bar by a third; a shudder; wound down again, a new stone at the end."""
        if u < 0.17:
            return -2.0 * ease(u / 0.17)
        if u < 0.33:
            return -2 + 88 * ((u - 0.17) / 0.16) ** 1.7
        if u < 0.5:
            return 86 - 9 * abs(math.sin((u - 0.33) / 0.17 * 2 * math.pi)) * (1 - (u - 0.33) / 0.17)
        return 86 * (1 - ease((u - 0.5) / 0.5))
    two = 2 * math.pi
    plan = [('idle', 2.2, True, 0.0, lambda u: stand(lift=0.5 * math.sin(two * u))),
            ('walk', 1.4, True, two * radius, lambda u: stand(roll=360 * u, bed=about(at['bed'], 'Y', 0.5 * math.sin(two * 2 * u)) @ about(at['bed'], 'X', 0.6 * math.sin(two * u)))),
            ('attack', attack, False, 0.0, lambda u: stand(lift=throw(u), hide=0.30 < u < 0.985, bed=about(at['wheel2'], 'Y', -2.2 * math.sin(math.pi * min(1.0, max(0.0, (u - 0.27) / 0.3)))))),
            ('flinch', 0.4, False, 0.0, lambda u: stand(bed=about(at['bed'], 'X', 2.5 * math.sin(two * 1.5 * u) * (1 - u)))),
            ('die_back', 1.1, False, 0.0, lambda u: stand(ruin=max(u, 1e-6)))]
    baked, clips = [], []
    for name, seconds, loop, stride, fn in plan:
        n, first = round(seconds * RATE), len(baked)
        baked += [fn(i / n) for i in range(n if loop else n + 1)]
        clips.append((name, first, len(baked) - first, seconds, loop, stride, 0.2 * seconds if name == 'attack' else -1.0))   # (loosed at a fifth)
    top_z = max(v.co.z for v in me.vertices)
    return work, model, baked, clips, top_z


def main():
    unit = sys.argv[1]
    out = U.arg('--out') or os.path.join(U.ROOT, 'game', 'web', 'models')
    if unit == 'spiders':
        import spider3d
        top = os.path.expanduser(U.arg('--work') or os.environ.get('TRIPO_WORK') or '~/Downloads/tripo_work')
        made = spider3d.scene(os.path.join(top, 'units', unit), top)
    elif unit in ('bear', 'ghost'):
        made_by = __import__(unit + '3d')
        top = os.path.expanduser(U.arg('--work') or os.environ.get('TRIPO_WORK') or '~/Downloads/tripo_work')
        made = made_by.scene(os.path.join(top, 'units', unit), top)
    elif unit == 'archers':
        top = os.path.expanduser(U.arg('--work') or os.environ.get('TRIPO_WORK') or '~/Downloads/tripo_work')
        made = archer_scene(os.path.join(top, 'units', unit))
    elif unit in ('hyena', 'catapult'):
        top = os.path.expanduser(U.arg('--work') or os.environ.get('TRIPO_WORK') or '~/Downloads/tripo_work')
        work = os.path.join(top, 'units', unit)
        made = hyena_scene(work) if unit == 'hyena' else engine_scene(work, top, ENGINE_THROW)
    else:
        made = tripo_scene(U.load_config(unit))
    work, model, baked, clips, height = made
    write(unit, work, out, model, baked, clips, height)


if __name__ == '__main__':
    main()
