"""Old brown bear: SDF body -> voxel remesh -> code sculpt (fur tufts, scars) ->
decimate -> claws/teeth -> UV -> painted 2048 texture -> armature + weights -> renders.
Run: python -I bear.py            (full build + previews)
     python -I bear.py shape      (clay preview of the base form only)
"""
import bpy, os, sys, math, time
import numpy as np
from mathutils import Vector, Matrix
from mathutils.bvhtree import BVHTree
from scipy.spatial import cKDTree
from scipy import sparse, ndimage
from PIL import Image

HERE = os.environ.get("CREATURE_OUT") or os.path.dirname(os.path.abspath(__file__))
NAME = "bear"
STAGE = sys.argv[1] if len(sys.argv) > 1 else "full"
T0 = time.time()


def log(*a):
    print("[%6.1fs]" % (time.time() - T0), *a, flush=True)


# ----------------------------------------------------------------------------- noise
_PERM = np.random.default_rng(11).random(1 << 16)


def vnoise(p, seed=0):
    """3D value noise in [0,1], p (N,3)."""
    p = np.asarray(p, dtype=np.float64)
    i = np.floor(p).astype(np.int64)
    f = p - i
    u = f * f * (3 - 2 * f)
    out = 0.0
    for dx in (0, 1):
        for dy in (0, 1):
            for dz in (0, 1):
                h = ((i[:, 0] + dx) * 73856093) ^ ((i[:, 1] + dy) * 19349663) ^ ((i[:, 2] + dz) * 83492791) ^ (seed * 2654435761)
                v = _PERM[h & 0xFFFF]
                wx = u[:, 0] if dx else 1 - u[:, 0]
                wy = u[:, 1] if dy else 1 - u[:, 1]
                wz = u[:, 2] if dz else 1 - u[:, 2]
                out = out + v * wx * wy * wz
    return out


def fbm(p, octaves=4, seed=0):
    s, a, tot = 0.0, 1.0, 0.0
    for o in range(octaves):
        s = s + a * vnoise(p * (2.0 ** o), seed + o * 17)
        tot += a
        a *= 0.5
    return s / tot


def smoothstep(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0, 1)
    return t * t * (3 - 2 * t)


def nrm(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)


# ----------------------------------------------------------------------------- SDF
def sd_round_cone(p, a, b, r1, r2):
    a = np.asarray(a, float); b = np.asarray(b, float)
    ba = b - a
    l2 = ba @ ba
    rr = r1 - r2
    a2 = l2 - rr * rr
    il2 = 1.0 / l2
    pa = p - a
    y = pa @ ba
    z = y - l2
    q = pa * l2 - np.outer(y, ba)
    x2 = np.einsum("ij,ij->i", q, q)
    y2 = y * y * l2
    z2 = z * z * l2
    k = np.sign(rr) * rr * rr * x2
    d3 = (np.sqrt(np.maximum(x2 * a2 * il2, 0)) + y * rr) * il2 - r1
    d1 = np.sqrt(x2 + z2) * il2 - r2
    d2 = np.sqrt(x2 + y2) * il2 - r1
    return np.where(np.sign(z) * a2 * z2 > k, d1, np.where(np.sign(y) * a2 * y2 < k, d2, d3))


def rot_y(deg):
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])


def rot_x(deg):
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
    return np.array([[1, 0, 0], [0, c, -s], [0, s, c]])


def rot_z(deg):
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])


def sd_ellipsoid(p, c, r, R=None):
    q = p - np.asarray(c, float)
    if R is not None:
        q = q @ R  # world->local (R columns are local axes)
    r = np.asarray(r, float)
    k0 = np.linalg.norm(q / r, axis=1)
    k1 = np.linalg.norm(q / (r * r), axis=1)
    return k0 * (k0 - 1.0) / np.maximum(k1, 1e-9)


def smin(a, b, k):
    if k <= 0:
        return np.minimum(a, b)
    h = np.clip(0.5 + 0.5 * (b - a) / k, 0, 1)
    return b + (a - b) * h - k * h * (1 - h)


def smax(a, b, k):
    return -smin(-a, -b, k)


class Prim:
    def __init__(self, kind, op, k, **kw):
        self.kind, self.op, self.k, self.kw = kind, op, k, kw
        if kind == "rc":
            a, b = np.array(kw["a"], float), np.array(kw["b"], float)
            r = max(kw["r1"], kw["r2"])
            self.lo, self.hi = np.minimum(a, b) - r, np.maximum(a, b) + r
        else:
            c, r = np.array(kw["c"], float), max(kw["r"])
            self.lo, self.hi = c - r, c + r

    def eval(self, p):
        kw = self.kw
        if self.kind == "rc":
            return sd_round_cone(p, kw["a"], kw["b"], kw["r1"], kw["r2"])
        return sd_ellipsoid(p, kw["c"], kw["r"], kw.get("R"))


def U(kind, k, **kw):
    return Prim(kind, "u", k, **kw)


def S(kind, k, **kw):
    return Prim(kind, "s", k, **kw)


MOUTH_C = np.array([1.19, 0.0, 0.748])
MOUTH_PITCH = 5.0
EYES = [np.array([1.075, s * 0.081, 0.89]) for s in (1, -1)]
NOSE = np.array([1.305, 0.0, 0.80])


def build_prims():
    P = []
    # torso: hump high over the shoulders, back sloping down to a lower rump
    P.append(U("el", 0.0, c=(-0.62, 0, 0.77), r=(0.37, 0.35, 0.29)))
    P.append(U("el", 0.18, c=(-0.15, 0, 0.79), r=(0.55, 0.40, 0.30)))
    P.append(U("el", 0.16, c=(0.32, 0, 0.84), r=(0.36, 0.35, 0.35)))
    P.append(U("el", 0.14, c=(0.20, 0, 1.04), r=(0.34, 0.24, 0.20)))
    P.append(U("el", 0.14, c=(-0.10, 0, 0.61), r=(0.44, 0.28, 0.14)))
    # neck: thick, carried low
    P.append(U("rc", 0.13, a=(0.50, 0, 0.92), b=(0.86, 0, 0.84), r1=0.27, r2=0.21))
    # head: broad skull, forehead step, long heavy muzzle
    P.append(U("el", 0.08, c=(0.95, 0, 0.87), r=(0.19, 0.19, 0.16)))
    for s in (1, -1):
        P.append(U("el", 0.06, c=(0.99, s * 0.095, 0.79), r=(0.12, 0.10, 0.10)))
        P.append(U("el", 0.04, c=(1.04, s * 0.07, 0.925), r=(0.06, 0.05, 0.035)))
    P.append(U("rc", 0.06, a=(1.05, 0, 0.845), b=(1.265, 0, 0.795), r1=0.106, r2=0.07))
    P.append(U("rc", 0.05, a=(0.99, 0, 0.735), b=(1.23, 0, 0.72), r1=0.09, r2=0.05))
    P.append(U("el", 0.02, c=tuple(NOSE + [-0.005, 0, 0]), r=(0.03, 0.05, 0.036)))
    # ears
    for s in (1, -1):
        P.append(U("el", 0.03, c=(0.875, s * 0.172, 1.005), r=(0.03, 0.052, 0.058), R=rot_x(s * 38)))
    # front legs: columns with heavy forearms and broad paws
    for s in (1, -1):
        P.append(U("el", 0.10, c=(0.38, s * 0.20, 0.80), r=(0.22, 0.15, 0.28)))
        P.append(U("rc", 0.10, a=(0.38, s * 0.22, 0.78), b=(0.33, s * 0.235, 0.45), r1=0.18, r2=0.145))
        P.append(U("rc", 0.07, a=(0.33, s * 0.235, 0.45), b=(0.41, s * 0.22, 0.13), r1=0.14, r2=0.10))
        P.append(U("el", 0.06, c=(0.49, s * 0.215, 0.065), r=(0.155, 0.115, 0.065)))
    # hind legs: heavy thighs, plantigrade feet
    for s in (1, -1):
        P.append(U("el", 0.10, c=(-0.56, s * 0.19, 0.68), r=(0.27, 0.17, 0.28)))
        P.append(U("rc", 0.10, a=(-0.58, s * 0.22, 0.70), b=(-0.40, s * 0.235, 0.42), r1=0.21, r2=0.145))
        P.append(U("rc", 0.07, a=(-0.40, s * 0.235, 0.42), b=(-0.66, s * 0.22, 0.15), r1=0.13, r2=0.09))
        P.append(U("rc", 0.05, a=(-0.66, s * 0.22, 0.15), b=(-0.70, s * 0.22, 0.07), r1=0.085, r2=0.07))
        P.append(U("el", 0.06, c=(-0.57, s * 0.22, 0.055), r=(0.17, 0.095, 0.055)))
    # tail
    P.append(U("el", 0.05, c=(-0.985, 0, 0.86), r=(0.05, 0.045, 0.04)))
    # --- carving
    P.append(S("el", 0.008, c=tuple(MOUTH_C), r=(0.17, 0.11, 0.011), R=rot_y(MOUTH_PITCH)))
    for e in EYES:
        P.append(S("el", 0.010, c=tuple(e + nrm(np.array([0.62, np.sign(e[1]) * 0.72, 0.25])) * 0.012), r=(0.022, 0.022, 0.017)))
    for s in (1, -1):
        P.append(S("el", 0.006, c=tuple(NOSE + [0.03, s * 0.02, 0.004]), r=(0.014, 0.011, 0.009)))
    # torn left ear (+y): bite out of the rim and a split
    P.append(S("el", 0.004, c=(0.875, 0.215, 1.06), r=(0.05, 0.022, 0.028)))
    P.append(S("el", 0.003, c=(0.875, 0.186, 1.062), r=(0.05, 0.008, 0.03)))
    # inner ear cups
    for s in (1, -1):
        P.append(S("el", 0.01, c=(0.898, s * 0.174, 1.005), r=(0.011, 0.032, 0.038), R=rot_x(s * 38)))
    # eyes (small, after sockets)
    for e in EYES:
        P.append(U("el", 0.003, c=tuple(e), r=(0.0135, 0.0135, 0.012)))
    return P


def _place_eyes():
    global EYES
    base = [p for p in build_prims()][:-2]  # without the eye beads
    out = []
    for e in EYES:
        sgn = np.sign(e[1])
        d = nrm(np.array([0.62, sgn * 0.72, 0.25]))
        p = np.array([1.0, 0.0, e[2]])
        for _ in range(600):
            if sdf(p[None], base)[0] > 0:
                break
            p = p + d * 0.001
        out.append(p - d * 0.004)
    EYES = out


PRIMS = build_prims()


def sdf(p, prims=None):
    prims = PRIMS if prims is None else prims
    d = np.full(len(p), 1.0)
    lo, hi = p.min(0), p.max(0)
    for pr in prims:
        m = pr.k + 0.05
        if np.any(pr.hi + m < lo) or np.any(pr.lo - m > hi):
            continue
        v = pr.eval(p)
        d = smin(d, v, pr.k) if pr.op == "u" else smax(d, -v, pr.k)
    return d


_place_eyes()
PRIMS = build_prims()


def sdf_grad(p, e=0.0015):
    g = np.zeros_like(p)
    for i in range(3):
        o = np.zeros(3); o[i] = e
        g[:, i] = (sdf(p + o) - sdf(p - o)) / (2 * e)
    return g


# ----------------------------------------------------------------------------- mesh utils
def mesh_from_arrays(name, V, F, smooth=True):
    me = bpy.data.meshes.new(name)
    F = np.asarray(F)
    nv = len(V)
    if F.ndim == 2:
        loop_tot = np.full(len(F), F.shape[1], dtype=np.int32)
        loops = F.ravel().astype(np.int32)
    else:
        raise ValueError
    me.vertices.add(nv)
    me.vertices.foreach_set("co", np.asarray(V, np.float32).ravel())
    me.loops.add(len(loops))
    me.loops.foreach_set("vertex_index", loops)
    me.polygons.add(len(F))
    starts = np.concatenate([[0], np.cumsum(loop_tot)[:-1]]).astype(np.int32)
    me.polygons.foreach_set("loop_start", starts)
    me.update(calc_edges=True)
    me.validate()
    if smooth:
        me.polygons.foreach_set("use_smooth", np.ones(len(me.polygons), bool))
    return me


def mesh_arrays(me):
    V = np.zeros(len(me.vertices) * 3, np.float32)
    me.vertices.foreach_get("co", V)
    me.calc_loop_triangles()
    T = np.zeros(len(me.loop_triangles) * 3, np.int32)
    me.loop_triangles.foreach_get("vertices", T)
    E = np.zeros(len(me.edges) * 2, np.int32)
    me.edges.foreach_get("vertices", E)
    return V.reshape(-1, 3).astype(np.float64), T.reshape(-1, 3), E.reshape(-1, 2)


def vertex_normals(V, T):
    fn = np.cross(V[T[:, 1]] - V[T[:, 0]], V[T[:, 2]] - V[T[:, 0]])
    n = np.zeros_like(V)
    for i in range(3):
        np.add.at(n, T[:, i], fn)
    return nrm(n)


def adjacency(nv, E):
    A = sparse.coo_matrix((np.ones(len(E) * 2), (np.r_[E[:, 0], E[:, 1]], np.r_[E[:, 1], E[:, 0]])), shape=(nv, nv)).tocsr()
    deg = np.asarray(A.sum(1)).ravel()
    return A, np.maximum(deg, 1)


def apply_modifier_copy(obj, mod_type, **props):
    m = obj.modifiers.new("m", mod_type)
    for k, v in props.items():
        setattr(m, k, v)
    dg = bpy.context.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(obj.evaluated_get(dg))
    obj.modifiers.remove(m)
    old = obj.data
    obj.data = me
    bpy.data.meshes.remove(old)
    return me


def reset_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)


# ----------------------------------------------------------------------------- base form
def build_base_mesh(h=0.0105, lo=(-1.15, -0.55, -0.05), hi=(1.45, 0.55, 1.40)):
    lo, hi = np.array(lo, float), np.array(hi, float)
    n = np.ceil((hi - lo) / h).astype(int)
    xs = lo[0] + (np.arange(n[0]) + 0.5) * h
    ys = lo[1] + (np.arange(n[1]) + 0.5) * h
    zs = lo[2] + (np.arange(n[2]) + 0.5) * h
    Y, Z = np.meshgrid(ys, zs, indexing="ij")
    inside = np.zeros(n, bool)
    for i, x in enumerate(xs):
        p = np.stack([np.full(Y.size, x), Y.ravel(), Z.ravel()], 1)
        d = sdf(p)
        inside[i] = (d < 0).reshape(Y.shape)
    inside[:, :, 0] = False  # keep floor closed (soles on z~0)
    inside[:, :, :int(round((0.0 - lo[2]) / h))] = False
    log("grid", n, "inside cells", inside.sum())
    nx, ny, nz = n
    cid = lambda i, j, k: (i * (ny + 1) + j) * (nz + 1) + k
    quads = []
    # x faces
    a, b = inside[:-1], inside[1:]
    for flip, m in ((False, a & ~b), (True, ~a & b)):
        i, j, k = np.nonzero(m); i = i + 1
        q = np.stack([cid(i, j, k), cid(i, j + 1, k), cid(i, j + 1, k + 1), cid(i, j, k + 1)], 1)
        quads.append(q[:, ::-1] if flip else q)
    a, b = inside[:, :-1], inside[:, 1:]
    for flip, m in ((False, a & ~b), (True, ~a & b)):
        i, j, k = np.nonzero(m); j = j + 1
        q = np.stack([cid(i, j, k), cid(i, j, k + 1), cid(i + 1, j, k + 1), cid(i + 1, j, k)], 1)
        quads.append(q[:, ::-1] if flip else q)
    a, b = inside[:, :, :-1], inside[:, :, 1:]
    for flip, m in ((False, a & ~b), (True, ~a & b)):
        i, j, k = np.nonzero(m); k = k + 1
        q = np.stack([cid(i, j, k), cid(i + 1, j, k), cid(i + 1, j + 1, k), cid(i, j + 1, k)], 1)
        quads.append(q[:, ::-1] if flip else q)
    Q = np.concatenate(quads)
    used, inv = np.unique(Q.ravel(), return_inverse=True)
    Q = inv.reshape(-1, 4)
    ci = used // ((ny + 1) * (nz + 1)); rem = used % ((ny + 1) * (nz + 1))
    cj = rem // (nz + 1); ck = rem % (nz + 1)
    V = lo + np.stack([ci, cj, ck], 1) * h
    me = mesh_from_arrays("blocky", V, Q, smooth=False)
    obj = bpy.data.objects.new(NAME, me)
    bpy.context.scene.collection.objects.link(obj)
    apply_modifier_copy(obj, "REMESH", mode="VOXEL", voxel_size=h, adaptivity=0.0)
    V, T, E = mesh_arrays(obj.data)
    log("remeshed verts", len(V))
    A, deg = adjacency(len(V), E)
    for it in range(6):
        for _ in range(3):
            d = sdf(V)
            g = sdf_grad(V)
            V = V - (d / np.maximum((g * g).sum(1), 1e-6))[:, None] * g
        if it < 5:
            n = nrm(sdf_grad(V))
            avg = (A @ V) / deg[:, None]
            dl = avg - V
            dl -= (dl * n).sum(1, keepdims=True) * n
            V = V + 0.6 * dl
    V[:, 2] = np.maximum(V[:, 2], 0.0)
    obj.data.vertices.foreach_set("co", V.astype(np.float32).ravel())
    obj.data.update()
    return obj


# ----------------------------------------------------------------------------- render
def setup_render(res=(600, 700), samples=24):
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    sc.cycles.device = "CPU"
    sc.cycles.samples = samples
    sc.cycles.use_adaptive_sampling = False
    try:
        sc.cycles.use_denoising = True
        sc.cycles.denoiser = "OPENIMAGEDENOISE"
    except Exception:
        pass
    sc.render.threads_mode = "FIXED"
    sc.render.threads = 4
    sc.render.resolution_x, sc.render.resolution_y = res
    sc.render.resolution_percentage = 100
    sc.render.image_settings.file_format = "PNG"
    sc.view_settings.view_transform = "AgX"
    sc.cycles.max_bounces = 6
    # world: soft grey sky gradient
    w = bpy.data.worlds.new("w"); sc.world = w
    w.use_nodes = True
    nt = w.node_tree; nt.nodes.clear()
    tc = nt.nodes.new("ShaderNodeTexCoord")
    sep = nt.nodes.new("ShaderNodeSeparateXYZ")
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    bg = nt.nodes.new("ShaderNodeBackground")
    out = nt.nodes.new("ShaderNodeOutputWorld")
    ramp.color_ramp.elements[0].position = 0.0
    ramp.color_ramp.elements[0].color = (0.30, 0.30, 0.29, 1)
    ramp.color_ramp.elements[1].position = 0.6
    ramp.color_ramp.elements[1].color = (0.42, 0.43, 0.46, 1)
    nt.links.new(tc.outputs["Generated"], sep.inputs[0])
    nt.links.new(sep.outputs[2], ramp.inputs[0])
    nt.links.new(ramp.outputs[0], bg.inputs[0])
    bg.inputs[1].default_value = 0.9
    nt.links.new(bg.outputs[0], out.inputs[0])
    # ground
    gm = bpy.data.meshes.new("ground")
    s = 80
    gm.from_pydata([(-s, -s, 0), (s, -s, 0), (s, s, 0), (-s, s, 0)], [], [(0, 1, 2, 3)])
    g = bpy.data.objects.new("ground", gm); sc.collection.objects.link(g)
    mat = bpy.data.materials.new("ground"); mat.use_nodes = True
    b = mat.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (0.20, 0.195, 0.16, 1)
    b.inputs["Roughness"].default_value = 1.0
    gm.materials.append(mat)
    # camera + sun
    cd = bpy.data.cameras.new("cam"); cd.lens = 50; cd.sensor_fit = "VERTICAL"; cd.sensor_height = 24
    cam = bpy.data.objects.new("cam", cd); sc.collection.objects.link(cam); sc.camera = cam
    ld = bpy.data.lights.new("sun", "SUN"); ld.energy = 3.2; ld.angle = math.radians(8)
    ld.color = (1.0, 0.95, 0.88)
    sun = bpy.data.objects.new("sun", ld); sc.collection.objects.link(sun)
    ld2 = bpy.data.lights.new("rim", "SUN"); ld2.energy = 1.2; ld2.angle = math.radians(15)
    ld2.color = (0.80, 0.86, 1.0)
    rim = bpy.data.objects.new("rim", ld2); sc.collection.objects.link(rim)
    return cam, sun, rim


def look_rot(dirv):
    return Vector(dirv).to_track_quat("Z", "Y").to_euler()  # camera -Z looks along -dir


def render_view(path, pts, az, el, cam, sun, rim, margin=0.88):
    sc = bpy.context.scene
    az, el = math.radians(az), math.radians(el)
    d = np.array([math.cos(el) * math.cos(az), math.cos(el) * math.sin(az), math.sin(el)])
    c = (pts.min(0) + pts.max(0)) / 2
    fov_v = 2 * math.atan(12 / cam.data.lens)
    tv = math.tan(fov_v / 2) * margin
    th = tv * sc.render.resolution_x / sc.render.resolution_y
    fwd = -d
    right = nrm(np.cross(fwd, [0, 0, 1.0]))
    up = np.cross(right, fwd)
    lo_d, hi_d = 0.5, 60
    for _ in range(50):
        dist = (lo_d + hi_d) / 2
        cp = c + d * dist
        r = pts - cp
        z = r @ fwd
        ok = np.all(z > 0.05) and np.all(np.abs(r @ right) / z <= th) and np.all(np.abs(r @ up) / z <= tv)
        if ok:
            hi_d = dist
        else:
            lo_d = dist
    # recenter vertically using projected extents
    cp = c + d * hi_d
    r = pts - cp; z = r @ fwd
    sx = (r @ right) / z; sy = (r @ up) / z
    shift = right * (sx.max() + sx.min()) / 2 * hi_d + up * (sy.max() + sy.min()) / 2 * hi_d
    cam.location = Vector(cp + shift)
    cam.rotation_euler = look_rot(d)
    k_az = az + math.radians(40)
    sun.rotation_euler = look_rot((math.cos(math.radians(50)) * math.cos(k_az), math.cos(math.radians(50)) * math.sin(k_az), math.sin(math.radians(50))))
    r_az = az + math.radians(160)
    rim.rotation_euler = look_rot((math.cos(math.radians(30)) * math.cos(r_az), math.cos(math.radians(30)) * math.sin(r_az), math.sin(math.radians(30))))
    sc.render.filepath = path
    bpy.ops.render.render(write_still=True)
    log("rendered", os.path.basename(path))


VIEWS = [("front", 0, 12), ("quarter", -45, 14), ("side", 90, 10), ("back", 180, 14)]


def eval_points(obj, step=1):
    dg = bpy.context.evaluated_depsgraph_get()
    ev = obj.evaluated_get(dg)
    me = ev.to_mesh()
    V = np.zeros(len(me.vertices) * 3); me.vertices.foreach_get("co", V)
    ev.to_mesh_clear()
    V = V.reshape(-1, 3)[::step]
    M = np.array(obj.matrix_world)
    return V @ M[:3, :3].T + M[:3, 3]


# ----------------------------------------------------------------------------- shape preview
def clay_preview():
    reset_scene()
    obj = build_base_mesh()
    V, T, E = mesh_arrays(obj.data)
    log("bbox", V.min(0).round(3), V.max(0).round(3))
    obj.data.polygons.foreach_set("use_smooth", np.ones(len(obj.data.polygons), bool))
    mat = bpy.data.materials.new("clay"); mat.use_nodes = True
    mat.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (0.35, 0.25, 0.17, 1)
    obj.data.materials.append(mat)
    cam, sun, rim = setup_render(samples=12)
    pts = V[::20]
    for nm, az, el in VIEWS[:3]:
        render_view(os.path.join(HERE, "_clay_%s.png" % nm), pts, az, el, cam, sun, rim)




def mouth_z(x):
    col = rot_y(MOUTH_PITCH)[:, 0]
    return MOUTH_C[2] + (x - MOUTH_C[0]) * col[2] / col[0]


# ----------------------------------------------------------------------------- anatomy helpers
LEGS = {}
for side, s in (("Left", 1), ("Right", -1)):
    LEGS[side + "Front"] = [np.array(p) * [1, s, 1] for p in
                            [(0.38, 0.22, 0.80), (0.33, 0.235, 0.45), (0.41, 0.22, 0.13), (0.60, 0.22, 0.05)]]
    LEGS[side + "Hind"] = [np.array(p) * [1, s, 1] for p in
                           [(-0.58, 0.22, 0.72), (-0.40, 0.235, 0.42), (-0.68, 0.22, 0.12), (-0.42, 0.22, 0.04)]]


def seg_dist(p, a, b):
    ab = b - a
    t = np.clip(((p - a) @ ab) / (ab @ ab), 0, 1)
    return np.linalg.norm(p - (a + t[:, None] * ab), axis=1), t


def leg_mask(P):
    """1 on the lower legs, 0 on the body."""
    m = np.zeros(len(P))
    for pts in LEGS.values():
        for a, b in zip(pts[1:-1], pts[2:]):
            d, _ = seg_dist(P, a, b)
            m = np.maximum(m, smoothstep(0.22, 0.12, d))
    return m * smoothstep(0.62, 0.42, P[:, 2])


def flow_field(P, N):
    g_body = np.tile([-1.0, 0, -0.25], (len(P), 1))
    g_body[:, 2] -= 0.7 * np.abs(N[:, 1])
    g_head = nrm(P - [1.40, 0, 0.82])
    g_head[:, 2] -= 0.2
    g_leg = np.tile([-0.15, 0, -1.0], (len(P), 1))
    wh = smoothstep(0.80, 0.96, P[:, 0])[:, None]
    wl = leg_mask(P)[:, None]
    g = g_body * (1 - wh) + g_head * wh
    g = g * (1 - wl) + g_leg * wl
    # little curl noise so the coat isn't combed
    g = g + 0.45 * (np.stack([fbm(P * 3.0, 2, s) for s in (1, 2, 3)], 1) - 0.5)
    t = g - (g * N).sum(1, keepdims=True) * N
    # where the comb direction points into the surface, fall back to hanging down / outward
    down = np.array([0, 0, -1.0]) - N[:, 2:3] * N
    lat = np.c_[np.zeros(len(P)), np.sign(P[:, 1] + 1e-6), np.zeros(len(P))]
    lat = lat - (lat * N).sum(1, keepdims=True) * N
    fb = nrm(down + 0.5 * lat + 1e-6)
    w = smoothstep(0.55, 0.2, np.linalg.norm(t, axis=1) / np.maximum(np.linalg.norm(g, axis=1), 1e-9))[:, None]
    t = nrm(t + 1e-9) * (1 - w) + fb * w
    return nrm(t)


def fur_length(P, N):
    """half-length of the fur clumps in metres."""
    x, z = P[:, 0], P[:, 2]
    L = np.full(len(P), 0.052)
    hump = np.exp(-(((x - 0.25) / 0.35) ** 2 + ((z - 1.15) / 0.2) ** 2))
    ruff = np.exp(-(((x - 0.68) / 0.18) ** 2)) * smoothstep(0.7, 1.0, z)
    belly = smoothstep(-0.2, -0.7, N[:, 2]) * smoothstep(0.75, 0.55, z) * (1 - leg_mask(P))
    elbow = np.zeros(len(P))
    for k in ("LeftFront", "RightFront"):
        d = np.linalg.norm(P - LEGS[k][1] - [-0.06, 0, 0], axis=1)
        elbow = np.maximum(elbow, np.exp(-(d / 0.12) ** 2))
    rump = np.exp(-(((x + 0.7) / 0.35) ** 2)) * smoothstep(0.5, 0.9, z)
    L += 0.03 * hump + 0.03 * ruff + 0.045 * belly + 0.03 * elbow + 0.018 * rump
    lm = leg_mask(P)
    L = L * (1 - 0.15 * lm)
    for s_ in (1, -1):
        L = L * (1 - 0.7 * smoothstep(0.08, 0.04, np.linalg.norm(P - [0.875, s_ * 0.172, 1.005], axis=1)))
    L = np.where(z < 0.12, L * 0.6, L)
    head = smoothstep(0.86, 0.98, x)
    L = L * (1 - 0.35 * head)
    muzzle = smoothstep(1.06, 1.16, x)
    L = L * (1 - 0.5 * muzzle)
    L += 0.18 * (fbm(P * 4.0, 2, 9) - 0.5) * L
    return np.maximum(L, 0.012)


SCARS_SIDE = [((0.16 + o, 1.00 - 0.2 * o), (0.40 + o, 0.70 - 0.2 * o)) for o in (0.0, 0.065, 0.13)]
SCAR_THIGH = ((-0.74, 0.92), (-0.47, 0.62))
SCAR_FACE = ((0.99, 0.10), (1.17, -0.05))


def _seg2(p2, a, b):
    a, b = np.array(a), np.array(b)
    ab = b - a
    t = np.clip(((p2 - a) @ ab) / (ab @ ab), 0, 1)
    return np.linalg.norm(p2 - (a + t[:, None] * ab), axis=1), t


def scar_field(P, N):
    """returns (mask 0..1 of bare scar tissue, ridge mask)."""
    d = np.full(len(P), 9.0)
    wob = 0.006 * (vnoise(P * 40, 5) - 0.5)
    xz = P[:, [0, 2]]
    right = (P[:, 1] < 0) & (N[:, 1] < -0.2)
    for a, b in SCARS_SIDE:
        dd, t = _seg2(xz, a, b)
        dd = dd + 0.012 * np.abs(t - 0.5) * 2  # taper ends
        d = np.where(right, np.minimum(d, dd), d)
    left = (P[:, 1] > 0) & (N[:, 1] > 0.2)
    dd, t = _seg2(xz, *SCAR_THIGH)
    d = np.where(left, np.minimum(d, dd + 0.01 * np.abs(t - 0.5) * 2), d)
    top = (N[:, 2] > 0.2) & (P[:, 0] > 0.9)
    dd, t = _seg2(P[:, [0, 1]], *SCAR_FACE)
    d = np.where(top, np.minimum(d, dd + 0.008 + 0.006 * np.abs(t - 0.5) * 2), d)
    d = d + wob
    return smoothstep(0.02, 0.009, d), smoothstep(0.042, 0.02, d) * (1 - smoothstep(0.02, 0.009, d))


def protect_mask(P):
    """areas with no fur clumps: eyes, nose, lips, soles."""
    m = np.zeros(len(P))
    for e in EYES:
        m = np.maximum(m, smoothstep(0.045, 0.022, np.linalg.norm(P - e, axis=1)))
    m = np.maximum(m, smoothstep(0.07, 0.04, np.linalg.norm((P - NOSE) * [1.0, 0.8, 1.0], axis=1)))
    lip = smoothstep(0.03, 0.012, np.abs(P[:, 2] - mouth_z(P[:, 0]))) * smoothstep(1.0, 1.06, P[:, 0])
    m = np.maximum(m, lip)
    m = np.maximum(m, smoothstep(0.045, 0.015, P[:, 2]))
    return m


class Tufts:
    def __init__(self, V, N, seed=3):
        rng = np.random.default_rng(seed)
        L = fur_length(V, N)
        # voxel remesh -> ~uniform vertex area
        area = 0.0105 ** 2
        dens = 2.6 / (0.86 * L * L)  # clumps per m^2 (clump covers ~2L x 0.7L)
        p = np.clip(dens * area, 0, 1)
        pick = rng.random(len(V)) < p
        self.C = V[pick]
        self.n = N[pick]
        t = flow_field(self.C, self.n)
        b0 = np.cross(self.n, t)
        ang = (rng.random(pick.sum()) - 0.5) * 0.7
        self.t = nrm(t * np.cos(ang)[:, None] + b0 * np.sin(ang)[:, None])
        self.b = np.cross(self.n, self.t)
        self.L = L[pick] * (0.8 + 0.4 * rng.random(pick.sum()))
        self.r = rng.random(pick.sum())
        self.tree = cKDTree(self.C)
        log("tufts", len(self.C))

    def eval(self, P, k=16, chunk=300000):
        H = np.zeros(len(P)); Uo = np.zeros(len(P)); Vo = np.zeros(len(P)); R = np.zeros(len(P)); Lo = np.zeros(len(P))
        for s in range(0, len(P), chunk):
            p = P[s:s + chunk]
            _, idx = self.tree.query(p, k=k)
            d = p[:, None, :] - self.C[idx]
            L = self.L[idx]
            u = (d * self.t[idx]).sum(2) / L
            v = (d * self.b[idx]).sum(2) / (0.36 * L)
            w = (d * self.n[idx]).sum(2) / (0.6 * L)
            uu = np.clip(u, -1, 1)
            hw = np.power(1 - uu, 0.55) * np.power(1 + uu, 0.45) + 1e-6
            h = np.sqrt(np.clip(1 - (v / hw) ** 2, 0, 1)) * np.power((uu + 1) / 2, 0.6) * (1 - 0.35 * smoothstep(0.55, 1.0, uu))
            h = np.where(np.abs(u) < 1, h, 0) * np.exp(-w * w)
            # slight random height per clump so they stack
            h = h * (0.75 + 0.25 * self.r[idx])
            j = np.argmax(h, 1)
            ar = np.arange(len(p))
            H[s:s + chunk] = h[ar, j]
            Uo[s:s + chunk] = u[ar, j]
            Vo[s:s + chunk] = v[ar, j] / hw[ar, j]
            R[s:s + chunk] = self.r[idx[ar, j]]
            Lo[s:s + chunk] = L[ar, j]
        return H, Uo, Vo, R, Lo


# ----------------------------------------------------------------------------- sculpt
def sculpt(obj):
    V, T, E = mesh_arrays(obj.data)
    N = nrm(sdf_grad(V))
    tufts = Tufts(V, N)
    H, Uo, Vo, R, Lc = tufts.eval(V)
    L = fur_length(V, N)
    A = 0.5 * L * (1 - 0.25 * smoothstep(0.88, 1.0, V[:, 0]))
    scar, ridge = scar_field(V, N)
    prot = protect_mask(V)
    fur = (H - 0.38) * A
    # clump split lines: deepen between strands toward tips
    fur -= 0.12 * A * np.abs(np.sin(Vo * 2.6 + R * 6)) * np.clip(Uo, 0, 1)
    lump = 0.026 * (fbm(V * 5.0, 3, 21) - 0.5)
    disp = (fur + lump) * (1 - scar) * (1 - prot) - 0.009 * scar + 0.004 * ridge
    # belly fringe hangs: push downward-facing long fur further down in ragged points
    belly = smoothstep(-0.3, -0.75, N[:, 2]) * smoothstep(0.75, 0.55, V[:, 2]) * (1 - leg_mask(V))
    disp += belly * 0.085 * np.clip(H - 0.2, 0, 1) * (0.5 + fbm(V * 9, 2, 33))
    V2 = V + N * disp[:, None]
    V2[:, 2] = np.maximum(V2[:, 2], 0.0)
    obj.data.vertices.foreach_set("co", V2.astype(np.float32).ravel())
    obj.data.update()
    return V, V2, tufts


# ----------------------------------------------------------------------------- claws & teeth
def surface_hit(p0, d, step=0.002):
    p = np.array(p0, float); d = np.asarray(d, float) / np.linalg.norm(d)
    for _ in range(400):
        if sdf(p[None])[0] > 0:
            return p
        p = p + d * step
    return p


def tube(path, widths, heights, sides=5, up=(0, 0, 1)):
    """lofted tapered tube ending in a point; returns verts, tris, param t per vertex."""
    path = np.asarray(path); n = len(path)
    V, F, Tp = [], [], []
    for i in range(n - 1):
        tang = nrm(path[min(i + 1, n - 1)] - path[max(i - 1, 0)])
        sd = nrm(np.cross(tang, up)); upv = np.cross(sd, tang)
        for k in range(sides):
            a = 2 * math.pi * k / sides
            V.append(path[i] + sd * math.cos(a) * widths[i] + upv * math.sin(a) * heights[i])
            Tp.append(i / (n - 1))
    V.append(path[-1]); Tp.append(1.0)
    tip = len(V) - 1
    for i in range(n - 2):
        for k in range(sides):
            a, b = i * sides + k, i * sides + (k + 1) % sides
            c, d = a + sides, b + sides
            F += [(a, b, d), (a, d, c)]
    base = (n - 2) * sides
    for k in range(sides):
        F.append((base + k, base + (k + 1) % sides, tip))
    return np.array(V), np.array(F), np.array(Tp)


def make_claws():
    parts = []
    for leg, pts in LEGS.items():
        front = "Front" in leg
        s = 1 if leg.startswith("Left") else -1
        cy = 0.215 * s if front else 0.22 * s
        cx = 0.49 if front else -0.57
        L = 0.095 if front else 0.055
        for i, off in enumerate((-0.07, -0.035, 0.0, 0.035, 0.07)):
            yaw = off * 3.0 + (0.12 * s if front else 0.0)
            d = np.array([math.cos(yaw), math.sin(yaw), -0.25])
            start = np.array([cx, cy + off * (1.0 if front else 0.9), 0.06 if front else 0.05])
            hit = surface_hit(start, d)
            base = hit - nrm(d) * 0.014
            ln = L * (1 - 0.18 * abs(off) / 0.07)
            path = [base]
            pitch = -0.25
            seg = ln / 6
            for k in range(6):
                pitch -= 0.20
                dirv = np.array([math.cos(yaw) * math.cos(pitch), math.sin(yaw) * math.cos(pitch), math.sin(pitch)])
                path.append(path[-1] + dirv * seg)
            path = np.array(path)
            if path[:, 2].min() < 0.004:
                path[:, 2] += 0.004 - path[:, 2].min()
            tt = np.linspace(0, 1, len(path))
            w = 0.0105 * (1 - tt) ** 0.7 + 0.0012
            h = 0.0145 * (1 - tt) ** 0.7 + 0.0012
            v, f, tp = tube(path, w, h, sides=5, up=(0, 0, 1))
            parts.append((v, f, tp, leg + "Paw", 1))
    return parts


def make_teeth():
    """A row above and a row below, the four fangs long; and a tongue (part 3)."""
    parts = []
    for s in (1, -1):
        for x, y, up, down, wide in ((1.245, 0.040, 0.050, 0.044, 0.0095), (1.262, 0.018, 0.018, 0.016, 0.0065), (1.205, 0.046, 0.022, 0.020, 0.009),
                                     (1.165, 0.050, 0.024, 0.022, 0.011), (1.120, 0.053, 0.022, 0.020, 0.011)):
            zm = mouth_z(x)
            for bone, way, long in (("Head", -1, up), ("Jaw", 1, down)):
                at = np.array([x - (0.012 if way > 0 else 0.0), s * (y - (0.006 if way > 0 else 0.0)), zm - way * 0.012])
                path = [at + [0.006 * t, 0, way * (0.010 + long) * t] for t in np.linspace(0, 1, 4)]
                v, f, tp = tube(path, [wide, wide * 0.85, wide * 0.45], [wide, wide * 0.85, wide * 0.45], sides=4, up=(1, 0, 0))
                parts.append((v, f, tp, bone, 2))
    xs = np.linspace(1.02, 1.225, 6)
    path = np.array([[x, 0.0, mouth_z(x) - 0.012 - 0.010 * k / 5] for k, x in enumerate(xs)])
    v, f, tp = tube(path, [0.034, 0.036, 0.034, 0.029, 0.018], [0.010, 0.011, 0.011, 0.009, 0.006], sides=6, up=(0, 0, 1))
    parts.append((v, f, tp, "Jaw", 3))
    return parts


# ----------------------------------------------------------------------------- UV raster + paint
def rasterize(UVt, res):
    """UVt (T,3,2) in [0,1]; returns tri id map and barycentrics, row 0 = top (v=1)."""
    tri = np.full((res, res), -1, np.int32)
    bary = np.zeros((res, res, 3), np.float32)
    px = UVt * res
    px[..., 1] = res - px[..., 1]
    for t in range(len(px)):
        a, b, c = px[t]
        x0 = max(int(math.floor(min(a[0], b[0], c[0]))), 0); x1 = min(int(math.ceil(max(a[0], b[0], c[0]))), res - 1)
        y0 = max(int(math.floor(min(a[1], b[1], c[1]))), 0); y1 = min(int(math.ceil(max(a[1], b[1], c[1]))), res - 1)
        if x1 < x0 or y1 < y0:
            continue
        xs, ys = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
        den = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1])
        if abs(den) < 1e-12:
            continue
        l1 = ((b[1] - c[1]) * (xs - c[0]) + (c[0] - b[0]) * (ys - c[1])) / den
        l2 = ((c[1] - a[1]) * (xs - c[0]) + (a[0] - c[0]) * (ys - c[1])) / den
        l3 = 1 - l1 - l2
        e = -2.5 / max(abs(den) ** 0.5, 1)  # include a thin border so edges are covered
        m = (l1 >= e) & (l2 >= e) & (l3 >= e)
        if not m.any():
            continue
        yy, xx = np.nonzero(m)
        yy += y0; xx += x0
        free = tri[yy, xx] < 0
        inside = (l1[m] >= 0) & (l2[m] >= 0) & (l3[m] >= 0)
        w = free | inside
        tri[yy[w], xx[w]] = t
        bary[yy[w], xx[w]] = np.stack([l1[m][w], l2[m][w], l3[m][w]], 1)
    return tri, bary


def vertex_ao(V, N, T, extra_ground=True, rays=40, maxd=0.6, seed=1):
    bvh = BVHTree.FromPolygons([tuple(v) for v in V], [tuple(t) for t in T])
    rng = np.random.default_rng(seed)
    ao = np.zeros(len(V))
    # cosine hemisphere samples in local frame
    u1, u2 = rng.random(rays), rng.random(rays)
    r = np.sqrt(u1); th = 2 * math.pi * u2
    loc = np.stack([r * np.cos(th), r * np.sin(th), np.sqrt(1 - u1)], 1)
    for i in range(len(V)):
        n = N[i]
        a = np.array([1.0, 0, 0]) if abs(n[0]) < 0.9 else np.array([0, 1.0, 0])
        tx = nrm(np.cross(n, a)); ty = np.cross(n, tx)
        dirs = loc[:, :1] * tx + loc[:, 1:2] * ty + loc[:, 2:] * n
        o = Vector(V[i] + n * 0.004)
        hit = 0
        for d in dirs:
            if extra_ground and d[2] < 0 and (V[i][2] + 0.004) / -d[2] < maxd:
                hit += 0.6
                continue
            if bvh.ray_cast(o, Vector(d), maxd)[0] is not None:
                hit += 1
        ao[i] = 1 - hit / rays
    return ao


def srgb(c):
    return np.array(c, float)


def paint_bear(P, Q, N, AO, part, tparam, tufts):
    n = len(P)
    col = np.zeros((n, 3))
    body = part == 0
    # ---------- fur
    Pb, Qb, Nb = P[body], Q[body], N[body]
    H, Uo, Vo, R, Lc = tufts.eval(Qb)
    x, z = Qb[:, 0], Qb[:, 2]
    dark = srgb((0.21, 0.135, 0.08))
    mid = srgb((0.39, 0.26, 0.15))
    warm = srgb((0.47, 0.32, 0.18))
    tip = srgb((0.66, 0.55, 0.40))
    grey = srgb((0.44, 0.38, 0.32))
    patch = fbm(Qb * 2.2, 4, 40)
    base = dark + (mid - dark) * smoothstep(0.25, 0.75, patch)[:, None]
    base = base + (warm - base) * (0.35 * smoothstep(0.55, 0.9, fbm(Qb * 1.3, 3, 41)))[:, None]
    lm = leg_mask(Qb)
    belly = smoothstep(-0.1, -0.7, Nb[:, 2])
    base = base * (1 - 0.38 * np.maximum(lm, 0.7 * belly))[:, None]
    # grizzled tips on the hump, back and shoulders
    griz = smoothstep(0.85, 1.2, z) * (0.5 + 0.5 * smoothstep(0.2, 0.8, Nb[:, 2]))
    griz = griz * (1 - smoothstep(0.95, 1.05, x)) + 0.25 * (1 - lm) * (1 - belly)
    streak = smoothstep(0.45, 0.75, fbm(Qb * [3.0, 6.0, 9.0], 3, 70))
    tipmix = (smoothstep(0.35, 0.95, Uo) * H * griz * (0.25 + 0.75 * streak) * (0.4 + 0.6 * R))[:, None]
    c = base + (tip - base) * np.clip(tipmix * 0.8, 0, 0.7)
    # head: lighter brown, grey old muzzle, dark eye mask
    head = smoothstep(0.88, 1.0, x)[:, None]
    hc = srgb((0.42, 0.29, 0.18)) * (0.85 + 0.3 * fbm(Qb * 6, 2, 50))[:, None]
    c = c * (1 - head) + hc * head
    muz = smoothstep(1.12, 1.24, x)[:, None] * (1 - smoothstep(1.27, 1.31, x))[:, None]
    c = c + (grey * (0.75 + 0.35 * fbm(Qb * 18, 2, 51))[:, None] - c) * muz * 0.25
    for e in EYES:
        d = np.linalg.norm(Qb - e, axis=1)
        c *= (1 - 0.35 * smoothstep(0.05, 0.022, d))[:, None]
    # ear insides darker
    for s_ in (1, -1):
        d = np.linalg.norm(Qb - [0.88, s_ * 0.165, 1.0], axis=1)
        c *= (1 - 0.5 * smoothstep(0.06, 0.03, d) * smoothstep(0.0, -0.6, Nb[:, 0]))[:, None]
    # fur relief: deep roots, lit clumps, strand lines
    strands = 0.5 + 0.5 * np.sin(Vo * (7 + 5 * R) + R * 20 + 3 * fbm(Qb * 30, 2, 52))
    fine = vnoise(np.c_[Qb[:, 0] * 220, Qb[:, 1] * 220, Qb[:, 2] * 220], 53)
    relief = 0.55 + 0.6 * H ** 0.8
    relief *= 0.82 + 0.22 * strands * np.clip(H * 1.5, 0, 1)
    relief *= 0.9 + 0.2 * fine
    # dark crack along the tip edge of each clump (the shadow under the next one)
    edge = smoothstep(0.7, 0.98, Uo) * (1 - H)
    relief *= (1 - 0.35 * edge)
    c = c * relief[:, None]
    # scars: bare pale-pink grey tissue with darker rims
    sc, ridge = scar_field(Qb, Nb)
    scar_c = srgb((0.36, 0.25, 0.21)) * (0.85 + 0.25 * fbm(Qb * 60, 2, 54))[:, None]
    c = c * (1 - 0.35 * ridge)[:, None]
    c = c + (scar_c - c) * sc[:, None]
    # nose, lips, inner mouth, eyes
    dn = np.linalg.norm((Qb - NOSE) * [1.2, 0.85, 1.0], axis=1)
    nose = smoothstep(0.052, 0.034, dn)[:, None]
    nosec = srgb((0.07, 0.06, 0.06)) * (0.8 + 0.5 * vnoise(Qb * 300, 55))[:, None]
    c = c + (nosec - c) * nose
    dz = Qb[:, 2] - mouth_z(x)
    lip = (smoothstep(0.016, 0.006, np.abs(dz)) * smoothstep(1.04, 1.12, x))[:, None]
    c = c + (srgb((0.08, 0.055, 0.05)) - c) * lip
    inner = (smoothstep(0.020, 0.008, np.abs(dz)) * smoothstep(0.35, 0.75, np.abs(Nb[:, 2])) * smoothstep(1.0, 1.06, x))[:, None]
    c = c + (srgb((0.25, 0.09, 0.08)) - c) * inner
    for e in EYES:
        d = np.linalg.norm(Qb - e, axis=1)
        eye = smoothstep(0.022, 0.016, d)[:, None]
        c = c + (srgb((0.035, 0.025, 0.02)) - c) * eye
        hl = smoothstep(0.006, 0.002, np.linalg.norm(Qb - (e + [0.012, 0, 0.007]), axis=1))[:, None]
        c = c + (srgb((0.35, 0.3, 0.25)) - c) * hl * 0.6
    # mud on the lower legs and belly, dried pale at the edges
    mud = smoothstep(0.30, 0.08, z + 0.1 * (fbm(Qb * 5, 3, 56) - 0.5)) * smoothstep(0.35, 0.6, fbm(Qb * 7, 3, 57))
    mud = np.maximum(mud, belly * smoothstep(0.55, 0.75, fbm(Qb * 6, 3, 58)) * 0.6)
    mudc = srgb((0.24, 0.205, 0.16)) * (0.8 + 0.45 * fbm(Qb * 40, 2, 59))[:, None]
    c = c + (mudc * relief[:, None] ** 0.5 - c) * (0.75 * mud)[:, None]
    # painted light: AO, sky from above, a bit of brushy value variation
    ao = np.clip(AO[body], 0, 1)
    light = (0.38 + 0.68 * ao ** 1.2) * (0.82 + 0.22 * Nb[:, 2])
    light *= 0.9 + 0.2 * fbm(Qb * 3.5, 3, 60)
    c = c * light[:, None]
    lum = (c * [0.3, 0.55, 0.15]).sum(1, keepdims=True)
    col[body] = lum + (c - lum) * 0.78
    # ---------- claws: dark horn base, pale worn tips
    cl = part == 1
    t = tparam[cl]
    cc = srgb((0.10, 0.085, 0.07)) + (srgb((0.62, 0.57, 0.47)) - srgb((0.10, 0.085, 0.07))) * smoothstep(0.25, 0.95, t)[:, None]
    cc *= (0.85 + 0.3 * vnoise(P[cl] * 400, 61))[:, None]
    col[cl] = cc * (0.5 + 0.5 * AO[cl])[:, None]
    # ---------- teeth
    th = part == 2
    tc = srgb((0.62, 0.55, 0.40)) * (0.7 + 0.3 * tparam[th])[:, None]
    col[th] = tc * (0.6 + 0.4 * AO[th])[:, None]
    mo = part == 4                      # inside the mouth, darker toward the throat
    col[mo] = srgb((0.33, 0.12, 0.11)) * (1.0 - 0.8 * tparam[mo])[:, None]
    tg = part == 3                      # the tongue
    col[tg] = srgb((0.42, 0.17, 0.16)) * (0.75 + 0.4 * vnoise(P[tg] * 120, 62))[:, None] * (0.6 + 0.4 * AO[tg])[:, None]
    return np.clip(col, 0, 1)


# ----------------------------------------------------------------------------- armature
BONES = [
    ("Hips", (-0.62, 0, 0.82), (-0.25, 0, 0.88), None),
    ("Spine", (-0.25, 0, 0.88), (0.05, 0, 0.92), "Hips"),
    ("Spine1", (0.05, 0, 0.92), (0.32, 0, 0.98), "Spine"),
    ("Spine2", (0.32, 0, 0.98), (0.58, 0, 0.94), "Spine1"),
    ("Neck", (0.58, 0, 0.94), (0.86, 0, 0.87), "Spine2"),
    ("Head", (0.86, 0, 0.87), (1.30, 0, 0.82), "Neck"),
    ("Jaw", (0.96, 0, 0.745), (1.25, 0, 0.725), "Head"),
    ("Tail", (-0.92, 0, 0.84), (-1.07, 0, 0.80), "Hips"),
]
for leg, pts in LEGS.items():
    par = "Spine2" if "Front" in leg else "Hips"
    BONES.append((leg + "Upper", tuple(pts[0]), tuple(pts[1]), par))
    BONES.append((leg + "Lower", tuple(pts[1]), tuple(pts[2]), leg + "Upper"))
    BONES.append((leg + "Paw", tuple(pts[2]), tuple(pts[3]), leg + "Lower"))


def build_armature(xf):
    ad = bpy.data.armatures.new(NAME + "_rig")
    arm = bpy.data.objects.new(NAME + "_rig", ad)
    bpy.context.scene.collection.objects.link(arm)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode="EDIT")
    eb = {}
    for name, h, t, par in BONES:
        b = ad.edit_bones.new(name)
        b.head = Vector(xf(np.array([h]))[0]); b.tail = Vector(xf(np.array([t]))[0])
        if par:
            b.parent = eb[par]
            if (np.allclose(h, [x for x in BONES if x[0] == par][0][2])) and name not in ("Jaw",):
                b.use_connect = True
        eb[name] = b
    # rolls: keep the bone's local X pointing world +Y so rotations around X are pitch
    for b in ad.edit_bones:
        b.align_roll(Vector((0, 0, 1)) if abs(b.vector.normalized().z) < 0.8 else Vector((1, 0, 0)))
    bpy.ops.object.mode_set(mode="OBJECT")
    return arm


# ----------------------------------------------------------------------------- posing helper
def rotate_bone_world(arm, name, axis, deg):
    pb = arm.pose.bones[name]
    bpy.context.view_layer.update()
    M = pb.matrix.copy()
    R = Matrix.Rotation(math.radians(deg), 4, Vector(axis))
    head = M.to_translation()
    newM = Matrix.Translation(head) @ R @ Matrix.Translation(-head) @ M
    pb.matrix = newM
    bpy.context.view_layer.update()


# ----------------------------------------------------------------------------- main build
def build():
    reset_scene()
    obj = build_base_mesh()
    log("base done")
    V0, Vd, tufts = sculpt(obj)
    log("sculpt done")
    nt = len(obj.data.polygons) * 2
    target = 12750
    apply_modifier_copy(obj, "DECIMATE", decimate_type="COLLAPSE", ratio=target / nt, use_collapse_triangulate=True)
    Vb, Tb, _ = mesh_arrays(obj.data)
    log("decimated tris", len(Tb))
    # rest-surface position of each low vertex (for consistent painting)
    tree = cKDTree(Vd)
    _, ni = tree.query(Vb)
    Qb = V0[ni] + (Vb - Vd[ni])
    # assemble final mesh: body + claws + teeth
    Vs, Fs, parts, tps, Qs, rigid = [Vb], [Tb], [np.zeros(len(Vb), int)], [np.zeros(len(Vb))], [Qb], []
    off = len(Vb)
    for plist in (make_claws(), make_teeth()):
        for v, f, tp, bone, kind in plist:
            Vs.append(v); Fs.append(f + off); parts.append(np.full(len(v), kind)); tps.append(tp); Qs.append(v)
            rigid.append((np.arange(off, off + len(v)), bone))
            off += len(v)
    # The mouth: the skin across the slit is taken out and a pocket put in its place, from the lips back to the throat, so that it opens.
    up = Qb[:, 2] > mouth_z(Qb[:, 0])
    front = (Qb[Tb][:, :, 0] > 1.05).all(1) & (np.abs(Qb[Tb][:, :, 2] - mouth_z(Qb[Tb][:, :, 0])) < 0.09).all(1)
    gone = front & up[Tb].any(1) & ~up[Tb].all(1)
    edges = {(int(a), int(b)) for t in Tb[gone] for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0]))}
    rim = [(a, b) for a, b in edges if (b, a) not in edges]
    lips = sorted({v for e in rim for v in e}); at = {v: off + k for k, v in enumerate(lips)}
    throat = off + len(lips)
    Fs[0] = Tb[~gone]
    Vs.append(np.concatenate([Vb[lips], [[1.05, 0.0, float(mouth_z(np.array([1.05]))[0])]]])); Qs.append(Vs[-1])
    Fs.append(np.array([(throat, at[a], at[b]) for a, b in rim]))
    parts.append(np.full(len(lips) + 1, 4)); tps.append(np.r_[np.zeros(len(lips)), 1.0])
    pocket = (np.arange(off, throat), np.array(lips), throat)
    off = throat + 1
    log("mouth: %d faces out, a rim of %d" % (gone.sum(), len(rim)))
    V = np.concatenate(Vs); F = np.concatenate(Fs); part = np.concatenate(parts); tpar = np.concatenate(tps); Q = np.concatenate(Qs)
    # fit to brief: 2.3 m nose-to-tail, 1.25 m at the hump
    bx = V[:, 0].min(), V[:, 0].max()
    sx = 2.30 / (bx[1] - bx[0]); cx = (bx[0] + bx[1]) / 2
    sz = 1.25 / V[part == 0, 2].max()
    def xf(p):
        p = np.array(p, float)
        p[:, 0] = (p[:, 0] - cx) * sx + cx - cx * sx * 0  # keep centred where it was
        p[:, 1] *= (sx + sz) / 2
        p[:, 2] *= sz
        return p
    V = xf(V)
    log("scale x %.3f z %.3f" % (sx, sz))
    me = mesh_from_arrays(NAME, V, F)
    old = obj.data; obj.data = me; bpy.data.meshes.remove(old)
    obj.name = NAME
    log("final tris", len(F))
    # UVs
    # unwrap on a smoothed copy of the surface so islands follow the big forms
    A_, deg_ = adjacency(len(V), np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]))
    Vs_ = xf(Q.copy())
    for _ in range(12):
        Vs_ = Vs_ + 0.5 * ((A_ @ Vs_) / deg_[:, None] - Vs_)
    me.vertices.foreach_set("co", Vs_.astype(np.float32).ravel())
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.smart_project(angle_limit=math.radians(62), island_margin=0.0025, area_weight=0.0, scale_to_bounds=True)
    bpy.ops.object.mode_set(mode="OBJECT")
    uv = np.zeros(len(me.loops) * 2); me.uv_layers.active.data.foreach_get("uv", uv)
    uv = uv.reshape(-1, 3, 2)  # all triangles
    me.vertices.foreach_set("co", V.astype(np.float32).ravel()); me.update()
    # paint
    RES = 2048
    N = vertex_normals(V, F)
    log("ao...")
    AO = vertex_ao(V, N, F)
    log("raster...")
    tri, bary = rasterize(uv, RES)
    cov = tri >= 0
    ti = tri[cov]; bw = bary[cov].astype(np.float64)
    def interp(A):
        return (A[F[ti]] * bw[:, :, None]).sum(1) if A.ndim == 2 else (A[F[ti]] * bw).sum(1)
    tP, tQ, tN = interp(V), interp(Q), nrm(interp(N))
    tAO = np.clip(interp(AO), 0, 1)
    tpart = part[F[ti, 0]]
    ttp = interp(tpar)
    log("paint texels", len(ti))
    C = paint_bear(tP, tQ, tN, tAO, tpart, ttp, tufts)
    img = np.zeros((RES, RES, 3))
    img[cov] = C
    _, (iy, ix) = ndimage.distance_transform_edt(~cov, return_indices=True)
    img = img[iy, ix]
    tex_path = os.path.join(HERE, NAME + "_color.png")
    Image.fromarray((np.clip(img, 0, 1) * 255 + 0.5).astype(np.uint8)).save(tex_path)
    log("texture saved")
    # material
    im = bpy.data.images.load(tex_path); im.pack()
    mat = bpy.data.materials.new(NAME + "_mat"); mat.use_nodes = True
    ntr = mat.node_tree
    bs = ntr.nodes["Principled BSDF"]
    tx = ntr.nodes.new("ShaderNodeTexImage"); tx.image = im
    ntr.links.new(tx.outputs["Color"], bs.inputs["Base Color"])
    bs.inputs["Roughness"].default_value = 0.88
    bs.inputs["Specular IOR Level"].default_value = 0.25
    me.materials.append(mat)
    # armature + weights
    arm = build_armature(lambda p: xf(p))
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True); arm.select_set(True)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.parent_set(type="ARMATURE_AUTO")
    fix_weights(obj, arm, V, Q, part, rigid, pocket)
    return obj, arm, V


def fix_weights(obj, arm, V, Q, part, rigid, pocket):
    names = [b.name for b in arm.data.bones]
    for n in names:
        if n not in obj.vertex_groups:
            obj.vertex_groups.new(name=n)
    nv = len(V)
    W = np.zeros((nv, len(names)))
    gi = {g.index: names.index(g.name) for g in obj.vertex_groups}
    for v in obj.data.vertices:
        for g in v.groups:
            W[v.index, gi[g.group]] = g.weight
    body = part == 0
    # vertices heat weighting missed: nearest bone segment
    miss = body & (W.sum(1) < 1e-4)
    if miss.any():
        segs = [(np.array(arm.data.bones[n].head_local), np.array(arm.data.bones[n].tail_local)) for n in names]
        D = np.stack([seg_dist(V[miss], a, b)[0] for a, b in segs], 1)
        W[np.nonzero(miss)[0], D.argmin(1)] = 1
    log("verts without heat weights:", int(miss.sum()))
    # jaw: everything below the mouth slit in front of the mouth corner
    x, z = Q[:, 0], Q[:, 2]
    jaw = smoothstep(0.001, -0.001, z - mouth_z(x)) * smoothstep(0.94, 1.04, x) * body
    jaw *= 1 - smoothstep(0.62, 0.55, z)  # not the chest
    j = names.index("Jaw"); h = names.index("Head")
    W[:, j] = 0
    W = W * (1 - jaw)[:, None]
    W[:, j] = jaw
    # muzzle above the slit belongs to Head only (heat can leak jaw/neck into it)
    upper = smoothstep(-0.001, 0.001, z - mouth_z(x)) * smoothstep(1.02, 1.08, x) * body
    W = W * (1 - upper)[:, None]; W[:, h] += upper
    for idx, bone in rigid:
        W[idx] = 0; W[idx, names.index(bone)] = 1
    W[pocket[0]] = W[pocket[1]]
    W[pocket[2]] = 0; W[pocket[2], j] = W[pocket[2], h] = 0.5
    W = W / np.maximum(W.sum(1, keepdims=True), 1e-9)
    for g in list(obj.vertex_groups):
        obj.vertex_groups.remove(g)
    for k, n in enumerate(names):
        g = obj.vertex_groups.new(name=n)
        nz = np.nonzero(W[:, k] > 0.003)[0]
        for i in nz:
            g.add([int(i)], float(W[i, k]), "REPLACE")


def pose_rear(arm):
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode="POSE")
    Y = (0, 1, 0)
    rotate_bone_world(arm, "Hips", Y, -62)
    for s in ("Left", "Right"):
        rotate_bone_world(arm, s + "HindUpper", Y, 50)
        rotate_bone_world(arm, s + "HindLower", Y, 4)
        rotate_bone_world(arm, s + "HindPaw", Y, 8)
    rotate_bone_world(arm, "Spine1", Y, -8)
    rotate_bone_world(arm, "Spine2", Y, -8)
    rotate_bone_world(arm, "Neck", Y, 30)
    rotate_bone_world(arm, "Head", Y, 18)
    rotate_bone_world(arm, "Jaw", Y, 34)
    for s, sg in (("Left", 1), ("Right", -1)):
        rotate_bone_world(arm, s + "FrontUpper", Y, 18)
        rotate_bone_world(arm, s + "FrontUpper", (1, 0, 0), sg * -12)
        rotate_bone_world(arm, s + "FrontLower", Y, -20)
        rotate_bone_world(arm, s + "FrontPaw", Y, -30)
    rotate_bone_world(arm, "Tail", Y, 30)
    bpy.ops.object.mode_set(mode="OBJECT")
    bpy.context.view_layer.update()
    # sit the hind feet on the ground
    return


def main():
    obj, arm, V = build()
    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(HERE, NAME + ".blend"), compress=True)
    log("saved blend")
    cam, sun, rim = setup_render()
    pts = V[::7]
    only = sys.argv[2].split(",") if len(sys.argv) > 2 else None
    for nm, az, el in VIEWS:
        if only and nm not in only:
            continue
        render_view(os.path.join(HERE, "%s_%s.png" % (NAME, nm)), pts, az, el, cam, sun, rim)
    if only and "head" in only:
        hp = pts[pts[:, 0] > 0.75]
        sc_ = bpy.context.scene; sc_.render.resolution_x = sc_.render.resolution_y = 500
        render_view(os.path.join(HERE, "_head_q.png"), hp, -35, 8, cam, sun, rim)
        render_view(os.path.join(HERE, "_head_s.png"), hp, -90, 0, cam, sun, rim)
        sc_.render.resolution_x, sc_.render.resolution_y = 600, 700
    if not only or "rear" in only:
        pose_rear(arm)
        P = eval_points(obj, 7)
        zmin = P[:, 2].min()
        arm.location.z -= zmin
        bpy.context.view_layer.update()
        P = eval_points(obj, 7)
        render_view(os.path.join(HERE, NAME + "_rear.png"), P, -40, 10, cam, sun, rim)


if __name__ == "__main__":
    if STAGE == "shape":
        clay_preview()
    else:
        main()
