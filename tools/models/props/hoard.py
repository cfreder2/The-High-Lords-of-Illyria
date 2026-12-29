"""hoard: somebody's buried treasure, dug at and never carried off: a pit's rim of thrown earth, a strong box in it, gold, a spade,
and what is left of the digger. Writes hoard.blend + previews."""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from treasure import *

random.seed(11)
rng = np.random.default_rng(11)
reset()
P = Pieces(['earth', 'chest', 'iron', 'gold', 'bone', 'wood', 'rock'])
# the thrown earth: a ring, highest at the back, broken at the front; its floor dark
nr, na = 9, 40
V, F = [], []
for i in range(nr):
    r = 0.25 + 1.75 * i / (nr - 1)
    for j in range(na):
        a = 2 * PI * j / na
        back = 0.5 + 0.5 * math.sin(a)
        z = (0.16 + 0.34 * back) * math.exp(-((r - 1.25) / 0.33) ** 2) + 0.035
        z += 0.10 * mnoise.noise(Vector((r * 2.3 * math.cos(a), r * 2.3 * math.sin(a), 1.0))) * (z > 0.06)
        if i == nr - 1:
            z = -0.12
        rr = r * (1 + 0.10 * mnoise.noise(Vector((math.cos(a) * 1.5, math.sin(a) * 1.5, 4.0))))
        V.append([rr * math.cos(a), rr * math.sin(a), z])
V.append([0, 0, 0.03])
for i in range(nr - 1):
    for j in range(na):
        k = (j + 1) % na
        F.append([i * na + j, (i + 1) * na + j, (i + 1) * na + k, i * na + k])
F += [[nr * na, j, (j + 1) % na] for j in range(na)]
P.add(jitter(np.array(V), 0.03, 5, 2), F, 'earth')
for k in range(12):   # clods and stones turned up
    a, r = rng.uniform(0, 2 * PI), rng.uniform(1.1, 2.0)
    C, G_ = ico(rng.uniform(0.05, 0.14), 1, seed=k, amp=0.4)
    P.add(C + [r * math.cos(a), r * math.sin(a), 0.06 + 0.25 * max(0, 1.6 - r)], G_, 'rock' if k % 3 == 0 else 'earth')
chest(P, chain(M_rot('X', -7), M_rot('Y', 5), M_rot('Z', 14), M_tr((0.05, 0.30, 0.04))), rng, 112, w=1.05, d=0.62, h=0.5)
heap(P, rng, (0.08, 0.28, 0.40), 0.36, 0.30, 16, seed=5)       # in the box
heap(P, rng, (-0.1, -0.52, 0.06), 0.62, 0.34, 46, seed=2)      # run out over its front
# the spade, standing where he left it
sp = chain(M_rot('X', -13), M_rot('Y', 9), M_tr((0.98, 0.62, 0.25)))
W, G_ = tube(np.array([[0, 0, 0.1], [0, 0, 0.7], [0, 0, 1.3]]), circle(0.022, 7), up=(1, 0, 0)); P.add(apply(sp, W), G_, 'wood')
W, G_ = tube(np.array([[-0.12, 0, 1.3], [0.12, 0, 1.3]]), circle(0.02, 6)); P.add(apply(sp, W), G_, 'wood')
W, G_ = box(0.24, 0.02, 0.36, (0, 0, 0.0)); P.add(apply(sp, W), G_, 'iron')
# the digger
skull(P, (-1.02, -0.72, 0.10), 40)
for a, b in (((-1.15, -0.45, .19), (-0.72, -0.35, .16)), ((-1.35, -0.6, .13), (-1.28, -0.2, .22)), ((-0.8, -0.95, .11), (-1.18, -1.1, .08))):
    bone(P, rng, a, b)
for k in range(4):   # his ribs
    t = np.linspace(-1.25, 1.25, 6)
    pts = np.array([[-1.38 + 0.08 * k, -0.72 + 0.15 * math.sin(x), 0.08 + 0.17 * math.cos(x)] for x in t])
    W, G_ = tube(pts, circle(0.010, 5), up=(1, 0, 0)); P.add(W, G_, 'bone')
ob = build(P, 'hoard')
bake_and_finish(ob, 'hoard', PAINT, metal_gold=True, smooth_angle=42)
render_views(ob, 'hoard', [('front', -90, 24), ('above', -60, 50)])
