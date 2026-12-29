"""cache: what an old soldier put by against his coming home, and he never came: a flat stone propped off a hole, an oilskin
bundle of swords and spears, a helm on his shield, a small box. Writes cache.blend + previews."""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from treasure import *

random.seed(23)
rng = np.random.default_rng(23)
reset()
P = Pieces(['rock', 'earth', 'iron', 'wood', 'cloth', 'chest', 'gold'])
# a cairn he heaped against the weather, and the great flat stone leaning on it
for k, (x, y, z, r) in enumerate(((-0.9, 0.55, 0.12, .42), (-0.35, 0.8, 0.10, .46), (0.35, 0.82, 0.12, .44), (0.95, 0.5, 0.08, .38), (-0.6, 0.75, 0.48, .32), (0.1, 0.85, 0.52, .36),
                                  (0.68, 0.72, 0.44, .27), (-0.2, 0.82, 0.85, .24), (-1.25, 0.05, 0.05, .25), (1.3, 0.0, 0.05, .22))):
    V, F = ico(r, 2, seed=k * 1.7, amp=0.42, squash=(1.2, 0.9, 0.72))
    P.add(V + [x, y, z], F, 'rock')
V, F = ico(1.0, 2, seed=8, amp=0.25, squash=(0.78, 0.55, 0.09))
P.add(apply(chain(M_rot('X', 52), M_rot('Z', 8), M_tr((0.05, 0.42, 0.55))), V), F, 'rock')
# the dug floor under it
V = [[0, -0.1, 0.05]] + [[1.25 * math.cos(a) * (1 + .12 * math.sin(3 * a)), -0.15 + 0.85 * math.sin(a) * (1 + .1 * math.cos(5 * a)), -0.02] for k, a in enumerate(np.linspace(0, 2 * PI, 24, endpoint=False))]
P.add(jitter(np.array(V), 0.02, 4), [[0, i + 1, (i + 1) % 24 + 1] for i in range(24)], 'earth')
# the bundle: oilskin tied about blades and shafts
B = chain(M_rot('Z', 12), M_tr((-0.18, -0.18, 0.15)))
pts = np.array([[x, 0, 0] for x in np.linspace(-0.62, 0.62, 9)])
V, F = tube(pts, circle(1.0, 10), scale=np.array([.10, .135, .15, .12, .15, .16, .125, .14, .09]))
P.add(jitter(apply(B, V), 0.025, 5, 3), F, 'cloth')
for x in (-0.3, 0.3):
    V, F = tube(np.array([[x - .02, 0, 0], [x + .02, 0, 0]]), circle(0.14, 10)); P.add(apply(B, V), F, 'wood')
for k in range(5):
    y, z = rng.uniform(-0.07, 0.07, 2)
    if k < 3:   # swords: hilt out at one end, point at the other
        V, F = box(1.0, 0.045, 0.012, (0.3, y, z)); V[V[:, 0] > 0.7, 1] = y; P.add(apply(B, V), F, 'iron')
        V, F = box(0.03, 0.2, 0.03, (-0.68, y, z)); P.add(apply(B, V), F, 'iron')
        V, F = tube(np.array([[-0.86, y, z], [-0.68, y, z]]), circle(0.017, 6)); P.add(apply(B, V), F, 'wood')
    else:
        V, F = tube(np.array([[-1.15, y, z], [1.05, y, z]]), circle(0.017, 6)); P.add(apply(B, V), F, 'wood')
        V, F = ico(1.0, 1, amp=0); P.add(apply(B, V * [0.15, 0.04, 0.012] + [1.15, y, z]), F, 'iron')
# his shield against the stones, his helm before it
S = chain(M_rot('X', 64), M_rot('Z', -28), M_tr((0.98, 0.02, 0.36)))
n = 20
ring = [[0.42 * math.cos(a), 0.42 * math.sin(a), 0] for a in np.linspace(0, 2 * PI, n, endpoint=False)]
P.add(apply(S, np.array([[0, 0, 0.09]] + ring)), [[0, i + 1, (i + 1) % n + 1] for i in range(n)], 'wood')
P.add(apply(S, np.array([[0, 0, -0.02]] + ring)), [[0, (i + 1) % n + 1, i + 1] for i in range(n)], 'wood')
V, F = tube(np.array([[0.42 * math.cos(a), 0.42 * math.sin(a), 0.005] for a in np.linspace(0, 2 * PI, 25)]), circle(0.02, 5)); P.add(apply(S, V), F, 'iron')
V, F = ico(0.11, 2, amp=0, squash=(1, 1, 0.6)); P.add(apply(S, V + [0, 0, 0.07]), F, 'iron')
V, F = ico(0.15, 2, amp=0, squash=(0.9, 1.05, 1.0)); V[:, 2] = np.maximum(V[:, 2], -0.04); P.add(V + [0.62, -0.42, 0.09], F, 'iron')
V, F = tube(np.array([[0.62 + 0.155 * math.cos(a), -0.42 + 0.175 * math.sin(a), 0.055] for a in np.linspace(0, 2 * PI, 17)]), circle(0.016, 5)); P.add(V, F, 'iron')
chest(P, chain(M_rot('Z', -20), M_tr((-0.92, -0.42, 0.02))), rng, 95, w=0.42, d=0.28, h=0.2)
heap(P, rng, (-0.92, -0.42, 0.15), 0.15, 0.09, 8, seed=3, n=9)
ob = build(P, 'cache')
bake_and_finish(ob, 'cache', PAINT, metal_gold=True, smooth_angle=42)
render_views(ob, 'cache', [('front', -90, 24), ('above', -60, 50)])
