"""The archer's knife: a blade in his right hand, seen only in the clip `knife`, his blow hand to hand (the bow kept low in his left).

    $BPY -I tools/models/soldiers/knife3d.py [--models game/web/models] [--archer archer_all.blend] [--look DIR]

The very last step for archers.bin: it adds one bone (the knife, nothing in every other clip), its few triangles at every level, and
the clip. Run again it takes its own work off first."""
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy  # noqa: E402
import numpy as np  # noqa: E402
from mathutils import Vector  # noqa: E402

import export3d as E  # noqa: E402
import motion  # noqa: E402
import stand3d as S  # noqa: E402
import styles  # noqa: E402
import unit as U  # noqa: E402
from hair3d import VT  # noqa: E402
from keyer import B, lean  # noqa: E402

BLOW, LENGTH = 0.40, 1.20                     # seconds into it the point goes home (motion.h observeBlow), and as long as his blows are apart
RATE = 30
KNIFE = 23                                    # the part its bone is said to be: what he holds, as his bow is
STEEL, EDGE, WOOD = (0.61, 0.60, 0.62), (0.89, 0.89, 0.87), (0.29, 0.13, 0.0)


def poses():
    """His key poses, and which way the knife points at each: (seconds, pose, point, edge)."""
    low = dict(shield_hand=(0.02, 0.43, 0.98), shield_elbow=(-0.24, 0.44, 1.20), blade=(0.86, 0.30, 0.42), edge=(0.42, 0.06, -0.90), fist={'Right': 62, 'Left': 0})
    feet = {'Left': (0.20, 0.15, 12), 'Right': (-0.22, -0.16, -38)}
    guard = dict(low, feet=feet, hips=(-0.01, 0.0, 0.95), hips_rot=lean(pitch=5, turn=-14), chest=lean(pitch=10, turn=-10), head=lean(pitch=-3, turn=16),
                 sword_hand=(0.33, -0.21, 1.14), sword_elbow=(-0.08, -0.40, 1.06))
    back = dict(guard, hips=(-0.07, -0.02, 0.95), hips_rot=lean(pitch=1, turn=-26), chest=lean(pitch=4, turn=-32), head=lean(turn=44),
                sword_hand=(-0.05, -0.40, 1.16), sword_elbow=(-0.40, -0.46, 1.22))
    step = {'Left': (0.40, 0.14, 8), 'Right': (-0.24, -0.16, -44)}
    stab = dict(guard, feet=step, hips=(0.15, 0.02, 0.89), hips_rot=lean(pitch=9, turn=14), chest=lean(pitch=17, turn=30), head=lean(pitch=-12, turn=-22),
                sword_hand=(0.74, 0.00, 1.20), sword_elbow=(0.36, -0.26, 1.10), shield_hand=(-0.12, 0.45, 1.02), shield_elbow=(-0.28, 0.46, 1.24))
    rip = dict(stab, hips=(0.10, 0.02, 0.91), chest=lean(pitch=13, turn=8), head=lean(pitch=-8, turn=0),
               sword_hand=(0.52, -0.33, 1.30), sword_elbow=(0.10, -0.47, 1.18))
    P = dict(GUARD=guard, BACK=back, STAB=stab, DEEP=dict(stab, sword_hand=(0.77, 0.01, 1.23), chest=lean(pitch=18, turn=32)), RIP=rip)
    return P, [(0.0, 'GUARD', (0.90, 0.22, 0.34), (0.3, 0, -0.95)), (0.21, 'BACK', (0.97, 0.16, 0.10), (0.1, 0, -1)), (BLOW, 'STAB', (0.98, 0.14, 0.10), (0.1, -0.3, -0.95)),
               (0.52, 'DEEP', (0.97, 0.10, 0.20), (0.1, -0.8, -0.6)), (0.68, 'RIP', (0.80, -0.38, 0.45), (0.3, -0.9, -0.2)), (LENGTH, 'GUARD', (0.90, 0.22, 0.34), (0.3, 0, -0.95))]


def knife(level):
    """Its triangles: along +x from the middle of the fist, its edge toward -z. (points, triangles, the colour of each point)."""
    P, T, C = [], [], []

    def ring(rows, colour):
        """Four-sided rings (x, half height, half thickness, drop), joined."""
        at = len(P)
        for x, h, t, d in rows:
            P.extend([(x, 0, d + h), (x, t, d + h * 0.25), (x, 0, d - h), (x, -t, d + h * 0.25)])
            C.extend([colour, colour, EDGE if colour is STEEL else colour, colour])
        n = len(rows)
        for i in range(n - 1):
            for k in range(4):
                a, b = at + 4 * i + k, at + 4 * i + (k + 1) % 4
                T.extend([(a, a + 4, b), (b, a + 4, b + 4)])
        for a in (at, at + 4 * (n - 1)):
            T.extend([(a, a + 1, a + 2), (a, a + 2, a + 3)])
    if level < 2:
        ring([(0.062, 0.018, 0.0035, 0), (0.20, 0.019, 0.0035, 0), (0.265, 0.013, 0.003, 0.003), (0.315, 0.001, 0.001, 0.010)], STEEL)
        ring([(0.050, 0.032, 0.010, 0), (0.063, 0.030, 0.010, 0)], STEEL)
        ring([(-0.060, 0.017, 0.013, 0), (0.0, 0.013, 0.011, 0), (0.052, 0.015, 0.012, 0)], WOOD)
    else:
        ring([(-0.05, 0.016, 0.012, 0), (0.055, 0.018, 0.010, 0)], WOOD)
        ring([(0.055, 0.022, 0.006, 0), (0.31, 0.003, 0.002, 0)], STEEL)
    return np.array(P), np.array(T), C


def main():
    path = os.path.join(U.arg('--models') or os.path.join(U.ROOT, 'game', 'web', 'models'), 'archers.bin')
    file = S.Bin(path)
    names = [c[0] for c in file.clips]
    again = 'knife' in names
    if again:                                 # his own last bone, and its vertices, which come last
        file.drop(lambda n: n == 'knife')
        gone = file.bones - 1
        for i, ((v, n), raw) in enumerate(zip(file.sizes, file.lods)):
            V, T = np.frombuffer(raw, VT, v), np.frombuffer(raw, '<u2', n, v * 28).reshape(-1, 3)
            keep = V['b'][:, 0] != gone
            V, T = V[keep], T[keep[T].all(1)]
            raw = V.tobytes() + T.tobytes()
            file.lods[i], file.sizes[i] = raw + b'\0' * (-len(raw) % 4), (len(V), T.size)
        file.bones -= 1
        file.poses = file.poses[:, :-1]
        file.table = file.table[:-16]

    arm, parts, hidden, rig, fit, _, _ = S.archer(None)
    E.LODS = ()
    model = E.Model(parts)
    if file.bones != model.count:
        raise SystemExit('%d bones in the file, %d in the blend' % (file.bones, model.count))
    # The knife in his fist as he is modelled: along his knuckles, its edge the way his fingers point.
    rig.rest()
    kn = rig.knuckles('Right')
    along = (kn[0] - kn[3]).normalized()
    fingers = (rig.head('RightHandMiddle1') - rig.head('RightHand')).normalized()
    edge = (fingers - along * along.dot(fingers)).normalized()
    rest = motion.blade_frame(along, edge)
    held = rig.rot('RightHand').inverted() @ rest
    frame = np.array(rest.to_matrix())        # its columns: the point, the edge, and across
    fist = np.array(rig.fist('Right'))
    table = np.frombuffer(file.table, np.dtype([('part', 'u1'), ('root', 'u1'), ('z', '<u2'), ('j', '<f4', 3)]))
    hand = next(i for i, (r, n) in enumerate(model.bones) if r == arm and n == B + 'RightHand')
    print('his right hand: bone %d, joint %s, knife at %s' % (hand, table['j'][hand].round(3), fist.round(3)))

    # Its colours: spots of the picture that are one colour through.
    from PIL import Image
    a = np.asarray(Image.open(path[:-4] + '.webp').convert('RGBA'), float) / 255
    V0 = np.frombuffer(file.lods[0], VT, file.sizes[0][0])
    of_bow = table['part'][V0['b'][:, 0]] == KNIFE
    uv = np.unique(V0['uv'][of_bow], axis=0)
    seen = a[np.clip((uv[:, 1] / 65535 * a.shape[0]).astype(int), 0, a.shape[0] - 1), np.clip((uv[:, 0] / 65535 * a.shape[1]).astype(int), 0, a.shape[1] - 1), :3]
    spot = {c: uv[np.abs(seen - c).sum(1).argmin()] for c in (STEEL, EDGE, WOOD)}
    bone = file.bones
    for i, ((v, n), raw) in enumerate(zip(file.sizes, file.lods)):
        P, T, C = knife(i)
        G = fist + P[:, :1] * frame[:, 0] - P[:, 2:] * frame[:, 1] + P[:, 1:2] * frame[:, 2]
        mid = G.mean(0)
        P2, T2 = G[T].reshape(-1, 3), np.arange(3 * len(T)).reshape(-1, 3)          # (hard edges)
        f = np.cross(P2[1::3] - P2[::3], P2[2::3] - P2[::3])
        near = np.array([G[np.abs(P[:, 0] - x) < 0.04].mean(0) if (np.abs(P[:, 0] - x) < 0.04).any() else mid for x in P[T].mean(1)[:, 0]])
        flip = (f * (G[T].mean(1) - near)).sum(1) < 0
        T2[flip] = T2[flip][:, ::-1]
        f[flip] *= -1
        W = np.zeros(len(P2), VT)
        W['p'], W['b'][:, 0], W['w'][:, 0] = P2, bone, 255
        W['n'][:, :3] = np.round(np.repeat(f / np.maximum(np.linalg.norm(f, axis=1, keepdims=True), 1e-12), 3, 0) * 127)
        W['uv'] = [spot[C[k]] for k in T.ravel()]
        V, F = np.frombuffer(raw, VT, v), np.frombuffer(raw, '<u2', n, v * 28)
        V, F = np.concatenate([V, W]), np.concatenate([F, (T2 + v).ravel()]).astype('<u2')
        assert len(V) < 65536
        raw = V.tobytes() + F.tobytes()
        file.lods[i], file.sizes[i] = raw + b'\0' * (-len(raw) % 4), (len(V), len(F))
    nothing = np.array(E.NOTHING)[:3].reshape(1, 1, 12) if hasattr(E, 'NOTHING') else np.zeros((1, 1, 12))
    file.poses = np.concatenate([file.poses, np.repeat(nothing, len(file.poses), 0).astype('<f2')], 1)
    file.table += struct.pack('<BBH3f', KNIFE, bone, 0, *fist)
    file.bones += 1

    # The clip.
    P, keys = poses()
    clip = styles._smooth([(t, n) for t, n, _, _ in keys], P)
    at = [k[0] for k in keys]
    turn = [motion.blade_frame(Vector(p), Vector(e)) for _, _, p, e in keys]
    plain, now = fit.pose, [0.0]

    def fn(t):
        now[0] = t
        return dict(clip['fn'](t), knife=t)

    def pose(p, _lift=None):
        got = plain(p, _lift)
        if 'knife' not in p:
            return got
        t = min(max(p['knife'], 0), LENGTH)
        i = max(0, min(len(at) - 2, int(np.searchsorted(at, t, 'right')) - 1))
        u = motion.smooth((t - at[i]) / (at[i + 1] - at[i]))
        want = turn[i].slerp(turn[i + 1], u) @ held.inverted()
        have = rig.rot('RightHand')
        # (A wrist goes 70 degrees and no further.)
        off = have.rotation_difference(want).angle
        off = min(off, 2 * math.pi - off)
        rig.set_rot('RightHand', have.slerp(want, min(1.0, math.radians(70) / max(off, 1e-6))))
        rig.open_hand('Right')
        rig.curl('Right', 62)
        return rig.snapshot(), got[1]
    fit.pose = pose
    act = motion.bake(rig, fit, 'knife', fn, LENGTH, U.FPS, False)
    U.assign(arm, act)
    n, rows = round(LENGTH * RATE), []
    for i in range(n + 1):
        E.seek(1 + LENGTH * U.FPS * i / n)
        bpy.context.view_layer.update()
        got = np.asarray(model.pose(None, hidden), float).reshape(model.count, 12)
        rows.append(np.concatenate([got, got[hand:hand + 1]]))
    file.add('knife', rows, LENGTH, False)
    file.clips[-1][6] = BLOW
    file.write(path)
    print('%s: %d bones, %d clips, %.0f KB' % (path, file.bones, len(file.clips), os.path.getsize(path) / 1024))


if __name__ == '__main__':
    main()
