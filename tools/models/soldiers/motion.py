"""How a body moves: every frame of a clip solved on its own, from what the body is doing, not blended between a few poses.

A clip is a function of time giving a pose (poses.py's space and keys, fit.Fit.pose's to solve), so hands stay on the haft they
hold and feet on the ground they stand on in every frame. Two kinds are made here:

    stride(...)   a walk or a run by the body's mechanics: heel, flat, ball and toe; the hips turning with the leg that goes
                  forward, dropping on the side that has no leg under it and swaying over the side that has; the shoulders
                  turning against them; the arms swung from the shoulder, elbow and hand late. A Gait has the amounts.
    keyed(...)    a stroke or a breath: key poses as before, but each channel (hips, chest, hand, blade...) a smooth curve
                  through its keys that does not stop at each, and the channels not together: the hips lead, the chest
                  follows, then the hand, and the blade comes last ("lead": seconds each is early).

A foot is (x, y, toe yaw, lift, pitch): pitch in degrees, + the heel raised with the ball on the ground, - the toes raised."""
import math
from dataclasses import dataclass, replace

import numpy as np
from mathutils import Matrix, Quaternion, Vector
from scipy.interpolate import PchipInterpolator

from keyer import lean

MAN_SHOULDER = Vector((0.0, 0.19, 0.46))
UPPER, FORE = 0.30, 0.25
SIDES = (('Left', 1.0), ('Right', -1.0))
HAND = {'Left': 'shield', 'Right': 'sword'}
TAU = 2 * math.pi


# ------------------------------------------------------------------------------------------------------------ strides
@dataclass
class Gait:
    period: float = 0.95      # seconds of a stride (two steps)
    stride: float = 1.45      # metres it covers, for a man whose hips stand at 1.04
    duty: float = 0.62        # of it each foot is on the ground
    wide: float = 0.095       # each foot from the middle line
    toe: float = 7
    lift: float = 0.055
    strike: float = 17        # degrees the toes are up as the heel lands
    push: float = 40          # and the heel is up as the toe leaves
    high: float = 1.0         # the hips' height
    bob: float = 0.016
    stamp: float = 0.0        # how far he sinks at once as his weight lands
    ahead: float = 0.0        # the hips ahead of the feet
    sway: float = 0.022
    turn: float = 7           # the hips' turn, their drop
    drop: float = 4
    pitch: float = 3          # the hips' lean, the chest's, the head's
    chest: float = 6
    head: float = 0
    nod: float = 1.5
    counter: float = 7        # the shoulders' turn against the hips, and their roll over the leg that bears him
    roll: float = 2.5
    facing: float = 0         # a turn the whole trunk keeps (a weapon side held back)
    arm: float = 22           # an arm's swing from the shoulder, where it hangs
    hang: float = 2
    elbow: float = 18
    bend: float = 14          # the elbow's own swing
    out: float = 9            # degrees it hangs out from his side
    late: float = 0.05        # of a stride the arms are behind the legs


def hermite(a, b, ma, mb, u):
    return (2 * u ** 3 - 3 * u * u + 1) * a + (u ** 3 - 2 * u * u + u) * ma + (3 * u * u - 2 * u ** 3) * b + (u ** 3 - u * u) * mb


def smooth(u):
    u = min(1.0, max(0.0, u))
    return u * u * (3 - 2 * u)


def foot(g, ph):
    """(x, lift, pitch) of a foot that lands at ph 0."""
    ph %= 1.0
    travel = g.stride * g.duty
    front, back = travel * 0.5 + g.ahead, -travel * 0.5 + g.ahead
    if ph < g.duty:
        s = ph / g.duty
        pitch = -g.strike * (1 - smooth(s / 0.16)) + g.push * max(0.0, (s - 0.52) / 0.48) ** 1.7
        return front + (back - front) * s, 0.0, pitch
    u = (ph - g.duty) / (1 - g.duty)
    m = -g.stride * (1 - g.duty)
    x = hermite(back, front, m * 0.8, m * 0.55, u)
    # The heel goes on up as the knee comes through, then the foot hangs level and the toes come up to land.
    pitch = g.push * (1 - smooth(u / 0.62)) + 0.25 * g.push * math.sin(math.pi * min(1.0, u / 0.5)) - g.strike * smooth((u - 0.5) / 0.5)
    raise_ = g.lift * (u ** 0.8 * (1 - u) ** 1.3) / 0.332
    return x, raise_, pitch


def arm(theta, elbow, out, sgn):
    """A hanging arm: the wrist and the elbow from the shoulder. theta: swung forward; elbow: bent; out: from his side; degrees."""
    t, e, o = (math.radians(v) for v in (theta, theta + elbow, out))
    up = Vector((math.sin(t) * math.cos(o), sgn * math.sin(o), -math.cos(t) * math.cos(o)))
    fore = Vector((math.sin(e), sgn * math.sin(o) * 0.15, -math.cos(e)))
    fore.normalize()
    el = up * UPPER
    return el + fore * FORE, el + Vector((-0.05, sgn * 0.04, -0.02)), fore


def trunk(g, ph):
    """The hips and trunk through a stride: the left foot lands at ph 0, the right at a half."""
    c = lambda late=0.0: math.cos(TAU * (ph - late))
    s = lambda late=0.0: math.sin(TAU * (ph - late))
    two = lambda at: math.cos(2 * TAU * (ph - at))
    running = g.duty < 0.5
    low = g.duty * 0.5 if running else 0.06     # a runner is lowest in the middle of a footfall, a walker as his heel lands
    z = g.high - g.bob * two(low)
    after = (ph % 0.5) / 0.5
    z -= g.stamp * math.exp(-((after - 0.14) / 0.09) ** 2)
    f = g.facing
    return dict(hips=(0.0, g.sway * s(0.03), z),
                hips_rot=lean(pitch=g.pitch, turn=f - g.turn * c(), roll=-g.drop * s(0.02)),
                chest=lean(pitch=g.chest + g.nod * two(low + 0.05), turn=f * 0.6 + g.counter * c(0.03), roll=g.roll * s(0.05)),
                head=lean(pitch=g.head - 0.5 * g.nod * two(low + 0.09), turn=0.12 * g.counter * c(0.06), roll=-0.35 * g.roll * s(0.07)))


def stride(g, ph, base=None, hang=('Left', 'Right')):
    """The pose at ph (0 .. 1) of a stride: the legs and trunk, and whichever arms hang free."""
    p = dict(base or {})
    p.update(trunk(g, ph))
    p['feet'] = {}
    for side, sgn in SIDES:
        x, up, pitch = foot(g, ph - (0.0 if side == 'Left' else 0.5))
        p['feet'][side] = (x, sgn * g.wide, sgn * g.toe, up, pitch)
        # An arm goes with the other leg.
        way = -sgn * math.cos(TAU * (ph - g.late))
        late = -sgn * math.cos(TAU * (ph - g.late - 0.07))
        p[side + '_shrug'] = p.get(side + '_shrug', 0) + 0.28 * g.arm * way
        if side in hang:
            wrist, elbow, _ = arm(g.hang + g.arm * way, g.elbow + g.bend * (0.5 + 0.5 * late), g.out, sgn)
            p[HAND[side] + '_off'], p[HAND[side] + '_el_off'] = wrist, elbow
    p['reach'] = True
    return p


def carried(p, side, off, elbow, blade=None, edge=(0, 0, -1)):
    """A hand held to the chest: off and elbow from the shoulder in the chest's own frame, and the blade with it."""
    q = p['chest']
    p[HAND[side] + '_off'], p[HAND[side] + '_el_off'] = q @ Vector(off), q @ Vector(elbow)
    if blade is not None:
        p['blade'], p['edge'] = q @ Vector(blade), q @ Vector(edge)
    return p


# ----------------------------------------------------------------------------------------------------- keys and curves
LEAD = {"hips": 0.045, "chest": 0.02, "arm": 0.0, "blade": -0.02, "head": 0.03, "free": -0.02}


def shoulder(p, sgn):
    q = p.get('hips_rot', lean()).slerp(p.get('chest', lean()), 0.6)
    return Vector(p['hips']) + q @ Vector((MAN_SHOULDER.x, sgn * MAN_SHOULDER.y, MAN_SHOULDER.z))


def blade_frame(b, e):
    b = Vector(b).normalized()
    e = Vector(e)
    e = e - b * b.dot(e)
    if e.length < 1e-4:
        e = b.orthogonal()
    e.normalize()
    return Matrix((b, e, b.cross(e))).transposed().to_quaternion()


def channels(p):
    """A pose as numbers that may be run through curves: group -> name -> values."""
    out = {'hips': {'hips': list(p['hips']), 'hips_rot': list(p.get('hips_rot', lean()))},
           'chest': {'chest': list(p.get('chest', lean()))}, 'head': {'head': list(p.get('head', p.get('chest', lean())))}, 'arm': {}, 'blade': {}, 'free': {}}
    for side, sgn in SIDES:
        n = HAND[side]
        sh = shoulder(p, sgn)
        off = Vector(p[n + '_off']) if n + '_off' in p else Vector(p[n + '_hand']) - sh
        el = Vector(p[n + '_el_off']) if n + '_el_off' in p else Vector(p[n + '_elbow']) - sh
        group = out['arm' if side == 'Right' else 'free']
        group[n + '_dir'], group[n + '_len'], group[n + '_el_off'] = list(off.normalized()), [off.length], list(el)
        out['chest'][side + '_girdle'] = [p.get(side + '_shrug', 0.0), p.get(side + '_lift', 0.0)]
        ft = list(p['feet'][side])
        out['hips'][side + '_foot'] = ft + [0.0] * (5 - len(ft))
        out['arm'][side + '_fist'] = [p.get('fist', {}).get(side, 0.0)]
    if 'blade' in p:
        out['blade']['frame'] = list(blade_frame(p['blade'], p.get('edge', (0, 0, -1))))
    if 'shield_face' in p:
        out['free']['shield_face'] = list(Vector(p['shield_face']).normalized())
    out['arm']['two_hands'] = [p.get('two_hands') or 0.0, 0.0 if p.get('two_hands') is None else 1.0]     # where the other hand is, and whether
    return out


TURNS = ('hips_rot', 'chest', 'head', 'frame')


def keyed(keys, poses, loop=False, lead=None):
    """keys: [(seconds, pose's name)]. A function of time giving the pose there."""
    lead = dict(LEAD, **(lead or {}))
    T = keys[-1][0]
    ks = [(t, channels(poses[n])) for t, n in keys]
    if loop:                                      # round again on either side: the curves meet where the clip does
        ks = [(t - T, c) for t, c in ks[:-1]] + ks[:-1] + [(t + T, c) for t, c in ks]
    held = [c['arm']['two_hands'] for _, c in ks]
    for i, h in enumerate(held):                  # a hand on its way to the haft goes to where it will take hold
        if not h[1]:
            h[0] = next((held[j % len(held)][0] for k in range(1, len(held)) for j in (i + k, i - k) if 0 <= j < len(held) and held[j][1]), 0.0)
    at = np.array([t for t, _ in ks])
    curves = {}
    for group, names in ks[0][1].items():
        for n in names:
            v = np.array([c[group][n] for _, c in ks], float)
            if n in TURNS:
                for i in range(1, len(v)):
                    if v[i] @ v[i - 1] < 0:
                        v[i] = -v[i]
            curves[n] = (group, PchipInterpolator(at, v, axis=0))
    late = lead.get('late', 1.0)

    def pose(t):
        got = {}
        for n, (group, f) in curves.items():
            u = t + lead[group] * late
            got[n] = f(min(max(u, at[0]), at[-1]) if loop else min(max(u, 0.0), T))
        p = dict(hips=tuple(got['hips']), feet={}, fist={}, reach=True)
        for n in ('hips_rot', 'chest', 'head'):
            p[n] = Quaternion(got[n]).normalized()
        for side, _ in SIDES:
            h = HAND[side]
            p[h + '_off'] = Vector(got[h + '_dir']).normalized() * float(got[h + '_len'][0])
            p[h + '_el_off'] = Vector(got[h + '_el_off'])
            p[side + '_shrug'], p[side + '_lift'] = (float(x) for x in got[side + '_girdle'])
            p['feet'][side] = tuple(float(x) for x in got[side + '_foot'])
            p['fist'][side] = float(got[side + '_fist'][0])
        if 'frame' in got:
            m = Quaternion(got['frame']).normalized().to_matrix()
            p['blade'], p['edge'] = m.col[0].copy(), m.col[1].copy()
        if 'shield_face' in got:
            p['shield_face'] = Vector(got['shield_face'])
        if got['two_hands'][1] > 0.02:
            p['two_hands'], p['two_grip'] = (float(x) for x in got['two_hands'])
        return p
    return pose


def bake(rig, fit, name, fn, seconds, fps, loop):
    """The clip's action: every frame solved. Says how true the weapon is held: the most degrees its line is off what the
    clip asked (a wrist has its limits) and the most centimetres the second hand is off the haft."""
    import bpy
    arm_ob = rig.arm
    ad = arm_ob.animation_data or arm_ob.animation_data_create()
    ad.action = None
    last = max(1, int(round(seconds * fps)))
    n = last if loop else last + 1
    poses = [dict(fn(f * seconds / last)) for f in range(n)]
    # How far the hips must come down for the legs to reach, eased: the limit comes and goes with each foot, hips do not.
    down = np.array([fit.short(p) if p.pop('reach', False) else 0.0 for p in poses])
    if down.max() > 0:
        k = max(1.0, 0.055 * last if loop else 1.6)
        w = np.exp(-0.5 * (np.arange(-12, 13) / k) ** 2)
        w /= w.sum()
        soft = np.array([sum(down[(i + j) % n if loop else min(n - 1, max(0, i + j))] * w[j + 12] for j in range(-12, 13)) for i in range(n)])
        for p, d in zip(poses, soft):
            h = p['hips']
            p['hips'] = (h[0], h[1], h[2] - d / fit.S)
    off, loose, snaps = (0.0, 0), (0.0, 0), []
    for f, p in enumerate(poses):
        snaps.append(fit.pose(p)[0])
        if rig.sword is not None and 'blade' in p:
            line = rig.rot('RightHand') @ rig.blade_local
            off = max(off, (math.degrees(line.angle(Vector(p['blade']))), f))
            if p.get('two_grip', 1.0) > 0.98 and p.get('two_hands') is not None:
                d = rig.fist('Left') - rig.fist('Right')
                loose = max(loose, (100 * (d - line * d.dot(line)).length, f))
    if loop:
        snaps.append(snaps[0])
    print('  %-10s hips let down %.0f cm, blade off by %.0f deg at %d, second hand off by %.0f cm at %d' % ((name, 100 * down.max()) + off + loose), flush=True)
    act = bpy.data.actions.new(name)
    act.use_fake_user = True
    ad.action = act
    prev = {}
    for f, snap in enumerate(snaps):
        for pb in rig.P:
            loc, q = snap[pb.name]
            q = q.copy()
            if pb.name in prev and prev[pb.name].dot(q) < 0:
                q = -q
            prev[pb.name] = q
            pb.location, pb.rotation_quaternion = loc, q
            pb.keyframe_insert('location', frame=f + 1)
            pb.keyframe_insert('rotation_quaternion', frame=f + 1)
    return act


def soften(turns, frames, loop, most, wide=3, sigma=2.2):
    """What single frames ask for ({frame: a rotation vector}) spread into one smooth movement: the largest asked within a few
    frames, blurred. A weapon eased out of a thigh through a stride, not flicked out of it for a frame."""
    n = len(frames) - (1 if loop else 0)
    V = np.zeros((n, 3))
    for i in range(n):
        v = turns.get(frames[i])
        if v is not None:
            V[i] = v
    at = (lambda i: i % n) if loop else (lambda i: min(n - 1, max(0, i)))
    L = np.linalg.norm(V, axis=1)
    big = np.array([V[max((at(i + k) for k in range(-wide, wide + 1)), key=lambda j: L[j])] for i in range(n)])
    w = np.exp(-0.5 * (np.arange(-6, 7) / sigma) ** 2)
    w /= w.sum()
    out = {}
    for i in range(n):
        v = sum(big[at(i + k)] * w[k + 6] for k in range(-6, 7))
        size = float(np.linalg.norm(v))
        if size > most:
            v = v * (most / size)
        if size > 1e-4:
            out[frames[i]] = Vector(v)
    if loop and frames[0] in out:
        out[frames[-1]] = out[frames[0]]
    return out


__all__ = ['Gait', 'stride', 'carried', 'keyed', 'bake', 'soften', 'replace', 'trunk', 'arm', 'foot']
