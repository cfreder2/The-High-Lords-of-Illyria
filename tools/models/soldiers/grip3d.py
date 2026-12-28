"""The hands of a finished model closed on what they hold, in every pose of every clip. Before clear3d.py, which
puts what they hold clear of the rest of him, hand and all.

    $BPY -I tools/models/soldiers/grip3d.py UNIT [--models game/web/models] [--bones FILE.json]

Each finger is bent joint by joint, from straight, till it lies on the haft (grip, bow, shield strap) that is found in that palm in
that pose; what a hand carries is first set down into the palm if it ran through the fingers. A hand with nothing in it is left
as open or shut as its clip had it, bent the way fingers bend. --bones: where the bones' places are kept between runs (else the
blend is opened for them)."""
import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np  # noqa: E402

from clear3d import SHIELD, TABLE, VT, WEAPON, Bin, arg, turn  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
FINGERS = ('Index', 'Middle', 'Ring', 'Pinky')
MOST = np.radians((88, 105, 75))        # how far each joint of a finger goes
EASY = np.radians((20, 28, 18))         # a hand at rest


def bones_of(unit, cache):
    """{bone's name: (its number in the file or -1, its head at rest, its tail)} of both hands."""
    if cache and os.path.exists(cache):
        return json.load(open(cache))
    import stand3d as s
    arm, parts, *_ = s.archer(None) if unit == 'archers' else s.soldier(unit)
    s.E.LODS = ()
    number = {n: i for i, (r, n) in enumerate(s.E.Model(parts).bones) if r == arm}
    out = {}
    for b in arm.data.bones:
        if 'Hand' in b.name:
            out[b.name.split(':')[-1]] = (number.get(b.name, -1), list(arm.matrix_world @ b.head_local), list(arm.matrix_world @ b.tail_local))
    if cache:
        json.dump(out, open(cache, 'w'))
    return out


def solid(M):
    return np.concatenate([M, [[0, 0, 0, 1]]])


def about(at, axis, a):
    """A turn by a about an axis through a point, 4 x 4."""
    R = turn(np.asarray(axis) * a)
    out = np.eye(4)
    out[:3, :3], out[:3, 3] = R, at - R @ at
    return out


class Hand:
    def __init__(self, side, bones, V, main):
        at = {n[len(side + 'Hand'):]: (i, np.array(h), np.array(t)) for n, (i, h, t) in bones.items() if n.startswith(side + 'Hand')}
        self.bone, wrist = at[''][0], at[''][1]
        self.fingers = []
        for f in FINGERS + ('Thumb',):
            chain = [at[f + str(k)] for k in (1, 2, 3) if f + str(k) in at]
            if len(chain) == 3:
                self.fingers.append((f, [c[0] for c in chain], np.array([c[1] for c in chain] + [chain[-1][2]])))
        kn = np.array([p[0] for f, _, p in self.fingers if f != 'Thumb'])
        self.mid = kn.mean(0)
        row = kn[-1] - kn[0]
        self.row = row / np.linalg.norm(row)
        out = self.mid - wrist
        out -= self.row * (out @ self.row)
        self.out = out / np.linalg.norm(out)
        self.palm = np.cross(self.out, self.row) * (1 if side == 'Right' else -1)
        self.F = np.array([self.out, self.palm, self.row])
        self.size = np.linalg.norm(self.mid - wrist) / 0.095     # against a man's of 1.8 m
        mine = np.isin(main, [i for i, *_ in at.values() if i >= 0])
        L = (V['p'][mine].astype(float) - self.mid) @ self.F.T
        z = self.size
        flat = (np.abs(L[:, 0]) < 0.02 * z) & (np.abs(L[:, 2]) < 0.035 * z)
        self.thick = float(np.percentile(L[flat, 1], 92)) if flat.sum() > 3 else 0.012 * z
        self.thick = min(max(self.thick, 0.008 * z), 0.022 * z)

    def haft(self, Q, k=WEAPON):
        """What lies along the palm among the points Q (in the hand's place at rest): its middle line (out, palm at the hand's middle; and
        how those change along the row of knuckles) and its thickness; or None. (Of a shield, its handle: not the board, which is behind the hand.)"""
        z = self.size
        L = (Q - self.mid) @ self.F.T
        L = L[(np.abs(L[:, 2]) < 0.034 * z) & (L[:, 0] > -0.075 * z) & (L[:, 0] < 0.075 * z) & (L[:, 1] > (0.005 if k == SHIELD else -0.045) * z) & (L[:, 1] < 0.095 * z)]
        if len(L) < 12:
            return None
        A = np.stack([np.ones(len(L)), L[:, 2]], 1)
        c = np.linalg.lstsq(A, L[:, :2], rcond=None)[0]
        c[1] = np.clip(c[1], -1.2, 1.2)
        r = float(np.median(np.linalg.norm(L[:, :2] - A @ c, axis=1)))
        return c, min(max(r, 0.006 * z), 0.030 * z)

    def close(self, c, r):
        """The turn of every joint that lays the fingers on that haft."""
        z, got = self.size, []
        for f, _, p in self.fingers:
            P = (p - self.mid) @ self.F.T
            if f == 'Thumb':
                got.append(np.zeros(3))
                continue
            at = np.array([1, P[0, 2]]) @ c
            joints, bend = [P[k, :2].copy() for k in range(4)], np.zeros(3)
            want = r + 0.0085 * z
            for k in range(3):
                for a in np.radians(np.arange(2, 110, 3)):
                    if a > MOST[k]:
                        break
                    R = np.array([[math.cos(a), -math.sin(a)], [math.sin(a), math.cos(a)]])
                    # (Straight on from this joint, its next piece and what is beyond it.)
                    q = joints[k] + (joints[k + 1] - joints[k]) @ R.T
                    e = q - joints[k]
                    t = np.clip((at - joints[k]) @ e / (e @ e), 0, 1)
                    if np.linalg.norm(joints[k] + t * e - at) < want and a > 0.15:
                        break
                    bend[k] = a
                a = bend[k]
                R = np.array([[math.cos(a), -math.sin(a)], [math.sin(a), math.cos(a)]])
                for j in range(k + 1, 4):
                    joints[j] = joints[k] + (joints[j] - joints[k]) @ R.T
            got.append(bend)
        return np.array(got)

    def place(self, bend, M, thumb):
        """The finger bones' matrices, the hand's being M, for those turns."""
        for (f, ids, p), b, t in zip(self.fingers, bend, thumb):
            H = solid(M[self.bone])
            for k in range(3):
                # (Turning out toward the palm.)
                if f == 'Thumb':
                    K = about(p[k], t[k][0], t[k][1])
                else:
                    K = about(p[k], np.cross(self.out, self.palm), b[k])
                H = H @ K
                if ids[k] >= 0:
                    M[ids[k]] = H[:3]


def points(V, T, item, step=0.008):
    """Points all over what is held, near together, each with its bone."""
    t = T[item[T].all(1)]
    P, main = V['p'].astype(float), V['b'][np.arange(len(V)), V['w'].argmax(1)]
    out, of = [P[np.unique(t)]], [main[np.unique(t)]]
    for a, b in ((0, 1), (1, 2), (2, 0)):
        A, B = P[t[:, a]], P[t[:, b]]
        n = np.minimum(np.ceil(np.linalg.norm(A - B, axis=1) / step).astype(int), 300)
        for A1, B1, n1, m in zip(A, B, n, main[t[:, a]]):
            if n1 > 1:
                s = np.arange(1, n1)[:, None] / n1
                out.append(A1 + (B1 - A1) * s)
                of.append(np.full(n1 - 1, m))
    return np.concatenate(out), np.concatenate(of)


def smooth(X, loop):
    if len(X) < 4:
        return X
    a, b = (np.roll(X, 1, 0), np.roll(X, -1, 0)) if loop else (np.concatenate([X[:1], X[:-1]]), np.concatenate([X[1:], X[-1:]]))
    return (a + 2 * X + b) / 4


def main():
    unit, folder = sys.argv[1], arg('--models', os.path.join(HERE, '..', '..', '..', 'game', 'web', 'models'))
    path = os.path.join(folder, unit + '.bin')
    f = Bin(path)
    bones = bones_of(unit, arg('--bones', None))
    table = np.frombuffer(f.table, TABLE)
    (v, n), raw = f.sizes[0], f.lods[0]
    V = np.frombuffer(raw, VT, v)
    T = np.frombuffer(raw, '<u2', n, v * 28).reshape(-1, 3).astype(int)
    own = V['b'][np.arange(v), V['w'].argmax(1)]
    part = table['part'][own]
    held = {k: points(V, T, part == k) for k in (WEAPON, SHIELD) if (part == k).any()}
    shape = f.poses.shape
    P = f.poses.reshape(len(f.poses), f.bones, 3, 4).astype(float)
    hands = {s: Hand(s, bones, V, own) for s in ('Right', 'Left')}

    def near(h, k, M):
        """The thing k in the hand's place at rest, near it."""
        Q, of = held[k]
        inv = np.linalg.inv(solid(M[h.bone]))
        out = np.zeros_like(Q)
        for b in np.unique(of):
            W = (inv @ solid(M[b]))[:3]
            out[of == b] = Q[of == b] @ W[:, :3].T + W[:, 3]
        return out[np.abs(out - h.mid).max(1) < 0.16 * h.size]
    seen = {k: 'Left' if k == SHIELD or unit == 'archers' else 'Right' for k in held}
    print('%-16s held by: %s' % (unit, ', '.join('%s %s' % ('weapon' if k == WEAPON else 'shield', s) for k, s in seen.items())))
    for name, first, count, seconds, loop, *_ in f.clips:
        # First each thing set into the palm of the hand that carries it, by the same all through the clip.
        for k, s in seen.items():
            h, z = hands[s], hands[s].size
            moves = []
            for i in range(first, first + count, max(1, count // 9)):
                got = h.haft(near(h, k, P[i]), k)
                if got:
                    (c, r), at = got, got[0][0]
                    moves.append([np.clip(at[0], -0.022 * z, 0.006 * z) - at[0], max(at[1], h.thick + r) - at[1] if at[1] < h.thick + r else max(-0.02 * z, h.thick + r - at[1])])
            if len(moves) < 3:
                continue
            go = np.clip(np.median(moves, 0), -0.035 * z, 0.035 * z)
            shift = h.out * go[0] + h.palm * go[1]
            mine = np.where(table['part'] == k)[0]
            for i in range(first, first + count):
                P[i][mine, :, 3] += P[i][h.bone][:, :3] @ shift
            if name in ('idle', 'attack', 'walk'):
                print('%-16s %-8s %s set %.1f cm out, %.1f cm into the palm' % (unit, name, s, go[0] * 100, go[1] * 100))
        for s, h in hands.items():
            bend, thumb = np.zeros((count, len(h.fingers), 3)), np.zeros((count, len(h.fingers), 3, 3))
            last = {}
            for i in range(count):
                M = P[first + i]
                # As its clip had it: how far the first joint was turned.
                was = []
                for (f1, ids, p) in h.fingers:
                    j = next((x for x in ids if x >= 0), -1)
                    R = M[h.bone][:, :3].T @ M[j][:, :3] if j >= 0 else np.eye(3)
                    was.append(math.acos(np.clip((np.trace(R) / max(1e-9, np.cbrt(np.linalg.det(R))) - 1) / 2, -1, 1)))
                a = np.median(was[:-1]) if len(was) > 1 else 0.0
                a = 0.0 if a > np.radians(100) else a          # (bent back upon itself: as good as nothing)
                open_ = np.array([np.maximum(EASY, np.array([1.0, 1.15, 0.75]) * min(a, 1.25))] * len(h.fingers))
                grip, share = open_, 0.0
                for k in held:
                    Q = near(h, k, M)
                    got = h.haft(Q, k) if len(Q) else None
                    if not got:
                        continue
                    c, r = got
                    off = abs(c[0, 1] - h.thick - r)
                    w = float(np.clip((0.055 * h.size - off) / (0.03 * h.size), 0, 1)) * float(np.clip((0.06 * h.size - abs(c[0, 0])) / (0.03 * h.size), 0, 1))
                    if w > share:
                        key = tuple(np.round(np.append(c.ravel() * 400, r * 800)).astype(int))
                        if key not in last:
                            last[key] = h.close(c, r)
                        grip, share = last[key], w
                bend[i] = open_ + (grip - open_) * share
            bend = smooth(smooth(bend, loop), loop)
            keep = {}
            for i in range(count):
                M = P[first + i]
                keep = [M[x].copy() for (f1, ids, p) in h.fingers if f1 == 'Thumb' for x in ids if x >= 0]
                h.place(bend[i], M, [[(h.row, 0.0)] * 3] * len(h.fingers))
                for x, m in zip([x for (f1, ids, p) in h.fingers if f1 == 'Thumb' for x in ids if x >= 0], keep):
                    M[x] = m
    f.poses = P.astype('<f2').reshape(shape)
    f.write(path)


if __name__ == '__main__':
    main()
