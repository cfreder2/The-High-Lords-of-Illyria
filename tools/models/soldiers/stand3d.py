"""Standing and fidgeting (stands.py) baked into a finished model: its clips `idle` (the archers': the others keep theirs), `stand*`
and `fidget*` are made new, everything else in the file stays as it was, byte for byte.

    $BPY -I tools/models/soldiers/stand3d.py UNIT [--work WORK] [--out game/web/models] [--look DIR]

After export3d.py, on the .blend that made UNIT. --look: also a picture of each clip at its thirds."""
import json
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy  # noqa: E402
import numpy as np  # noqa: E402
from mathutils import Matrix, Vector  # noqa: E402

import export3d as E  # noqa: E402
import fit as fitting  # noqa: E402
import keyer  # noqa: E402
import motion  # noqa: E402
import stands  # noqa: E402
import unit as U  # noqa: E402

SLOW, QUICK = 4.6, 10.0                       # poses a second of a stand and of a fidget: enough for a man so slow (the game blends between them)


class Bin:
    """A model's file in its pieces (export3d.py write)."""

    def __init__(self, path):
        d = open(path, 'rb').read()
        magic, self.version, self.bones, poses, clips, lods, self.height = struct.unpack_from('<4s5If', d)
        assert magic == b'ISKN' and self.version == 4
        at, self.clips = 28, []
        for _ in range(clips):
            name, first, n, *rest = struct.unpack_from('<16sIIfIff', d, at)
            self.clips.append([name.rstrip(b'\0').decode(), first, n, *rest])
            at += 40
        self.sizes = [struct.unpack_from('<II', d, at + 8 * i) for i in range(lods)]
        at += 8 * lods
        self.lods = []
        for v, n in self.sizes:
            size = v * 28 + n * 2 + (-n * 2 % 4)
            self.lods.append(d[at:at + size])
            at += size
        self.poses = np.frombuffer(d, '<f2', poses * self.bones * 12, at).reshape(poses, self.bones, 12)
        at += self.poses.nbytes
        self.table = d[at:]
        assert len(self.table) == 16 * self.bones

    def drop(self, gone):
        """Without the clips `gone` names."""
        kept, rows, n = [], [], 0
        for c in self.clips:
            if gone(c[0]):
                continue
            rows.append(self.poses[c[1]:c[1] + c[2]])
            kept.append([c[0], n] + c[2:])
            n += c[2]
        self.clips, self.poses = kept, np.concatenate(rows)

    def add(self, name, rows, seconds, loop, first=False):
        self.clips.insert(0 if first else len(self.clips), [name, len(self.poses), len(rows), seconds, int(loop), 0.0, -1.0])
        self.poses = np.concatenate([self.poses, np.asarray(rows, '<f2').reshape(len(rows), self.bones, 12)])

    def write(self, path):
        with open(path, 'wb') as fh:
            fh.write(b'ISKN' + struct.pack('<5If', 4, self.bones, len(self.poses), len(self.clips), len(self.lods), self.height))
            for name, *rest in self.clips:
                fh.write(struct.pack('<16sIIfIff', name.encode(), *rest))
            for v, n in self.sizes:
                fh.write(struct.pack('<II', v, n))
            for l in self.lods:
                fh.write(l)
            fh.write(self.poses.astype('<f2').tobytes())
            fh.write(self.table)


def archer(work):
    """His scene at rest, its parts in the order of his file; and a Fit whose hands hold the bow as a pose's blade and edge say."""
    bpy.ops.wm.open_mainfile(filepath=os.path.expanduser(U.arg('--archer') or '~/Downloads/archer_parts/work/archer_all.blend'))
    D, s = bpy.data, bpy.context.scene
    root, bow_rig, bow, string, arrow = (D.objects[n] for n in ('rig_root', 'bow_rig', 'bow', 'string', 'arrow'))
    arm = next(o for o in s.objects if o.type == 'ARMATURE' and o != bow_rig)
    body = next(o for o in s.objects if o.type == 'MESH' and o.parent == arm)
    if s.rigidbody_world:
        s.rigidbody_world.enabled = False
    base = Matrix.Scale(E.ARCHER_SCALE, 4) @ root.matrix_world.copy()
    root.matrix_world = base
    # The bow in his hand, as it is when he looses: which way is up, and which way it shoots.
    U.assign(arm, D.actions['shoot'])
    U.assign(bow_rig, D.actions['bow|shoot'])
    s.frame_set(1 + round(E.SHOT * U.FPS) - 2)
    bpy.context.view_layer.update()

    def points(o):
        e = o.evaluated_get(bpy.context.evaluated_depsgraph_get())
        return np.array([tuple(e.matrix_world @ v.co) for v in e.data.vertices])
    z = points(bow)[:, 2]
    top, foot = int(z.argmax()), int(z.argmin())
    U.assign(arm, None)
    U.assign(bow_rig, D.actions['bow|carry'])
    U.assign(arrow, D.actions['arrow|hidden'])
    for pb in arm.pose.bones:
        pb.rotation_mode = 'QUATERNION'
        pb.matrix_basis = Matrix()
    s.frame_set(1)
    bpy.context.view_layer.update()
    # (Carried, it is turned in his hand by its own bones: found from where its ends and its string are then.)
    b, t = points(bow), points(string)
    hand = (arm.matrix_world @ arm.pose.bones[keyer.B + 'LeftHand'].matrix).to_quaternion()
    held = hand.inverted() @ motion.blade_frame(Vector(b[top] - b[foot]), Vector(b.mean(0) - t.mean(0)))
    shaft = E.Part(arrow, flat=[[1, 1, 1]])
    parts = [E.Part(body, arm, team=True), E.Part(bow, bow_rig, big=False), E.Part(string, bow_rig, big=False), shaft]
    rig = keyer.Rig(arm)
    fit = fitting.Fit(rig, body)
    fit.options({'clear': False})
    plain = fit.pose

    def pose(p, _lift=None):
        got = plain(p, _lift)
        if 'blade' not in p:
            return got
        rig.set_rot('LeftHand', motion.blade_frame(Vector(p['blade']), Vector(p['edge'])) @ held.inverted())
        return rig.snapshot(), got[1]
    fit.pose = pose
    # The bow stood on its foot: slid through his hand along itself, and to where its limb, not its grip, is in his fist.
    mid = (top, foot)
    global slide

    def slide(rows, model):
        b = points(bow)
        up = b[mid[0]] - b[mid[1]]
        up /= np.linalg.norm(up)
        fist = np.array(rig.fist('Left')) if hasattr(rig, 'fist') else b.mean(0)
        go = up * (-b[mid[1]][2] / up[2])
        along = (b + go - fist) @ up
        near = np.abs(along) < 0.03
        if near.any():
            off = (b[near] + go - fist).mean(0)
            go = go - (off - up * (off @ up))
            go = go - up * ((b[mid[1]] + go)[2] / up[2])
        for i in range(len(model.bones)):
            if model.bones[i][0] == bow_rig:
                rows[i][:, 3] += go
        return rows
    return arm, parts, [shaft], rig, fit, stands.archer()[1], (lambda n: n == 'idle')


def soldier(unit):
    """One of units/ on his own feet, as unit.py built him: his rig and what it holds read back off his blend."""
    cfg = U.load_config(unit)
    bpy.ops.wm.open_mainfile(filepath=cfg['blend'])
    s = bpy.context.scene
    arm = next(o for o in s.objects if o.type == 'ARMATURE')
    U.assign(arm, None)
    for pb in arm.pose.bones:
        pb.matrix_basis = Matrix()
    s.frame_set(1)
    U.swing_items(s, {})
    bpy.context.view_layer.update()
    body = s.objects['body']
    # (In export3d.py tripo_scene's order.)
    parts, thing = [E.Part(body, arm, team=True)], None
    for o in [o for o in s.objects if o.type == 'MESH' and 'tripo_item' in o]:
        it = json.loads(o['tripo_item'])
        parts.append(E.Part(o, team=bool(it.get('team')), drops=False))
        if it.get('hold') == 'strap':
            shield = o
        elif it.get('hold') == 'grip':
            thing = o
    for o in [o for o in s.objects if o.type == 'MESH' and 'tripo_worn' in o]:
        p = E.Part(o, flat=[[1, 1, 1]] * len(o.data.materials))
        p.worn = 'head' if 'Head' in json.loads(o['tripo_worn']).get('bone', '') else 'body'
        parts.append(p)
    rig = keyer.Rig(arm)
    rig.skin = body
    rig.rest()
    if thing:
        # unit.py attach_item's frame: along the knuckles, and what lies flat to the fingers.
        kn = rig.knuckles('Right')
        along = (kn[0] - kn[3]).normalized()
        fingers = (rig.head('RightHandMiddle1') - rig.head('RightHand')).normalized()
        edge = (fingers - along * along.dot(fingers)).normalized()
        hand = rig.rot('RightHand').inverted()
        rig.sword, rig.blade_local, rig.flat_local = thing, hand @ along, hand @ along.cross(edge)
    if any(json.loads(p.ob['tripo_item']).get('hold') == 'strap' for p in parts if 'tripo_item' in p.ob):
        along = (rig.head('LeftHand') - rig.head('LeftForeArm')).normalized()
        out = Vector((0, 1, 0)) - along * along.y
        rig.shield, rig.shield_face_local = shield, rig.rot('LeftForeArm').inverted() @ out.normalized()
    fit = fitting.Fit(rig, body, cfg)
    fit.options(cfg)
    if thing:
        thing['ends'] = [min(v.co.z for v in thing.data.vertices), max(v.co.z for v in thing.data.vertices)]
    return arm, parts, [], rig, fit, stands.STANDS[cfg.get('stands', cfg['style'])](), (lambda n: False)


def plant(ob, still, fist, most=0.4):
    """What he holds slid through his hand till its lower end is on the ground, or as far as it may go: never out of his fist."""
    ob.matrix_basis = still
    bpy.context.view_layer.update()
    w = ob.matrix_world
    ends = [w @ Vector((0, 0, z)) for z in ob['ends']]
    low = min(ends, key=lambda p: p.z)
    up = (max(ends, key=lambda p: p.z) - low).normalized()
    far = (ends[1] - ends[0]).length * most
    top = max(ends, key=lambda p: p.z)
    least = min(0.0, 0.07 * (ends[1] - ends[0]).length - (top - fist).dot(up))
    go = up * max(-far, least, min(far, -low.z / max(0.3, up.z)))
    ob.matrix_world = Matrix.Translation(go) @ w
    bpy.context.view_layer.update()


def main():
    unit = sys.argv[1]
    out = U.arg('--out') or os.path.join(U.ROOT, 'game', 'web', 'models')
    path = os.path.join(out, unit + '.bin')
    file = Bin(path)
    arm, parts, hidden, rig, fit, clips, ours = archer(None) if unit == 'archers' else soldier(unit)
    E.LODS = ()
    model = E.Model(parts)
    # The same bones in the same order, or the poses would be another's.
    table = b''.join(struct.pack('<BBH3f', p, r, 0, *j) for p, r, j in model.table)
    was, now = (np.frombuffer(x, np.dtype([('p', 'u1'), ('r', 'u1'), ('z', '<u2'), ('j', '<f4', 3)])) for x in (file.table[:len(table)], table))
    if len(file.table) < len(table) or (was['p'] != now['p']).any() or np.abs(was['j'] - now['j']).max() > 0.02:
        raise SystemExit('the blend is not the one the file was made of')
    s = bpy.context.scene
    skins = [m for o in s.objects if o.type == 'MESH' for m in o.modifiers if m.type == 'ARMATURE']
    file.drop(lambda n: n.startswith(('stand', 'fidget')) or ours(n))
    held = rig.sword.matrix_basis.copy() if rig.sword else None
    for name, c in clips.items():
        loop = c['kind'] == 'loop'
        for m in skins:
            m.show_viewport = False
        rig.rest()
        act = motion.bake(rig, fit, name + '.stands', c['fn'], c['seconds'], U.FPS, loop)
        for m in skins:
            m.show_viewport = True
        U.assign(arm, act)
        n, rows = round(c["seconds"] * (SLOW if loop else QUICK)), []
        last = c['seconds'] * U.FPS
        for i in range(n if loop else n + 1):
            E.seek(1 + last * i / n)
            bpy.context.view_layer.update()
            if c.get('plant') and rig.sword:
                plant(rig.sword, held, rig.fist('Right'))
            got = model.pose(None, hidden)
            rows.append(slide(got, model) if c.get('plant') and not rig.sword else got)
        extra = file.bones - model.count      # (what hair3d.py has added goes with his head: it is put on again after this)
        if extra:
            raise SystemExit('take the hair off first: export3d.py, stand3d.py, then hair3d.py')
        file.add(name, rows, c['seconds'], loop, first=name == 'idle')
        if U.arg('--look'):
            look(U.arg('--look'), unit, name, c['seconds'], file.height, (lambda: plant(rig.sword, held, rig.fist('Right'))) if c.get('plant') and rig.sword else None)
        if held:
            rig.sword.matrix_basis = held
        U.assign(arm, None)
    file.write(path)
    print('%s: %d clips, %d poses, %.0f KB' % (path, len(file.clips), len(file.poses), os.path.getsize(path) / 1024), flush=True)


def look(folder, unit, name, seconds, height, put):
    s = bpy.context.scene
    cam = bpy.data.objects.get('look')
    if not cam:
        cam = bpy.data.objects.new('look', bpy.data.cameras.new('look'))
        s.collection.objects.link(cam)
        s.camera = cam
        s.render.engine = 'BLENDER_WORKBENCH'
        s.display.shading.color_type = 'TEXTURE'
        s.display.shading.light = 'STUDIO'
        s.render.resolution_x, s.render.resolution_y, s.render.resolution_percentage = 380, 560, 100
        cam.data.type, cam.data.ortho_scale = 'ORTHO', 1.42 * height
        cam.data.clip_end = 1000
        for o in s.objects:
            if o.name == 'arrow':
                o.hide_render = True
    for i, (u, a) in enumerate(((0.05, 25), (0.4, 25), (0.75, 25), (0.4, -70))):
        E.seek(1 + seconds * U.FPS * u)
        if put:
            put()
        a = math.radians(a)
        cam.location = (6 * height * math.cos(a), 6 * height * math.sin(a), height)
        cam.rotation_euler = (math.radians(86), 0, a + math.pi / 2)
        s.render.filepath = os.path.join(folder, '%s-%s-%d.png' % (unit, name, i))
        bpy.ops.render.render(write_still=True)


if __name__ == '__main__':
    main()
