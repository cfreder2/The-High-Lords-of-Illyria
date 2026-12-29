"""well: an ancient round stone well of life. Writes well.blend + previews."""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

random.seed(5)
rng = np.random.default_rng(5)
reset()

P = Pieces(['stone', 'flower', 'leaf', 'glow'])
WATER_Z = 0.34
R_IN = 0.80


def stone(a0, a1, r0, r1, z0, z1, b=0.045, top_round=False, rings=6, jit=0.04, seed=0.0, M=None,
          tag=None, mat='stone'):
    if top_round:
        prof = np.array([[r0 + b, z0], [r1 - b, z0], [r1, z0 + b], [r1, z1 - 2.2 * b], [r1 - 0.6 * b, z1 - 0.7 * b],
                         [r1 - 2.0 * b, z1], [(r0 + r1) / 2, z1 + 0.012], [r0 + 2.0 * b, z1], [r0 + 0.5 * b, z1 - 0.8 * b],
                         [r0, z1 - 2.2 * b], [r0, z0 + b]])
    else:
        prof = np.array([[r0, z0], [r1 - b, z0], [r1, z0 + b], [r1, z1 - b], [r1 - 1.3 * b, z1],
                         [r0 + 0.5 * b, z1], [r0, z1 - 0.5 * b]])
    c = prof.mean(0)
    gap = 0.012
    endb = b / ((r0 + r1) / 2)
    angs = np.concatenate([[a0 + gap], np.linspace(a0 + gap + endb, a1 - gap - endb, rings - 2), [a1 - gap]])
    V = []
    for i, a in enumerate(angs):
        pr = prof if 0 < i < len(angs) - 1 else c + (prof - c) * 0.82
        for r, z in pr:
            V.append([r * math.cos(a), r * math.sin(a), z])
    V = np.array(V)
    m = len(prof)
    F = []
    for i in range(len(angs) - 1):
        for j in range(m):
            jn = (j + 1) % m
            F.append([i * m + j, i * m + jn, (i + 1) * m + jn, (i + 1) * m + j])
    F.append(list(range(m))[::-1])
    F.append([(len(angs) - 1) * m + j for j in range(m)])
    V = jitter(V, jit, 2.2, seed)
    if M is not None:
        V = apply(M, V)
    P.add(V, F, mat, tag=tag)
    return V


def course_stones(n, r0, r1, z0, z1, phase, b=0.045, top_round=False, skip=(), wobble=1.0):
    w = rng.uniform(0.75, 1.25, n)
    w = w / w.sum() * 2 * PI
    a = phase
    out = []
    for i in range(n):
        a0, a1 = a, a + w[i]
        a = a1
        if i in skip:
            out.append((a0, a1))
            continue
        mid = (a0 + a1) / 2
        # each stone settles a little differently
        tilt = M_about(((r0 + r1) / 2 * math.cos(mid), (r0 + r1) / 2 * math.sin(mid), z0),
                       chain(M_rot('Z', rng.normal(0, 0.6) * wobble), M_look((rng.normal(0, 0.012 * wobble),
                             rng.normal(0, 0.012 * wobble), 1))))
        push = rng.normal(0, 0.012) * wobble
        M = chain(tilt, M_tr((push * math.cos(mid), push * math.sin(mid), rng.normal(0, 0.006))))
        stone(a0, a1, r0 + rng.uniform(-0.01, 0.01), r1 + rng.uniform(-0.03, 0.015), z0, z1 + rng.uniform(-0.03, 0.01),
              b=b * rng.uniform(0.7, 1.3), top_round=top_round, seed=random.random() * 50, M=M,
              rings=6 if top_round else 5)
        out.append((a0, a1))
    return out


# three courses of massive dressed stones, the lowest sunk into the turf
course_stones(10, R_IN, 1.20, -0.12, 0.27, 0.3, b=0.04, wobble=2.0)
course_stones(11, R_IN + 0.01, 1.18, 0.29, 0.56, 0.62, b=0.035, wobble=1.6)
course_stones(11, R_IN + 0.01, 1.17, 0.58, 0.83, 0.05, b=0.035)
# carved coping, one stone gone, one slewed outward
cop = course_stones(8, R_IN - 0.03, 1.24, 0.85, 1.02, 0.9, b=0.04, top_round=True, skip=(5,), wobble=0.6)
a0, a1 = cop[5]
# the missing coping stone lies broken at the foot
for k, (fa, fb, rot_, off) in enumerate(((0.0, 0.55, 74, (1.85, 0.15, 0.0)), (0.6, 1.0, 101, (2.05, -0.35, 0.0)))):
    aa, ab = a0 + (a1 - a0) * fa, a0 + (a1 - a0) * fb
    mid = (aa + ab) / 2
    rc = 1.0
    M = chain(M_tr((-rc * math.cos(mid), -rc * math.sin(mid), -0.85)), M_rot('Z', rot_ - math.degrees(mid)),
              M_rot('X', 8 + 10 * k), M_rot('Z', math.degrees((a0 + a1) / 2)),
              M_tr((off[0] * math.cos((a0 + a1) / 2) - off[1] * math.sin((a0 + a1) / 2),
                    off[0] * math.sin((a0 + a1) / 2) + off[1] * math.cos((a0 + a1) / 2), -0.03 + 0.04 * k)))
    stone(aa, ab, R_IN - 0.03, 1.24, 0.85, 1.02, b=0.04, top_round=True, seed=40 + k, M=M, jit=0.03)

# ring of sunken flagstones around the foot
fw = rng.uniform(0.7, 1.3, 9); fw = fw / fw.sum() * 2 * PI
a = 1.9
for i in range(9):
    b0, b1 = a, a + fw[i]
    a = b1
    if i == 6:
        continue    # one flag lost to the turf
    r1 = 1.72 + rng.uniform(-0.12, 0.12)
    mid = (b0 + b1) / 2
    M = chain(M_about((1.45 * math.cos(mid), 1.45 * math.sin(mid), 0),
                      M_look((rng.normal(0, 0.022), rng.normal(0, 0.022), 1))), M_tr((0, 0, rng.uniform(-0.04, 0.0))))
    if i == 2:   # cracked in two
        cm = b0 + (b1 - b0) * 0.45
        stone(b0, cm, 1.19, r1, -0.06, 0.06, b=0.03, rings=3, seed=i * 7, M=M)
        stone(cm, b1, 1.19, r1, -0.09, 0.03, b=0.03, rings=3, seed=i * 7 + 1, M=M)
    else:
        stone(b0, b1, 1.19, r1, -0.07, 0.04, b=0.03, rings=4, seed=i * 7, M=M)

# a few old stones half-buried nearby
for c, r, sq in (((-2.0, 1.3, -0.02), 0.22, (1.3, 1.0, 0.5)), ((1.3, -2.1, -0.02), 0.16, (1.0, 1.4, 0.55))):
    V, F = ico(r, 1, seed=c[0], amp=0.25, squash=sq)
    P.add(V + c, F, 'stone')

# glowing water, slightly wider than the shaft so its edge tucks into the stones
V = np.concatenate([[[0, 0, WATER_Z]], np.c_[circle(R_IN + 0.04, 28), np.full(28, WATER_Z)]])
F = [[0, i + 1, (i + 1) % 28 + 1] for i in range(28)]
P.add(V, F, 'glow', lz=0.0)

# small white flowers and their leaves at the foot of the well
def flower(c, size, tilt):
    n = 5
    pts = [[0, 0, 0.004]]
    for i in range(2 * n):
        r = size if i % 2 == 0 else size * 0.38
        a = i * PI / n + rng.uniform(-0.15, 0.15)
        pts.append([r * math.cos(a), r * math.sin(a), 0.006 * (r / size)])
    V = np.array(pts)
    F = [[0, i + 1, (i + 1) % (2 * n) + 1] for i in range(2 * n)]
    M = chain(M_rot('Z', rng.uniform(0, 360)), M_look(tilt), M_tr(c))
    P.add(apply(M, V), F, 'flower', lz=0.0)


def leaves(c, n, h):
    for i in range(n):
        a = rng.uniform(0, 2 * PI)
        L = rng.uniform(0.6, 1.0) * h
        d = np.array([math.cos(a), math.sin(a), 0])
        sd = np.array([-d[1], d[0], 0]) * 0.018
        base = np.array(c) + d * 0.02
        tip = base + d * L * 0.6 + [0, 0, L]
        V = np.array([base - sd, base + sd, (base + tip) / 2 + sd * 1.3 + [0, 0, 0.01], tip])
        P.add(V, [[0, 1, 2], [0, 2, 3]], 'leaf', lz=0.0)


clusters = []
for i in range(17):
    a = rng.normal(2.6, 1.1) if i < 9 else rng.uniform(0, 2 * PI)
    r = rng.uniform(1.22, 1.75) if i < 13 else rng.uniform(1.8, 2.3)
    clusters.append((r * math.cos(a), r * math.sin(a), rng.integers(3, 7)))
# also tucked against the lowest course
for a in (0.4, 1.3, 3.5, 4.4, 5.3):
    clusters.append((1.24 * math.cos(a), 1.24 * math.sin(a), 3))
for cx, cy, k in clusters:
    leaves((cx, cy, 0.0), int(k) + 3, 0.17)
    for j in range(int(k)):
        p = (cx + rng.normal(0, 0.06), cy + rng.normal(0, 0.06), rng.uniform(0.04, 0.12))
        rr = math.hypot(p[0], p[1])
        if rr < 1.21:
            p = (p[0] / rr * 1.23, p[1] / rr * 1.23, p[2])
        flower(p, rng.uniform(0.03, 0.045), rng.normal(0, 0.25, 3) + [0, 0, 1])

# the whole thing has settled a touch toward one side over the ages
P.transform(M_rot('Y', 1.2))
ob = build(P, 'well')


# ---------------------------------------------------------------- paint
def paint_stone(g):
    co = g.co()
    rnd = g.attr('rnd')
    x, y, z = g.sep(co)
    cv = g.vadd(co, g.vmul((3.1, 7.7, 1.3), rnd))
    n1 = g.noise(cv, 2.2, 6, 0.62)
    n2 = g.noise(cv, 9.0, 4, 0.6)
    base = g.ramp(n1, [(0.30, (0.10, 0.095, 0.08)), (0.55, (0.20, 0.185, 0.155)), (0.78, (0.30, 0.28, 0.24))])
    base = g.mix(base, g.ramp(rnd, [(0.0, (0.12, 0.11, 0.10)), (0.5, (0.22, 0.18, 0.13)), (1.0, (0.27, 0.26, 0.23))]), 0.45)
    base = g.mul(base, g.mr(n2, 0.3, 0.7, 0.75, 1.15))            # each stone its own tone
    pits = g.mr(g.vor(cv, 18.0), 0.0, 0.25)
    base = g.mix(g.mul(base, 0.55), base, pits)
    # carved braid on the outer face of the coping
    ang = g.math('ARCTAN2', y, x)
    rr = g.vmath('LENGTH', g.node('ShaderNodeCombineXYZ', ins={'X': x, 'Y': y, 'Z': 0.0}).outputs[0])
    on_face = g.math('MULTIPLY', g.mr(rr, 1.15, 1.21), g.math('MULTIPLY', g.mr(z, 0.86, 0.88), g.mr(z, 0.98, 0.96)))
    zc = g.math('SUBTRACT', z, 0.925)
    carve = 0.0
    for ph in (0.0, PI):
        wv = g.math('MULTIPLY', g.math('SINE', g.math('ADD', g.math('MULTIPLY', ang, 18.0), ph)), 0.045)
        d = g.math('ABSOLUTE', g.math('SUBTRACT', zc, wv))
        line = g.mr(d, 0.014, 0.006)
        carve = line if carve == 0.0 else g.math('MAXIMUM', carve, line)
    border = g.math('MAXIMUM', g.mr(g.math('ABSOLUTE', g.math('SUBTRACT', z, 0.873)), 0.007, 0.002),
                    g.mr(g.math('ABSOLUTE', g.math('SUBTRACT', z, 0.977)), 0.007, 0.002))
    carve = g.math('MAXIMUM', carve, border)
    worn = g.mr(g.noise(co, 4.0, 3), 0.35, 0.55)
    carve = g.math('MULTIPLY', g.math('MULTIPLY', carve, on_face), worn)
    base = g.mix(base, g.mul(base, 0.35), carve)
    # rings carved on top of the coping (worn nearly smooth)
    ontop = g.math('MULTIPLY', g.mr(z, 0.97, 1.0), g.mr(g.sep(g.geo('Normal'))[2], 0.7, 0.9))
    ring = g.mr(g.math('ABSOLUTE', g.math('SUBTRACT', rr, 1.02)), 0.012, 0.005)
    base = g.mix(base, g.mul(base, 0.5), g.math('MULTIPLY', g.math('MULTIPLY', ring, ontop), worn))
    # cavity darkening
    ao = g.ao(0.3, 16)
    base = g.mix((0.03, 0.03, 0.025), base, g.mr(ao, 0.1, 0.85))
    # worn pale edges
    base = g.mix(base, (0.36, 0.35, 0.31), g.math('MULTIPLY', g.edge(0.03, 0.03, 0.3), 0.4))
    # moss: on tops, in joints, thick near the ground
    nz = g.sep(g.geo('Normal'))[2]
    mn = g.noise(co, 5.0, 5, 0.65)
    moss_amt = g.math('ADD', g.math('MULTIPLY', g.mr(nz, 0.35, 0.85), 0.5), g.mr(ao, 0.75, 0.35))
    moss_amt = g.math('ADD', moss_amt, g.mr(z, 0.45, 0.0, 0.0, 0.7))
    moss_amt = g.math('MULTIPLY', moss_amt, g.mr(mn, 0.38, 0.62))
    moss = g.ramp(g.noise(co, 22.0, 3), [(0.3, (0.04, 0.06, 0.02)), (0.7, (0.10, 0.13, 0.04))])
    base = g.mix(base, moss, g.mr(moss_amt, 0.3, 0.8))
    # pale lichen blotches
    lich = g.math('MULTIPLY', g.mr(g.vor(co, 7.0), 0.18, 0.1), g.mr(g.noise(co, 3.0), 0.5, 0.6))
    base = g.mix(base, (0.42, 0.42, 0.32), g.math('MULTIPLY', lich, 0.6))
    # inside the shaft: wet, dark, with a faint gold-green bloom near the water
    inside = g.mr(rr, 0.9, 0.84)
    base = g.mix(base, g.mul(base, 0.45), g.math('MULTIPLY', inside, g.mr(z, 0.9, 0.5)))
    bloom = g.math('MULTIPLY', inside, g.mr(z, 0.75, 0.42))
    base = g.mix(base, (0.30, 0.36, 0.16), g.math('MULTIPLY', bloom, 0.55))
    return base


def paint_flower(g):
    co = g.co()
    return g.mix((0.78, 0.78, 0.70), (0.85, 0.75, 0.35), g.mr(g.vmath('LENGTH', g.vmul(g.co(), (1, 1, 0))), 0.0, 3.0, 0.0, 0.0))


def paint_leaf(g):
    co = g.co()
    return g.ramp(g.noise(co, 30.0, 3), [(0.3, (0.05, 0.09, 0.025)), (0.7, (0.13, 0.18, 0.05))])


def paint_glow(g):
    return (0.6, 0.75, 0.4)


glow = bpy.data.materials.new('glow')
gg = G(glow)
co = gg.co()
x, y, z = gg.sep(co)
r = gg.vmath('LENGTH', gg.node('ShaderNodeCombineXYZ', ins={'X': x, 'Y': y, 'Z': 0.0}).outputs[0])
swirl = gg.noise(co, 3.5, 4, 0.6, 0.6)
col = gg.mix((0.42, 0.55, 0.24), (0.88, 0.78, 0.42), gg.mr(r, 0.8, 0.1))
col = gg.mix(col, (0.45, 0.62, 0.30), gg.mr(swirl, 0.45, 0.7, 0.0, 0.5))
bs = gg.node('ShaderNodeBsdfPrincipled')
gg.set(bs.inputs['Base Color'], (0.03, 0.05, 0.035))
gg.set(bs.inputs['Roughness'], 0.08)
gg.set(bs.inputs['Emission Color'], col)
gg.set(bs.inputs['Emission Strength'], gg.mr(r, 0.82, 0.0, 0.35, 1.1))
out = gg.node('ShaderNodeOutputMaterial')
gg.set(out.inputs['Surface'], bs.outputs[0])

bake_and_finish(ob, 'well', dict(stone=paint_stone, flower=paint_flower, leaf=paint_leaf, glow=paint_glow),
                glow_mat=glow, smooth_angle=40)
render_views(ob, 'well', [('front', 0, 20), ('side', -90, 20), ('above', 130, 55)])
