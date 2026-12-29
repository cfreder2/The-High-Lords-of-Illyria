"""cave: a bear's den: a hump of great rocks with a black mouth to the south, bones before it, and gold in the back of it.
Writes cave.blend + previews."""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from treasure import *

random.seed(31)
rng = np.random.default_rng(31)
reset()
P = Pieces(['rock', 'earth', 'gold', 'bone'])
# The hump: a shell over a chamber, open at the mouth (-Y). nu round it, nv up it; the inner skin goes in from the lip.
def hump(a, t, inner):
    rx, ry, h = (4.6, 3.9, 3.7) if not inner else (2.1, 2.7, 1.95)
    c = math.cos(t * PI / 2) ** 0.62
    p = np.array([rx * c * math.cos(a), ry * c * math.sin(a) + 0.4, h * math.sin(t * PI / 2)])
    q = Vector(p * (0.42 if not inner else 0.7))
    crag = (mnoise.noise(q) * 0.75 + mnoise.noise(q * 2.3) * 0.38 + abs(mnoise.noise(q * 4.6)) * 0.22) * (1.0 if not inner else 0.35)
    d = np.array([math.cos(a) * c, math.sin(a) * c, 0.8 * math.sin(t * PI / 2)])
    return p + d * crag


half = 0.36   # of the mouth, in radians
nu, nv = 46, 13
A0, A1 = -PI / 2 + half, 1.5 * PI - half
def skin(inner):
    return np.array([[hump(A0 + (A1 - A0) * i / (nu - 1), j / (nv - 1), inner) for j in range(nv)] for i in range(nu)])
O, I = skin(False), skin(True)
O[:, 0, 2] = -0.5
I[:, 0, 2] = -0.1
def sheet(S, flip):
    F = []
    for i in range(nu - 1):
        for j in range(nv - 1):
            q = [i * nv + j, (i + 1) * nv + j, (i + 1) * nv + j + 1, i * nv + j + 1]
            F.append(q[::-1] if flip else q)
    return F
P.add(O.reshape(-1, 3), sheet(O, False), 'rock')
P.add(I.reshape(-1, 3), sheet(I, True), 'rock')
# the jambs of the mouth, from the outer skin's edge to the inner's
for e, flip in ((0, True), (nu - 1, False)):
    V = np.concatenate([O[e], I[e]])
    F = [[j, j + 1, nv + j + 1, nv + j] for j in range(nv - 1)]
    P.add(V, [f[::-1] if flip else f for f in F], 'rock')
# the brow: what stands over the mouth, and boulders about it
for k, (x, y, z, r, sq) in enumerate(((-0.2, -2.55, 2.75, 1.15, (1.55, .85, .72)), (0.1, -1.0, 3.55, 1.35, (1.25, 1.35, .62)), (-1.75, -3.0, 0.75, 1.05, (.75, .85, 1.35)), (1.85, -2.9, 0.65, 1.0, (.8, .9, 1.3)), (0.9, -2.3, 3.0, .9, (1.2, .9, .7)),
                                      (-3.1, -2.7, 0.2, .85, (1.2, 1, .8)), (3.2, -2.5, 0.25, .95, (1.1, 1, .85)), (4.4, 0.2, 0.1, .9, (1, 1.3, .7)), (-4.5, 0.9, 0.2, 1.0, (1, 1.2, .75)),
                                      (1.0, 4.1, 0.2, 1.1, (1.4, .9, .8)), (-2.3, -4.0, 0.02, .38, (1.2, 1, .7)), (2.6, -4.0, 0.0, .45, (1, 1.2, .6)), (-1.5, 1.2, 3.35, 1.0, (1.3, 1.1, .6)))):
    V, F = ico(r, 3 if r > 0.8 else 2, seed=k * 2.1, amp=0.42, squash=sq)
    P.add(jitter(V, 0.07 * r, 2.6 / r, k) + [x, y, z], F, 'rock')
# the floor, trodden bare from the back to a few paces out
V, F = [], []
m = 9
for i in range(14):
    y = 3.0 - i * 0.62
    w = 2.0 if y > -2.4 else 1.55 + 0.5 * math.sin(max(0.0, min(1.0, (-2.4 - y) / 2.4)) * PI) - 0.5 * max(0.0, (-3.8 - y))
    for j in range(m):
        x = (j / (m - 1) * 2 - 1) * max(w, 0.4)
        e = abs(j / (m - 1) * 2 - 1)
        V.append([x + 0.2 * mnoise.noise(Vector((x, y, 1))), y, (0.07 + 0.04 * mnoise.noise(Vector((x * 2, y * 2, 3)))) * (1 - e ** 4) - 0.03 * e ** 4 - (0.05 if i == 13 else 0)])
for i in range(13):
    for j in range(m - 1):
        F.append([i * m + j, (i + 1) * m + j, (i + 1) * m + j + 1, i * m + j + 1])
P.add(np.array(V), F, 'earth')
heap(P, rng, (0.45, -0.35, 0.05), 0.85, 0.5, 60, seed=4)
for k in range(9):
    a = np.array([rng.uniform(-1.6, 1.6), rng.uniform(-4.6, -2.2), 0.10])
    th = rng.uniform(0, 2 * PI); L = rng.uniform(0.25, 0.5)
    bone(P, rng, a, a + [L * math.cos(th), L * math.sin(th), 0.0], 0.026)
skull(P, (-0.85, -3.7, 0.05), 25, 0.13)
skull(P, (0.95, -3.3, 0.05), -50, 0.11)
for k in range(5):
    t = np.linspace(-1.3, 1.3, 7)
    W, G_ = tube(np.array([[-1.25 + 0.13 * k, -3.05 + 0.26 * math.sin(x), 0.05 + 0.3 * math.cos(x)] for x in t]), circle(0.016, 5), up=(1, 0, 0)); P.add(W, G_, 'bone')
ob = build(P, 'cave')
bake_and_finish(ob, 'cave', PAINT, metal_gold=True, smooth_angle=48)
render_views(ob, 'cave', [('front', -90, 14), ('above', -60, 42)])
