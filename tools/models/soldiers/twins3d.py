"""The twins (tools/models/creatures/twins.py builds them): how they move, worked out by rule, and the two written as the soldiers are
(export3d.py). They never fight and never fall: they stand in the cold, sit huddled, get up, walk, run, see who has come, and rejoice.

    $BPY -I tools/models/soldiers/twins3d.py girl|boy [--out game/web/models]      -> OUT/twin_girl.bin, twin_girl.webp (or _boy)

Legs and arms are set by where the feet and hands are to be; skirts, cloak and plaits are chains of bones, let hang and swung by a small
simulation of cloth, which the legs push before them.
"""
import math
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
WHO = sys.argv[1] if len(sys.argv) > 1 else 'girl'
sys.path[:0] = [HERE, os.path.join(HERE, '..', 'creatures')]
import bpy  # noqa: E402
import numpy as np  # noqa: E402

import twins as T  # noqa: E402
from bear import nrm  # noqa: E402

A, two = T.A, 2 * math.pi
RATE = 24.0
BONES = T.bones()
HEAD = {n: A(*h) for n, h, _, _ in BONES}
UP = {n: u for n, _, _, u in BONES}
CHAINS = {c: np.array(p) for c, p in T.chains().items()}
BODY = [n for n in HEAD if '_' not in n]
SIDES = (('Left', 1), ('Right', -1))


def ease(t):
    t = min(1.0, max(0.0, t))
    return t * t * (3 - 2 * t)


def rot(axis, deg):
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
    return {'X': A([1, 0, 0], [0, c, -s], [0, s, c]), 'Y': A([c, 0, s], [0, 1, 0], [-s, 0, c]), 'Z': A([c, -s, 0], [s, c, 0], [0, 0, 1])}[axis]


def lean(pitch=0, roll=0, yaw=0):
    """Forward, to his left, and turned to his left."""
    return rot('Z', yaw) @ rot('Y', pitch) @ rot('X', -roll)


class M:
    """A turn and a move, model space to model space."""

    def __init__(self, r=np.eye(3), t=np.zeros(3)):
        self.r, self.t = r, t

    def __matmul__(self, o):
        return M(self.r @ o.r, self.r @ o.t + self.t) if isinstance(o, M) else self.r @ np.asarray(o, float) + self.t


def at(joint, r, to=None):
    """r about a joint of the model at rest, which goes to `to`."""
    return M(r, (joint if to is None else to) - r @ joint)


def frame(d, p):
    d = nrm(np.asarray(d, float))
    p = np.asarray(p, float)
    p = nrm(p - d * (p @ d))
    return np.stack([d, p, np.cross(d, p)], 1)


def hinged(upper, lower, pole):
    """The lower half of a limb as the upper one's hinge lets it turn."""
    return frame(lower, np.cross(nrm(np.cross(upper, pole)), lower))


def bend(a, c, l1, l2, pole):
    """Where the joint between is: a limb from a toward c, bent toward pole."""
    d = c - a
    L = np.linalg.norm(d)
    far = (l1 + l2) * 0.9985
    if L > far:
        c, L = a + d * far / L, far
    d = nrm(c - a)
    x = (l1 * l1 - l2 * l2 + L * L) / (2 * L)
    p = pole - d * (pole @ d)
    return a + d * x + nrm(p) * math.sqrt(max(l1 * l1 - x * x, 0)), c


# ------------------------------------------------------------------------------------------------------------------- a pose
def arm(s, fwd=0, out=8, elbow=14, across=0):
    """A hanging or swinging arm: where its hand is (in the chest's own space, at rest) and where its elbow points."""
    side = rot('X', s * out) @ rot('Z', -s * across)
    u = side @ rot('Y', -fwd) @ A(0, 0, -1)
    f = side @ rot('Y', -fwd - elbow) @ A(0, 0, -1)
    a = A(*T.SHOULDER) * [1, s, 1]
    l1, l2 = np.linalg.norm(T.ELBOW - T.SHOULDER), np.linalg.norm(T.WRIST - T.ELBOW)
    return a + u * l1 + f * l2, side @ rot('Y', -fwd) @ A(-1, 0, 0)


def base(**more):
    p = dict(hips=A(0, 0, -0.004), hrot=A(0, 0, 0), chest=A(3, 0, 0), head=A(0, 0, 0), shrug=A(0, 0), brow=A(0, 0), lip=0.0, lid=0.0, curl=A(22, 22), thumb=A(8, 8), held=A(0, 0))
    for i, (n, s) in enumerate(SIDES):
        p['foot' + n] = A(T.ANKLE[0], s * 0.072, T.ANKLE[2], 0, s * 9)      # the ankle; toes down, turned out to his left
        p['hand' + n], p['elbow' + n] = arm(s)
        p['world' + n] = A(0, 0, 0)
        p['wrist' + n] = A(0, 0, 0)                                          # bent toward the palm, toward the thumb, turned
        p['knee' + n] = A(1, s * 0.12, 0)
    p.update(more)
    return p


def mix(a, b, t):
    return {k: a[k] + (b[k] - a[k]) * t for k in a}


def keyed(keys):
    """Through poses at their moments (0 to 1), easing into and out of each."""
    def fn(u):
        for (a, p), (b, q) in zip(keys, keys[1:]):
            if u <= b:
                return mix(p, q, ease((u - a) / (b - a)))
        return dict(keys[-1][1])
    return fn


def stand(p):
    """Every bone of the body but what hangs."""
    G = {}
    h = HEAD['Hips']
    G['Hips'] = at(h, lean(*p['hrot']), h + p['hips'])

    def under(n, r):
        G[n] = G[UP[n]] @ at(HEAD[n], r)
    for n, k in (('Spine', 0.30), ('Spine1', 0.35), ('Spine2', 0.35)):
        under(n, lean(*(p['chest'] * k)))
    under('Neck', lean(*(p['head'] * 0.40)))
    under('Head', lean(*(p['head'] * 0.60)))
    for i, (n, s) in enumerate(SIDES):
        under(n + 'Shoulder', rot('X', s * p['shrug'][i]))
        flip = A(1, s, 1)
        # The arm.
        a = G[n + 'Shoulder'] @ HEAD[n + 'Arm']
        c = G['Spine2'] @ p['hand' + n]
        c = c + (p['world' + n] - c) * p['held'][i]
        pole = G['Spine2'].r @ p['elbow' + n]
        e0, w0 = HEAD[n + 'ForeArm'], HEAD[n + 'Hand']
        e, c = bend(a, c, np.linalg.norm(e0 - HEAD[n + 'Arm']), np.linalg.norm(w0 - e0), pole)
        back = A(-1, 0, 0)
        G[n + 'Arm'] = at(HEAD[n + 'Arm'], frame(e - a, pole) @ frame(e0 - HEAD[n + 'Arm'], back).T, a)
        G[n + 'ForeArm'] = at(e0, hinged(e - a, c - e, pole) @ hinged(e0 - HEAD[n + 'Arm'], w0 - e0, back).T, e)
        along, palm, fore = T.ALONG * flip, T.PALM * flip, T.FORE * flip

        def turned(deg, axis):
            k = np.cross(np.eye(3), axis)
            r = math.radians(deg)
            return np.eye(3) + math.sin(r) * k.T * -1 + (1 - math.cos(r)) * (k @ k)
        # (turned: about an axis, so that a positive angle takes `along` toward `palm` about cross(along, palm))
        shut = np.cross(along, palm)
        w = p['wrist' + n]
        G[n + 'Hand'] = G[n + 'ForeArm'] @ at(w0, turned(w[2] * s, along) @ turned(w[0], shut) @ turned(w[1], np.cross(along, fore)))
        under(n + 'HandMiddle1', turned(p['curl'][i], shut))
        under(n + 'HandMiddle2', turned(p['curl'][i] * 1.15, shut))
        under(n + 'HandThumb1', turned(p['thumb'][i], shut))
        # The leg.
        f = p['foot' + n]
        a = G['Hips'] @ HEAD[n + 'UpLeg']
        k0, n0 = HEAD[n + 'Leg'], HEAD[n + 'Foot']
        pole = rot('Z', 0.5 * p['hrot'][2]) @ p['knee' + n]
        k, c = bend(a, f[:3], np.linalg.norm(k0 - HEAD[n + 'UpLeg']), np.linalg.norm(n0 - k0), pole)
        fwd = A(1, 0, 0)
        G[n + 'UpLeg'] = at(HEAD[n + 'UpLeg'], frame(k - a, pole) @ frame(k0 - HEAD[n + 'UpLeg'], fwd).T, a)
        G[n + 'Leg'] = at(k0, hinged(k - a, c - k, pole) @ hinged(k0 - HEAD[n + 'UpLeg'], n0 - k0, fwd).T, k)
        G[n + 'Foot'] = at(n0, rot('Z', f[4]) @ rot('Y', f[3]), c)
        under(n + 'ToeBase', rot('Y', -max(0, f[3]) * 0.75))
        # The face.
        H = G['Head']
        G['Brow' + n] = H @ M(np.eye(3), A(0, 0, p['brow'][0]) + (A(0, 0, 0)))
        G['Lip' + n] = H @ M(np.eye(3), A(-0.35 * abs(p['lip']), s * 0.6 * max(p['lip'], 0), p['lip']))
        G['Lid' + n] = H @ at(HEAD['Lid' + n], rot('Y', 46 * p['lid']))
    return G


# --------------------------------------------------------------------------------------------------------------------- cloth
SKIRTS = [c for c in CHAINS if c.startswith('Skirt')]
CLOAKS = [c for c in CHAINS if c.startswith('Cloak')]
PLAITS = [c for c in CHAINS if c.startswith('Plait')]


class Cloth:
    """All that hangs: each chain's top goes with the body, the rest is let hang, kept to its length, and kept out of him."""

    def __init__(self):
        self.P = {}
        self.was = {}

    def tops(self, G, c):
        return G['Hips' if c in SKIRTS else 'Spine2' if c in CLOAKS else 'Head']

    def solids(self, G):
        J = lambda n: G[n] @ HEAD[n]  # noqa: E731
        legs, trunk = [], []
        for n, _ in SIDES:
            h, k, a = J(n + 'UpLeg'), J(n + 'Leg'), J(n + 'Foot')
            legs += [(h, k, 0.060, 0.056), (k, a, 0.054, 0.058), (a, G[n + 'Foot'] @ (HEAD[n + 'ToeBase'] + A(0.02, 0, 0.015)), 0.050, 0.045)]
        low, top = G['Hips'] @ A(-0.005, 0, 0.66), G['Spine2'] @ A(-0.005, 0, 0.95)
        trunk = [(low, top, 0.118, 0.112)]
        arms = []
        for n, _ in SIDES:
            arms += [(J(n + 'Arm'), J(n + 'ForeArm'), 0.052, 0.050), (J(n + 'ForeArm'), J(n + 'Hand'), 0.050, 0.046)]
        chest = [(G['Spine1'] @ A(0.0, s * 0.045, 0.80), G['Spine2'] @ A(-0.012, s * 0.045, 1.0), 0.118, 0.092) for s in (1, -1)]
        return legs, trunk, arms, chest

    def lap(self, G, rest, want):
        """Where a skirt lies when the thighs are up, as one sits: along the legs, over the knees and down; and how far that holds."""
        out = nrm((rest[:, 1] - [0.0, 0, rest[0, 1, 2]]) * [1, 1, 0])
        lies, up = [], 0
        for n, s in SIDES:
            h, k, a = G[n + 'UpLeg'] @ HEAD[n + 'UpLeg'], G[n + 'Leg'] @ HEAD[n + 'Leg'], G[n + 'Foot'] @ HEAD[n + 'Foot']
            L1, L2 = np.linalg.norm(k - h), np.linalg.norm(a - k)
            d1, d2 = (k - h) / L1, (a - k) / L2
            up += 0.5 * ease(((1 - d1 @ (G['Hips'].r @ A(0, 0, -1))) - 0.30) / 0.45)
            f1, f2, q = G[n + 'UpLeg'].r @ A(1, 0, 0), G[n + 'Leg'].r @ A(1, 0, 0), G[n + 'UpLeg'].r @ A(0, 1, 0)
            at_ = np.zeros_like(want)
            for j in range(rest.shape[1]):
                # (A little of its length goes in rounding the knee.)
                t = (rest[0, 0, 2] - rest[0, j, 2]) * 1.0 + 0.05 - 0.05 * ease(j / 3)
                b = ease((t - L1 + 0.06) / 0.12)
                f = nrm((1 - b) * f1 + b * f2)
                spot = h + d1 * min(t, L1) + d2 * max(0.0, t - L1)
                at_[:, j] = spot + np.maximum(out[:, :1], -0.25) * f * (0.078 + 0.035 * 4 * b * (1 - b)) + out[:, 1:2] * q * 0.085
            lies.append(at_)
        side = np.clip(0.5 + out[:, 1] / 0.9, 0, 1)[:, None, None]
        front = np.clip((out[:, 0] + 0.35) / 0.5, 0, 1)[:, None, None]
        k = up * front
        lie = side * lies[0] + (1 - side) * lies[1]
        # (The middle one, between the knees, sinks a little.)
        return want * (1 - k) + lie * k, 9.0 + 70.0 * k

    def over_legs(self, G, new, rest, much):
        """Skirts lie over the legs, never under or between: what hangs before him stays before each leg, whichever way that leg now
        points, and what hangs beside or behind him beside or behind it; the lengths between the joints too."""
        out = rest[:, 1] - [0.0, 0, rest[0, 1, 2]]
        out = nrm(out * [1, 1, 0])
        for n, s in SIDES:
            for a, b, r0, r1, t0, t1 in ((n + 'UpLeg', n + 'Leg', 0.066, 0.070, 0.05, 1.12), (n + 'Leg', n + 'Foot', 0.068, 0.070, -0.12, 1.15)):
                A_, B_ = G[a] @ HEAD[a], G[a] @ HEAD[b]
                d = B_ - A_
                L = np.linalg.norm(d)
                d = d / L
                f, q = G[a].r @ A(1, 0, 0), G[a].r @ A(0, 1, 0)
                o = out[:, :1] * f + out[:, 1:2] * q
                o = nrm(o - (o @ d)[:, None] * d)
                mine = out[:, 0] > 0.35                                 # (before him: of both legs; else of the leg on that side)
                mine = mine | (out[:, 1] * s > 0.1) | (out[:, 0] < -0.8)
                for k in range(new.shape[1] - 1):
                    for w in (0.33, 0.67, 1.0):
                        x = new[:, k] * (1 - w) + new[:, k + 1] * w
                        t = (x - A_) @ d / L
                        # (Beside a leg it is only kept from it; before it, it is kept before it.)
                        near = np.clip(1.25 - 2.2 * np.abs(((x - A_) - ((x - A_) @ d)[:, None] * d) @ q) / 0.16, 0.0, 1)
                        lack = (r0 + (r1 - r0) * np.clip(t, 0, 1)) * (0.55 + 0.45 * near) - ((x - A_) * o).sum(1)
                        go = np.where(mine & (t > t0) & (t < t1) & (lack > 0), np.minimum(lack, 0.03), 0)[:, None] * o * much
                        if k == 0:
                            new[:, 1] += go * min(1.0, w * 1.3)
                        else:
                            e = w * w + (1 - w) * (1 - w)
                            new[:, k] += go * (1 - w) / e
                            new[:, k + 1] += go * w / e

    def step(self, G, dt, wind):
        """One small step of time; the body is already where it is to be."""
        legs, trunk, arms, chest = self.solids(G)
        for group, closed, hold, solid, stretch in ((SKIRTS, True, 9.0, [], 1.10), (CLOAKS, False, 5.0, trunk + legs + arms, 1.12), (PLAITS, None, 16.0, chest + arms, 1)):
            if not group:
                continue
            rest = np.stack([CHAINS[c] for c in group])                     # chain, point
            top = self.tops(G, group[0])
            want = (rest @ top.r.T) + top.t
            # (Cloth hangs down whatever its top leans: what it is drawn back to is his own shape, but half upright.)
            level = want[:, :1] + (rest - rest[:, :1]) @ rot('Z', math.degrees(math.atan2(top.r[1, 0], top.r[0, 0]))).T
            want = np.concatenate([want[:, :1], 0.35 * want[:, 1:] + 0.65 * level[:, 1:]], 1)
            key = group[0]
            if key not in self.P:
                self.P[key], self.was[key] = want.copy(), want.copy()
            if closed:
                want[:, 1:], hold = (lambda w, h: (w[:, 1:], h))(*self.lap(G, rest, want))
            if closed is None:                                              # (huddled, her plaits lie on her breast)
                k = min(1.0, sum(ease((1 - nrm(G[n + 'Leg'] @ HEAD[n + 'Leg'] - G[n + 'UpLeg'] @ HEAD[n + 'UpLeg']) @ (G['Hips'].r @ A(0, 0, -1)) - 0.5) / 0.45) for n, _ in SIDES) / 2)
                lain = (rest @ G['Spine2'].r.T) + G['Spine2'].t
                to = k * np.clip(np.arange(rest.shape[1]) / 2, 0, 1)[None, :, None]
                want, hold = want * (1 - to) + lain * to, 16.0 + 90.0 * k
                solid = chest + arms if k < 0.3 else []
            P, was = self.P[key], self.was[key]
            v = (P - was) / dt
            v += (A(wind, 0, 0) - v) * min(1, 2.6 * dt) + A(0, 0, -6.0) * dt
            speed = np.linalg.norm(v, axis=2, keepdims=True)
            v *= np.minimum(1, 5.0 / np.maximum(speed, 1e-6))
            new = P + v * dt
            new += (want - new) * np.minimum(1, hold * dt)
            new[:, 0] = want[:, 0]
            long = np.linalg.norm(rest[:, 1:] - rest[:, :-1], axis=2)
            n = len(group)
            for it in range(5):
                for a, b, r0, r1 in solid:
                    ab = b - a
                    q = new[:, 1:] - a
                    t = np.clip((q @ ab) / max(ab @ ab, 1e-9), 0, 1)[..., None]
                    off = q - t * ab
                    d = np.linalg.norm(off, axis=2, keepdims=True)
                    r = r0 + (r1 - r0) * t
                    # (Pushed out the way it hangs, never through to the other side.)
                    out = (want[:, 1:] - want[:, :1] * 0 - (top @ A(0, 0, 0.69)))
                    out[..., 2] = 0
                    way = nrm(off / np.maximum(d, 1e-6) + 0.55 * nrm(out + 1e-9))
                    new[:, 1:] += np.where(d < r, (r - d) * way, 0)
                if closed:
                    self.over_legs(G, new, rest, 1 - (hold[:, 0] - 9.0) / 70.0)      # (not where a lap holds it)
                if closed is not None:                                      # round him: no wider and no closer than cloth allows
                    i = np.arange(n if closed else n - 1)
                    j = (i + 1) % n
                    gap0 = np.linalg.norm(rest[j] - rest[i], axis=2)[:, 1:, None]
                    ab = new[j][:, 1:] - new[i][:, 1:]
                    gap = np.linalg.norm(ab, axis=2, keepdims=True)
                    fix = np.where(gap > gap0 * stretch, gap - gap0 * stretch, np.where(gap < gap0 * 0.45, gap - gap0 * 0.45, 0)) / np.maximum(gap, 1e-6) * ab * 0.5
                    np.add.at(new, (i, slice(1, None)), fix)
                    np.add.at(new, (j, slice(1, None)), -fix)
                new[:, 1:, 2] = np.maximum(new[:, 1:, 2], 0.016)
                for k in range(rest.shape[1] - 1):
                    ab = new[:, k + 1] - new[:, k]
                    L = np.linalg.norm(ab, axis=1, keepdims=True)
                    fix = ab * (1 - long[:, k:k + 1] / np.maximum(L, 1e-6))
                    if k == 0:
                        new[:, 1] -= fix
                    else:
                        new[:, k] += 0.5 * fix
                        new[:, k + 1] -= 0.5 * fix
            self.was[key], self.P[key] = P, new

    def bones(self, G):
        out = {}
        for group, closed in ((SKIRTS, True), (CLOAKS, False), (PLAITS, None)):
            if not group:
                continue
            rest, now = np.stack([CHAINS[c] for c in group]), self.P[group[0]]
            n = len(group)
            for i, c in enumerate(group):
                a, b = ((i - 1) % n, (i + 1) % n) if closed else (max(i - 1, 0), min(i + 1, n - 1))
                for k in range(rest.shape[1] - 1):
                    if closed is None:
                        t0, t1 = A(0, 1, 0), G['Spine2'].r @ A(0, 1, 0)
                    else:
                        m = min(k + 1, rest.shape[1] - 1)
                        t0 = (rest[b, k] - rest[a, k]) + (rest[b, m] - rest[a, m])
                        t1 = (now[b, k] - now[a, k]) + (now[b, m] - now[a, m])
                    r = frame(now[i, k + 1] - now[i, k], t1) @ frame(rest[i, k + 1] - rest[i, k], t0).T
                    out['%s_%d' % (c, k)] = at(rest[i, k], r, now[i, k])
        return out


def play(fn, seconds, loop, speed=0.0):
    """A clip's poses, every bone's matrix; what hangs has come to rest, or into the swing of it, before the first is taken."""
    n = round(seconds * RATE)
    sub = 10
    dt = 1 / (RATE * sub)
    cloth = Cloth()
    start, first = base(), fn(0.0)
    for k in range(int(1.4 * RATE * sub)):
        cloth.step(stand(mix(start, first, ease(k * dt / 1.0))), dt, -speed * ease(k * dt / 1.0))
    takes = []
    count = n if loop else n + 1
    for turn in range(3 if loop else 1):
        takes = []
        for i in range(count):
            G = stand(fn(i / n))
            if turn or i:
                for j in range(sub):
                    u = (i - 1 + (j + 1) / sub) / n
                    cloth.step(stand(fn(u % 1.0 if loop else u)), dt, -speed)
            takes.append((G, {k: v.copy() for k, v in cloth.P.items()}))
    if loop:                                        # (its last moments drawn to its first, lest it jump)
        for j in range(sub):
            cloth.step(stand(fn((n - 1 + (j + 1) / sub) / n % 1.0)), dt, -speed)
        for i in range(count):
            k = (i / count) ** 2
            for g in cloth.P:
                takes[i][1][g] += (takes[0][1][g] - cloth.P[g]) * k if i else 0
    out = []
    for G, P in takes:
        cloth.P = P
        out.append({**G, **cloth.bones(G)})
    return out


# --------------------------------------------------------------------------------------------------------------------- clips
def planted(x, y, yaw, pitch, s):
    """The ankle of a foot on the ground, up on its toes (pitch over 0) or its heel."""
    about = A(0.066 if pitch > 0 else -0.045, 0, 0.0)
    rest = A(T.ANKLE[0], 0, T.ANKLE[2])
    p = about + rot('Y', pitch) @ (rest - about)
    q = rot('Z', yaw) @ p
    return A(x + q[0], s * y + q[1], q[2], pitch, yaw)


def gait(seconds, stride, duty, lift, drop, bob, sway, turn, counter, pitch, swing, elbow, out, strike, push, width, carry=None):
    reach = stride * duty / 2

    def fn(u):
        p = base()
        for i, (n, s) in enumerate(SIDES):
            v = (u + 0.5 * i) % 1.0
            if v < duty:
                q = v / duty
                x = reach * (1 - 2 * q)
                deg = -strike * (1 - ease(q / 0.16)) + push * ease((q - 0.52) / 0.48) ** 1.3
                f = planted(x, width, s * 6, deg, s)
            else:
                q = (v - duty) / (1 - duty)
                # (It leaves and lands at the ground's own pace.)
                m = -2 * reach / duty * (1 - duty)
                h = 2 * q ** 3 - 3 * q ** 2 + 1, q ** 3 - 2 * q ** 2 + q, -2 * q ** 3 + 3 * q ** 2, q ** 3 - q ** 2
                x = h[0] * -reach + h[1] * m + h[2] * reach + h[3] * m
                deg = push * (1 - ease(q / 0.75)) + 14 * math.sin(math.pi * min(1, q / 0.5)) - strike * ease((q - 0.5) / 0.5)
                f = planted(x, width, s * 6, deg, s)
                f[2] += lift * math.sin(math.pi * q) ** 1.2 * (1.25 - 0.5 * q)
            p['foot' + n] = f
            way = -math.cos(two * (u + 0.5 * i - 0.03))
            p['hand' + n], p['elbow' + n] = arm(s, 4 + swing * way, out, elbow + 0.45 * swing * max(0, way), 6)
        mid = duty / 2 if duty > 0.5 else duty / 2 + 0.25            # a walker is highest over his foot; a runner in the air
        p['hips'] = A(0.012 if pitch > 8 else 0.0, sway * math.cos(two * (u - duty / 2)), -drop + bob * math.cos(2 * two * (u - mid)))
        c = math.cos(two * u)
        p['hrot'] = A(pitch * 0.4, 1.8 * math.cos(two * (u - duty / 2)), -turn * c)
        p['chest'] = A(pitch, -2.2 * math.cos(two * (u - duty / 2)), (turn + counter) * c)
        p['head'] = A(-pitch * 0.9 + 1.5 * math.cos(2 * two * u), 0, -counter * c)
        if carry:
            carry(p, u)
        return p
    return fn


def breath(p, t, deep=1.0):
    b = math.sin(t)
    p['chest'] = p['chest'] + A(-1.1 * b * deep, 0, 0)
    p['shrug'] = p['shrug'] + 1.6 * b * deep
    p['hips'] = p['hips'] + A(0, 0, 0.0015 * b)
    return p


def shiver(p, u, seconds, much):
    w = math.sin(two * round(seconds * 7) * u)
    p['chest'] = p['chest'] + A(0, 0.5 * w * much, 0.7 * w * much)
    p['shrug'] = p['shrug'] + 1.2 * w * much
    p['head'] = p['head'] + A(0, -0.4 * w * much, 0)
    return p


def blink(p, t, *at_):
    for a in at_:
        p['lid'] = max(p['lid'], max(0.0, 1 - abs(t - a) / 0.09))
    return p


def clips():
    girl = WHO == 'girl'
    # Her right hand holds the shawl to at her breast, her left arm is about herself; he has his hands to himself.
    if girl:
        HOLD = dict(handRight=A(0.158, -0.006, 0.880), elbowRight=A(-0.25, -0.75, -0.75), wristRight=A(28, 0, 10), handLeft=A(0.138, -0.040, 0.800), elbowLeft=A(-0.45, 0.85, -0.45), wristLeft=A(22, 0, 0),
                    curl=A(18, 62), thumb=A(6, 34), shrug=A(5, 6))
    else:
        HOLD = dict(handLeft=A(0.168, 0.030, 0.862), elbowLeft=A(-0.35, 0.80, -0.60), handRight=A(0.158, -0.026, 0.846), elbowRight=A(-0.35, -0.80, -0.60), wristLeft=A(8, 0, 0), wristRight=A(8, 0, 0),
                    curl=A(34, 20), thumb=A(20, 12), shrug=A(8, 8))
    worried = dict(brow=A(0.0016, 0), lip=-0.0008)
    HOME = base(chest=A(7, 0, 0), head=A(3, 0, 0), **HOLD, **worried)
    left = dict(hips=A(0, 0.014, -0.006), hrot=A(0, 2.5, 3), chest=A(6, -3, 8), head=A(-3, 3, 38))
    right = dict(hips=A(0, -0.016, -0.007), hrot=A(0, -2.5, -3), chest=A(6, 3, -8), head=A(-4, -3, -42))
    LOOKL, LOOKR = {**HOME, **left}, {**HOME, **right}
    DOWN = {**HOME, 'chest': A(11, 0, 0), 'head': A(17, 2, 4), 'shrug': HOME['shrug'] + 4}
    # Blowing on cold fingers.
    BLOW = {**DOWN, 'head': A(12, 0, 0)}
    if not girl:
        BLOW.update(handLeft=A(0.150, 0.026, 0.985), handRight=A(0.148, -0.024, 0.972), elbowLeft=A(-0.2, 0.7, -0.9), elbowRight=A(-0.2, -0.7, -0.9), wristLeft=A(18, 0, 0), wristRight=A(18, 0, 0))
    idle_keys = keyed([(0, HOME), (0.10, LOOKL), (0.27, LOOKL), (0.40, DOWN), (0.48, BLOW), (0.60, BLOW), (0.70, LOOKR), (0.88, LOOKR), (1, HOME)])
    idle_s = 7.0

    def idle(u):
        t = u * idle_s
        p = breath(idle_keys(u), two * 2 * u)
        k = ease((u - 0.38) / 0.05) * ease((0.66 - u) / 0.05)
        shiver(p, u, idle_s, 0.35 + 1.1 * k)
        if not girl:                                # (he rubs his hands)
            r = 0.011 * math.sin(two * 21 * u) * ease((u - 0.33) / 0.05) * ease((0.50 - u) / 0.04)
            p['handLeft'], p['handRight'] = p['handLeft'] + T.ALONG * r, p['handRight'] - T.ALONG * [1, -1, 1] * r
        return blink(p, t, 0.55, 2.7, 4.75, 6.3)

    # Huddled on the ground, arms about the knees; the feet are where they will stand.
    feet = {'foot' + n: A(0.0, s * 0.060, T.ANKLE[2], 0, s * 7) for n, s in SIDES}
    SIT = base(hips=A(-0.285, 0, -0.535), hrot=A(-10, 0, 0), chest=A(34, 0, 0), head=A(8, 0, 0), held=A(1, 1), worldLeft=A(0.066, 0.030, 0.232), worldRight=A(0.082, -0.022, 0.208),
               elbowLeft=A(-0.2, 1.0, 0.1), elbowRight=A(-0.2, -1.0, 0.1), wristLeft=A(42, 0, 0), wristRight=A(42, 0, 0), curl=A(30, 30), thumb=A(20, 20), shrug=A(5, 5), kneeLeft=A(0.55, 0.05, 1), kneeRight=A(0.55, -0.05, 1), **feet, **worried)
    HIDE = {**SIT, 'chest': A(39, 0, 0), 'head': A(25, 4, 6), 'shrug': A(9, 9)}
    PEER = {**SIT, 'chest': A(30, 0, 5), 'head': A(-17, 3, 30), 'brow': A(0.0026, 0)}
    PEER2 = {**SIT, 'chest': A(31, 0, -4), 'head': A(-14, -3, -26), 'brow': A(0.0026, 0)}
    sit_s = 8.0
    sit_keys = keyed([(0, HIDE), (0.30, HIDE), (0.40, PEER), (0.54, PEER), (0.64, PEER2), (0.78, PEER2), (0.92, HIDE), (1, HIDE)])

    def sit(u):
        p = breath(sit_keys(u), two * 2 * u, 1.3)
        p['chest'] = p['chest'] + A(1.3 * math.sin(two * 3 * u), 0, 0)
        shiver(p, u, sit_s, 0.7)
        return blink(p, u * sit_s, 1.1, 3.6, 5.4, 6.0)

    # Up off the ground: a hand down behind, the weight over the feet, and up.
    PUSH = {**SIT, 'hips': A(-0.255, 0, -0.500), 'chest': A(38, 0, 0), 'head': A(-16, 0, 0), 'worldLeft': A(-0.02, 0.150, 0.300), 'worldRight': A(-0.02, -0.150, 0.300), 'wristLeft': A(8, 0, 0), 'wristRight': A(8, 0, 0)}
    LOW = {**PUSH, 'hips': A(-0.105, 0, -0.300), 'hrot': A(22, 0, 0), 'chest': A(30, 0, 0), 'head': A(-26, 0, 0), 'held': A(0.35, 0.35), 'kneeLeft': A(1, 0.1, 0.1), 'kneeRight': A(1, -0.1, 0.1)}
    HALF = {**mix(LOW, HOME, 0.6), 'hips': A(-0.030, 0, -0.095), 'held': A(0, 0), 'chest': A(18, 0, 0), 'head': A(-14, 0, 0)}
    rise = keyed([(0, SIT), (0.22, PUSH), (0.52, LOW), (0.76, HALF), (1, HOME)])

    # Somebody has come: up goes the head, the hands fall, a step toward them, and the arms out.
    glad = dict(brow=A(0.0034, 0), lip=0.0090)
    SEE = {**HOME, 'head': A(-13, 0, 0), 'chest': A(0, 0, 0), 'hips': A(0, 0, 0.000), 'brow': A(0.0042, 0), 'lip': 0.0005}
    loose = {}
    for i, (n, s) in enumerate(SIDES):
        loose['hand' + n], loose['elbow' + n] = arm(s, 16, 16, 34)
        loose['wrist' + n] = A(0, 0, 0)
    FALL = {**SEE, **loose, 'curl': A(16, 16), 'thumb': A(4, 4), 'shrug': A(2, 2), 'hips': A(0.030, -0.018, -0.008), 'lip': 0.0055}
    UPF = {**FALL, 'footLeft': A(0.075, 0.072, T.ANKLE[2] + 0.055, 14, 8), 'hips': A(0.050, -0.014, -0.014), 'head': A(-11, 0, 0)}
    step = {'footLeft': planted(0.155, 0.074, 8, 0, 1), 'footRight': planted(0.0, 0.074, -12, 18, -1)}
    OPEN = {**UPF, **step, 'hips': A(0.098, 0.006, -0.030), 'chest': A(1, 0, 0), 'head': A(-13, 0, 0), 'handLeft': A(0.238, 0.226, 0.985), 'handRight': A(0.238, -0.226, 0.985), 'elbowLeft': A(-0.3, 0.55, -0.85),
            'elbowRight': A(-0.3, -0.55, -0.85), 'wristLeft': A(-22, 0, -62), 'wristRight': A(-22, 0, -62), 'curl': A(8, 8), 'thumb': A(-6, -6), 'shrug': A(6, 6), **glad}
    relief_keys = keyed([(0, HOME), (0.16, SEE), (0.34, SEE), (0.46, FALL), (0.56, UPF), (0.68, OPEN), (1, OPEN)])
    relief_s = 2.9

    def relief(u):
        p = relief_keys(u)
        p['chest'] = p['chest'] + A(-1.4 * math.sin(two * 1.5 * u), 0, 0) * ease((u - 0.68) / 0.1) * ease((1 - u) / 0.1)
        return blink(p, u * relief_s, 0.50, 0.78)

    # And goes on so: he waves one arm over his head; she holds out both, up on her toes.
    joy_s = 2.4

    def joy(u):
        p = dict(OPEN)
        hop = math.sin(two * 2 * u - math.pi / 2) * 0.5 + 0.5
        p['hips'] = OPEN['hips'] + A(0, 0, 0.018 * hop - 0.002)
        p['footLeft'] = planted(0.155, 0.074, 8, 15 * hop, 1)
        p['footRight'] = planted(0.0, 0.074, -12, 18 + 12 * hop, -1)
        up = ease(u / 0.16) * ease((1 - u) / 0.16)
        w = math.sin(two * 4 * u)
        if girl:
            p['handLeft'] = OPEN['handLeft'] + A(0.018 * hop, 0.012 * hop, 0.060 * hop) * up
            p['handRight'] = OPEN['handRight'] + A(0.018 * hop, -0.012 * hop, 0.060 * hop) * up
            p['head'] = OPEN['head'] + A(-2 * hop, 5 * math.sin(two * u), 7 * math.sin(two * u))
        else:
            p['handRight'] = OPEN['handRight'] + (A(0.065, -0.205 + 0.055 * w, 1.315 - 0.015 * abs(w)) - OPEN['handRight']) * up
            p['elbowRight'] = OPEN['elbowRight'] + (A(-0.1, -1.0, -0.25) - OPEN['elbowRight']) * up
            p['wristRight'] = OPEN['wristRight'] + (A(-6, 14 * w, 10) - OPEN['wristRight']) * up
            p['shrug'] = OPEN['shrug'] + A(0, 12) * up
            p['chest'] = OPEN['chest'] + A(0, 5, 2 * w) * up
            p['head'] = OPEN['head'] + A(0, -4 * up, 4 * math.sin(two * u))
        return blink(p, u * joy_s, 1.3)

    def shawl_held(p, u):
        for k in ('handRight', 'elbowRight', 'wristRight'):
            p[k] = HOME[k] + (A(0.004 * math.cos(2 * two * u), 0, 0) if k == 'handRight' else 0)
        p['curl'], p['thumb'] = A(26, 62), A(10, 34)
        p['brow'], p['lip'] = HOME['brow'], HOME['lip']

    def plain(p, u):
        p['curl'], p['brow'], p['lip'] = A(34, 34), HOME['brow'], HOME['lip']
    walk_s, walk_far, run_s, run_far = 0.86, 0.92, 0.56, 1.42
    walk = gait(walk_s, walk_far, 0.61, 0.030, 0.020, 0.010, 0.014, 7, 5, 4, 24, 16, 10, 15, 40, 0.055, shawl_held if girl else plain)
    run = gait(run_s, run_far, 0.37, 0.085, 0.040, 0.016, 0.008, 9, 9, 13, 40, 74, 13, 4, 52, 0.045, plain)
    return [('idle', idle_s, True, 0.0, idle), ('walk', walk_s, True, walk_far, walk), ('run', run_s, True, run_far, run), ('celebrate', joy_s, True, 0.0, joy),
            ('sit', sit_s, True, 0.0, sit), ('rise', 1.6, False, 0.0, lambda u: rise(u)), ('relief', relief_s, False, 0.0, relief)]


def main():
    import export3d as E
    lab = T.OUT
    bpy.ops.wm.open_mainfile(filepath=os.path.join(lab, 'twin_%s.blend' % WHO))
    s = bpy.context.scene
    rig = next(o for o in s.objects if o.type == 'ARMATURE')
    E.LODS = ((20000, 0), (5200, 0), (2500, 0))          # (each of two: the head, which is looked at, has a picture of its own)
    model = E.Model([E.Part(s.objects[n], rig, team=False) for n in ('head', 'body')])
    order = [n[len(T.PRE):] for _, n in model.bones]
    baked, plan = [], []
    only = E.U.arg('--only')
    for name, seconds, loop, stride, fn in clips():
        if only and name not in only.split(','):
            continue
        poses = play(fn, seconds, loop, stride / seconds)
        plan.append((name, len(baked), len(poses), seconds, loop, stride, -1.0))
        baked += [np.array([np.c_[G[n].r, G[n].t] for n in order]) for G in poses]
        print('%-10s %3d poses, %.2f s%s' % (name, len(poses), seconds, ', loops' if loop else ''), flush=True)
    unit, out = 'twin_' + WHO, E.U.arg('--out') or os.path.join(E.U.ROOT, 'game', 'web', 'models')
    top = max(v.co.z for n in ('head', 'body') for v in s.objects[n].data.vertices)
    E.write(unit, os.path.join(lab, 'units', unit), out, model, baked, plan, top)
    if '--no-picture' not in sys.argv:
        subprocess.run([sys.executable, os.path.join(HERE, 'export3d_atlas.py'), unit, '--work', lab, '--out', out], check=True)


if __name__ == '__main__':
    main()
