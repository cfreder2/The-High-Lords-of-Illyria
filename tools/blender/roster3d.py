"""A type of the coded roster (sprites/: modelled, rigged and keyed from numbers, no downloads) as a model the game
animates itself, in the file tools/sprites/tripo/export3d.py describes.

    $BPY tools/blender/roster3d.py UNIT [--work WORK] [--out game/web/models]        -> OUT/UNIT.bin, WORK/units/UNIT/*.png
    python3 tools/sprites/tripo/export3d_atlas.py UNIT [--work WORK] [--out ...]     -> OUT/UNIT.webp

All its parts become one skin. The procedural materials are baked into one picture (the side's cloth in the key blue, as
the Tripo models have it), with a normal map, roughness and metal. The sheet's 26 keyed frames are read back from the
rig (its constraints solved) and a smooth curve is put through them, 24 poses a second; a man on foot has his standing,
marching and fighting solved frame by frame instead (sprites/afoot.py).
"""
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
sys.path[:0] = [HERE, os.path.join(ROOT, 'tools', 'sprites', 'tripo'), os.path.join(ROOT, 'tools', 'sprites')]

import bpy  # noqa: E402
import bmesh  # noqa: E402
import numpy as np  # noqa: E402
from mathutils import Matrix, Quaternion, Vector  # noqa: E402

import export3d as E  # noqa: E402  (tools/sprites/tripo: the file, its levels of detail)
import layout  # noqa: E402
from sprites import render, rig, units  # noqa: E402
from sprites import afoot, human  # noqa: E402
from sprites import beasts, beasts2, roster, roster2  # noqa: E402,F401  (they register themselves)

TRIANGLES = 9000
SIDE = 2048                       # of the baked pictures; the atlas halves them
IDLE, WALK, FLINCH, DIE = 2.2, 1.0, 0.3, 1.0
FLIERS = ('griffins', 'pegasi', 'dragons', 'archons')
KEY_BLUE = np.array((0.0, 0.28, 1.0))   # hue 0.62, as export3d_atlas.py looks for it


def arg(name, default=None):
    return sys.argv[sys.argv.index(name) + 1] if name in sys.argv else default


def one_skin(arm):
    """Every part at rest, smoothed and thickened, joined into one mesh, both sides of a thin sheet made."""
    s = bpy.context.scene
    arm.data.pose_position = 'REST'
    made = []
    for o in [o for o in s.objects if o.type == 'MESH']:
        for m in o.modifiers:
            if m.type == 'SUBSURF':
                m.levels = min(m.levels, 1)
            if m.type == 'ARMATURE':
                m.show_viewport = False
        bpy.context.view_layer.update()
        dg = bpy.context.evaluated_depsgraph_get()
        me = bpy.data.meshes.new_from_object(o.evaluated_get(dg), preserve_all_data_layers=True, depsgraph=dg)
        c = bpy.data.objects.new(o.name + '_skin', me)
        s.collection.objects.link(c)
        if not c.vertex_groups:
            for g in o.vertex_groups:
                c.vertex_groups.new(name=g.name)
        bm = bmesh.new()
        bm.from_mesh(me)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        # The renderer draws front faces only: a sheet with an edge gets a back.
        todo, open_faces = set(bm.faces), []
        while todo:
            stack = [todo.pop()]
            isle, edge = [], False
            while stack:
                f = stack.pop()
                isle.append(f)
                for e in f.edges:
                    edge = edge or e.is_boundary
                    for g in e.link_faces:
                        if g in todo:
                            todo.discard(g)
                            stack.append(g)
            if edge:
                open_faces += isle
        if open_faces:
            back = bmesh.ops.duplicate(bm, geom=open_faces)['geom']
            faces = [f for f in back if isinstance(f, bmesh.types.BMFace)]
            bmesh.ops.reverse_faces(bm, faces=faces)
            for v in {v for f in faces for v in f.verts}:
                v.co += v.normal * -0.0005
        bm.to_mesh(me)
        bm.free()
        made.append(c)
        o.hide_render = True
    bpy.ops.object.select_all(action='DESELECT')
    for c in made:
        c.select_set(True)
    bpy.context.view_layer.objects.active = made[0]
    bpy.ops.object.join()
    ob = bpy.context.view_layer.objects.active
    ob.name = 'body'
    me = ob.data
    me.use_auto_texspace = False
    me.texspace_location, me.texspace_size = (0, 0, 1), (1, 1, 1)
    have = sum(len(p.vertices) - 2 for p in me.polygons)
    if have > TRIANGLES:
        m = ob.modifiers.new('cut', 'DECIMATE')
        m.ratio, m.use_collapse_triangulate = TRIANGLES / have, True
        bpy.ops.object.modifier_apply(modifier='cut')
    ob.data.shade_smooth()
    print('one skin: %d triangles, of %d' % (sum(len(p.vertices) - 2 for p in ob.data.polygons), have), flush=True)
    return ob


def unwrap(ob):
    me = ob.data
    old = me.uv_layers[0].name
    new = me.uv_layers.new(name='atlas')
    me.uv_layers.active = new
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.uv.smart_project(angle_limit=math.radians(70), island_margin=0.0025, area_weight=0.3)
    bpy.ops.object.mode_set(mode='OBJECT')
    me.uv_layers[old].active_render = True       # the materials' weave and streaks run on their own


def bake(ob, folder):
    """The materials into pictures: colour (cloth in the key blue), normal, roughness, metal."""
    s = bpy.context.scene
    s.cycles.samples, s.cycles.use_denoising = 1, False
    s.render.bake.margin = 12
    mats = [m for m in ob.data.materials]

    def picture(kind, bake_type='EMIT', samples=1, data=True):
        im = bpy.data.images.new(kind, SIDE, SIDE, float_buffer=False)
        if data:
            im.colorspace_settings.name = 'Non-Color'
        for m in mats:
            n = m.node_tree.nodes.new('ShaderNodeTexImage')
            n.image = im
            m.node_tree.nodes.active = n
        s.cycles.samples = samples
        bpy.ops.object.bake(type=bake_type, use_clear=True)
        a = np.empty(SIDE * SIDE * 4, np.float32)
        im.pixels.foreach_get(a)
        return a.reshape(SIDE, SIDE, 4)[::-1, :, :3].copy()

    normal = picture('normal', 'NORMAL')
    s.world.light_settings.distance = 0.35
    shade = picture('shade', 'AO', 48)
    says = {}
    for m in mats:
        nt = m.node_tree
        b = next(n for n in nt.nodes if n.type == 'BSDF_PRINCIPLED')
        em = [n for n in nt.nodes if n.type == 'EMISSION' and any(l.to_node.type == 'ADD_SHADER' for l in n.outputs[0].links)]
        out = next(n for n in nt.nodes if n.type == 'OUTPUT_MATERIAL')
        flat = nt.nodes.new('ShaderNodeEmission')
        nt.links.new(flat.outputs[0], out.inputs['Surface'])
        says[m.name] = (b, flat, nt, em)

    def of(value):
        for m in mats:
            b, flat, nt, em = says[m.name]
            c = flat.inputs['Color']
            for l in list(c.links):
                nt.links.remove(l)
            v = value(m, b, em)
            if isinstance(v, tuple):
                c.default_value = v
            else:
                nt.links.new(v, c)

    def colour(m, b, em):
        if em:                                   # what glows: its light, as bright as a picture goes
            return tuple(min(1.0, x) for x in em[0].inputs['Color'].default_value[:3]) + (1.0,)
        c = b.inputs['Base Color']
        return c.links[0].from_socket if c.is_linked else tuple(c.default_value)

    def grey(name):
        return lambda m, b, em: (b.inputs[name].default_value,) * 3 + (1.0,)

    of(colour)
    rgb = picture('colour', data=False)
    of(grey('Roughness'))
    rough = picture('rough')
    of(grey('Metallic'))
    metal = picture('metal')
    of(lambda m, b, em: (1.0,) * 4 if m.name.split('.')[0] == 'team' else (0.0, 0.0, 0.0, 1.0))
    team = picture('team')[..., :1] > 0.5
    of(lambda m, b, em: (1.0,) * 4 if em else (0.0, 0.0, 0.0, 1.0))
    glows = picture('glows')[..., :1] > 0.5
    # The game lights the picture as it is stored, and brightens it: stored darker, so that it comes out as the sheets did.
    rgb = np.where(glows, rgb, np.power(rgb, 1.7) * (0.45 + 0.55 * shade))
    rgb = np.where(team, rgb.max(2, keepdims=True) * KEY_BLUE, rgb)
    from PIL import Image
    os.makedirs(folder, exist_ok=True)
    for name, a in (('color', rgb), ('Normal', normal), ('baked_roughness', rough), ('baked_metallic', metal)):
        Image.fromarray(np.uint8(np.clip(a, 0, 1) * 255 + 0.5)).save(os.path.join(folder, name + '.png'))
    print('baked: %.0f%% cloth' % (100 * team.mean()), flush=True)
    # One plain material holding the picture, which is what the writer looks for.
    m = bpy.data.materials.new('baked')
    m.use_nodes = True
    t = m.node_tree.nodes.new('ShaderNodeTexImage')
    t.image = bpy.data.images.load(os.path.join(folder, 'color.png'))
    b = next(n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED')
    m.node_tree.links.new(t.outputs['Color'], b.inputs['Base Color'])
    ob.data.materials.clear()
    ob.data.materials.append(m)
    ob.data.uv_layers.remove(next(u for u in ob.data.uv_layers if u.name != 'atlas'))
    ob.data.uv_layers[0].active_render = True


def keys_of(arm):
    """Each of the 26 frames as the solved rig stands: every bone's place in its parent's space."""
    arm.data.pose_position = 'POSE'
    out = []
    for f in range(1, rig.FRAMES + 1):
        bpy.context.scene.frame_set(f)
        bpy.context.view_layer.update()
        row = {}
        for pb in arm.pose.bones:
            m = pb.parent.matrix.inverted() @ pb.matrix if pb.parent else pb.matrix.copy()
            row[pb.name] = m.decompose()
        out.append(row)
    return out


def solved(arm, B, moves):
    """afoot.py's clips: name -> every pose's bones in their parents' space, with what the file says of the clip."""
    arm.data.pose_position = 'POSE'
    act, arm.animation_data.action = arm.animation_data.action, None
    out = {}
    for name, seconds, loop, stride, lands, pose in moves:
        n, poses = max(4, round(seconds * E.RATE)), []
        for i in range(n if loop else n + 1):
            rig.apply(arm, human.to_pose(pose(seconds * i / n), B))
            bpy.context.view_layer.update()
            poses.append({pb.name: pb.parent.matrix.inverted() @ pb.matrix if pb.parent else pb.matrix.copy() for pb in arm.pose.bones})
        out[name] = (seconds, loop, stride, lands, poses)
    arm.animation_data.action = act
    return out


def curve(a, b, c, d, t):
    return b + (c - a) * (0.5 * t) + (a * 2 - b * 5 + c * 4 - d) * (0.5 * t * t) + (b * 3 - a - c * 3 + d) * (0.5 * t * t * t)


def between(keys, x, loop):
    """The pose at x (0 .. len, in keys) along a smooth curve through them."""
    n = len(keys)
    i = int(math.floor(x + 1e-9))
    t = x - i
    if not loop and i >= n - 1:
        i, t = n - 2, 1.0
    at = [keys[(i + k) % n] if loop else keys[min(n - 1, max(0, i + k))] for k in (-1, 0, 1, 2)]
    out = {}
    for name in keys[0]:
        l, q, s = zip(*(k[name] for k in at))
        q = [np.array(v) for v in q]
        for k in range(1, 4):
            if q[k].dot(q[k - 1]) < 0:
                q[k] = -q[k]
        # What is hidden is hidden at once (a loosed stone does not shrink away).
        size = s[2] if t > 0.999 else s[1]
        out[name] = Matrix.LocRotScale(Vector(curve(*l, t)), Quaternion(curve(*q, t)).normalized(), size)
    return out


def main():
    unit = sys.argv[1]
    work = os.path.expanduser(arg('--work') or os.environ.get('TRIPO_WORK') or '~/Downloads/tripo_work')
    folder = os.path.join(work, 'units', unit)
    out = arg('--out') or os.path.join(ROOT, 'game', 'web', 'models')
    render.reset()
    arm = units.TYPES[unit][1]()
    B, moves = afoot.man(unit)
    own = solved(arm, B, moves) if moves else {}
    keys = keys_of(arm)
    ob = one_skin(arm)
    unwrap(ob)
    bake(ob, os.path.join(folder, 'baked'))
    ob.parent = arm
    bpy.context.scene.frame_set(1)
    arm.data.pose_position = 'REST'
    bpy.context.view_layer.update()
    model = E.Model([E.Part(ob, arm, team=True)])
    order = [pb.name for pb in arm.pose.bones if not pb.parent]
    for n in order:
        order += [c.name for c in arm.pose.bones[n].children]
    parent = {pb.name: pb.parent.name if pb.parent else None for pb in arm.pose.bones}
    world = arm.matrix_world.copy()

    def matrices(local):
        m = {}
        for n in order:
            m[n] = m[parent[n]] @ local[n] if parent[n] else local[n]
        return np.array([np.array(world @ m[n] @ r)[:3] for (_, n), r in zip(model.bones, model.rest)])

    part = {a: keys[rig.FIRST[a]:rig.FIRST[a] + n] for a, n in rig.ANIMS}
    plan = [('idle', part['idle'], IDLE, True)]
    if unit in FLIERS:
        plan += [('walk', part['walk'][:4], WALK, True), ('fly', part['walk'][4:], 1 / 1.1, True)]
    else:
        plan += [('walk', part['walk'], WALK, True)]
    # A blow ends where the idle begins; the sheet cut from the one to the other.
    plan += [('attack', part['attack'], layout.UNITS[unit][3], False), ('flinch', part['flinch'] + part['idle'][:1], FLINCH, False),
             ('die_back', part['idle'][:1] + part['die'], DIE, False)]
    if own:
        stood = [{b: m.decompose() for b, m in own['idle'][4][0].items()}]
        plan = [(n, stood[:1] + ks[1:] if n == 'die_back' else ks[:-1] + stood if n == 'flinch' else ks, s, l) for n, ks, s, l in plan]
    baked, clips = [], []
    for name, (seconds, loop, stride, lands, poses) in own.items():
        clips.append((name, len(baked), len(poses), seconds, loop, stride, lands))
        baked += [matrices(p) for p in poses]
    for name, ks, seconds, loop in plan:
        if name in own:
            continue
        n = max(4, round(seconds * E.RATE))
        first = len(baked)
        for i in range(n if loop else n + 1):
            baked.append(matrices(between(ks, i / n * (len(ks) if loop else len(ks) - 1), loop)))
        clips.append((name, first, len(baked) - first, seconds, loop, 0.0))
    E.write(unit, folder, out, model, baked, clips, layout.UNITS[unit][2])


main()
