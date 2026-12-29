"""treasure: gold, a chest and their paint, for the hoard, the bear's cave and the old soldier's cache (the wreck has its own)."""
from common import *


def coin(P, rng, c, n_up, r=0.05):
    V, F = sweep(np.array([[0, 0, -0.005], [0, 0, 0.005]]), np.tile([1.0, 0, 0], (2, 1)), np.tile([0, 1.0, 0], (2, 1)),
                 circle(r, 6, rng.uniform(0, 1)))
    P.add(apply(chain(M_look(n_up, (1, 0, 0)), M_tr(c)), V), F, 'gold', lz=5.0)


def heap(P, rng, at, radius, high, coins, seed=0.0, n=13):
    """A heap of coin on the ground at `at`, its loose coins about it."""
    at = np.asarray(at, float)
    V, F = [], []
    g = np.linspace(-1.15, 1.15, n)
    top = lambda x, y: high * max(0.0, 1 - math.hypot(x, y)) ** 1.2 * (1 + 0.5 * mnoise.noise(Vector((x * 2.2, y * 2.2, seed)))) \
        + 0.05 * high * mnoise.noise(Vector((x * 8, y * 8, seed + 3)))
    for x in g:
        for y in g:
            V.append(at + [x * radius, y * radius, top(x, y) - 0.05 * (math.hypot(x, y) > 0.98)])
    for i in range(n - 1):
        for j in range(n - 1):
            if math.hypot((g[i] + g[i + 1]) / 2, (g[j] + g[j + 1]) / 2) < 1.12:
                F.append([i * n + j, (i + 1) * n + j, (i + 1) * n + j + 1, i * n + j + 1])
    P.add(np.array(V), F, 'gold', lz=5.0)
    for _ in range(coins):
        a, r = rng.uniform(0, 2 * PI), abs(rng.normal(0.55, 0.4))
        x, y = r * math.cos(a), r * math.sin(a)
        coin(P, rng, at + [x * radius, y * radius, max(top(x, y), 0) + 0.012], rng.normal(0, 0.45 if r < 1 else 0.12, 3) + [0, 0, 1])


def chest(P, M, rng, open_=118, w=0.9, d=0.55, h=0.48):
    """A strong box standing on the ground at M's foot, its lid thrown back by open_ degrees (0: shut)."""
    def cbox(sx, sy, sz, c, mat='chest', R=None):
        V, F = box(sx, sy, sz, c)
        V = V if R is None else apply(R, V)
        P.add(jitter(apply(M, V), 0.006, 6, random.random() * 9), F, mat, lz=5.0)
    cbox(w, d, 0.05, (0, 0, 0.025))
    for s in (-1, 1):
        cbox(w, 0.045, h, (0, s * (d / 2 - 0.022), h / 2))
        cbox(0.045, d - 0.09, h, (s * (w / 2 - 0.022), 0, h / 2))
    lid = M_about((0, d / 2, h), M_rot('X', open_))
    arc = [(-d / 2 - 0.02, h), (-d / 2 * 0.72, h + 0.12), (0, h + 0.17), (d / 2 * 0.72, h + 0.12), (d / 2 + 0.02, h)]
    V, F = sweep(np.array([[-w / 2 - 0.02, 0, 0], [w / 2 + 0.02, 0, 0]]), np.tile([0, 1.0, 0], (2, 1)), np.tile([0, 0, 1.0], (2, 1)), np.array(arc))
    P.add(apply(M, apply(lid, V)), F, 'chest', lz=5.0)
    for x in (-w * 0.32, w * 0.32):
        V, F = sweep(np.array([[x - 0.03, 0, 0], [x + 0.03, 0, 0]]), np.tile([0, 1.0, 0], (2, 1)), np.tile([0, 0, 1.0], (2, 1)),
                     np.array([(y * 1.05, h + (z - h) * 1.08 + 0.008) for y, z in arc]))
        P.add(apply(M, apply(lid, V)), F, 'iron', lz=5.0)
        for s in (-1, 1):
            cbox(0.06, 0.02, h, (x, s * (d / 2 + 0.008), h / 2), 'iron')
    cbox(0.14, 0.03, 0.16, (0, -d / 2 - 0.012, h - 0.1), 'iron')


def paint_chest(g):
    co = g.co()
    base = g.ramp(g.noise(g.vmul(co, (2, 9, 9)), 5.0, 5, 0.6), [(0.35, (0.055, 0.032, 0.02)), (0.65, (0.17, 0.10, 0.055))])
    base = g.mix(base, (0.30, 0.25, 0.19), g.math('MULTIPLY', g.edge(0.012), 0.6))
    base = g.mix(base, (0.05, 0.06, 0.03), g.mr(g.noise(co, 4.0, 4), 0.55, 0.72, 0, 0.6))
    return g.mix((0.02, 0.015, 0.01), base, g.ao(0.2, 12))


def paint_iron(g):
    co = g.co()
    base = g.ramp(g.noise(co, 14.0, 4), [(0.35, (0.05, 0.045, 0.04)), (0.7, (0.24, 0.11, 0.045))])
    return g.mix(base, (0.3, 0.28, 0.25), g.math('MULTIPLY', g.edge(0.008), 0.5))


def paint_gold(g):
    co = g.co()
    cc = g.vor(co, 24.0, 'F1', 'Color')
    rim = g.mr(g.math('SUBTRACT', g.vor(co, 24.0, 'F2', 'Distance'), g.vor(co, 24.0, 'F1', 'Distance')), 0.0, 0.07)
    tone = g.math('ADD', g.math('MULTIPLY', g.sep(cc)[0], 0.6), g.math('MULTIPLY', g.noise(co, 6.0, 3), 0.4))
    base = g.ramp(tone, [(0.2, (0.32, 0.19, 0.04)), (0.55, (0.64, 0.43, 0.11)), (0.85, (0.86, 0.66, 0.26))])
    base = g.mix((0.14, 0.08, 0.02), base, rim)
    base = g.mix(base, (0.14, 0.10, 0.05), g.mr(g.noise(co, 2.5, 3), 0.55, 0.72, 0.0, 0.6))
    return g.mix((0.10, 0.06, 0.02), base, g.mr(g.ao(0.25, 12), 0.1, 0.8))


def paint_rock(g):
    co = g.co()
    base = g.ramp(g.noise(co, 1.3, 7, 0.62), [(0.28, (0.075, 0.072, 0.066)), (0.5, (0.17, 0.165, 0.15)), (0.74, (0.31, 0.30, 0.275))])
    base = g.mix(base, (0.34, 0.33, 0.29), g.mr(g.vor(co, 2.4), 0.16, 0.10, 0, 0.35))   # lichen
    base = g.mix(base, (0.02, 0.02, 0.018), g.mr(g.math('ABSOLUTE', g.math('SUBTRACT', g.noise(g.vmul(co, (1, 1, 2.4)), 1.1, 5, 0.6), 0.5)), 0.02, 0.0, 0, 0.7))
    base = g.mix(base, (0.42, 0.40, 0.36), g.math('MULTIPLY', g.edge(0.06, 0.04, 0.3), 0.4))
    nz = g.sep(g.geo('Normal'))[2]
    moss = g.ramp(g.noise(co, 12.0, 3), [(0.3, (0.045, 0.062, 0.022)), (0.7, (0.12, 0.145, 0.05))])
    base = g.mix(base, moss, g.math('MULTIPLY', g.mr(nz, 0.45, 0.85), g.mr(g.noise(co, 1.8, 4), 0.40, 0.58)))
    return g.mix((0.012, 0.011, 0.01), base, g.mr(g.ao(1.2, 16), 0.12, 0.85))


def paint_earth(g):
    co = g.co()
    base = g.ramp(g.noise(co, 5.0, 6, 0.65), [(0.3, (0.05, 0.034, 0.021)), (0.7, (0.135, 0.095, 0.06))])
    base = g.mix(base, (0.22, 0.20, 0.17), g.mr(g.vor(co, 9.0), 0.14, 0.08, 0, 0.5))
    return g.mix((0.012, 0.009, 0.006), base, g.mr(g.ao(0.5, 12), 0.1, 0.85))


def paint_bone(g):
    co = g.co()
    base = g.ramp(g.noise(co, 9.0, 5), [(0.3, (0.27, 0.22, 0.15)), (0.7, (0.55, 0.49, 0.38))])
    return g.mix((0.05, 0.035, 0.02), base, g.mr(g.ao(0.12, 12), 0.1, 0.8))


def paint_cloth(g):
    co = g.co()
    base = g.ramp(g.noise(co, 7.0, 5), [(0.3, (0.07, 0.055, 0.04)), (0.7, (0.19, 0.15, 0.105))])
    return g.mix((0.02, 0.016, 0.012), base, g.ao(0.15, 12))


def paint_wood(g):
    co = g.co()
    base = g.ramp(g.noise(g.vmul(co, (2, 8, 8)), 3.0, 6, 0.6), [(0.3, (0.06, 0.05, 0.038)), (0.7, (0.22, 0.19, 0.15))])
    return g.mix((0.02, 0.017, 0.012), base, g.ao(0.2, 12))


PAINT = dict(gold=paint_gold, chest=paint_chest, iron=paint_iron, rock=paint_rock, earth=paint_earth, bone=paint_bone, cloth=paint_cloth, wood=paint_wood)


def bone(P, rng, a, b, r=0.022):
    a, b = np.asarray(a, float), np.asarray(b, float)
    pts = np.array([a + (b - a) * t for t in (0, 0.12, 0.5, 0.88, 1)])
    V, F = tube(pts, circle(1.0, 6), up=(0.3, 0.2, 1), scale=np.array([1.9, 1.1, 0.8, 1.1, 1.8]) * r)
    P.add(V, F, 'bone')


def skull(P, at, yaw=0.0, r=0.1):
    V, F = ico(r, 2, seed=1, amp=0.05, squash=(0.8, 1.05, 0.85))
    V = np.where((V[:, 1:2] < -0.4 * r) & (V[:, 2:3] < -0.2 * r), V * [0.72, 1.0, 1.15], V)
    M = chain(M_rot('X', 14), M_rot('Z', yaw), M_tr(np.asarray(at, float) + [0, 0, 0.75 * r]))
    P.add(apply(M, V), F, 'bone')
    for s in (-1, 1):   # the holes he sees with
        E, G_ = ico(r * 0.24, 1, amp=0.0)
        P.add(apply(M, E + [s * 0.33 * r, -0.93 * r, 0.02 * r]), G_, 'earth')
