"""wreck: a broken 9 m clinker-built boat on a shore. Writes wreck.blend + previews."""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

random.seed(11)
rng = np.random.default_rng(11)
reset()

L2 = 4.5          # half length
NS = 8            # strakes per side
TH = 0.032        # plank thickness
XB = 0.25         # break station
WL = 0.82         # waterline in hull-local z

P = Pieces(['wood', 'chest', 'iron', 'gold', 'stone', 'weed'])


# ---------------------------------------------------------------- hull form
def hull_pt(x, u, side):
    s = np.clip(x / L2, -1, 1)
    B = 1.22 * max(0.0, 1 - abs(s) ** 2.3) ** 0.55 + 0.03
    zk = 0.30 * abs(s) ** 3
    zt = 1.02 + 0.38 * s * s + 0.06 * s
    th = u * PI / 2
    y = B * (math.sin(th) + 0.06 * u ** 3)
    z = zk + (zt - zk) * (0.22 * u + 0.78 * (1 - math.cos(th)))
    xr = x + math.copysign(0.5, x) * abs(s) ** 5 * u ** 1.4      # raked stem/stern
    return np.array([xr, side * y, z])


def hull_n(x, u, side):
    e = 1e-3
    a, b = hull_pt(x, max(0, u - e), side), hull_pt(x, min(1, u + e), side)
    t = b - a
    n = np.array([0.0, t[2], -t[1]]) * side
    n = n / (np.linalg.norm(n) + 1e-9)
    return n


def inner(x, u, side, depth=TH):
    return hull_pt(x, u, side) - hull_n(x, u, side) * depth


# ---------------------------------------------------------------- planks
def plank(side, k, xa, xb, tag, jag_a=True, jag_b=True, spring=None, warp=0.0):
    ulo = max(0.0, k / NS - 0.03)
    uhi = (k + 1) / NS
    n = max(4, int((xb - xa) / 0.42) + 2)
    xs = np.linspace(xa, xb, n)
    us = [ulo, (ulo + uhi) / 2, uhi]
    S = np.zeros((n, 3, 3)); N = np.zeros((n, 3, 3))
    for i, x in enumerate(xs):
        for j, u in enumerate(us):
            nn = hull_n(x, u, side)
            S[i, j] = hull_pt(x, u, side) + nn * 0.026 * (1 - j / 2)
            N[i, j] = nn
    # splintered ends
    for end, ok in ((0, jag_a), (n - 1, jag_b)):
        if not ok:
            continue
        sgn = -1 if end == 0 else 1
        offs = rng.uniform(-0.22, 0.05, 3)
        offs[1] = rng.uniform(0.05, 0.3)
        for j in range(3):
            S[end, j, 0] += sgn * offs[j]
    if spring is not None:
        for i, x in enumerate(xs):
            S[i] += N[i] * spring(x)
            # spring also lifts the free end off its line a little
    if warp:
        S += jitter(S.reshape(-1, 3), warp, 1.3, k * 3.1 + side).reshape(S.shape) - S
    V, F, fl = slab(S, N, TH)
    pv = np.tile([0.0, 0.5, 1.0], n)
    P.add(V, F, 'wood', ff=fl, tag=tag, pv=np.concatenate([pv, pv]))


def add_strake(side, k, segs):
    """segs: list of (xa, xb, jag_a, jag_b, spring)"""
    for xa, xb, ja, jb, sp in segs:
        if xb - xa < 0.25:
            continue
        mid = (xa + xb) / 2
        tag = 'bow' if mid > XB else 'stern'
        plank(side, k, xa, xb, tag, ja, jb, sp, warp=0.012)


def spring_end(x0, x1, amt):
    """outward spring growing from x0 towards x1"""
    def f(x):
        t = np.clip((x - x0) / (x1 - x0), 0, 1)
        return amt * t ** 2
    return f


END = 4.5
for k in range(NS):
    for side in (-1, 1):
        b = XB + rng.uniform(-0.45, 0.45)
        g = rng.uniform(0.08, 0.3)
        sa, sb = -END, b - g / 2          # stern part
        ba, bb = b + g / 2, END           # bow part
        segs = []
        if side == -1:
            # starboard (lies low): mostly whole, a few gaps and sprung ends
            sp1 = spring_end(sb - 1.4, sb, 0.22) if k in (5, 7) else None
            sp2 = spring_end(ba + 1.6, ba, 0.18) if k in (4, 6) else None
            if k == 6:
                segs += [(sa, -1.5, False, True, None), (-0.9, sb, True, True, sp1)]
            else:
                segs += [(sa, sb, False, True, sp1)]
            if k == 7:
                segs += [(ba, 1.1, True, True, None), (2.2, bb, True, False, None)]
            elif k == 3:
                segs += [(ba, 2.0, True, True, sp2), (2.7, bb, True, False, None)]
            else:
                segs += [(ba, bb, True, False, sp2)]
        else:
            # port (rolled upward): opened wide amidships
            if k <= 1:
                segs += [(sa, sb, False, True, None), (ba, bb, True, False, None)]
            else:
                h0 = -2.5 + rng.uniform(-0.7, 0.5) + (k - 2) * 0.12
                h1 = 1.5 + rng.uniform(-0.5, 0.7) - (k - 2) * 0.05
                sp = spring_end(h0 - 1.3, h0, rng.uniform(0.15, 0.35)) if k in (3, 5, 7) else None
                segs += [(sa, h0, False, True, sp)]
                if k == 2:
                    segs += [(-1.2, -0.25, True, True, None)]      # a lone surviving piece
                if k == 4:
                    segs += [(h1, bb, True, False, spring_end(h1 + 1.2, h1, 0.3))]
                else:
                    segs += [(h1, bb, True, False, None)]
        add_strake(side, k, segs)


# ---------------------------------------------------------------- ribs
RIB_X = np.arange(-3.85, 3.9, 0.55)
for i, x in enumerate(RIB_X):
    if abs(x - XB) < 0.2:
        continue
    tag = 'bow' if x > XB else 'stern'
    in_hole = -2.9 < x < 1.9
    u_star = 0.97 if rng.random() > 0.15 else rng.uniform(0.5, 0.8)
    u_port = rng.uniform(0.35, 0.85) if in_hole else 0.97
    if in_hole and rng.random() < 0.25:
        u_port = rng.uniform(0.1, 0.25)
    us = np.concatenate([np.linspace(u_star, 0, 8)[:-1], np.linspace(0, u_port, 8)])
    sides = np.concatenate([-np.ones(7), np.ones(8)])
    Pp = np.array([inner(x, u, s, TH + 0.035) for u, s in zip(us, sides)])
    Nn = np.array([hull_n(x, max(u, 0.01), s) for u, s in zip(us, sides)])
    A = np.tile([1.0, 0, 0], (len(Pp), 1))
    Bv = Nn
    sc_ = np.ones(len(Pp)); sc_[-1] = 0.6 if in_hole else 1.0
    V, F = sweep(Pp, A, Bv, rect(0.085, 0.07), scale=sc_)
    V = jitter(V, 0.01, 2.0, i)
    P.add(V, F, 'wood', ff=0.0, tag=tag)

# ---------------------------------------------------------------- keel, stems, rails, thwarts
def keel_path(xa, xb):
    pts = []
    if xa <= -4.3:
        for u in np.linspace(1.08, 0.05, 7):
            pts.append(hull_pt(-4.48, min(u, 1), 0) + np.array([-0.05 - 0.1 * max(0, u - 1), 0, 0.35 * max(0, u - 1)]))
    for x in np.linspace(max(xa, -4.2), min(xb, 4.2), max(3, int((min(xb, 4.2) - max(xa, -4.2)) / 0.6))):
        p = hull_pt(x, 0, 0); pts.append(p)
    if xb >= 4.3:
        for u in np.linspace(0.05, 1.12, 7):
            pts.append(hull_pt(4.48, min(u, 1), 0) + np.array([0.05 + 0.25 * max(0, u - 1), 0, 0.6 * max(0, u - 1)]))
    return np.array(pts)


for xa, xb, tag in ((-5, XB - 0.06, 'stern'), (XB + 0.08, 5, 'bow')):
    Pk = keel_path(xa, xb)
    A = np.tile([0, 1.0, 0], (len(Pk), 1))
    T = norm(np.gradient(Pk, axis=0))
    Bv = norm(np.cross(T, A))
    prof = np.array([[-0.07, 0.0], [0.07, 0.0], [0.06, -0.17], [-0.06, -0.17]])
    V, F = sweep(Pk, A, Bv, prof)   # Bv points into the hull; profile hangs outside
    P.add(V, F, 'wood', ff=1.0, tag=tag)

# gunwale rails
def rail(side, xa, xb, tag, sag=0.0):
    xs = np.linspace(xa, xb, max(3, int((xb - xa) / 0.5) + 2))
    Pp = np.array([hull_pt(x, 1.0, side) + hull_n(x, 1.0, side) * 0.01 + [0, 0, 0.03] for x in xs])
    if sag:
        t = np.linspace(0, 1, len(xs))
        Pp[:, 2] -= sag * t ** 2
    V, F = tube(Pp, rect(0.08, 0.1), up=(0, 0, 1))
    P.add(V, F, 'wood', ff=1.0, tag=tag)


rail(-1, -4.3, XB - 0.2, 'stern'); rail(-1, XB + 0.15, 4.3, 'bow')
rail(1, -4.3, -2.7, 'stern'); rail(1, 2.0, 4.3, 'bow')
rail(1, -2.7, -1.6, 'stern', sag=0.35)     # snapped rail end drooping into the hole

for x, broken in ((-2.3, False), (2.4, False), (-0.55, True)):
    u = 0.78
    zl = inner(x, u, 1)[2]
    w = inner(x, u, 1)[1] - 0.02
    tag = 'bow' if x > XB else 'stern'
    if not broken:
        V, F = box(0.26, 2 * w, 0.045, (x, 0, zl))
        P.add(jitter(V, 0.01, 3, x), F, 'wood', tag=tag)
    else:
        # snapped thwart: two halves hanging into the hull
        for s in (-1, 1):
            V, F = box(0.26, w * 0.95, 0.045, (0, s * w * 0.475, 0))
            V = apply(chain(M_rot('X', -s * 28), M_tr((x, s * w * 0.95, zl - 0.02))), V - [0, s * w * 0.95, 0])
            P.add(V, F, 'wood', tag=tag)

# ---------------------------------------------------------------- snap the back, roll, settle
T_bow = M_about((XB, 0, 0), chain(M_rot('Y', 4.0), M_rot('Z', -2.0)))
T_stern = chain(M_about((XB, 0, 0), chain(M_rot('Y', -6.5), M_rot('X', 9.0), M_rot('Z', 6.0))),
                M_tr((-0.28, 0.06, 0.0)))
T_roll = M_rot('X', 21.0)
P.transform(T_bow, 'bow'); P.transform(T_stern, 'stern')
P.transform(T_roll)


def W(p, tag):
    return apply(T_roll @ (T_bow if tag == 'bow' else T_stern), np.array([p]))[0]


# slight overall warp of the old timbers
P.transform(None, fn=lambda V: jitter(V, 0.015, 0.7, 5.0))
zmin = P.all_verts()[:, 2].min()
DZ = -zmin - 0.12
P.transform(M_tr((0, 0, DZ)))


def Wd(p, tag):
    return W(p, tag) + [0, 0, DZ]


# ---------------------------------------------------------------- gold heap inside the open stern half
def heap_surface():
    xs = np.linspace(-1.95, -0.55, 12)
    ts = np.linspace(-0.8, 0.8, 12)
    S = np.zeros((len(xs), len(ts), 3))
    cx, ct = -1.25, -0.15
    for i, x in enumerate(xs):
        for j, t in enumerate(ts):
            side = 1 if t >= 0 else -1
            u = abs(t) * 0.5
            p = Wd(inner(x, u, side, TH + 0.01), 'stern')
            r = math.hypot((x - cx) / 0.7, (t - ct) / 0.65)
            r2 = math.hypot((x - cx + 0.4) / 0.35, (t - ct - 0.3) / 0.4)
            h = 0.48 * max(0, 1 - r) ** 1.4 + 0.15 * max(0, 1 - r2 * r2) ** 1.5
            h += 0.08 * mnoise.noise(Vector((x * 3.0, t * 3.0, 0.3))) * max(0, 1 - r)
            h += 0.03 * mnoise.noise(Vector((x * 9.0, t * 9.0, 1.3))) * max(0, 1 - r)
            h *= 0.85
            S[i, j] = p + [0, 0, max(0.0, h) - 0.035]
    return S


S = heap_surface()
nu, nv, _ = S.shape
V = S.reshape(-1, 3)
F = [[i * nv + j, (i + 1) * nv + j, (i + 1) * nv + j + 1, i * nv + j + 1] for i in range(nu - 1) for j in range(nv - 1)]
P.add(V, F, 'gold', lz=5.0)
heap_pts = S[2:-2, 2:-2].reshape(-1, 3)


def coin(c, n_up, r=0.05):
    V, F = sweep(np.array([[0, 0, -0.005], [0, 0, 0.005]]), np.tile([1.0, 0, 0], (2, 1)),
                 np.tile([0, 1.0, 0], (2, 1)), circle(r, 6, rng.uniform(0, 1)))
    M = chain(M_look(n_up, (1, 0, 0)), M_tr(c))
    P.add(apply(M, V), F, 'gold', lz=5.0)


for p in heap_pts[rng.choice(len(heap_pts), 40, replace=False)]:
    coin(p + rng.normal(0, 0.03, 3) * [1, 1, 0] + [0, 0, 0.015], rng.normal(0, 0.6, 3) + [0, 0, 1])

# a trickle of coins that ran out through the open side onto the shore
for i in range(16):
    t = i / 15
    g0 = Wd(hull_pt(-1.4, 0.25, 1), 'stern')
    c = np.array([g0[0] + rng.normal(0, 0.25 + 0.2 * t), g0[1] + 0.1 + t * 1.1 + rng.normal(0, 0.1), 0.0])
    c[2] = 0.012
    coin(c, rng.normal(0, 0.15, 3) + [0, 0, 1])

# ---------------------------------------------------------------- burst chest beside the heap
chest_base = Wd(inner(-2.05, 0.18, 1, TH + 0.07), 'stern')
CM = chain(M_rot('Y', -8), M_rot('X', 14), M_rot('Z', 72), M_tr(chest_base + [0, 0, 0.02]))
cw, cd, ch = 0.9, 0.55, 0.48


def cbox(sx, sy, sz, c, mat='chest', R=None, jit=0.006):
    V, F = box(sx, sy, sz, c)
    if R is not None:
        V = apply(R, V)
    P.add(jitter(apply(CM, V), jit, 6, random.random() * 9), F, mat, lz=5.0)


cbox(cw, cd, 0.05, (0, 0, 0.025))                                    # floor
cbox(cw, 0.045, ch, (0, cd / 2 - 0.022, ch / 2))                     # back wall
cbox(0.045, cd, ch, (-cw / 2 + 0.022, 0, ch / 2))                    # end wall
cbox(0.045, cd, ch * 0.55, (cw / 2 - 0.022, 0.05, ch * 0.27),
     R=M_about((cw / 2, 0, 0), M_rot('Y', 25)))                      # end wall split and leaning out
for i, (h, ang) in enumerate(((0.07, 0), (0.18, -35), (0.31, -70))):  # front boards burst outward
    if i == 2:
        continue
    cbox(cw * (0.95 - 0.25 * i), 0.04, 0.11, (-0.08 * i, -cd / 2 - 0.02, h),
         R=M_about((0, -cd / 2, 0.02), M_rot('X', ang)))
# lid flung open on its hinge, cracked
LR = M_about((0, cd / 2, ch), M_rot('X', 118))
cbox(cw + 0.04, cd + 0.04, 0.05, (0, 0, ch + 0.03), R=LR)
for xx in (-0.28, 0.28):
    cbox(0.05, cd + 0.06, 0.06, (xx, 0, ch + 0.035), 'iron', R=LR)
    cbox(0.05, 0.06, ch + 0.02, (xx, cd / 2 + 0.008, ch / 2), 'iron')
# coins left in the chest and spilling out the burst front
for _ in range(10):
    c = apply(CM, np.array([[rng.uniform(-0.3, 0.3), rng.uniform(-0.15, 0.15), 0.07 + rng.uniform(0, 0.06)]]))[0]
    coin(c, rng.normal(0, 0.5, 3) + [0, 0, 1])
for t in np.linspace(0, 1, 9):
    a = apply(CM, np.array([[0.0, -cd / 2 - 0.1, 0.06]]))[0]
    b = heap_pts[len(heap_pts) // 2]
    c = a + (b - a) * t + rng.normal(0, 0.08, 3) * [1, 1, 0]
    c[2] = a[2] + (b[2] - a[2]) * t + 0.02
    coin(c, rng.normal(0, 0.7, 3) + [0, 0, 1])

# ---------------------------------------------------------------- mast lying across
A_ = Wd(inner(1.4, 0.3, 1, TH + 0.14), 'bow') + [0, 0, 0.05]
B_ = np.array([-2.9, -3.9, 0.12])
n = 9
Pm = np.array([A_ + (B_ - A_) * t for t in np.linspace(0, 1, n)])
# lift so it rests over the low (starboard) rail
Pm[:, 2] += np.sin(np.linspace(0, PI, n)) * 0.35
rad = np.linspace(0.10, 0.135, n)
V, F = tube(Pm, circle(1.0, 8), scale=rad)
m = 8
# splinter the broken top end (first ring)
for j in range(m):
    V[j] += (Pm[0] - Pm[1]) / np.linalg.norm(Pm[0] - Pm[1]) * rng.uniform(0, 0.35)
V[:m] = Pm[0] + (V[:m] - Pm[0]) * 0.8
P.add(jitter(V, 0.01, 3, 2), F, 'wood', lz=5.0)
# broken top piece of the mast lying beyond
C_ = A_ + (A_ - B_) / np.linalg.norm(A_ - B_) * 0.6 + [0.6, 0.5, -0.0]
D_ = C_ + np.array([2.2, 0.9, 0])
C_[2] = 0.08; D_[2] = 0.07
Pm2 = np.array([C_ + (D_ - C_) * t for t in np.linspace(0, 1, 4)])
V, F = tube(Pm2, circle(1.0, 8), scale=np.linspace(0.095, 0.075, 4))
for j in range(m):
    V[j] += norm(C_ - D_) * rng.uniform(0, 0.3)
P.add(V, F, 'wood', lz=5.0)

# ---------------------------------------------------------------- shore rocks under the break, loose planks
for c, r, sq in (((0.6, -1.3, 0.0), 0.55, (1.3, 1.0, 0.6)), ((-0.6, 1.5, 0.0), 0.4, (1.0, 1.2, 0.55)),
                 ((3.8, -1.4, 0.0), 0.32, (1.2, 1, .6)), ((-4.6, 1.2, 0.0), 0.28, (1, 1.3, .7))):
    V, F = ico(r, 2, seed=c[0], amp=0.38, squash=sq)
    P.add(V + c, F, 'stone', lz=5.0)
for i in range(5):
    L = rng.uniform(1.0, 2.2)
    V, F = box(L, rng.uniform(0.16, 0.22), 0.03, (0, 0, 0.0))
    V[:, 2] += 0.012 * np.sin(V[:, 0] * 2)
    V[V[:, 0] > 0, 0] += rng.uniform(-0.15, 0.15, 4)
    ang = rng.uniform(0, 180)
    c = [rng.uniform(-3, 3), rng.choice([-1, 1]) * rng.uniform(2.0, 3.4), 0.02]
    P.add(apply(chain(M_rot('X', rng.uniform(-6, 6)), M_rot('Z', ang), M_tr(c)), V), F, 'wood', lz=0.3, ff=1.0)

ob = build(P, 'wreck')


# ---------------------------------------------------------------- paint
def paint_wood(g):
    co = g.co()
    rnd = g.attr('rnd')
    lz = g.attr('lz')
    ff = g.attr('ff')
    cv = g.vadd(co, g.vmul((7.3, 3.1, 5.7), rnd))
    grain = g.noise(g.vmul(cv, (0.5, 7, 7)), 3.0, 6, 0.62, 0.4)
    blot = g.noise(cv, 1.6, 4, 0.6)
    base = g.ramp(grain, [(0.30, (0.07, 0.058, 0.045)), (0.52, (0.16, 0.135, 0.10)), (0.74, (0.27, 0.25, 0.21))])
    base = g.mix(base, g.ramp(blot, [(0.3, (0.10, 0.075, 0.05)), (0.7, (0.24, 0.23, 0.20))]), 0.4)
    base = g.mix(base, g.ramp(rnd, [(0.0, (0.06, 0.05, 0.035)), (0.5, (0.18, 0.15, 0.11)), (1.0, (0.30, 0.29, 0.26))]), 0.5)       # per-plank tone
    # shadowed lap line along the lower edge of each strake, pale weathered top edge
    pv = g.attr('pv')
    lap = g.math('MULTIPLY', g.mr(pv, 0.16, 0.0), g.mr(ff, 0.6, 0.95))
    base = g.mix(base, (0.025, 0.02, 0.015), g.math('MULTIPLY', lap, 0.85))
    base = g.mix(base, (0.36, 0.34, 0.30), g.math('MULTIPLY', g.mr(pv, 0.85, 1.0), 0.35))
    # tar in the laps / crevices
    ao = g.ao(0.35, 12)
    base = g.mix((0.03, 0.025, 0.02), base, g.mr(ao, 0.15, 0.9, 0.0, 1.0))
    # worn bleached edges
    ed = g.edge(0.025, 0.02, 0.3)
    base = g.mix(base, (0.46, 0.43, 0.37), g.math('MULTIPLY', ed, 0.55))
    # wet dark interior bilge
    inside = g.math('MULTIPLY', g.mr(ff, 0.4, 0.0), g.mr(lz, 0.5, 0.15))
    base = g.mix(base, (0.06, 0.06, 0.04), g.math('MULTIPLY', inside, 0.7))
    # below the waterline: slime, weed and barnacles on the outside
    wlz = g.math('ADD', lz, g.math('MULTIPLY', g.noise(co, 3.0, 3), 0.25))
    below = g.math('MULTIPLY', g.mr(wlz, WL + 0.12, WL - 0.02), g.mr(ff, 0.6, 0.95))
    slime = g.ramp(g.noise(g.vmul(co, (6, 6, 1.2)), 3.0, 4), [(0.35, (0.035, 0.045, 0.025)), (0.65, (0.10, 0.12, 0.05))])
    base = g.mix(base, slime, below)
    band = g.math('MULTIPLY', g.mr(g.math('ABSOLUTE', g.math('SUBTRACT', wlz, WL + 0.02)), 0.12, 0.0),
                  g.mr(ff, 0.6, 0.95))
    streak = g.mr(g.noise(g.vmul(co, (14, 14, 1.0)), 2.0, 3), 0.45, 0.65)
    base = g.mix(base, (0.09, 0.15, 0.04), g.mr(g.math('MULTIPLY', band, streak), 0.0, 0.5))
    barn = g.mr(g.vor(co, 30.0), 0.36, 0.2)
    dens = g.math('MULTIPLY', g.mr(wlz, WL - 0.05, WL - 0.4), g.mr(g.noise(co, 2.0, 2), 0.3, 0.55))
    base = g.mix(base, (0.52, 0.50, 0.44), g.math('MULTIPLY', g.math('MULTIPLY', barn, dens), below))
    # grime where it meets the ground
    x, y, z = g.sep(co)
    base = g.mix(base, (0.07, 0.065, 0.045), g.mr(z, 0.25, -0.05, 0, 0.8))
    return base


def paint_chest(g):
    co = g.co()
    grain = g.noise(g.vmul(co, (6, 1, 6)), 6.0, 5, 0.6)
    base = g.ramp(grain, [(0.35, (0.07, 0.035, 0.02)), (0.65, (0.20, 0.10, 0.05))])
    paint = g.mr(g.noise(co, 9.0, 3), 0.55, 0.6)
    base = g.mix(base, (0.26, 0.07, 0.04), g.math('MULTIPLY', paint, 0.8))
    base = g.mix(base, (0.35, 0.28, 0.2), g.math('MULTIPLY', g.edge(0.01), 0.6))
    return g.mix((0.02, 0.015, 0.01), base, g.ao(0.2, 12))


def paint_iron(g):
    co = g.co()
    r = g.noise(co, 14.0, 4)
    base = g.ramp(r, [(0.35, (0.05, 0.045, 0.04)), (0.7, (0.26, 0.11, 0.04))])
    return g.mix(base, (0.3, 0.28, 0.25), g.math('MULTIPLY', g.edge(0.008), 0.5))


def paint_gold(g):
    co = g.co()
    cells = g.vor(co, 30.0, 'F2', 'Distance')
    cells1 = g.vor(co, 30.0, 'F1', 'Distance')
    cc = g.vor(co, 30.0, 'F1', 'Color')
    rim = g.mr(g.math('SUBTRACT', cells, cells1), 0.0, 0.07)
    n = g.noise(co, 6.0, 3)
    tone = g.math('ADD', g.math('MULTIPLY', g.sep(cc)[0], 0.6), g.math('MULTIPLY', n, 0.4))
    base = g.ramp(tone, [(0.2, (0.30, 0.18, 0.04)), (0.55, (0.62, 0.42, 0.11)), (0.85, (0.85, 0.65, 0.26))])
    base = g.mix((0.14, 0.08, 0.02), base, rim)
    tarn = g.mr(g.noise(co, 2.5, 3), 0.55, 0.7, 0.0, 0.6)
    base = g.mix(base, (0.18, 0.15, 0.08), tarn)
    base = g.mix(base, (1.0, 0.86, 0.5), g.math('MULTIPLY', g.edge(0.006), 0.7))
    return g.mix((0.12, 0.07, 0.02), base, g.mr(g.ao(0.25, 12), 0.1, 0.8))


def paint_stone(g):
    co = g.co()
    n = g.noise(co, 3.0, 6, 0.6)
    base = g.ramp(n, [(0.3, (0.12, 0.115, 0.10)), (0.7, (0.30, 0.29, 0.26))])
    nz = g.sep(g.geo('Normal'))[2]
    base = g.mix(base, (0.09, 0.11, 0.05), g.math('MULTIPLY', g.mr(nz, 0.5, 0.9), g.mr(g.noise(co, 5.0), 0.45, 0.6)))
    x, y, z = g.sep(co)
    base = g.mix(base, (0.05, 0.06, 0.03), g.mr(z, 0.25, 0.0))
    return g.mix((0.03, 0.03, 0.025), base, g.ao(0.3, 12))


def paint_weed(g):
    co = g.co()
    n = g.noise(co, 12.0, 4)
    return g.ramp(n, [(0.3, (0.04, 0.05, 0.02)), (0.7, (0.14, 0.15, 0.05))])


bake_and_finish(ob, 'wreck', dict(wood=paint_wood, chest=paint_chest, iron=paint_iron, gold=paint_gold,
                                  stone=paint_stone, weed=paint_weed), metal_gold=True, smooth_angle=30)
render_views(ob, 'wreck', [('front', 0, 20), ('side', -90, 18), ('above', 125, 52)])
