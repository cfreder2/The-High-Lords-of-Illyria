"""What a unit wears that its Tripo model lacks: horns, a hat, a beard, a tail, wings, made here from the coded roster's
shapes (tools/blender/sprites) in plain colours. A config's "worn": [{"name", "made", "bone", "at", ...}]: `made` a function
below, `bone` what carries it, `at` metres from the crown of the head (or the bone's head, if it is not a head), the
unit facing +x at rest. Each is a separate stiff object on its bone; "sway" lets it beat or swing about its root
(export3d.py: degrees, by clip)."""
import json
import math
import os
import sys

sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'blender')))
import bpy
from mathutils import Matrix, Vector

from sprites import batwing, gear, geo, rig as srig

X, Y, Z = Vector((1, 0, 0)), Vector((0, 1, 0)), Vector((0, 0, 1))
COLOURS = {'horn': (0.30, 0.24, 0.16), 'horn_dark': (0.035, 0.028, 0.024), 'hat': (0.022, 0.022, 0.06), 'gold': (0.50, 0.32, 0.09),
           'white': (0.52, 0.50, 0.46), 'skin': (0.22, 0.022, 0.014), 'membrane': (0.05, 0.014, 0.034), 'wing_bone': (0.09, 0.03, 0.07),
           'pearl': (0.72, 0.62, 0.42)}
W = {'on': 1.0}


def horns(p, it):
    """A pair from the brow: out, up, and back or round."""
    for side in (1, -1):
        at, d = Vector((0, side * it.get('apart', 0.07), 0)), Vector((-it.get('back', 0.3), side * it.get('spread', 0.6), it.get('rise', 0.9))).normalized()
        pts, radii = [], []
        for k in range(9):
            pts.append(at.copy())
            radii.append(it.get('thick', 0.028) * (1 - 0.92 * k / 8) + 0.001)
            d = (d + Vector((it.get('curl', 0.25), 0, 0.10))).normalized() if k else d
            at = at + d * it['size_m'] / 8
        p.chain(pts, radii, it.get('colour', 'horn'), [W] * 9, hint=X, n=9)


def spire(p, it):
    """One straight horn, turned like a shell."""
    d = Vector((0.75, 0, 0.66)).normalized()
    n = 24
    pts = [d * (it['size_m'] * k / n) for k in range(n + 1)]
    radii = [(0.034 * (1 - k / n) + 0.002) * (1.0 if k % 2 else 0.84) for k in range(n + 1)]
    p.chain(pts, radii, 'pearl', [W] * (n + 1), hint=Y, n=9)


def hat(p, it):
    """A wizard's: a broad brim, a tall crown bent back, a gold band."""
    r, h = it.get('round', 0.135), it['size_m']
    brim = lambda z, k: {'c': Vector((0, 0, z)), 'u': X, 'v': Y, 'ru': r * k, 'rv': r * k * 0.95, 'w': W, 'shape': lambda th: 1 + 0.05 * math.sin(3 * th)}
    p.loft([brim(-0.022, 2.1), brim(-0.004, 2.12), brim(0.012, 1.02)], 'hat', n=24, cap0=True, cap1=False)
    pts, radii = [], []
    for k in range(9):
        t = k / 8
        pts.append(Vector((-0.55 * h * t ** 2.4, 0.03 * math.sin(5 * t), h * (t - 0.18 * t ** 3))))
        radii.append(r * (1 - t) ** 0.85 + 0.004)
    p.chain(pts, radii, lambda j, s: 'gold' if j == 0 else 'hat', [W] * 9, hint=X, n=18, cap0=False)


def beard(p, it):
    """From the jaw down over the breast."""
    rings = []
    for k in range(8):
        t = k / 7
        rings.append({'c': Vector((0.035 * math.sin(2.4 * t), 0, -it['size_m'] * t)), 'u': X, 'v': Y, 'ru': 0.050 * (1 - 0.75 * t) + 0.004,
                      'rv': 0.075 * (1 - 0.85 * t ** 1.4) + 0.004, 'w': W, 'shape': lambda th, t=t: 1 + 0.09 * math.sin(9 * th + 5 * t)})
    p.loft(rings, 'white', n=20)


def tail(p, it):
    """Down, back and up again to a spade."""
    L = it['size_m']
    n = 14
    pts = [Vector((-L * 0.75 * t, 0.10 * L * math.sin(5 * t), -L * 0.62 * math.sin(2.5 * t) + 0.12 * L * t * t)) for t in (k / n for k in range(n + 1))]
    p.chain(pts, [0.045 * L * (1 - 0.78 * k / n) for k in range(n + 1)], it.get('colour', 'skin'), [W] * (n + 1), hint=Z, n=9)
    d = (pts[-1] - pts[-2]).normalized()
    side = d.cross(Y).normalized()
    p.chain([pts[-1] - d * 0.02 * L, pts[-1] + d * 0.05 * L, pts[-1] + d * 0.20 * L], [(0.012 * L, 0.02 * L), (0.02 * L, 0.085 * L), (0.002, 0.002)],
            it.get('colour', 'skin'), [W] * 3, hint=side, n=8)


def wing(p, it):
    """A bat's, half open: posed once from batwing.py's bones, then stiff."""
    side = it['side']
    w = batwing.BatWing('', side, Vector((0, 0, 0)), span=it['size_m'], body_attach=Vector((-0.10, 0.02 * side, -0.30 * it['size_m'])),
                        membrane='membrane', bone_mat='wing_bone')
    part = geo.Part('w')
    w.build(part, part)
    bones = {b.name: b for b in w.bones()}
    pose = srig.Pose()
    w.pose(pose, it.get('fold', 0.22), 34, 28, twist=8)
    world = {'chest': Matrix()}

    def of(name):
        if name not in world:
            b = bones[name]
            q = Matrix()
            for axis, deg in pose.get(name, []):
                q = Matrix.Rotation(math.radians(deg), 4, Vector(axis)) @ q
            world[name] = of(b.parent) @ Matrix.Translation(b.head) @ q @ Matrix.Translation(-b.head)
        return world[name]
    first = len(p.verts)
    for v, ws in zip(part.verts, part.weights):
        total = sum(ws.values())
        p.vert(sum(((of(b) @ v) * (x / total) for b, x in ws.items()), Vector()), W)
    for f, m, uv in zip(part.faces, part.face_mat, part.uvs):
        f = tuple(first + i for i in f)
        name = part.materials[m]
        p.face(f, name)
        if name == 'membrane':                   # seen from both sides
            p.face(f[::-1], name)


MADE = {f.__name__: f for f in (horns, spire, hat, beard, tail, wing)}


def plain(name):
    m = bpy.data.materials.new('worn_' + name)
    m.use_nodes = True
    b = next(n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED')
    b.inputs['Base Color'].default_value = (*COLOURS[name], 1)
    b.inputs['Roughness'].default_value = 0.6
    return m


def put_on(it, scene, arm, bone, origin, scale=1.0):
    """Make it and fix it to arm's bone, its root at origin (world) + it["at"]; the armature stands at rest."""
    p = geo.Part(it['name'])
    MADE[it['made']](p, it)
    turn = Matrix.Rotation(math.radians(it.get('pitch', 0)), 4, 'Y')
    ob = p.make(scene.collection, materials={n: plain(n) for n in p.materials}, subdiv=0)
    import bmesh
    if it['made'] != 'wing':
        bm = bmesh.new()
        bm.from_mesh(ob.data)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        bm.to_mesh(ob.data)
        bm.free()
    ob.data.transform(turn)
    ob.parent, ob.parent_type, ob.parent_bone = arm, 'BONE', bone
    bpy.context.view_layer.update()
    ob.matrix_world = Matrix.Translation(origin + Vector(it.get('at', (0, 0, 0))))
    bpy.context.view_layer.update()
    ob['tripo_worn'] = json.dumps(it)
    print('worn %s on %s: %d faces' % (it['name'], bone, len(ob.data.polygons)), flush=True)
    return ob


def swing(it, clip, u):
    """A worn thing's turn about its root in a clip, u 0..1 through it: a matrix in the unit's own frame."""
    s = it.get('sway')
    if not s:
        return Matrix()
    a = 2 * math.pi * u
    if it['made'] == 'wing':
        side = it['side']
        beat = {'idle': 0.35 * math.sin(a), 'walk': 0.45 * math.sin(a), 'run': -0.2 + 0.8 * math.sin(a), 'celebrate': 0.5 + 0.8 * math.sin(3 * a),
                'attack': math.sin(math.pi * min(1.0, u / 0.45)) * 1.3 - math.sin(math.pi * u) * 0.5, 'flinch': math.sin(math.pi * u)}.get(clip, -1.6 * min(1.0, 1.6 * u))
        return Matrix.Rotation(math.radians(s * beat * side), 4, 'X')
    turn = {'idle': math.sin(a), 'walk': math.sin(a), 'run': 0.8 * math.sin(a), 'celebrate': math.sin(2 * a)}.get(clip, 0.6 * math.sin(2 * a) * (1 - u))
    return Matrix.Rotation(math.radians(s * turn), 4, 'Z')
