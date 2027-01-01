"""The twins as the game has them: the shipped .bin and .webp, skinned here as the game does and rendered, every clip at three moments.

    $BPY -I tools/models/soldiers/twins_look.py [girl boy] [--out out/looks/8-twins.png] [--models game/web/models] [--clips sit,walk] [--small] [--level N]
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy  # noqa: E402
import numpy as np  # noqa: E402
from mathutils import Vector  # noqa: E402
from PIL import Image, ImageDraw, ImageFont  # noqa: E402

from lods3d import File  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../..'))
KIND = np.dtype([('name', 'S16'), ('first', '<u4'), ('n', '<u4'), ('s', '<f4'), ('loop', '<u4'), ('stride', '<f4'), ('lands', '<f4')])


def arg(name, default=None):
    return sys.argv[sys.argv.index(name) + 1] if name in sys.argv else default


class Shown:
    def __init__(self, path, level=0):
        f = File(path)
        self.V, self.T = f.lods[level]
        self.clips = {c['name'].decode(): c for c in np.frombuffer(f.clips, KIND)}
        self.M = np.frombuffer(f.rest[:-16 * f.bones], '<f2').astype(float).reshape(-1, f.bones, 3, 4)

    def at(self, clip, u):
        c = self.clips[clip]
        M = self.M[c['first'] + min(int(c['n']) - 1, int(round(u * (c['n'] - (0 if c['loop'] else 1)))))]
        V, w = self.V, self.V['w'] / 255.0
        p, q = np.c_[V['p'], np.ones(len(V))], V['n'][:, :3] / 127.0
        P = sum(np.einsum('nij,nj->ni', M[V['b'][:, i]], p) * w[:, i:i + 1] for i in range(4))
        N = sum(np.einsum('nij,nj->ni', M[V['b'][:, i], :, :3], q) * w[:, i:i + 1] for i in range(4))
        return P, N / np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-9)


def material(path, work):
    im = Image.open(path).convert('RGBA')
    w, h = im.size
    os.makedirs(work, exist_ok=True)
    name = os.path.basename(path)[:-5]
    top, low = np.array(im.crop((0, 0, w, h // 2))), np.array(im.crop((0, h // 2, w, h))).astype(float)
    n = low[..., :2] / 127.5 - 1
    nz = np.sqrt(np.maximum(0, 1 - (n ** 2).sum(-1)))
    files = {}
    for k, px in (('color', top[..., :3]), ('normal', np.dstack([low[..., :2], nz * 127.5 + 127.5]).astype('u1')), ('rough', np.repeat(low[..., 2:3], 3, 2).astype('u1'))):
        files[k] = os.path.join(work, '%s_%s.png' % (name, k))
        Image.fromarray(px).save(files[k])
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    t = m.node_tree
    b = t.nodes['Principled BSDF']

    def pic(k, raw):
        x = t.nodes.new('ShaderNodeTexImage')
        x.image = bpy.data.images.load(files[k])
        if raw:
            x.image.colorspace_settings.name = 'Non-Color'
        return x.outputs[0]
    t.links.new(pic('color', False), b.inputs['Base Color'])
    t.links.new(pic('rough', True), b.inputs['Roughness'])
    nm = t.nodes.new('ShaderNodeNormalMap')
    t.links.new(pic('normal', True), nm.inputs['Color'])
    t.links.new(nm.outputs[0], b.inputs['Normal'])
    return m


def scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    s = bpy.context.scene
    s.render.engine = 'CYCLES'
    s.cycles.device = 'CPU'
    s.cycles.samples = 20 if '--small' in sys.argv else 40
    s.cycles.use_denoising = True
    s.render.threads_mode, s.render.threads = 'FIXED', 2
    s.view_settings.view_transform = 'AgX'
    w = s.world = bpy.data.worlds.new('w')
    w.use_nodes = True
    w.node_tree.nodes['Background'].inputs[0].default_value = (0.42, 0.47, 0.55, 1)
    w.node_tree.nodes['Background'].inputs[1].default_value = 0.75
    for turn, high, power, size, tint in ((-38, 48, 3.4, 0.08, (1, 0.93, 0.83)), (150, 30, 1.3, 0.3, (0.75, 0.85, 1))):
        d = bpy.data.lights.new('sun', 'SUN')
        d.energy, d.angle, d.color = power, size, tint
        o = bpy.data.objects.new('sun', d)
        a, e = math.radians(turn), math.radians(high)
        o.rotation_euler = Vector((math.cos(a) * math.cos(e), math.sin(a) * math.cos(e), math.sin(e))).to_track_quat('Z', 'Y').to_euler()
        s.collection.objects.link(o)
    bpy.ops.mesh.primitive_plane_add(size=60)
    g = bpy.data.materials.new('ground')
    g.use_nodes = True
    g.node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value = (0.20, 0.19, 0.17, 1)
    g.node_tree.nodes['Principled BSDF'].inputs['Roughness'].default_value = 0.95
    bpy.context.object.data.materials.append(g)
    s.camera = bpy.data.objects.new('cam', bpy.data.cameras.new('cam'))
    s.collection.objects.link(s.camera)
    return s


def put(who, P, N, mat):
    V, T = who.V, who.T
    me = bpy.data.meshes.new('twin')
    me.from_pydata(P.tolist(), [], T.tolist())
    uv = me.uv_layers.new(name='uv')
    co = V['uv'][T.reshape(-1)] / 65535.0
    # (The atlas is two halves, the colours above: v there is from 0 at the top to a half.)
    uv.data.foreach_set('uv', np.c_[co[:, 0], 1 - 2 * co[:, 1]].astype('f4').ravel())
    me.materials.append(mat)
    me.polygons.foreach_set('use_smooth', np.ones(len(T), bool))
    me.normals_split_custom_set_from_vertices(N.tolist())
    ob = bpy.data.objects.new('twin', me)
    bpy.context.scene.collection.objects.link(ob)
    return ob


def shoot(s, look, far, turn, high, lens, size, path):
    a, e = math.radians(turn), math.radians(high)
    c = s.camera
    c.data.lens = lens
    c.location = Vector(look) + Vector((math.cos(a) * math.cos(e), math.sin(a) * math.cos(e), math.sin(e))) * far
    c.rotation_euler = (c.location - Vector(look)).to_track_quat('Z', 'Y').to_euler()
    s.render.resolution_x, s.render.resolution_y = size
    s.render.filepath = path
    bpy.ops.render.render(write_still=True)
    return Image.open(path).convert('RGB')


def main():
    who = [a for a in sys.argv[1:] if a in ('girl', 'boy')] or ['girl', 'boy']
    models = arg('--models', os.path.join(ROOT, 'game/web/models'))
    out = arg('--out', os.path.join(ROOT, 'out/looks/8-twins.png'))
    work = os.path.join(ROOT, 'out/models-lab/twins/look')
    size = (220, 300) if '--small' in sys.argv else (320, 440)
    only = arg('--clips')
    s = scene()
    sheets = []
    for w in who:
        m = Shown(os.path.join(models, 'twin_%s.bin' % w), int(arg('--level', 0)))
        mat = material(os.path.join(models, 'twin_%s.webp' % w), work)
        tmp = os.path.join(work, w + '.png')
        cells = []

        def shot(clip, u, says, turn=-32, look=(0.03, 0, 0.66), far=4.9, high=8, lens=100):
            P, N = m.at(clip, u)
            ob = put(m, P, N, mat)
            cells.append((says, shoot(s, look, far, turn, high, lens, size, tmp)))
            bpy.data.objects.remove(ob)
        if not only:
            for says, turn in (('front', 0), ('side', -90), ('back', 180)):
                shot('idle', 0, says, turn)
            shot('idle', 0, 'face', -12, (0.04, 0, 1.12), 2.2, 2, 150)
            shot('relief', 1, 'face, relieved', -24, (0.14, 0, 1.11), 2.2, 2, 150)
            shot('sit', 0.47, 'face, huddled', -20, (-0.03, 0, 0.60), 2.4, 5, 150)
        for clip in (only.split(',') if only else ('idle', 'sit', 'rise', 'walk', 'run', 'relief', 'celebrate')):
            for u in {'idle': (0.20, 0.52, 0.80), 'sit': (0.10, 0.47, 0.72), 'rise': (0.25, 0.52, 0.78), 'walk': (0.0, 0.25, 0.5), 'run': (0.0, 0.2, 0.5), 'relief': (0.25, 0.56, 1.0), 'celebrate': (0.25, 0.45, 0.70)}[clip]:
                turn = float(arg('--turn', {'walk': -68, 'run': -68, 'rise': -58, 'sit': -40}.get(clip, -32)))
                shot(clip, u, '%s %.1f s' % (clip, u * m.clips[clip]['s']), turn)
        sheets.append((w, cells))
    across = int(arg('--across', 9 if not only else 3 * min(3, len(only.split(',')))))
    rows = sum(-(-len(c) // across) for _, c in sheets)
    W, H = size
    page = Image.new('RGB', (across * W, rows * H + 26 * len(sheets)), (28, 27, 26))
    d, y = ImageDraw.Draw(page), 0
    font = ImageFont.load_default(15)
    for w, cells in sheets:
        d.text((8, y + 4), 'THE TWINS: the %s' % w, fill=(235, 220, 190), font=font)
        y += 26
        for i, (says, im) in enumerate(cells):
            x, r = i % across * W, y + i // across * H
            page.paste(im, (x, r))
            d.text((x + 7, r + 5), says, fill=(250, 245, 230), font=font, stroke_width=2, stroke_fill=(20, 20, 20))
        y += -(-len(cells) // across) * H
    os.makedirs(os.path.dirname(out), exist_ok=True)
    page.save(out)
    print(out, page.size)


if __name__ == '__main__':
    main()
