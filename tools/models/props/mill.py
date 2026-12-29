"""mill: a crumbling stone water mill with a fallen roof, a broken front wall, a tilted 5 m wheel
and a stone lectern with an open book inside. Writes mill.blend + previews."""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

random.seed(3)
rng = np.random.default_rng(3)
reset()

P = Pieces(['stone', 'slate', 'wood', 'lstone', 'page', 'leather'])
WT = 0.6           # wall thickness
EAVE = 5.0
RIDGE = 8.0
DT = EAVE / 12     # course height of the wall cells


def n2(a, b, seed=0.0):
    return mnoise.noise(Vector((a, b, seed)))


# ---------------------------------------------------------------- cell-built masonry sheets
def cell_sheet(ns, nt, ds, dt, occ, pt, thick, tclip=None, mat='stone', jit=0.035, jsc=1.2, seed=0.0, lz=None):
    def top(s):
        return 1e9 if tclip is None else tclip(s)

    def inc(i, j):
        if i < 0 or j < 0 or i >= ns or j >= nt or not occ(i, j):
            return False
        sa, sb = i * ds, (i + 1) * ds
        return max(top(sa), top(sb)) > j * dt + 0.03

    V, F, FF = [], [], []

    def quad(ps, flag):
        b = len(V)
        V.extend(ps)
        F.append([b, b + 1, b + 2, b + 3])
        FF.append(flag)

    for i in range(ns):
        for j in range(nt):
            if not inc(i, j):
                continue
            sa, sb = i * ds, (i + 1) * ds
            ta = j * dt
            tA = min(max(top(sa), ta), (j + 1) * dt)
            tB = min(max(top(sb), ta), (j + 1) * dt)
            st = [(sa, ta), (sb, ta), (sb, tB), (sa, tA)]
            o = [pt(s, t, 0.0) for s, t in st]
            n = [pt(s, t, thick) for s, t in st]
            quad(o, 1.0)
            quad(n[::-1], 0.0)
            if not inc(i, j - 1):
                quad([o[1], o[0], n[0], n[1]], 0.5)
            if not inc(i, j + 1):
                quad([o[3], o[2], n[2], n[3]], 0.5)
            if not inc(i - 1, j):
                quad([o[0], o[3], n[3], n[0]], 0.5)
            if not inc(i + 1, j):
                quad([o[2], o[1], n[1], n[2]], 0.5)
    V = np.array(V)
    V = jitter(V, jit, jsc, seed)
    P.add(V, F, mat, ff=FF, lz=lz)


def ragged(x, y, amp=0.3, sc=1.6, seed=0.0):
    return amp * n2(x * sc, y * sc, seed)


# long walls (south -y carries the wheel, north +y has the door)
def long_wall(side):
    yo = side * 3.5
    ns = 20
    ds = 9.0 / ns

    def pt(s, t, d):
        return np.array([-4.5 + s, yo - side * d, t])

    def tclip(s):
        x = -4.5 + s
        c = EAVE - 0.12 - abs(ragged(x, 0, 0.18, 1.3, side))
        if x > 1.5:   # the front end, under the collapsed roof, has crumbled down
            c -= (x - 1.5) * 0.32 + abs(ragged(x, 1, 0.5, 1.1, side * 3))
        return c

    def occ(i, j):
        x = -4.5 + (i + 0.5) * ds
        z = (j + 0.5) * DT
        r = ragged(x, z, 0.25, 2.0, side * 7)
        if side < 0:
            for wx in (-2.3, 2.6):          # arched windows
                if abs(x - wx) < 0.38 and 2.4 < z < 3.5 + 0.35 * math.cos((x - wx) * 3):
                    return False
            if abs(x - 0.8) < 0.3 and abs(z - 2.7) < 0.25:   # axle hole
                return False
            if (x - 3.6) ** 2 / 1.1 + (z - 1.0) ** 2 / 1.4 < 1 + r:  # cracked low corner by the race
                return False
        else:
            if abs(x + 0.9) < 0.6 and z < 2.1 + 0.5 * math.cos((x + 0.9) * 2.4):      # door
                return False
            if abs(x - 2.4) < 0.38 and 2.6 < z < 3.6:
                return False
            if (x - 3.4) ** 2 / 0.8 + (z - 3.6) ** 2 / 0.7 < 1 + r:   # stones fallen out high up
                return False
        return True

    cell_sheet(ns, 12, ds, DT, occ, pt, WT, tclip, seed=side * 11)


long_wall(-1)
long_wall(1)


def gable(xface, inward, front):
    ns = 15
    ds = 7.0 / ns

    def pt(s, t, d):
        return np.array([xface - inward * d, -3.5 + s, t])

    def gable_h(y):
        return EAVE + (RIDGE - EAVE) * (1 - abs(y) / 3.5)

    def tclip(s):
        y = -3.5 + s
        h = gable_h(y) - 0.08 - abs(ragged(y, 2, 0.12, 2.0))
        if front:   # upper gable has come down, leaving a jagged stump higher on the -y side
            h = min(h, 5.2 + max(0.0, -y + 0.6) * 0.75 + ragged(y, 5, 0.45, 1.7))
        return h

    def occ(i, j):
        y = -3.5 + (i + 0.5) * ds
        z = (j + 0.5) * DT
        if abs(y) > 3.0 and z < EAVE:
            return False
        if not front:
            if abs(y + 0.2) < 0.35 and 5.4 < z < 6.5:     # loft window
                return False
            return True
        r = ragged(y, z, 0.35, 1.4, 3.3) + ragged(y, z, 0.12, 4.0, 1.1)
        if ((y - 0.35) / 1.75) ** 2 + (z / 4.1) ** 2 < 1 + r:      # the breach
            return False
        return True

    cell_sheet(ns, 20, ds, DT, occ, pt, WT, tclip, seed=xface)


gable(-4.5, -1, False)
gable(4.5, 1, True)

# floor of worn flags
V, F = box(7.8, 5.8, 0.08, (0, 0, 0.0))
P.add(V, F, 'stone', ff=0.2)

# ---------------------------------------------------------------- roof
SLOPE = math.atan2(RIDGE - EAVE, 3.5)


def roof_frame(side):
    D = norm(np.array([0, side * math.cos(SLOPE), -math.sin(SLOPE)]))
    N = norm(np.array([0, side * math.sin(SLOPE), math.cos(SLOPE)]))
    return D, N


def roof_sheet(side, edge_x, hole=None):
    D, N = roof_frame(side)
    L = 3.9 / math.cos(SLOPE)
    ns, nt = 19, 10
    ds, dt = 9.5 / ns, L / nt
    ridge = np.array([0, 0, RIDGE + 0.04])

    def edge(t):
        return edge_x + ragged(t, side, 0.7, 1.2, 9) + 0.25 * math.sin(t * 2.1)

    def pt(s, t, d):
        x = -4.75 + s
        sag = 0.28 * np.clip((x - (edge(t) - 2.2)) / 2.2, 0, 1) ** 2 * math.sin(min(t / L, 1) * PI)
        return ridge + np.array([x, 0, 0]) + D * t + N * (0.12 - d - sag)

    def occ(i, j):
        x = -4.75 + (i + 0.5) * ds
        t = (j + 0.5) * dt
        e = edge(t)
        if x > e:
            return False
        if x > e - 1.2 and rng.random() < 0.25:
            return False
        if hole and (x - hole[0]) ** 2 + (t - hole[1]) ** 2 < hole[2] ** 2:
            return False
        return True

    cell_sheet(ns, nt, ds, dt, occ, pt, 0.12, None, mat='slate', jit=0.025, jsc=1.0, seed=side * 5 + 40)


roof_sheet(1, 0.7, hole=(-2.2, 2.6, 0.55))
roof_sheet(-1, -1.3)


def beam(p0, p1, w, h, mat='wood', up=(0, 0, 1), jit=0.01, splinter=0.0):
    p0, p1 = np.asarray(p0, float), np.asarray(p1, float)
    Pp = np.array([p0, (p0 + p1) / 2, p1])
    V, F = tube(Pp, rect(w, h), up=up)
    if splinter:
        d = norm(p1 - p0)
        V[-4:] += d * rng.uniform(-splinter, splinter * 0.5, (4, 1))
    P.add(jitter(V, jit, 2.0, random.random() * 9), F, mat)


def rafter(side, x, frm=0.0, to=1.0, splinter=0.0):
    D, N = roof_frame(side)
    L = 3.95 / math.cos(SLOPE)
    ridge = np.array([x, 0, RIDGE + 0.04]) - N * 0.1
    beam(ridge + D * L * frm, ridge + D * L * to, 0.13, 0.19, splinter=splinter)


for x in np.arange(-4.2, 4.3, 0.6):
    for side in (1, -1):
        edge = 0.7 if side == 1 else -1.3
        if x < edge - 0.4:
            rafter(side, x)
            continue
        r = rng.random()
        if r < 0.3:
            continue                                    # gone
        elif r < 0.65:
            rafter(side, x, rng.uniform(0.35, 0.65), 1.0, splinter=0.25)  # snapped, eave half left
        else:
            rafter(side, x)
# ridge beam with a snapped, drooping end
beam((-4.5, 0, RIDGE - 0.12), (1.3, 0, RIDGE - 0.12), 0.2, 0.24)
beam((1.3, 0, RIDGE - 0.18), (3.0, 0.15, 6.7), 0.19, 0.22, splinter=0.3)
# purlins
for side, x1 in ((1, 2.6), (-1, 0.2)):
    D, N = roof_frame(side)
    t = 2.4
    p = np.array([0, 0, RIDGE]) + D * t - N * 0.28
    beam(p + [-4.5, 0, 0], p + [x1, 0, 0], 0.18, 0.2)
# tie beams
for x in (-3.0, -0.6):
    beam((x, -3.3, EAVE - 0.15), (x, 3.3, EAVE - 0.15), 0.24, 0.26)
beam((1.9, 3.2, EAVE - 0.2), (2.3, 0.2, 0.25), 0.24, 0.26, splinter=0.3)       # one fallen in, end on the floor
# fallen rafters lying inside
for (a, b) in (((1.0, -2.8, 4.6), (2.6, -0.4, 0.12)), ((3.3, 2.7, 3.9), (2.0, 0.9, 0.1)),
               ((2.9, -2.6, 0.12), (0.4, -0.8, 0.12))):
    beam(a, b, 0.13, 0.19, splinter=0.3)

# heaps of fallen slate and stone
for c, r, sq, m in (((2.8, -1.7, 0.0), 0.95, (1.4, 1.0, 0.35), 'slate'), ((0.6, -0.9, 0.0), 0.8, (1.5, 1.1, 0.3), 'slate'),
                    ((5.2, 0.3, 0.0), 0.8, (1.0, 1.6, 0.5), 'stone'), ((5.5, 1.2, 0.0), 0.5, (1.2, 1, 0.6), 'stone'), ((4.4, -1.6, 0.0), 0.5, (1.2, 1, 0.6), 'stone'),
                    ((5.9, 1.7, 0.0), 0.35, (1.2, 1, 0.7), 'stone'), ((5.6, -1.3, 0.0), 0.3, (1, 1.2, 0.7), 'stone'),
                    ((3.6, 2.4, 0.0), 0.4, (1.4, 1, 0.4), 'stone'), ((-1.5, 4.1, 0.0), 0.3, (1.2, 1, 0.6), 'stone')):
    V, F = ico(r, 2 if r > 0.6 else 1, seed=c[0] + c[1], amp=0.35, squash=sq)
    P.add(V + c, F, m)
for i in range(16):   # loose blocks from the breach
    c = np.array([rng.uniform(4.6, 6.6), rng.uniform(-1.8, 2.4), 0.1])
    V, F = box(rng.uniform(0.3, 0.55), rng.uniform(0.25, 0.4), rng.uniform(0.2, 0.3))
    V = apply(chain(M_rot('Z', rng.uniform(0, 90)), M_rot('X', rng.uniform(-20, 20)), M_tr(c)), jitter(V, 0.03, 3, i))
    P.add(V, F, 'stone')

# ---------------------------------------------------------------- water wheel, slipped off its axle
WR = 2.5
WW = 0.95


def wheel():
    parts = []
    gap0 = 1.3
    for y in (-WW / 2, WW / 2):
        a = np.linspace(gap0 if y < 0 else 0.0, 2 * PI if y > 0 else 2 * PI - 0.0, 17 if y > 0 else 14)
        if y > 0:
            a = np.linspace(0, 2 * PI, 17)
        Pp = np.stack([WR * np.cos(a), np.full_like(a, y), WR * np.sin(a)], 1)
        A = np.stack([np.cos(a), np.zeros_like(a), np.sin(a)], 1)
        Bv = np.tile([0, 1.0, 0], (len(a), 1))
        closed = y > 0
        V, F = sweep(Pp, A, Bv, rect(0.16, 0.12), caps=not closed)
        parts.append((V, F))
        for k in range(8):
            ang = k * PI / 4 + 0.2
            if y < 0 and k == 1:
                continue                      # spoke gone with the broken rim
            p0 = np.array([0.25 * math.cos(ang), y, 0.25 * math.sin(ang)])
            p1 = np.array([(WR - 0.05) * math.cos(ang), y, (WR - 0.05) * math.sin(ang)])
            V, F = tube(np.array([p0, p1]), rect(0.12, 0.1), up=(0, 1, 0))
            parts.append((V, F))
    for k in range(16):
        ang = k * 2 * PI / 16 + 0.1
        if k in (2, 5, 6, 11, 14):
            continue                          # paddles missing
        depth = 0.55 if k not in (8, 9) else 0.3
        c = np.array([(WR - depth / 2 + 0.05) * math.cos(ang), 0, (WR - depth / 2 + 0.05) * math.sin(ang)])
        V, F = box(depth, WW + 0.05 if k != 3 else WW * 0.55, 0.045)
        tw = 12 if k == 8 else 0
        V = apply(chain(M_rot('X', tw), M_rot('Y', -math.degrees(ang) + 8), M_tr(c - ([0, 0.2, 0] if k == 3 else 0))), V)
        parts.append((V, F))
    V, F = tube(np.array([[0, -WW / 2 - 0.15, 0], [0, WW / 2 + 0.15, 0]]), circle(0.3, 8), up=(0, 0, 1))
    parts.append((V, F))
    return parts


WM = chain(M_rot('X', -11), M_rot('Z', 7), M_tr((0.8, -4.45, 2.2)))
for V, F in wheel():
    P.add(jitter(apply(WM, V), 0.012, 2.0, random.random() * 9), F, 'wood', lz=apply(WM, V)[:, 2] - 0.0)
# axle still sticking out of the wall, snapped
V, F = tube(np.array([[0.8, -2.6, 2.7], [0.8, -4.0, 2.7], [0.8, -4.75, 2.66]]), circle(0.17, 8), up=(0, 0, 1))
V[-8:, 1] -= rng.uniform(0, 0.25, 8)
P.add(V, F, 'wood')
# broken head-race flume on posts, ending in mid air above the wheel
fl = [(-6.6, -1.6), (-1.6, -0.9)]
for (x0, x1), dz in zip(fl, (0.0, -0.55)):
    z0, z1 = 5.2, 5.2 + dz
    for oy, oz, w, h in ((0, -0.04, 0.7, 0.06), (-0.33, 0.18, 0.06, 0.45), (0.33, 0.18, 0.06, 0.45)):
        if x0 > -2 and oy > 0:
            continue
        beam((x0, -4.45 + oy, z0 + oz), (x1, -4.45 + oy, z1 + oz), w, h, splinter=0.2 if x0 > -2 else 0)
for x in (-6.1, -3.4):
    beam((x, -4.45, 0.0), (x, -4.45, 5.12), 0.2, 0.2)
    beam((x, -4.85, 0.0), (x, -4.45, 2.6), 0.14, 0.14)

# ---------------------------------------------------------------- millstones
def millstone(M, r=0.62, th=0.24, n=14):
    a = np.linspace(0, 2 * PI, n + 1)
    Pp = np.stack([r * np.cos(a) * 0.82, r * np.sin(a) * 0.82, np.zeros_like(a)], 1)
    A = np.stack([np.cos(a), np.sin(a), np.zeros_like(a)], 1)
    Bv = np.tile([0, 0, 1.0], (len(a), 1))
    prof = np.array([[-0.62 * r, -th / 2], [0.18 * r, -th / 2], [0.18 * r, th / 2], [-0.62 * r, th / 2]])
    V, F = sweep(Pp, A, Bv, prof, caps=False)
    P.add(jitter(apply(M, V), 0.015, 3, 1), F, 'lstone')


millstone(chain(M_rot('X', 78), M_rot('Z', 4), M_tr((1.2, 3.75, 0.58))))
millstone(chain(M_rot('X', 6), M_tr((-2.6, 1.2, 0.17))))

# ---------------------------------------------------------------- the lectern and its open book
LC = np.array([2.35, 0.35, 0.0])
V, F = box(0.8, 0.8, 0.14, LC + [0, 0, 0.11]); P.add(jitter(V, 0.015, 3, 2), F, 'lstone')
V, F = box(0.62, 0.62, 0.1, LC + [0, 0, 0.23]); P.add(jitter(V, 0.012, 3, 3), F, 'lstone')
Ps = np.array([LC + [0, 0, 0.26], LC + [0, 0, 0.62], LC + [0, 0, 1.0]])
V, F = tube(Ps, circle(1.0, 8, PI / 8), scale=[0.2, 0.16, 0.19])
P.add(jitter(V, 0.008, 4, 4), F, 'lstone')
V, F = box(0.48, 0.48, 0.08, LC + [0, 0, 1.04]); P.add(jitter(V, 0.01, 3, 5), F, 'lstone')
TOPM = chain(M_rot('Y', 24), M_tr(LC + [0, 0, 1.17]))
V, F = box(0.6, 0.66, 0.1); P.add(apply(TOPM, jitter(V, 0.01, 3, 6)), F, 'lstone')
V, F = box(0.05, 0.6, 0.05, (0.29, 0, 0.07)); P.add(apply(TOPM, V), F, 'lstone')      # book ledge
# covers
V, F = box(0.36, 0.52, 0.018, (0.0, 0, 0.06)); P.add(apply(TOPM, V), F, 'leather')
# pages: two curved page blocks rising from the spine
for s in (-1, 1):
    ys = np.linspace(0.006, 0.245, 6)
    xs = np.array([-0.165, 0.165])
    S = np.zeros((2, 6, 3)); N = np.zeros((2, 6, 3))
    for i, x in enumerate(xs):
        for j, y in enumerate(ys):
            q = y / 0.245
            z = 0.07 + 0.035 * math.sin(q * PI * 0.85) ** 0.6 - 0.012 * q
            S[i, j] = [x, s * y, z]
            N[i, j] = [0, 0, 1]
    V, F, fl = slab(S, N, 0.028)
    P.add(apply(TOPM, V), F, 'page', ff=fl)

ob = build(P, 'mill', merge=True)


# ---------------------------------------------------------------- paint
def masonry(g, co, c1, c2, mortar, w=0.62, h=0.42, sc=1.0, seed=0.0):
    x, y, z = g.sep(co)
    u = g.math('ADD', x, y)
    nv = g.noise(co, 1.8, 2, 0.5)
    u = g.math('ADD', u, g.math('MULTIPLY', nv, 0.3))
    v = g.math('ADD', z, g.math('MULTIPLY', g.noise(co, 2.3, 2, 0.5), 0.14))
    vec = g.node('ShaderNodeCombineXYZ', ins={'X': u, 'Y': v, 'Z': seed}).outputs[0]
    b = g.node('ShaderNodeTexBrick', offset=0.45, offset_frequency=2, squash=1.0, squash_frequency=2)
    g.set(b.inputs['Vector'], vec)
    g.set(b.inputs['Color1'], c1); g.set(b.inputs['Color2'], c2); g.set(b.inputs['Mortar'], mortar)
    g.set(b.inputs['Scale'], sc); g.set(b.inputs['Mortar Size'], 0.025); g.set(b.inputs['Mortar Smooth'], 0.4)
    g.set(b.inputs['Bias'], 0.0); g.set(b.inputs['Brick Width'], w); g.set(b.inputs['Row Height'], h)
    return b.outputs['Color'], b.outputs['Fac']


def paint_stone(g):
    co = g.co()
    x, y, z = g.sep(co)
    col, mort = masonry(g, co, (0.15, 0.14, 0.12), (0.27, 0.245, 0.20), (0.035, 0.03, 0.025))
    n1 = g.noise(co, 3.0, 5, 0.62)
    col = g.mul(col, g.mr(n1, 0.25, 0.75, 0.55, 1.3))
    col = g.mix(col, (0.24, 0.17, 0.10), g.mr(g.noise(co, 0.8, 3, 0.5), 0.5, 0.75, 0.0, 0.5))
    # dressed quoins at the corners
    ax = g.math('ABSOLUTE', x); ay = g.math('ABSOLUTE', y)
    corner = g.math('MULTIPLY', g.mr(ax, 3.85, 4.0), g.mr(ay, 2.85, 3.0))
    qc, qm = masonry(g, co, (0.26, 0.245, 0.21), (0.33, 0.31, 0.27), (0.04, 0.035, 0.03), w=0.9, h=0.42, seed=3)
    col = g.mix(col, g.mul(qc, g.mr(n1, 0.25, 0.75, 0.7, 1.15)), corner)
    # interior: remnants of lime plaster, soot
    inside = g.math('MULTIPLY', g.mr(ax, 3.95, 3.85), g.mr(ay, 2.95, 2.85))
    plaster = g.mr(g.noise(co, 1.3, 4, 0.6), 0.48, 0.55)
    col = g.mix(col, g.ramp(g.noise(co, 8.0), [(0.3, (0.36, 0.34, 0.29)), (0.7, (0.46, 0.44, 0.38))]),
                g.math('MULTIPLY', inside, g.math('MULTIPLY', plaster, g.mr(z, 0.3, 0.8))))
    col = g.mix(col, (0.05, 0.045, 0.04), g.math('MULTIPLY', inside, g.mr(z, 3.0, 5.0, 0.0, 0.5)))
    # rain streaks and damp from the broken tops
    streak = g.mr(g.noise(g.vmul(co, (5, 5, 0.4)), 3.0, 3), 0.5, 0.7)
    col = g.mix(col, (0.08, 0.085, 0.06), g.math('MULTIPLY', streak, 0.45))
    ao = g.ao(0.45, 16)
    col = g.mix((0.025, 0.025, 0.02), col, g.mr(ao, 0.1, 0.85))
    col = g.mix(col, (0.38, 0.36, 0.32), g.math('MULTIPLY', g.edge(0.04, 0.03, 0.3), 0.35))
    # moss: on tops, low on the walls, in damp hollows
    nz = g.sep(g.geo('Normal'))[2]
    mn = g.noise(co, 2.5, 5, 0.65)
    amt = g.math('ADD', g.mr(nz, 0.6, 0.95, 0, 0.6), g.mr(z, 0.7, 0.0, 0, 0.5))
    amt = g.math('MULTIPLY', amt, g.mr(mn, 0.35, 0.6))
    moss = g.ramp(g.noise(co, 14.0, 3), [(0.3, (0.05, 0.07, 0.025)), (0.7, (0.13, 0.15, 0.05))])
    col = g.mix(col, moss, g.mr(amt, 0.3, 0.7))
    return col


def paint_slate(g):
    co = g.co()
    x, y, z = g.sep(co)
    ay = g.math('ABSOLUTE', y)
    vec = g.node('ShaderNodeCombineXYZ', ins={'X': x, 'Y': g.math('MULTIPLY', ay, 1.3), 'Z': 0.0}).outputs[0]
    b = g.node('ShaderNodeTexBrick', offset=0.5, offset_frequency=2)
    g.set(b.inputs['Vector'], vec)
    g.set(b.inputs['Color1'], (0.09, 0.095, 0.10)); g.set(b.inputs['Color2'], (0.17, 0.165, 0.16))
    g.set(b.inputs['Mortar'], (0.02, 0.02, 0.02)); g.set(b.inputs['Scale'], 1.0)
    g.set(b.inputs['Mortar Size'], 0.018); g.set(b.inputs['Brick Width'], 0.32); g.set(b.inputs['Row Height'], 0.2)
    col = b.outputs['Color']
    n = g.noise(co, 2.0, 4, 0.6)
    col = g.mul(col, g.mr(n, 0.3, 0.7, 0.7, 1.3))
    nz = g.sep(g.geo('Normal'))[2]
    moss = g.math('MULTIPLY', g.mr(g.noise(co, 1.5, 4, 0.7), 0.45, 0.65), g.mr(nz, 0.3, 0.7))
    col = g.mix(col, (0.12, 0.14, 0.05), g.math('MULTIPLY', moss, 0.8))
    lich = g.math('MULTIPLY', g.mr(g.vor(co, 5.0), 0.2, 0.1), g.mr(g.noise(co, 2.0), 0.5, 0.6))
    col = g.mix(col, (0.40, 0.40, 0.30), g.math('MULTIPLY', lich, 0.6))
    col = g.mix(col, (0.3, 0.3, 0.3), g.math('MULTIPLY', g.edge(0.03, 0.03, 0.3), 0.3))
    return g.mix((0.02, 0.02, 0.02), col, g.mr(g.ao(0.4, 12), 0.1, 0.85))


def paint_wood(g):
    co = g.co()
    rnd = g.attr('rnd')
    cv = g.vadd(co, g.vmul((5.1, 2.3, 7.7), rnd))
    grain = g.noise(g.vmul(cv, (3, 3, 3)), 3.0, 6, 0.65, 1.5)
    col = g.ramp(grain, [(0.3, (0.05, 0.04, 0.03)), (0.55, (0.13, 0.11, 0.085)), (0.78, (0.24, 0.22, 0.18))])
    col = g.mix(col, (0.09, 0.07, 0.05), g.mr(rnd, 0, 1, 0, 0.4))
    x, y, z = g.sep(co)
    slime = g.math('MULTIPLY', g.mr(z, 1.6, 0.3), g.mr(g.noise(co, 3.0, 3), 0.35, 0.6))
    col = g.mix(col, (0.06, 0.09, 0.035), slime)
    col = g.mix(col, (0.36, 0.33, 0.28), g.math('MULTIPLY', g.edge(0.02, 0.03, 0.3), 0.45))
    return g.mix((0.02, 0.015, 0.01), col, g.mr(g.ao(0.3, 12), 0.1, 0.85))


def paint_lstone(g):
    co = g.co()
    n = g.noise(co, 5.0, 5, 0.6)
    col = g.ramp(n, [(0.3, (0.27, 0.26, 0.23)), (0.7, (0.45, 0.43, 0.38))])
    x, y, z = g.sep(co)
    bands = g.mr(g.math('ABSOLUTE', g.math('SINE', g.math('MULTIPLY', z, 38.0))), 0.15, 0.0)
    shaft = g.math('MULTIPLY', g.mr(z, 0.3, 0.35), g.mr(z, 0.95, 0.9))
    col = g.mix(col, g.mul(col, 0.5), g.math('MULTIPLY', bands, g.math('MULTIPLY', shaft, 0.7)))
    col = g.mix(col, (0.55, 0.53, 0.47), g.math('MULTIPLY', g.edge(0.02, 0.03, 0.3), 0.5))
    nz = g.sep(g.geo('Normal'))[2]
    col = g.mix(col, (0.10, 0.12, 0.05), g.math('MULTIPLY', g.mr(g.noise(co, 4.0, 4), 0.5, 0.65), g.mr(nz, 0.6, 0.95)))
    return g.mix((0.03, 0.03, 0.025), col, g.mr(g.ao(0.3, 12), 0.1, 0.85))


def paint_page(g):
    co = g.co()
    ff = g.attr('ff')
    x, y, z = g.sep(co)
    col = g.ramp(g.noise(co, 30.0, 3), [(0.3, (0.50, 0.45, 0.33)), (0.7, (0.64, 0.58, 0.44))])
    lines = g.mr(g.math('SINE', g.math('MULTIPLY', x, 340.0)), 0.55, 0.9)
    words = g.mr(g.noise(g.vmul(co, (2, 25, 2)), 3.0, 2), 0.42, 0.5)
    ay = g.math('ABSOLUTE', g.math('SUBTRACT', y, 0.35))
    margin = g.math('MULTIPLY', g.mr(ay, 0.03, 0.05), g.mr(ay, 0.22, 0.2))
    text = g.math('MULTIPLY', g.math('MULTIPLY', lines, words), g.math('MULTIPLY', margin, g.mr(ff, 0.8, 1.0)))
    col = g.mix(col, (0.10, 0.06, 0.04), g.math('MULTIPLY', text, 0.8))
    rubric = g.math('MULTIPLY', g.mr(g.noise(co, 60.0), 0.6, 0.65), margin)
    col = g.mix(col, (0.35, 0.06, 0.03), g.math('MULTIPLY', rubric, g.mr(ff, 0.8, 1.0)))
    return g.mix(col, (0.30, 0.26, 0.18), g.mr(ff, 0.6, 0.4))


def paint_leather(g):
    co = g.co()
    return g.ramp(g.noise(co, 25.0, 4), [(0.3, (0.06, 0.025, 0.015)), (0.7, (0.17, 0.07, 0.035))])


bake_and_finish(ob, 'mill', dict(stone=paint_stone, slate=paint_slate, wood=paint_wood, lstone=paint_lstone,
                                 page=paint_page, leather=paint_leather), smooth_angle=35)
render_views(ob, 'mill', [('front', 0, 18), ('side', -90, 18), ('above', -40, 52)])
