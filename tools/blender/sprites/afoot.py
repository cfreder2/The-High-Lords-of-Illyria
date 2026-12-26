"""A coded man's standing, marching, running and striking for the 3D game, every frame solved (the sheet has eight poses of a
walk and six of a blow; people.py): his feet stay where they are set, his hips go over the leg that bears him, his shoulders
turn against them and his weapon arm swings late. The gait's measures are motion.py's, as the Tripo men's."""
import math

import numpy as np
from mathutils import Vector
from scipy.interpolate import PchipInterpolator

import motion

from . import human

TAU = 2 * math.pi
FIELDS = ('lean', 'side_lean', 'twist', 'hip_twist', 'nod', 'head_turn')
PAIRS = ('shoulder', 'shoulder_out', 'arm_twist', 'elbow', 'wrist', 'clav')


class Legs:
    def __init__(self, B):
        self.hip, self.knee, self.ankle = (B.P(0, 0, z).z for z in (0.95, 0.52, 0.085))
        self.upper, self.lower = self.hip - self.knee, self.knee - self.ankle
        self.wide = B.P(0, 0.105, 0).y
        self.ball, self.heel = 0.11 * B.s, 0.05 * B.s
        self.k = self.hip / 0.95

    def stand(self, st, hips, feet):
        """hips: (ahead, aside, up) moved, in metres; feet: left and right (x, y, lift, pitch) on the ground."""
        st.root = Vector(hips)
        for i, (x, y, lift, pitch) in enumerate(feet):
            sgn = 1 if i == 0 else -1
            p = math.radians(pitch)
            # On the ball of his foot, or on his heel.
            pivot = self.ball if p > 0 else -self.heel
            ax = x + pivot * (1 - math.cos(p)) + math.sin(p) * self.ankle * 0.6
            az = self.ankle + lift + pivot * math.sin(p)
            dx = ax - hips[0]
            down = self.hip + hips[2] - az
            across = y - sgn * self.wide - hips[1]
            down = math.hypot(down, across)
            d = min(math.hypot(dx, down), (self.upper + self.lower) * 0.999)
            U, L = self.upper, self.lower
            bend = math.pi - math.acos(max(-1.0, min(1.0, (U * U + L * L - d * d) / (2 * U * L))))
            fore = math.acos(max(-1.0, min(1.0, (U * U + d * d - L * L) / (2 * U * d))))
            st.thigh[i] = math.degrees(math.atan2(dx, down) + fore)
            st.knee[i] = math.degrees(bend) + 4.0
            st.thigh_out[i] = 3.0 + sgn * math.degrees(math.atan2(across, self.hip))
            st.ankle[i] = pitch
        return st


def swing(base, L, g, ph, carry):
    """A walk or a run at ph: carry(st, way, late) moves his arms."""
    st = base.copy()
    c, s = (lambda late=0.0: math.cos(TAU * (ph - late))), (lambda late=0.0: math.sin(TAU * (ph - late)))
    low = g.duty * 0.5 if g.duty < 0.5 else 0.06
    two = math.cos(2 * TAU * (ph - low))
    st.hip_twist, st.twist = -g.turn * c(), base.twist + (g.counter + g.turn) * c(0.03)
    st.lean, st.side_lean = g.chest + g.nod * two, -g.roll * s(0.05)
    st.nod, st.head_turn = g.head - 0.5 * g.nod * two, -0.6 * g.counter * c(0.05) - base.twist * 0.6
    feet = []
    for i, sgn in ((0, 1), (1, -1)):
        x, lift, pitch = motion.foot(g, ph - (0.0 if sgn > 0 else 0.5))
        feet.append((x, sgn * g.wide, lift, pitch))
    L.stand(st, (0.0, g.sway * s(0.03), (g.high - 1) * L.hip - g.bob * two), feet)
    # +1 as the right arm is furthest forward: with the left leg.
    carry(st, c(g.late), c(g.late + 0.07))
    return st


def stroke(keys, L, loop=False):
    """keys: [(seconds, Stance, hips, feet)]: every number on a smooth curve that does not stop at each key."""
    T = keys[-1][0]

    def row(st, hips, feet):
        return [getattr(st, f) for f in FIELDS] + [v for f in PAIRS for v in getattr(st, f)] + list(hips) + [v for f in feet for v in f]
    at, rows = [k[0] for k in keys], np.array([row(*k[1:]) for k in keys], float)
    if loop:
        n = len(at) - 1
        at = [t - T for t in at[:n]] + at[:n] + [t + T for t in at]
        rows = np.concatenate([rows[:n], rows[:n], rows])
    f = PchipInterpolator(at, rows)

    def pose(t):
        v = f(t)
        st = keys[0][1].copy()
        for i, name in enumerate(FIELDS):
            setattr(st, name, float(v[i]))
        v = v[len(FIELDS):]
        for i, name in enumerate(PAIRS):
            setattr(st, name, [float(v[2 * i]), float(v[2 * i + 1])])
        v = [float(x) for x in v[2 * len(PAIRS):]]
        return L.stand(st, v[:3], [v[3:7], v[7:11]])
    return pose


def axeman(B, base):
    """The dwarf's: [(name, seconds, loop, stride, lands, pose(t))]. A short-legged, heavy-shouldered roll; the axe chops from
    behind his shoulder with his weight going in under it."""
    L = Legs(B)
    # (He goes at 1.7 metres a second in the battle, units.cpp: at that he trots; held up, he walks.)
    walk = motion.Gait(period=0.78, stride=0.90, duty=0.60, wide=L.wide * 1.15, lift=0.05, strike=20, push=42, high=0.965, bob=0.014, sway=0.030, turn=9,
                       counter=9, chest=7, head=-3, nod=2.5, roll=5.5, late=0.05)
    run = motion.Gait(period=0.60, stride=1.02, duty=0.44, wide=L.wide, lift=0.10, strike=8, push=48, high=0.945, bob=0.026, sway=0.018, turn=11,
                      counter=12, chest=12, head=-6, nod=3.0, roll=4.5, late=0.04)

    def marching(st, way, late):
        st.shoulder = [base.shoulder[0] - 7 * way, base.shoulder[1] - 4 + 17 * way]
        st.shoulder_out = [base.shoulder_out[0], base.shoulder_out[1] + 4]
        st.elbow = [base.elbow[0] - 4 * late, base.elbow[1] - 6 + 10 * late]
        st.wrist[1] = base.wrist[1] + 7 * late
        st.clav = [-2 * way, 2 * way]

    def running(st, way, late):
        st.shoulder = [base.shoulder[0] - 10 * way, base.shoulder[1] + 26 * way]
        st.shoulder_out = [base.shoulder_out[0], base.shoulder_out[1] + 8]
        st.elbow = [base.elbow[0], base.elbow[1] + 8 + 14 * late]
        st.wrist[1] = base.wrist[1] + 8 * late
        st.clav = [-3 * way, 4 * way]

    W = L.wide * 1.35
    HOME = ((0.09, W, 0, 0), (-0.10, -W, 0, 0))
    STEP = ((0.24, W, 0, 0), (-0.10, -W, 0, 30))

    def st(**kw):
        s = base.copy()
        for k, v in kw.items():
            if k in PAIRS and not isinstance(v, (list, tuple)):
                v = [getattr(s, k)[0], v]
            setattr(s, k, v)
        return s
    low = -0.020
    home = st(lean=3)
    idle = [(0.0, home, (0, 0.0, low), HOME),
            (0.9, st(lean=5, side_lean=-2, head_turn=16, shoulder=base.shoulder[1] + 4), (0.005, 0.018, low - 0.004), HOME),
            (1.5, st(lean=3, side_lean=-2.5, head_turn=20, elbow=base.elbow[1] - 5), (0.0, 0.022, low), HOME),
            (2.4, st(lean=5, side_lean=2, head_turn=-18, twist=base.twist - 4, shoulder=base.shoulder[1] + 3), (0.0, -0.020, low - 0.006), HOME),
            (3.0, st(lean=3, side_lean=2, head_turn=-12, wrist=base.wrist[1] + 8), (0.0, -0.016, low), HOME),
            (3.6, home, (0, 0.0, low), HOME)]
    shield = dict(shoulder=[base.shoulder[0] + 14, 0], shoulder_out=[base.shoulder_out[0] - 4, 0])
    aside = dict(shoulder=[base.shoulder[0] - 16, 0], shoulder_out=[base.shoulder_out[0] + 14, 0])

    def cut(left, sh, out, el, wr, tw, **kw):
        return st(shoulder=[left['shoulder'][0], sh], shoulder_out=[left['shoulder_out'][0], out], elbow=el, wrist=wr, arm_twist=tw, **kw)
    blow = [(0.0, home, (0, 0, low), HOME),
            (0.24, cut(shield, 148, 34, 105, 30, -14, lean=-7, twist=-34, hip_twist=-14, side_lean=4, nod=6, head_turn=26, clav=8), (-0.05, -0.02, -0.012),
             ((0.09, W, 0.0, -8), HOME[1])),
            (0.32, cut(shield, 146, 26, 70, 28, -8, lean=2, twist=-14, hip_twist=2, side_lean=0, nod=4, head_turn=12, clav=9), (0.05, 0, -0.030), ((0.22, W, 0.02, -6), (-0.10, -W, 0, 14))),
            (0.41, cut(aside, 84, 14, 12, -14, 0, lean=18, twist=20, hip_twist=12, side_lean=-3, nod=-10, head_turn=-14, clav=4), (0.10, 0.01, -0.060), STEP),
            (0.51, cut(aside, 58, 6, 16, -20, 6, lean=24, twist=30, hip_twist=15, side_lean=-4, nod=-16, head_turn=-20), (0.12, 0.012, -0.075), STEP),
            (0.60, cut(aside, 55, 7, 22, -22, 6, lean=23, twist=28, hip_twist=14, side_lean=-3, nod=-15, head_turn=-18), (0.11, 0.01, -0.070), STEP),
            (0.95, home, (0, 0, low), HOME)]
    I, A = stroke(idle, L, loop=True), stroke(blow, L)
    return [('idle', 3.6, True, 0.0, -1.0, I),
            ('walk', walk.period, True, walk.stride, -1.0, lambda t: swing(base, L, walk, t / walk.period, marching)),
            ('run', run.period, True, run.stride, -1.0, lambda t: swing(base, L, run, t / run.period, running)),
            ('attack', 0.95, False, 0.0, 0.41, A)]


def man(unit):
    """What he does, for a unit made here; None: his sheet's poses are all there is."""
    if unit != 'dwarves':
        return None, None
    from . import people
    B = human.Body(1.35, 1.45, legs=0.62, head=1.22)      # as roster2.dwarves
    return B, axeman(B, people.stance(people.Kit('axe', shield='round', heavy=1.3)))
