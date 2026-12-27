"""How soldiers stand about: nobody in a line stands as the next man does, nor quite still. Poses in poses.py's space (a man whose
hips stand at 1.04 m, x forward, y his left), made clips by styles._smooth. stand3d.py bakes them into a finished model.

    stand1, stand2 ...     loops he may stand in for a while, at his ease: his weight on one leg or the other, his weapon at rest (an
                           archer's `idle` is another of them; the others' is their guard, for when the foe is near)
    fidget1, fidget2 ...   done once and over, from the first of those and back to it: a scratch, a stretch, a look at his gear

A clip's `plant`: what he holds is slid through his hand till its lower end is on the ground.

The game picks which (sprite_clips.cpp standing) and turns his head about on top of it (skinned.cpp carry), so a head here is
level and near enough straight before him, but where the pose is about looking at something."""
import math

from keyer import lean
from styles import _smooth

EVEN = {'Left': (0.10, 0.15, 14), 'Right': (-0.08, -0.15, -22)}
ON_RIGHT = {'Left': (0.20, 0.17, 24), 'Right': (-0.05, -0.12, -14)}          # his weight on the right leg, the left eased out
ON_LEFT = {'Left': (0.00, 0.12, 10), 'Right': (0.12, -0.20, -34)}


# In a man at his ease each part moves in its own time: his eyes go first, his hips take his weight over, his chest follows them, and
# his arms and what is in them come last.
EASY = {'late': 1.0, 'head': 0.30, 'hips': 0.22, 'chest': 0.06, 'arm': -0.10, 'blade': -0.16, 'free': -0.14}


def _alive(clip, seed):
    """Never quite still: he sways on his feet, his head nods and turns a little, by several slow beats that do not agree (each of
    them whole in a loop; from nothing and back to nothing in what is done once)."""
    T, inner, once = clip['seconds'], clip['fn'], clip['kind'] != 'loop'

    def beat(t, *which):
        w = math.sin(math.pi * t / T) ** 0.7 if once and 0 < t < T else 0.0 if once else 1.0
        return w * sum(a * math.sin(2 * math.pi * n * t / T + p + seed) for a, n, p in which)

    def fn(t):
        p = inner(t)
        x, y, z = p['hips']
        side = beat(t, (0.0065, 2, 0.4), (0.0035, 5, 2.1))
        p['hips'] = (x + beat(t, (0.0060, 3, 1.0), (0.0025, 7, 0.2)), y + side, z)
        p['hips_rot'] = p['hips_rot'] @ lean(turn=beat(t, (1.1, 2, 2.0), (0.5, 5, 0.7)), roll=70 * side)
        p['chest'] = p['chest'] @ lean(turn=beat(t, (1.5, 3, 0.1), (0.8, 5, 1.3)), roll=-80 * side, pitch=beat(t, (0.8, 2, 2.6)))
        p['head'] = p['head'] @ lean(turn=beat(t, (2.4, 3, 1.9), (1.4, 7, 0.4)), pitch=beat(t, (1.5, 4, 0.9), (0.9, 7, 2.2)), roll=beat(t, (1.4, 2, 1.1)))
        return p
    return dict(clip, fn=fn)


def _loop(P, a, b, c, seconds, breath):
    """His weight goes over from a to b, comes back by way of a, goes to c, and home, never twice for as long."""
    k = seconds / 6.0
    T = 10.4 * k
    c = _smooth([(0.0, a), (1.2 * k, b), (3.6 * k, b), (4.7 * k, a), (5.7 * k, a), (6.9 * k, c), (9.0 * k, c), (T, a)], P, 'loop', lead=EASY, breath=breath, frames=12)
    return _alive(c, 0.7 * seconds)


def _once(P, keys):
    return _alive(_smooth([(t, n) for t, n in keys], P, 'still', lead=dict(EASY, late=0.5), breath=2.4, frames=12), len(keys))


def archer():
    """The bow is his `blade` (its upper limb) and `edge` (from the string to the grip: where it would shoot). In a hanging hand it lies
    level, fore and aft beside him, string uppermost; else its foot is on the ground (`plant`: he has it by the upper limb), or it
    lies across before him in both hands. Never through him: clear3d.py measures it."""
    loose = {'Right': 28, 'Left': 0}
    # At his side; his other thumb in his belt.
    HOME = dict(feet=EVEN, hips=(0.0, -0.01, 1.005), hips_rot=lean(pitch=1, turn=-10), chest=lean(pitch=0, turn=-6), head=lean(turn=2),
                sword_hand=(0.16, -0.17, 1.06), sword_elbow=(-0.16, -0.48, 1.18), shield_hand=(0.08, 0.37, 0.90), shield_elbow=(-0.12, 0.42, 1.16),
                blade=(0.93, 0.10, 0.34), edge=(0.34, 0.06, -0.94), fist=loose)
    P = {'HOME': HOME}
    P['HOME_B'] = dict(HOME, hips=(0.0, -0.04, 1.0), hips_rot=lean(pitch=1, turn=-12, roll=-4), chest=lean(pitch=0, turn=2, roll=3), head=lean(turn=20),
                       shield_hand=(0.11, 0.36, 0.91), blade=(0.90, 0.06, 0.42), edge=(0.42, 0.06, -0.90))
    P['HOME_C'] = dict(HOME, hips=(0.02, 0.035, 1.0), hips_rot=lean(pitch=2, turn=-6, roll=4), chest=lean(pitch=3, turn=-14, roll=-3), head=lean(turn=-24),
                       shield_hand=(0.05, 0.38, 0.90), sword_hand=(0.14, -0.20, 1.05))
    # The bow stood on its foot out before him, the other hand on his hip.
    HIP = dict(HOME, feet=ON_RIGHT, hips=(-0.01, -0.055, 1.0), hips_rot=lean(turn=-12, roll=-5), chest=lean(pitch=-1, turn=2, roll=4), head=lean(turn=4),
               sword_hand=(0.02, -0.235, 1.10), sword_elbow=(-0.20, -0.50, 1.24), shield_hand=(0.38, 0.33, 1.20), shield_elbow=(0.06, 0.50, 1.14),
               blade=(-0.04, 0.02, 1.0), edge=(0.75, 0.66, 0), fist={'Right': 50, 'Left': 0})
    P.update(HIP=HIP, HIP_B=dict(HIP, hips=(0.0, -0.045, 1.0), chest=lean(pitch=1, turn=12, roll=3), head=lean(turn=30)),
             HIP_C=dict(HIP, hips=(-0.01, -0.06, 0.995), chest=lean(pitch=-2, turn=-8, roll=5), head=lean(turn=-24)))
    # Leaning on it, one hand over the other.
    LEAN = dict(HOME, feet=ON_LEFT, hips=(0.0, 0.045, 0.995), hips_rot=lean(pitch=3, turn=4, roll=4), chest=lean(pitch=11, turn=-4, roll=-3), head=lean(pitch=2),
                shield_hand=(0.48, 0.09, 1.26), shield_elbow=(0.18, 0.40, 1.14), sword_hand=(0.42, -0.055, 1.33), sword_elbow=(0.16, -0.38, 1.18),
                blade=(-0.12, 0.0, 1.0), edge=(0.55, 0.83, 0), fist={'Right': 45, 'Left': 0})
    P.update(LEAN=LEAN, LEAN_B=dict(LEAN, chest=lean(pitch=13, turn=7, roll=-3), head=lean(pitch=2, turn=26)),
             LEAN_C=dict(LEAN, hips=(0.0, 0.03, 0.99), chest=lean(pitch=9, turn=-11, roll=-1), head=lean(pitch=1, turn=-26)))
    # His hands clasped low before him, the bow in them, its foot out in front of his toes.
    CRADLE = dict(HOME, feet={'Left': (0.05, 0.17, 20), 'Right': (-0.02, -0.16, -20)}, hips=(-0.01, 0.0, 1.01), hips_rot=lean(turn=2), chest=lean(pitch=-2, turn=2), head=lean(),
                  shield_hand=(0.40, 0.13, 1.00), shield_elbow=(0.0, 0.44, 1.14), sword_hand=(0.31, 0.03, 1.02), sword_elbow=(-0.02, -0.44, 1.12),
                  blade=(-0.12, 0.42, 0.90), edge=(0.95, 0.28, 0.0), fist={'Right': 45, 'Left': 0})
    P.update(CRADLE=CRADLE, CRADLE_B=dict(CRADLE, hips=(-0.01, 0.035, 1.005), hips_rot=lean(turn=5, roll=4), chest=lean(pitch=-1, turn=12, roll=-3), head=lean(turn=28)),
             CRADLE_C=dict(CRADLE, hips=(-0.01, -0.035, 1.005), hips_rot=lean(turn=-2, roll=-4), chest=lean(pitch=0, turn=-9, roll=3), head=lean(turn=-28)))

    # The back of his neck.
    P['NAPE'] = dict(HOME, chest=lean(pitch=2, turn=4, roll=3), head=lean(pitch=9, turn=16, roll=8), Right_lift=12,
                     sword_hand=(-0.06, -0.12, 1.60), sword_elbow=(0.08, -0.52, 1.58), fist={'Right': 25, 'Left': 0})
    P['NAPE_B'] = dict(P['NAPE'], sword_hand=(-0.07, -0.10, 1.66), head=lean(pitch=12, turn=18, roll=10))
    # A hand over his eyes, looking far off.
    P['SHADE'] = dict(HOME, hips=(0.03, 0.0, 0.995), chest=lean(pitch=6, turn=2), head=lean(pitch=-3, turn=20), Right_lift=8,
                      sword_hand=(0.20, -0.09, 1.72), sword_elbow=(0.18, -0.44, 1.52), fist={'Right': 8, 'Left': 0})
    P['SHADE_B'] = dict(P['SHADE'], chest=lean(pitch=6, turn=-14), head=lean(pitch=-3, turn=-26), sword_hand=(0.19, -0.16, 1.72), sword_elbow=(0.08, -0.48, 1.52))
    # The bow brought up before him, and the string tried.
    P['TRY'] = dict(HOME, chest=lean(pitch=5, turn=-8), head=lean(pitch=20, turn=8), shield_hand=(0.46, 0.18, 1.18), shield_elbow=(0.12, 0.44, 1.12),
                    blade=(0.10, -0.62, 0.78), edge=(0.96, 0.24, 0.08), sword_hand=(0.29, -0.02, 1.24), sword_elbow=(0.0, -0.42, 1.20), fist={'Right': 48, 'Left': 0})
    P['PLUCK'] = dict(P['TRY'], chest=lean(pitch=4, turn=-14), sword_hand=(0.24, -0.07, 1.25), sword_elbow=(-0.08, -0.44, 1.24))
    # A hand back over his shoulder, to feel how many arrows are left.
    P['COUNT'] = dict(HOME, chest=lean(pitch=0, turn=6, roll=-3), head=lean(pitch=4, turn=-34), Right_lift=22,
                      sword_hand=(-0.09, -0.20, 1.72), sword_elbow=(0.10, -0.42, 1.80), fist={'Right': 20, 'Left': 0})
    P['COUNT_B'] = dict(P['COUNT'], sword_hand=(-0.11, -0.17, 1.76), head=lean(pitch=6, turn=-40))
    # His shoulders rolled, his neck eased.
    P['UP'] = dict(HOME, hips=(0.0, 0.0, 1.015), chest=lean(pitch=-7, turn=-4), head=lean(pitch=-8, turn=0, roll=-9), Left_lift=11, Right_lift=12, Left_shrug=-8, Right_shrug=-10,
                   sword_hand=(0.02, -0.33, 1.00), sword_elbow=(-0.22, -0.44, 1.22))
    P['DOWN'] = dict(P['UP'], chest=lean(pitch=5, turn=-6), head=lean(pitch=8, roll=10), Left_lift=-4, Right_lift=-5, Left_shrug=8, Right_shrug=10, hips=(0.0, 0.0, 1.0))
    # A cough into his fist.
    P['COUGH'] = dict(HOME, chest=lean(pitch=9, turn=-2), head=lean(pitch=13, turn=-10), Right_lift=8, sword_hand=(0.21, -0.05, 1.50), sword_elbow=(0.10, -0.42, 1.30), fist={'Right': 70, 'Left': 0})
    P['COUGH_B'] = dict(P['COUGH'], chest=lean(pitch=15, turn=-2), head=lean(pitch=21, turn=-10), sword_hand=(0.23, -0.05, 1.46), Right_shrug=6, Left_shrug=6)
    # A look behind him.
    P['BEHIND'] = dict(HOME, hips=(0.0, 0.03, 1.0), hips_rot=lean(turn=-26, roll=3), chest=lean(turn=-54, pitch=1), head=lean(turn=-112, pitch=1), sword_hand=(0.0, -0.32, 0.98), sword_elbow=(-0.26, -0.42, 1.18))
    clips = {
        'idle': _loop(P, 'HOME', 'HOME_B', 'HOME_C', 6.4, 3.2),
        'stand1': _loop(P, 'HIP', 'HIP_B', 'HIP_C', 7.0, 3.5),
        'stand2': _loop(P, 'LEAN', 'LEAN_B', 'LEAN_C', 7.6, 3.8),
        'stand3': _loop(P, 'CRADLE', 'CRADLE_B', 'CRADLE_C', 6.8, 3.4),
        'fidget1': _once(P, [(0, 'HOME'), (0.7, 'NAPE'), (0.95, 'NAPE_B'), (1.2, 'NAPE'), (1.45, 'NAPE_B'), (1.8, 'NAPE'), (2.6, 'HOME')]),
        'fidget2': _once(P, [(0, 'HOME'), (0.6, 'SHADE'), (1.5, 'SHADE'), (2.3, 'SHADE_B'), (3.1, 'SHADE_B'), (3.8, 'HOME')]),
        'fidget3': _once(P, [(0, 'HOME'), (0.8, 'TRY'), (1.2, 'TRY'), (1.6, 'PLUCK'), (1.75, 'TRY'), (2.2, 'TRY'), (3.0, 'HOME')]),
        'fidget4': _once(P, [(0, 'HOME'), (0.8, 'COUNT'), (1.2, 'COUNT_B'), (1.6, 'COUNT'), (2.0, 'COUNT_B'), (2.8, 'HOME')]),
        'fidget5': _once(P, [(0, 'HOME'), (0.8, 'UP'), (1.2, 'UP'), (1.8, 'DOWN'), (2.2, 'DOWN'), (2.9, 'HOME')]),
        'fidget6': _once(P, [(0, 'HOME'), (0.6, 'COUGH'), (0.8, 'COUGH_B'), (1.0, 'COUGH'), (1.2, 'COUGH_B'), (1.6, 'COUGH'), (2.4, 'HOME')]),
        'fidget7': _once(P, [(0, 'HOME'), (0.9, 'BEHIND'), (1.9, 'BEHIND'), (2.8, 'HOME')]),
    }
    clips['stand1']['plant'] = clips['stand2']['plant'] = True
    return P, clips


def _sways(P, *names, look=22):
    """Two more of each stance: his weight over to the left with a look that way, and to the right."""
    for n in names:
        h = P[n]
        for end, k in (('_B', 1), ('_C', -1)):
            at = h['hips']
            P[n + end] = dict(h, hips=(at[0], at[1] + 0.026 * k, at[2] - 0.004), hips_rot=lean(turn=3 * k, roll=2.6 * k) @ h['hips_rot'],
                              chest=lean(turn=8 * k, roll=-2 * k, pitch=1.5 * k) @ h['chest'], head=lean(turn=look * k, pitch=0) @ h['head'])


def _stances(P, seconds, **named):
    """The clips of stances {clip: pose}, each a little longer than the last so that no two keep time."""
    return {c: _loop(P, n, n + '_B', n + '_C', seconds + 0.5 * i, 3.0 + 0.3 * i) for i, (c, n) in enumerate(named.items())}


def _common(P, home, k=1.0):
    """What anybody does who has stood a good while: rolls his shoulders and his neck, has a word with the next man, shifts his feet."""
    H = P[home]
    P['UP'] = dict(H, hips=(H['hips'][0], H['hips'][1], H['hips'][2] + 0.008), chest=lean(pitch=-8) @ H['chest'], head=lean(pitch=-9, roll=-10) @ H['head'], Left_lift=11, Right_lift=11,
                   Left_shrug=-9, Right_shrug=-9)
    P['DOWN'] = dict(H, chest=lean(pitch=5) @ H['chest'], head=lean(pitch=10, roll=11) @ H['head'], Left_lift=-4, Right_lift=-4, Left_shrug=9, Right_shrug=9)
    P['WORD'] = dict(H, hips_rot=lean(turn=8, roll=2) @ H['hips_rot'], chest=lean(turn=24, pitch=2) @ H['chest'], head=lean(turn=62, pitch=2) @ H['head'])
    P['NOD'] = dict(P['WORD'], head=lean(turn=60, pitch=13) @ H['head'], chest=lean(turn=24, pitch=5) @ H['chest'])
    P['BEHIND'] = dict(H, hips_rot=lean(turn=20, roll=-3) @ H['hips_rot'], chest=lean(turn=44, pitch=1) @ H['chest'], head=lean(turn=100, pitch=1) @ H['head'])
    P['ARCH'] = dict(H, hips=(H['hips'][0] + 0.03, H['hips'][1], H['hips'][2]), chest=lean(pitch=-13, roll=-3) @ H['chest'], head=lean(pitch=-20, turn=6) @ H['head'], Left_lift=13, Right_lift=13,
                     Left_shrug=-13, Right_shrug=-13)
    L, R = H['feet']['Left'], H['feet']['Right']
    at = H['hips']
    P['OFF_L'] = dict(H, hips=(at[0], at[1] - 0.055, at[2] - 0.004), hips_rot=lean(roll=-4) @ H['hips_rot'], chest=lean(roll=4) @ H['chest'], head=lean(pitch=8, turn=8) @ H['head'],
                      feet={'Left': L[:3] + (0.085, 12), 'Right': R})
    P['OFF_R'] = dict(H, hips=(at[0], at[1] + 0.055, at[2] - 0.004), hips_rot=lean(roll=4) @ H['hips_rot'], chest=lean(roll=-4) @ H['chest'], head=lean(pitch=6, turn=-8) @ H['head'],
                      feet={'Left': L, 'Right': R[:3] + (0.085, 12)})

    def t(*keys):
        return _once(P, [(a * k, n) for a, n in keys])
    return {'fidget1': t((0, home), (0.8, 'UP'), (1.2, 'UP'), (1.9, 'DOWN'), (2.3, 'DOWN'), (3.1, home)),
            'fidget2': t((0, home), (0.8, 'WORD'), (1.3, 'WORD'), (1.6, 'NOD'), (1.9, 'WORD'), (2.5, 'WORD'), (3.4, home)),
            'fidget3': t((0, home), (0.45, 'OFF_L'), (0.65, 'OFF_L'), (0.95, home), (1.15, home), (1.6, 'OFF_R'), (1.8, 'OFF_R'), (2.3, home)),
            'fidget6': t((0, home), (0.9, 'BEHIND'), (1.8, 'BEHIND'), (2.8, home)),
            'fidget7': t((0, home), (0.9, 'ARCH'), (1.6, 'ARCH'), (2.1, 'DOWN'), (3.0, home))}


def hero():
    """Sword and shield: the shield let down by his side, the sword low, or back on his shoulder."""
    grip = {'Right': 70, 'Left': 66}
    LOW = dict(feet=ON_RIGHT, hips=(0.0, -0.03, 1.0), hips_rot=lean(pitch=1, turn=-8, roll=-3), chest=lean(pitch=2, turn=-3, roll=2), head=lean(),
               sword_hand=(0.10, -0.35, 0.90), sword_elbow=(-0.24, -0.42, 1.14), blade=(0.74, -0.10, -0.52), edge=(-0.5, 0, -0.8),
               shield_hand=(0.23, 0.26, 1.06), shield_elbow=(-0.06, 0.42, 1.10), shield_face=(0.35, 1, 0), fist=grip)
    P = {'LOW': LOW}
    P['BACK'] = dict(LOW, feet=ON_LEFT, hips=(0.0, 0.035, 1.0), hips_rot=lean(pitch=1, turn=-2, roll=3), chest=lean(pitch=-1, turn=-4, roll=-2),
                     sword_hand=(0.19, -0.29, 1.21), sword_elbow=(-0.06, -0.44, 1.10), blade=(-0.52, -0.06, 0.84), edge=(0.8, 0, 0.5),
                     shield_hand=(0.20, 0.30, 0.98), shield_elbow=(-0.10, 0.42, 1.12), shield_face=(0.15, 1, 0))
    P['REST'] = dict(LOW, feet=EVEN, hips=(0.0, 0.0, 1.0), hips_rot=lean(pitch=2, turn=-14), chest=lean(pitch=4, turn=-8), sword_hand=(0.22, -0.30, 1.02), sword_elbow=(-0.12, -0.46, 1.12),
                     blade=(0.42, 0.10, 0.88), edge=(0.88, 0, -0.42), shield_hand=(0.33, 0.12, 1.10), shield_elbow=(0.04, 0.44, 1.10), shield_face=(0.8, 0.7, 0))
    _sways(P, 'LOW', 'BACK', 'REST')
    # The edge looked along; the shield hitched higher and thumped with the flat.
    P['EDGE'] = dict(LOW, chest=lean(pitch=3, turn=-12), head=lean(pitch=9, turn=-8), sword_hand=(0.30, -0.16, 1.26), sword_elbow=(0.02, -0.46, 1.14), blade=(0.42, 0.30, 0.85), edge=(0.8, 0.2, -0.5))
    P['EDGE_B'] = dict(P['EDGE'], sword_hand=(0.29, -0.14, 1.29), edge=(0.2, 0.9, -0.4), head=lean(pitch=4, turn=-4), blade=(0.35, 0.34, 0.87))
    P['HITCH'] = dict(LOW, hips=(0.0, 0.0, 1.0), chest=lean(pitch=-3, turn=6, roll=-3), head=lean(pitch=8, turn=26), Left_lift=14, shield_hand=(0.28, 0.20, 1.24), shield_elbow=(0.02, 0.46, 1.18),
                      shield_face=(0.5, 1, 0))
    clips = _stances(P, 6.4, stand1='LOW', stand2='BACK', stand3='REST')
    clips.update(_common(P, 'LOW'))
    clips['fidget4'] = _once(P, [(0, 'LOW'), (0.8, 'EDGE'), (1.4, 'EDGE'), (1.9, 'EDGE_B'), (2.5, 'EDGE_B'), (3.4, 'LOW')])
    clips['fidget5'] = _once(P, [(0, 'LOW'), (0.4, 'HITCH'), (0.65, 'HITCH'), (1.05, 'LOW'), (1.3, 'LOW')])
    return clips


def spearman():
    """The spear stood on its butt beside him, his shield let down."""
    grip = {'Right': 70, 'Left': 66}
    TALL = dict(feet=ON_LEFT, hips=(0.0, 0.03, 1.0), hips_rot=lean(pitch=1, turn=-4, roll=3), chest=lean(pitch=1, turn=-4, roll=-2), head=lean(),
                sword_hand=(0.20, -0.36, 1.18), sword_elbow=(-0.10, -0.46, 1.06), blade=(0.02, -0.02, 1.0), edge=(1, 0, 0),
                shield_hand=(0.23, 0.26, 1.06), shield_elbow=(-0.06, 0.42, 1.10), shield_face=(0.35, 1, 0), fist=grip)
    P = {'TALL': TALL}
    P['LEAN'] = dict(TALL, feet=ON_RIGHT, hips=(0.02, -0.055, 0.995), hips_rot=lean(pitch=2, turn=-10, roll=-4), chest=lean(pitch=7, turn=-8, roll=2),
                     sword_hand=(0.26, -0.24, 1.34), sword_elbow=(0.02, -0.46, 1.16), blade=(-0.12, 0.10, 0.99), shield_hand=(0.20, 0.30, 0.98), shield_elbow=(-0.10, 0.42, 1.12), shield_face=(0.15, 1, 0))
    P['SLOPE'] = dict(TALL, feet=EVEN, hips=(0.0, 0.0, 1.005), hips_rot=lean(turn=-8), chest=lean(pitch=0, turn=-4), sword_hand=(0.23, -0.27, 1.16), sword_elbow=(-0.06, -0.44, 1.10),
                      blade=(-0.46, -0.10, 0.88), edge=(0.88, 0, 0.46), shield_hand=(0.30, 0.16, 1.10), shield_elbow=(0.02, 0.44, 1.10), shield_face=(0.7, 0.8, 0))
    _sways(P, 'TALL', 'LEAN', 'SLOPE')
    P['POINT'] = dict(TALL, chest=lean(pitch=-3, turn=-6), head=lean(pitch=-22, turn=-10), blade=(0.05, 0.05, 1), sword_hand=(0.26, -0.28, 1.22))
    P['HITCH'] = dict(TALL, chest=lean(pitch=-3, turn=6, roll=-3), head=lean(pitch=8, turn=26), Left_lift=14, shield_hand=(0.28, 0.20, 1.24), shield_elbow=(0.02, 0.46, 1.18), shield_face=(0.5, 1, 0))
    clips = _stances(P, 6.6, stand1='TALL', stand2='LEAN', stand3='SLOPE')
    clips.update(_common(P, 'TALL'))
    clips['fidget4'] = _once(P, [(0, 'TALL'), (0.8, 'POINT'), (1.9, 'POINT'), (2.7, 'TALL')])
    clips['fidget5'] = _once(P, [(0, 'TALL'), (0.4, 'HITCH'), (0.65, 'HITCH'), (1.05, 'TALL'), (1.3, 'TALL')])
    for n, c in clips.items():
        c['plant'] = n != 'stand3'
    return clips


def pikeman():
    """The pike upright on its butt, a hand or both on it; a free hand for his brow, his belt."""
    one = {'Right': 70, 'Left': 34}
    TALL = dict(feet=ON_LEFT, hips=(0.0, 0.03, 1.0), hips_rot=lean(pitch=1, turn=-6, roll=3), chest=lean(pitch=1, turn=-6, roll=-2), head=lean(),
                sword_hand=(0.22, -0.34, 1.24), sword_elbow=(-0.08, -0.46, 1.08), blade=(0.02, -0.01, 1.0), edge=(1, 0, 0),
                shield_hand=(0.07, 0.28, 1.08), shield_elbow=(-0.18, 0.50, 1.20), fist=one)
    P = {'TALL': TALL}
    P['BOTH'] = dict(TALL, feet=ON_RIGHT, hips=(0.03, -0.045, 0.995), hips_rot=lean(pitch=3, turn=-4, roll=-4), chest=lean(pitch=8, turn=-2, roll=3),
                     sword_hand=(0.34, -0.12, 1.34), sword_elbow=(0.06, -0.44, 1.16), blade=(-0.05, 0.03, 1.0), shield_hand=(0.34, 0.04, 1.14), shield_elbow=(0.06, 0.46, 1.08),
                     two_hands=0.17, fist={'Right': 70, 'Left': 70})
    P['DROP'] = dict(TALL, feet=EVEN, hips=(0.0, 0.0, 1.01), hips_rot=lean(turn=-12), chest=lean(pitch=-1, turn=-10), sword_hand=(0.17, -0.38, 1.12), sword_elbow=(-0.14, -0.46, 1.06),
                     blade=(0.05, 0.05, 1.0), shield_hand=(0.10, 0.31, 0.86), shield_elbow=(-0.14, 0.40, 1.12))
    _sways(P, 'TALL', 'BOTH', 'DROP')
    P['TIP'] = dict(TALL, chest=lean(pitch=-4, turn=-8), head=lean(pitch=-26, turn=-10), sword_hand=(0.27, -0.28, 1.26))
    P['BROW'] = dict(TALL, chest=lean(pitch=5, turn=-4), head=lean(pitch=12, turn=6, roll=-5), Left_lift=9, shield_hand=(0.22, 0.12, 1.62), shield_elbow=(0.16, 0.48, 1.40), fist={'Right': 70, 'Left': 20})
    P['BROW_B'] = dict(P['BROW'], shield_hand=(0.19, 0.20, 1.61), head=lean(pitch=8, turn=0, roll=-3))
    clips = _stances(P, 6.6, stand1='TALL', stand2='BOTH', stand3='DROP')
    clips.update(_common(P, 'TALL'))
    clips['fidget4'] = _once(P, [(0, 'TALL'), (0.8, 'TIP'), (1.9, 'TIP'), (2.7, 'TALL')])
    clips['fidget5'] = _once(P, [(0, 'TALL'), (0.7, 'BROW'), (1.0, 'BROW'), (1.4, 'BROW_B'), (2.2, 'TALL')])
    for c in clips.values():
        c['plant'] = True
    return clips


def longsword(broad=False):
    """The great sword back on his shoulder, or its point let down to the ground before him. `broad`: he has too much shoulder and wing for
    that, and holds it up clear of them."""
    one = {'Right': 70, 'Left': 45}
    OVER = dict(feet=ON_RIGHT, hips=(0.0, -0.035, 1.0), hips_rot=lean(pitch=0, turn=-8, roll=-4), chest=lean(pitch=-2, turn=-2, roll=3), head=lean(),
                sword_hand=(0.19, -0.29, 1.24), sword_elbow=(-0.02, -0.46, 1.08), blade=(-0.62, -0.10, 0.76), edge=(0.75, 0, 0.6),
                shield_hand=(0.05, 0.27, 1.09), shield_elbow=(-0.18, 0.52, 1.20), fist=one)
    if broad:
        OVER.update(sword_hand=(0.36, -0.40, 1.12), sword_elbow=(-0.02, -0.56, 1.10), blade=(0.16, -0.34, 0.93), edge=(0.95, 0, -0.2))
    P = {'OVER': OVER}
    P['POINT'] = dict(OVER, feet=ON_LEFT, hips=(0.0, 0.035, 1.0), hips_rot=lean(pitch=1, turn=-6, roll=4), chest=lean(pitch=3, turn=-8, roll=-3),
                      sword_hand=(0.20, -0.36, 0.96), sword_elbow=(-0.14, -0.46, 1.16), blade=(0.58, 0.06, -0.80), edge=(-0.8, 0, -0.58),
                      shield_hand=(0.12, 0.33, 0.86), shield_elbow=(-0.12, 0.42, 1.12))
    P['BOTH'] = dict(OVER, feet=EVEN, hips=(0.0, 0.0, 0.995), hips_rot=lean(pitch=2, turn=-14), chest=lean(pitch=3, turn=-14), sword_hand=(0.27, -0.24, 1.16), sword_elbow=(0.0, -0.48, 1.06),
                     blade=(-0.30, -0.16, 0.94), edge=(0.92, 0, 0.3), shield_hand=(0.27, 0.0, 1.05), shield_elbow=(0.08, 0.42, 1.02), two_hands=0.16, fist={'Right': 70, 'Left': 70})
    _sways(P, 'OVER', 'POINT', 'BOTH')
    P['HEFT'] = dict(OVER, chest=lean(pitch=1, turn=-10), head=lean(pitch=4, turn=-6), sword_hand=(0.36, -0.26, 1.16), sword_elbow=(0.04, -0.48, 1.06), blade=(0.50, 0.02, 0.86), edge=(0.86, 0, -0.5))
    P['HEFT_B'] = dict(P['HEFT'], blade=(0.80, 0.10, 0.55), sword_hand=(0.38, -0.27, 1.10), edge=(0.5, 0.3, -0.8))
    P['BEARD'] = dict(OVER, chest=lean(pitch=3, turn=-4), head=lean(pitch=-4, turn=14, roll=4), Left_lift=6, shield_hand=(0.20, 0.09, 1.60), shield_elbow=(0.18, 0.46, 1.28), fist={'Right': 70, 'Left': 35})
    P['BEARD_B'] = dict(P['BEARD'], shield_hand=(0.23, 0.08, 1.52), head=lean(pitch=-6, turn=16, roll=4))
    clips = _stances(P, 6.4, stand1='OVER', stand2='POINT', stand3='BOTH')
    if broad:
        P['POINT'].update(sword_hand=(0.24, -0.50, 0.92), sword_elbow=(-0.10, -0.60, 1.14), blade=(0.80, -0.34, -0.50))
        P['BOTH'].update(sword_hand=(0.40, -0.20, 1.08), blade=(0.10, -0.24, 0.97), shield_hand=(0.38, 0.0, 1.0))
        _sways(P, 'OVER', 'POINT', 'BOTH')
    clips = _stances(P, 6.4, stand1='OVER', stand2='POINT', stand3='BOTH')
    clips['stand2']['plant'] = not broad
    clips.update(_common(P, 'OVER'))
    clips['fidget4'] = _once(P, [(0, 'OVER'), (0.7, 'HEFT'), (1.1, 'HEFT_B'), (1.5, 'HEFT'), (1.9, 'HEFT_B'), (2.3, 'HEFT'), (3.1, 'OVER')])
    clips['fidget5'] = _once(P, [(0, 'OVER'), (0.7, 'BEARD'), (1.0, 'BEARD_B'), (1.3, 'BEARD'), (1.6, 'BEARD_B'), (2.4, 'OVER')])
    return clips


def healer():
    """His staff stood beside him, or leaned on with both hands."""
    one = {'Right': 70, 'Left': 25}
    TALL = dict(feet=ON_LEFT, hips=(0.0, 0.025, 1.005), hips_rot=lean(turn=-4, roll=3), chest=lean(pitch=3, turn=-4, roll=-2), head=lean(),
                sword_hand=(0.24, -0.31, 1.22), sword_elbow=(-0.06, -0.42, 1.08), blade=(0.0, 0.0, 1), edge=(1, 0, 0),
                shield_hand=(0.22, 0.10, 1.10), shield_elbow=(-0.08, 0.42, 1.12), fist=one)
    P = {'TALL': TALL}
    P['BOTH'] = dict(TALL, feet=ON_RIGHT, hips=(0.03, -0.04, 0.995), hips_rot=lean(pitch=3, turn=-2, roll=-4), chest=lean(pitch=9, turn=0, roll=3), sword_hand=(0.36, -0.08, 1.32),
                     sword_elbow=(0.08, -0.42, 1.14), blade=(-0.06, 0.02, 1), shield_hand=(0.36, 0.05, 1.14), shield_elbow=(0.08, 0.44, 1.06), two_hands=0.15, fist={'Right': 70, 'Left': 70})
    P['HANG'] = dict(TALL, feet=EVEN, hips=(0.0, 0.0, 1.015), hips_rot=lean(turn=-8), chest=lean(pitch=1, turn=-6), sword_hand=(0.20, -0.36, 1.14), blade=(0.05, 0.06, 1),
                     shield_hand=(0.09, 0.29, 0.88), shield_elbow=(-0.13, 0.36, 1.13))
    _sways(P, 'TALL', 'BOTH', 'HANG')
    P['SKY'] = dict(TALL, chest=lean(pitch=-6, turn=4), head=lean(pitch=-24, turn=12))
    P['CHIN'] = dict(TALL, chest=lean(pitch=5, turn=2), head=lean(pitch=5, turn=10, roll=4), Left_lift=5, shield_hand=(0.24, 0.09, 1.45), shield_elbow=(0.16, 0.42, 1.16), fist={'Right': 70, 'Left': 40})
    P['CHIN_B'] = dict(P['CHIN'], shield_hand=(0.26, 0.08, 1.38), head=lean(pitch=3, turn=14, roll=5))
    clips = _stances(P, 7.0, stand1='TALL', stand2='BOTH', stand3='HANG')
    clips.update(_common(P, 'TALL', 1.15))
    clips['fidget4'] = _once(P, [(0, 'TALL'), (0.9, 'SKY'), (2.1, 'SKY'), (3.0, 'TALL')])
    clips['fidget5'] = _once(P, [(0, 'TALL'), (0.8, 'CHIN'), (1.2, 'CHIN_B'), (1.6, 'CHIN'), (2.0, 'CHIN_B'), (2.9, 'TALL')])
    for c in clips.values():
        c['plant'] = True
    return clips


def dwarf_thrower():
    """His satchel in one hand; the other at his belt, his beard, or swinging."""
    WIDE = {'Left': (0.02, 0.19, 16), 'Right': (-0.02, -0.19, -16)}
    BELT = dict(feet=WIDE, hips=(0.0, 0.03, 0.995), hips_rot=lean(roll=3), chest=lean(pitch=1, roll=-2), head=lean(pitch=-2),
                sword_hand=(0.13, -0.54, 0.98), sword_elbow=(-0.24, -0.62, 1.12), shield_hand=(0.24, 0.20, 1.10), shield_elbow=(-0.08, 0.58, 1.16), fist={'Right': 65, 'Left': 55})
    P = {'BELT': BELT}
    P['SWING'] = dict(BELT, feet={'Left': (0.10, 0.20, 24), 'Right': (-0.04, -0.17, -10)}, hips=(0.0, -0.04, 0.995), hips_rot=lean(roll=-4, turn=-6), chest=lean(pitch=-3, roll=3, turn=-2),
                      shield_hand=(0.10, 0.40, 0.92), shield_elbow=(-0.18, 0.52, 1.12))
    P['HOLD'] = dict(BELT, hips=(0.0, 0.0, 1.0), hips_rot=lean(turn=6), chest=lean(pitch=5, turn=4), sword_hand=(0.26, -0.48, 1.08), sword_elbow=(-0.12, -0.62, 1.10),
                     shield_hand=(0.02, 0.40, 1.10), shield_elbow=(-0.22, 0.62, 1.22))
    _sways(P, 'BELT', 'SWING', 'HOLD')
    P['BEARD'] = dict(BELT, chest=lean(pitch=2, turn=2), head=lean(pitch=-7, turn=10, roll=4), shield_hand=(0.40, 0.10, 1.42), shield_elbow=(0.18, 0.56, 1.22), fist={'Right': 65, 'Left': 40})
    P['BEARD_B'] = dict(P['BEARD'], shield_hand=(0.41, 0.10, 1.26), head=lean(pitch=-9, turn=12, roll=5))
    P['WEIGH'] = dict(BELT, chest=lean(pitch=5, turn=-10), head=lean(pitch=12, turn=-26), sword_hand=(0.34, -0.46, 1.20), sword_elbow=(0.0, -0.62, 1.12), Right_lift=6)
    P['WEIGH_B'] = dict(P['WEIGH'], sword_hand=(0.34, -0.46, 1.10), Right_lift=0)
    clips = _stances(P, 6.0, stand1='BELT', stand2='SWING', stand3='HOLD')
    clips.update(_common(P, 'BELT'))
    clips['fidget4'] = _once(P, [(0, 'BELT'), (0.7, 'BEARD'), (1.1, 'BEARD_B'), (1.4, 'BEARD'), (1.8, 'BEARD_B'), (2.6, 'BELT')])
    clips['fidget5'] = _once(P, [(0, 'BELT'), (0.6, 'WEIGH'), (0.9, 'WEIGH_B'), (1.15, 'WEIGH'), (1.45, 'WEIGH_B'), (1.7, 'WEIGH'), (2.5, 'BELT')])
    return clips


def giant():
    """The club back on his shoulder, or leaned on like a stick."""
    WIDE = {'Left': (0.08, 0.19, 18), 'Right': (-0.04, -0.19, -20)}
    one = {'Right': 70, 'Left': 40}
    OVER = dict(feet=WIDE, hips=(0.0, -0.03, 0.985), hips_rot=lean(pitch=2, roll=-3), chest=lean(pitch=6, roll=2), head=lean(pitch=-3), sword_hand=(0.23, -0.34, 1.24), sword_elbow=(0.0, -0.52, 1.08),
                blade=(-0.66, -0.18, 0.72), edge=(0.7, 0, 0.7), shield_hand=(0.14, 0.38, 0.90), shield_elbow=(-0.10, 0.46, 1.16), fist=one)
    P = {'OVER': OVER}
    P['STICK'] = dict(OVER, hips=(0.02, 0.035, 0.98), hips_rot=lean(pitch=4, roll=4), chest=lean(pitch=13, roll=-3, turn=-4), head=lean(pitch=-4), sword_hand=(0.26, -0.42, 0.98), sword_elbow=(-0.08, -0.54, 1.16),
                      blade=(0.40, -0.10, -0.90), edge=(-0.9, 0, -0.4), shield_hand=(0.10, 0.32, 1.06), shield_elbow=(-0.16, 0.56, 1.20))
    _sways(P, 'OVER', 'STICK')
    P['BELLY'] = dict(OVER, chest=lean(pitch=2, turn=4), head=lean(pitch=8, turn=14), shield_hand=(0.34, 0.12, 1.12), shield_elbow=(0.0, 0.58, 1.10))
    P['BELLY_B'] = dict(P['BELLY'], shield_hand=(0.34, 0.18, 1.02))
    clips = _stances(P, 8.4, stand1='OVER', stand2='STICK')
    clips['stand2']['plant'] = True
    clips.update(_common(P, 'OVER', 1.6))
    clips['fidget4'] = _once(P, [(0, 'OVER'), (1.1, 'BELLY'), (1.6, 'BELLY_B'), (2.1, 'BELLY'), (2.6, 'BELLY_B'), (3.1, 'BELLY'), (4.2, 'OVER')])
    return clips


def minotaur():
    """The great axe held low across his thighs, or back on his shoulder, or stood on its head."""
    WIDE = {'Left': (0.10, 0.18, 18), 'Right': (-0.10, -0.19, -26)}
    both = {'Right': 70, 'Left': 70}
    ACROSS = dict(feet=WIDE, hips=(0.0, 0.0, 0.97), hips_rot=lean(pitch=4, turn=-8), chest=lean(pitch=11, turn=-8), head=lean(pitch=-2), sword_hand=(0.34, -0.28, 0.98), sword_elbow=(-0.04, -0.54, 1.10),
                  blade=(0.20, -0.86, 0.46), edge=(0.9, 0.1, -0.2), shield_hand=(0.36, 0.10, 0.92), shield_elbow=(0.02, 0.54, 1.04), two_hands=0.19, fist=both)
    P = {'ACROSS': ACROSS}
    P['OVER'] = {k: v for k, v in dict(ACROSS, hips=(0.0, -0.035, 0.98), hips_rot=lean(pitch=3, turn=-4, roll=-3), chest=lean(pitch=7, turn=-2, roll=2), sword_hand=(0.26, -0.36, 1.26), sword_elbow=(0.02, -0.56, 1.08),
                 blade=(-0.60, -0.28, 0.74), edge=(0.75, 0, 0.6), shield_hand=(0.14, 0.40, 0.90), shield_elbow=(-0.10, 0.50, 1.14), fist={'Right': 70, 'Left': 50}).items() if k != 'two_hands'}
    P['STICK'] = dict(P['OVER'], hips=(0.02, 0.035, 0.97), hips_rot=lean(pitch=5, turn=-8, roll=3), chest=lean(pitch=13, turn=-8, roll=-3), sword_hand=(0.26, -0.42, 0.98), sword_elbow=(-0.08, -0.56, 1.16),
                      blade=(0.42, -0.08, -0.90), edge=(-0.9, 0, -0.42))
    _sways(P, 'OVER', 'ACROSS', 'STICK')
    P['SNORT'] = dict(P['OVER'], chest=lean(pitch=2), head=lean(pitch=-14, turn=8), Left_lift=9, Right_lift=9)
    P['TOSS'] = dict(P['OVER'], chest=lean(pitch=14, turn=4), head=lean(pitch=20, turn=-14, roll=8), Left_lift=-3, Right_lift=-3)
    clips = _stances(P, 6.6, stand1='OVER', stand2='ACROSS', stand3='STICK')
    clips['stand3']['plant'] = True
    clips.update(_common(P, 'OVER', 1.2))
    clips['fidget4'] = _once(P, [(0, 'OVER'), (0.7, 'SNORT'), (1.0, 'SNORT'), (1.35, 'TOSS'), (1.6, 'TOSS'), (2.0, 'SNORT'), (2.8, 'OVER')])
    return clips


def greatsword():
    return longsword(True)


STANDS = {f.__name__: f for f in (hero, spearman, pikeman, longsword, greatsword, healer, dwarf_thrower, giant, minotaur)}
