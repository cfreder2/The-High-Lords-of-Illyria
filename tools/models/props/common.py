"""Shared helpers for the prop scripts (wreck.py, well.py, mill.py).

Geometry is assembled from numpy "pieces", joined into one mesh, unwrapped,
and its colour is baked from procedural paint shaders into one 1024 texture.
"""
import os, math, random
import numpy as np
import bpy, bmesh
from mathutils import Vector, Matrix, noise as mnoise
from bpy_extras.object_utils import world_to_camera_view

HERE = os.path.abspath(os.environ.get('PROP_OUT', 'out/models-lab/props'))  # where the .blend, picture and previews go
PI = math.pi


def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.render.engine = 'CYCLES'
    sc.cycles.device = 'CPU'
    sc.render.threads_mode = 'FIXED'
    sc.render.threads = 4
    return sc


# ------------------------------------------------------------------ maths
def norm(v):
    v = np.asarray(v, float)
    n = np.linalg.norm(v, axis=-1, keepdims=True)
    return v / np.maximum(n, 1e-9)


def M_rot(axis, deg):
    return np.array(Matrix.Rotation(math.radians(deg), 4, axis))


def M_tr(v):
    M = np.eye(4)
    M[:3, 3] = v
    return M


def M_sc(v):
    M = np.eye(4)
    M[0, 0], M[1, 1], M[2, 2] = v
    return M


def M_about(pivot, M):
    return M_tr(pivot) @ M @ M_tr(-np.asarray(pivot, float))


def chain(*Ms):
    """chain(A, B, C) applies A first, then B, then C."""
    R = np.eye(4)
    for M in Ms:
        R = M @ R
    return R


def apply(M, V):
    V = np.asarray(V, float)
    return V @ M[:3, :3].T + M[:3, 3]


def M_look(z_axis, x_hint=(1, 0, 0)):
    """Rotation whose local +Z points along z_axis."""
    z = norm(z_axis)
    x = np.asarray(x_hint, float)
    x = x - z * np.dot(x, z)
    if np.linalg.norm(x) < 1e-6:
        x = np.array([0, 1, 0.0]) - z * z[1]
    x = norm(x)
    y = np.cross(z, x)
    M = np.eye(4)
    M[:3, 0], M[:3, 1], M[:3, 2] = x, y, z
    return M


def nvec(p, scale=1.0, seed=0.0):
    return np.array(mnoise.noise_vector(Vector((p[0] * scale + seed, p[1] * scale - seed * .7, p[2] * scale + seed * 1.3))))


def jitter(V, amp, scale, seed=0.0):
    V = np.asarray(V, float)
    if amp == 0:
        return V
    return V + np.array([nvec(p, scale, seed) for p in V]) * amp


# ------------------------------------------------------------------ primitives (return V, F, face-flags)
def box(sx, sy, sz, center=(0, 0, 0)):
    x, y, z = sx / 2, sy / 2, sz / 2
    V = np.array([[-x, -y, -z], [x, -y, -z], [x, y, -z], [-x, y, -z],
                  [-x, -y, z], [x, -y, z], [x, y, z], [-x, y, z]]) + np.asarray(center, float)
    F = [[0, 3, 2, 1], [4, 5, 6, 7], [0, 1, 5, 4], [1, 2, 6, 5], [2, 3, 7, 6], [3, 0, 4, 7]]
    return V, F


def frames(P, up=(0, 0, 1)):
    P = np.asarray(P, float)
    T = np.gradient(P, axis=0)
    T = norm(T)
    up = np.asarray(up, float)
    A = np.cross(up, T)
    bad = np.linalg.norm(A, axis=1) < 1e-4
    if bad.any():
        A[bad] = np.cross([1, 0, 0], T[bad])
    A = norm(A)
    B = norm(np.cross(T, A))
    return A, B


def sweep(P, A, B, prof, scale=None, caps=True):
    """Sweep a 2D profile (m,2) along path P with per-point frame A,B."""
    P = np.asarray(P, float)
    prof = np.asarray(prof, float)
    k, m = len(P), len(prof)
    if scale is None:
        scale = np.ones(k)
    scale = np.asarray(scale, float)
    if scale.ndim == 1:
        scale = np.stack([scale, scale], 1)
    V = (P[:, None, :] + (prof[None, :, 0:1] * scale[:, None, 0:1]) * A[:, None, :]
         + (prof[None, :, 1:2] * scale[:, None, 1:2]) * B[:, None, :]).reshape(-1, 3)
    F = []
    for i in range(k - 1):
        for j in range(m):
            jn = (j + 1) % m
            F.append([i * m + j, i * m + jn, (i + 1) * m + jn, (i + 1) * m + j])
    if caps:
        F.append(list(range(m))[::-1])
        F.append([(k - 1) * m + j for j in range(m)])
    return V, F


def circle(r, n, phase=0.0):
    a = np.linspace(0, 2 * PI, n, endpoint=False) + phase
    return np.stack([np.cos(a) * r, np.sin(a) * r], 1)


def rect(w, h):
    return np.array([[-w / 2, -h / 2], [w / 2, -h / 2], [w / 2, h / 2], [-w / 2, h / 2]])


def tube(P, prof, up=(0, 0, 1), scale=None, caps=True):
    A, B = frames(P, up)
    return sweep(P, A, B, prof, scale, caps)


def slab(S, N, t):
    """Thick sheet from surface grid S (nu,nv,3) with normals N, extruded by -N*t.
    Returns V, F, flags (1 = outer face, 0 = inner face, .5 = edges)."""
    nu, nv, _ = S.shape
    O = S.reshape(-1, 3)
    I = (S - N * t).reshape(-1, 3)
    V = np.concatenate([O, I])
    off = nu * nv
    idx = lambda i, j: i * nv + j
    F, fl = [], []
    for i in range(nu - 1):
        for j in range(nv - 1):
            a, b, c, d = idx(i, j), idx(i + 1, j), idx(i + 1, j + 1), idx(i, j + 1)
            F.append([a, b, c, d]); fl.append(1.0)
            F.append([d + off, c + off, b + off, a + off]); fl.append(0.0)
    ring = [idx(i, 0) for i in range(nu)] + [idx(nu - 1, j) for j in range(1, nv)] + \
           [idx(i, nv - 1) for i in range(nu - 2, -1, -1)] + [idx(0, j) for j in range(nv - 2, 0, -1)]
    for q in range(len(ring)):
        a, b = ring[q], ring[(q + 1) % len(ring)]
        F.append([b, a, a + off, b + off]); fl.append(0.5)
    return V, F, fl


def ico(r, subdiv=1, seed=0, amp=0.25, squash=(1, 1, 1)):
    bm = bmesh.new()
    bmesh.ops.create_icosphere(bm, subdivisions=subdiv, radius=1.0)
    V = np.array([v.co[:] for v in bm.verts])
    F = [[v.index for v in f.verts] for f in bm.faces]
    bm.free()
    V = V * (1 + amp * np.array([mnoise.noise(Vector(p * 1.3 + seed * 3.1)) for p in V]))[:, None]
    return V * r * np.asarray(squash, float), F


def grid_surface(fn, us, vs):
    """fn(u,v) -> point. returns (nu,nv,3)"""
    return np.array([[fn(u, v) for v in vs] for u in us])


# ------------------------------------------------------------------ mesh assembly
class Pieces:
    def __init__(self, mats):
        self.mats = list(mats)
        self.p = []

    def add(self, V, F, mat, rnd=None, lz=None, ff=None, tag=None, pv=None):
        V = np.asarray(V, float).copy()
        if rnd is None:
            rnd = random.random()
        if lz is None:
            lz = V[:, 2].copy()
        elif np.isscalar(lz):
            lz = np.full(len(V), float(lz))
        if ff is None:
            ff = np.full(len(F), 0.5)
        elif np.isscalar(ff):
            ff = np.full(len(F), float(ff))
        if pv is None:
            pv = np.full(len(V), 0.5)
        d = dict(pv=np.asarray(pv, float), V=V, F=[list(f) for f in F], mat=self.mats.index(mat), rnd=rnd, lz=np.asarray(lz, float),
                 ff=np.asarray(ff, float), tag=tag)
        self.p.append(d)
        return d

    def transform(self, M, tag=None, fn=None):
        for d in self.p:
            if tag is None or d['tag'] == tag or (isinstance(tag, (list, tuple, set)) and d['tag'] in tag):
                d['V'] = apply(M, d['V']) if fn is None else fn(d['V'])

    def all_verts(self):
        return np.concatenate([d['V'] for d in self.p])

    def tris(self):
        return sum(len(f) - 2 for d in self.p for f in d['F'])

    def to_object(self, name, merge=False):
        V, F, FM, FR, FF, LZ, PV = [], [], [], [], [], [], []
        n = 0
        for d in self.p:
            V.append(d['V']); LZ.append(d['lz']); PV.append(d['pv'])
            for f in d['F']:
                F.append([i + n for i in f])
            FM += [d['mat']] * len(d['F'])
            FR += [d['rnd']] * len(d['F'])
            FF += list(d['ff'])
            n += len(d['V'])
        V = np.concatenate(V)
        me = bpy.data.meshes.new(name)
        me.from_pydata(V.tolist(), [], F)
        me.update()
        me.polygons.foreach_set('material_index', np.array(FM, np.int32))
        a = me.attributes.new('lz', 'FLOAT', 'POINT'); a.data.foreach_set('value', np.concatenate(LZ).astype(np.float32))
        a = me.attributes.new('pv', 'FLOAT', 'POINT'); a.data.foreach_set('value', np.concatenate(PV).astype(np.float32))
        a = me.attributes.new('rnd', 'FLOAT', 'FACE'); a.data.foreach_set('value', np.array(FR, np.float32))
        a = me.attributes.new('ff', 'FLOAT', 'FACE'); a.data.foreach_set('value', np.array(FF, np.float32))
        bm = bmesh.new(); bm.from_mesh(me)
        if merge:
            bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-4)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        bm.to_mesh(me); bm.free()
        me.validate()
        ob = bpy.data.objects.new(name, me)
        bpy.context.scene.collection.objects.link(ob)
        return ob


# ------------------------------------------------------------------ shader graph helper
class G:
    def __init__(self, mat):
        try:
            mat.use_nodes = True
        except Exception:
            pass
        self.nt = mat.node_tree
        self.nt.nodes.clear()
        self.L = self.nt.links

    def set(self, sock, v):
        if isinstance(v, bpy.types.NodeSocket):
            self.L.new(v, sock)
        elif isinstance(v, bpy.types.Node):
            self.L.new(v.outputs[0], sock)
        else:
            if sock.type == 'RGBA' and not np.isscalar(v) and len(v) == 3:
                v = tuple(v) + (1.0,)
            elif sock.type == 'RGBA' and np.isscalar(v):
                v = (v, v, v, 1.0)
            elif sock.type == 'VECTOR' and np.isscalar(v):
                v = (v, v, v)
            sock.default_value = v

    def node(self, t, ins=None, **kw):
        n = self.nt.nodes.new(t)
        for k, v in kw.items():
            setattr(n, k, v)
        if ins:
            for k, v in ins.items():
                self.set(n.inputs[k], v)
        return n

    # inputs
    def co(self):
        return self.node('ShaderNodeTexCoord').outputs['Object']

    def attr(self, name, kind='GEOMETRY'):
        return self.node('ShaderNodeAttribute', attribute_name=name, attribute_type=kind).outputs['Fac']

    def geo(self, out='Normal'):
        return self.node('ShaderNodeNewGeometry').outputs[out]

    def sep(self, vec):
        n = self.node('ShaderNodeSeparateXYZ')
        self.set(n.inputs[0], vec)
        return n.outputs['X'], n.outputs['Y'], n.outputs['Z']

    def vmath(self, op, a, b=None):
        n = self.node('ShaderNodeVectorMath', operation=op)
        self.set(n.inputs[0], a)
        if b is not None:
            self.set(n.inputs[1], b)
        return n.outputs['Value'] if op in ('DOT_PRODUCT', 'LENGTH', 'DISTANCE') else n.outputs['Vector']

    def math(self, op, a, b=None, clamp=False):
        n = self.node('ShaderNodeMath', operation=op, use_clamp=clamp)
        self.set(n.inputs[0], a)
        if b is not None:
            self.set(n.inputs[1], b)
        return n.outputs[0]

    def mr(self, x, a, b, c=0.0, d=1.0):
        n = self.node('ShaderNodeMapRange', clamp=True)
        self.set(n.inputs['Value'], x)
        self.set(n.inputs['From Min'], a); self.set(n.inputs['From Max'], b)
        self.set(n.inputs['To Min'], c); self.set(n.inputs['To Max'], d)
        return n.outputs['Result']

    def noise(self, vec, scale, detail=4.0, rough=0.55, distort=0.0, dims='3D', w=0.0):
        n = self.node('ShaderNodeTexNoise', noise_dimensions=dims)
        if vec is not None:
            self.set(n.inputs['Vector'], vec)
        self.set(n.inputs['Scale'], scale); self.set(n.inputs['Detail'], detail)
        self.set(n.inputs['Roughness'], rough); self.set(n.inputs['Distortion'], distort)
        if dims == '4D':
            self.set(n.inputs['W'], w)
        return n.outputs['Fac']

    def vor(self, vec, scale, feature='F1', out='Distance', rand=1.0, metric='EUCLIDEAN'):
        n = self.node('ShaderNodeTexVoronoi', feature=feature, distance=metric)
        if vec is not None:
            self.set(n.inputs['Vector'], vec)
        self.set(n.inputs['Scale'], scale)
        self.set(n.inputs['Randomness'], rand)
        return n.outputs[out]

    def wave(self, vec, scale, distort=4.0, detail=3.0, axis='X', kind='BANDS', profile='SIN'):
        n = self.node('ShaderNodeTexWave', wave_type=kind, bands_direction=axis, wave_profile=profile)
        if vec is not None:
            self.set(n.inputs['Vector'], vec)
        self.set(n.inputs['Scale'], scale); self.set(n.inputs['Distortion'], distort)
        self.set(n.inputs['Detail'], detail)
        return n.outputs['Fac']

    def ramp(self, fac, stops, interp='LINEAR'):
        n = self.node('ShaderNodeValToRGB')
        cr = n.color_ramp
        cr.interpolation = interp
        while len(cr.elements) < len(stops):
            cr.elements.new(0.5)
        for e, (p, c) in zip(cr.elements, stops):
            e.position = p
            e.color = tuple(c) + (1.0,) if len(c) == 3 else c
        self.set(n.inputs['Fac'], fac)
        return n.outputs['Color']

    def mix(self, a, b, fac, blend='MIX'):
        n = self.node('ShaderNodeMix', data_type='RGBA', blend_type=blend)
        ins = [s for s in n.inputs if s.type == 'RGBA']
        self.set(n.inputs[0], fac)
        self.set(ins[0], a); self.set(ins[1], b)
        return [s for s in n.outputs if s.type == 'RGBA'][0]

    def mul(self, a, b):
        return self.mix(a, b, 1.0, 'MULTIPLY')

    def ao(self, dist=0.5, samples=16, only_local=False):
        n = self.node('ShaderNodeAmbientOcclusion', samples=samples, only_local=only_local)
        self.set(n.inputs['Distance'], dist)
        return n.outputs['AO']

    def edge(self, radius=0.02, lo=0.02, hi=0.25):
        b = self.node('ShaderNodeBevel', samples=8)
        self.set(b.inputs['Radius'], radius)
        d = self.vmath('DOT_PRODUCT', b.outputs['Normal'], self.geo('Normal'))
        return self.mr(self.math('SUBTRACT', 1.0, d), lo, hi)

    def vmul(self, vec, s):
        return self.vmath('MULTIPLY', vec, s)

    def vadd(self, vec, s):
        return self.vmath('ADD', vec, s)

    def emit(self, col, strength=1.0):
        e = self.node('ShaderNodeEmission')
        self.set(e.inputs['Color'], col); self.set(e.inputs['Strength'], strength)
        o = self.node('ShaderNodeOutputMaterial')
        self.L.new(e.outputs[0], o.inputs['Surface'])
        return e


# ------------------------------------------------------------------ unwrap + bake + final material
def unwrap(ob):
    bpy.context.view_layer.objects.active = ob
    for o in bpy.context.scene.objects:
        o.select_set(o == ob)
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.uv.smart_project(angle_limit=math.radians(58), island_margin=0.0015, area_weight=0.0,
                             correct_aspect=True, scale_to_bounds=False)
    bpy.ops.uv.average_islands_scale()
    bpy.ops.uv.pack_islands(rotate=True, margin=0.0015)
    bpy.ops.object.mode_set(mode='OBJECT')


def bake_and_finish(ob, name, painters, glow_mat=None, metal_gold=False, smooth_angle=None,
                    post=None, size=1024):
    """painters: dict material-name -> fn(G) returning a colour socket."""
    sc = bpy.context.scene
    me = ob.data
    img = bpy.data.images.new(name + '_tex', size, size, alpha=False)
    mats_in_order = PIECES_MATS[ob.name]
    mi0 = np.zeros(len(me.polygons), np.int32)
    me.polygons.foreach_get('material_index', mi0)
    # What is carried off when the place is taken (still.py marks it in the picture).
    gone = [i for i, mn in enumerate(mats_in_order) if mn in ('gold', 'page', 'leather')]
    at = me.attributes.new('gone', 'INT', 'FACE')
    at.data.foreach_set('value', np.isin(mi0, gone).astype(np.int32))
    me.materials.clear()
    for mn in mats_in_order:
        m = bpy.data.materials.new('bake_' + mn)
        g = G(m)
        col = painters[mn](g) if mn in painters else (0.2, 0.2, 0.2)
        g.emit(col)
        t = g.node('ShaderNodeTexImage', image=img)
        g.nt.nodes.active = t
        t.select = True
        me.materials.append(m)
    me.polygons.foreach_set('material_index', mi0)
    me.update()
    if smooth_angle:
        me.polygons.foreach_set('use_smooth', np.ones(len(me.polygons), bool))
        try:
            me.set_sharp_from_angle(angle=math.radians(smooth_angle))
        except Exception as e:
            print('smooth', e)
    unwrap(ob)
    sc.cycles.samples = 24
    sc.render.bake.margin = 8
    sc.render.bake.use_clear = True
    bpy.ops.object.bake(type='EMIT', margin=8, use_clear=True)
    if post:
        px = np.array(img.pixels[:], np.float32).reshape(size, size, 4)
        px = post(px)
        img.pixels.foreach_set(px.ravel())
    img.filepath_raw = os.path.join(HERE, name + '_tex.png')
    img.file_format = 'PNG'
    img.save()
    img.pack()
    # final materials
    fm = bpy.data.materials.new(name + '_mat')
    g = G(fm)
    t = g.node('ShaderNodeTexImage', image=img)
    bs = g.node('ShaderNodeBsdfPrincipled')
    g.set(bs.inputs['Base Color'], t.outputs['Color'])
    g.set(bs.inputs['Roughness'], 0.86)
    try:
        g.set(bs.inputs['Specular IOR Level'], 0.35)
    except Exception:
        pass
    if metal_gold:
        r, gg, b = None, None, None
        s = g.node('ShaderNodeSeparateColor')
        g.set(s.inputs[0], t.outputs['Color'])
        d = g.math('SUBTRACT', s.outputs[0], s.outputs[2])
        mask = g.mr(d, 0.22, 0.34)
        g.set(bs.inputs['Metallic'], g.math('MULTIPLY', mask, 0.55))
        g.set(bs.inputs['Roughness'], g.mr(mask, 0, 1, 0.86, 0.45))
    o = g.node('ShaderNodeOutputMaterial')
    g.set(o.inputs['Surface'], bs.outputs[0])
    gidx = mats_in_order.index('glow') if 'glow' in mats_in_order else -1
    mi = np.where(mi0 == gidx, 1, 0).astype(np.int32)
    me.materials.clear()
    me.materials.append(fm)
    if glow_mat is not None:
        me.materials.append(glow_mat)
    me.polygons.foreach_set('material_index', mi)
    me.update()
    for m in list(bpy.data.materials):
        if m.name.startswith('bake_'):
            bpy.data.materials.remove(m)
    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(HERE, name + '.blend'), compress=True)
    return img


PIECES_MATS = {}


def build(pieces, name, merge=False):
    ob = pieces.to_object(name, merge)
    PIECES_MATS[ob.name] = pieces.mats
    print(name, 'triangles:', pieces.tris())
    return ob


# ------------------------------------------------------------------ preview renders
def grass_material():
    m = bpy.data.materials.new('ground_grass')
    g = G(m)
    co = g.co()
    n1 = g.noise(co, 0.35, 4, 0.6)
    n2 = g.noise(co, 6.0, 3, 0.6)
    c = g.ramp(n1, [(0.35, (0.030, 0.040, 0.022)), (0.6, (0.055, 0.065, 0.032)), (0.8, (0.075, 0.068, 0.040))])
    c = g.mix(c, (0.04, 0.05, 0.025), g.mr(n2, 0.4, 0.7, 0, 0.5))
    bs = g.node('ShaderNodeBsdfPrincipled')
    g.set(bs.inputs['Base Color'], c)
    g.set(bs.inputs['Roughness'], 0.95)
    bump = g.node('ShaderNodeBump')
    g.set(bump.inputs['Height'], g.noise(co, 14.0, 2, 0.5))
    g.set(bump.inputs['Strength'], 0.35)
    g.set(bs.inputs['Normal'], bump.outputs['Normal'])
    o = g.node('ShaderNodeOutputMaterial')
    g.set(o.inputs['Surface'], bs.outputs[0])
    return m


def setup_stage():
    sc = bpy.context.scene
    me = bpy.data.meshes.new('ground')
    s = 300
    me.from_pydata([(-s, -s, 0), (s, -s, 0), (s, s, 0), (-s, s, 0)], [], [(0, 1, 2, 3)])
    gr = bpy.data.objects.new('ground', me)
    sc.collection.objects.link(gr)
    me.materials.append(grass_material())
    w = bpy.data.worlds.new('overcast')
    sc.world = w
    g = G(w)
    bg = g.node('ShaderNodeBackground')
    sky = g.node('ShaderNodeTexGradient', gradient_type='LINEAR')
    tc = g.node('ShaderNodeTexCoord')
    sp = g.sep(tc.outputs['Generated'])
    col = g.ramp(g.mr(g.vmath('DOT_PRODUCT', tc.outputs['Generated'], (0, 0, 1)), -0.2, 1.0),
                 [(0.0, (0.30, 0.31, 0.32)), (1.0, (0.62, 0.64, 0.66))])
    g.set(bg.inputs['Color'], col)
    g.set(bg.inputs['Strength'], 1.25)
    o = g.node('ShaderNodeOutputWorld')
    g.set(o.inputs['Surface'], bg.outputs[0])
    sun = bpy.data.lights.new('sun', 'SUN')
    sun.energy = 1.4
    sun.angle = math.radians(35)
    sun.color = (1.0, 0.96, 0.9)
    so = bpy.data.objects.new('sun', sun)
    so.rotation_euler = (math.radians(40), math.radians(10), math.radians(-35))
    sc.collection.objects.link(so)
    cam = bpy.data.cameras.new('cam')
    cam.lens = 50
    co = bpy.data.objects.new('cam', cam)
    sc.collection.objects.link(co)
    sc.camera = co
    r = sc.render
    r.resolution_x, r.resolution_y, r.resolution_percentage = 900, 700, 100
    r.image_settings.file_format = 'PNG'
    sc.cycles.samples = 24
    sc.cycles.use_denoising = True
    try:
        sc.cycles.denoiser = 'OPENIMAGEDENOISE'
    except Exception:
        pass
    sc.render.threads_mode = 'FIXED'
    sc.render.threads = 4
    try:
        sc.view_settings.view_transform = 'AgX'
        sc.view_settings.look = 'AgX - Medium High Contrast'
    except Exception:
        pass
    return co


def frame_camera(cam, pts, az, el, fill=0.86):
    sc = bpy.context.scene
    d = np.array([math.cos(math.radians(el)) * math.cos(math.radians(az)),
                  math.cos(math.radians(el)) * math.sin(math.radians(az)), math.sin(math.radians(el))])
    tgt = (pts.min(0) + pts.max(0)) / 2
    dist = np.linalg.norm(pts.max(0) - pts.min(0)) * 1.5
    rot = Vector(-d).to_track_quat('-Z', 'Y')
    cam.rotation_euler = rot.to_euler()
    right = np.array(rot @ Vector((1, 0, 0))); up = np.array(rot @ Vector((0, 1, 0)))
    sub = pts[::max(1, len(pts) // 3000)]
    for _ in range(6):
        cam.location = Vector(tgt + d * dist)
        bpy.context.view_layer.update()
        P = np.array([world_to_camera_view(sc, cam, Vector(p))[:2] for p in sub])
        lo, hi = P.min(0), P.max(0)
        ext = max((hi[0] - lo[0]), (hi[1] - lo[1]))
        c = (lo + hi) / 2 - 0.5
        # frame size at target distance
        fw = 2 * dist * math.tan(cam.data.angle_x / 2)
        fh = fw * sc.render.resolution_y / sc.render.resolution_x
        tgt = tgt + right * c[0] * fw + up * c[1] * fh
        ex = max((hi[0] - lo[0]) / fill, (hi[1] - lo[1]) / fill)
        dist *= ex ** 0.9
    cam.location = Vector(tgt + d * dist)


def render_views(ob, name, views):
    cam = setup_stage()
    pts = np.array([ob.matrix_world @ v.co for v in ob.data.vertices])
    for suffix, az, el in views:
        frame_camera(cam, pts, az, el)
        bpy.context.scene.render.filepath = os.path.join(HERE, f'{name}_{suffix}.png')
        bpy.ops.render.render(write_still=True)
