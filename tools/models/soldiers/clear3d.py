"""How deep what a man holds goes into him, in every pose of every clip of a finished model.

    $BPY -I tools/models/soldiers/clear3d.py UNIT... [--models game/web/models] [--clips stand,fidget] [--over 0.02] [--all] [--fix]

A line a clip: the deepest, in metres, at which pose, by which part of him, and how much of what he holds is in him then. The hand
and forearm that hold it do not count. --fix: first puts it clear, in the file (in making a model: export3d.py, stand3d.py, hair3d.py, grip3d.py, this, arms3d.py, lods3d.py)."""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np  # noqa: E402
from scipy.interpolate import CubicSpline  # noqa: E402
from scipy.spatial import cKDTree  # noqa: E402

from hair3d import VT, Bin  # noqa: E402

TABLE = np.dtype([('part', 'u1'), ('root', 'u1'), ('z', '<u2'), ('j', '<f4', 3)])
PART = ('trunk', 'head', 'upper arm L', 'forearm L', 'upper arm R', 'forearm R', 'thigh L', 'shin L', 'thigh R', 'shin R')
WEAPON, SHIELD = 23, 24


def arg(name, other):
    return sys.argv[sys.argv.index(name) + 1] if name in sys.argv else other


def skin(V, M):
    p = np.concatenate([V['p'].astype(float), np.ones((len(V), 1))], 1)
    out = np.zeros((len(V), 3))
    for k in range(4):
        out += np.einsum('nij,nj->ni', M[V['b'][:, k]], p) * (V['w'][:, k] / 255.0)[:, None]
    return out


def on_him(V):
    """What he may or may not be wearing (hair3d.py: beards, long hair, hats and the fuzz of his hair), not his own skin."""
    code = V['n'][:, 3]
    return (code > 1) & (code != 8)


def winding(Q, A, B, C):
    """How many times the surface goes round each of the points Q."""
    a, b, c = (X[None] - Q[:, None] for X in (A, B, C))
    la, lb, lc = (np.linalg.norm(x, axis=2) for x in (a, b, c))
    det = (a * np.cross(b, c)).sum(2)
    den = la * lb * lc + (a * b).sum(2) * lc + (b * c).sum(2) * la + (c * a).sum(2) * lb
    return np.arctan2(det, den).sum(1) / (2 * np.pi)


class Man:
    def __init__(self, path):
        self.file = f = Bin(path)
        self.part = np.frombuffer(f.table, TABLE)['part']
        (v, n), raw = f.sizes[1], f.lods[1]
        V = np.frombuffer(raw, VT, v)
        T = np.frombuffer(raw, '<u2', n, v * 28).reshape(-1, 3).astype(int)
        worn = on_him(V)
        of = self.part[V['b'][np.arange(v), V['w'].argmax(1)]]
        self.V, self.of = V, of
        item = np.isin(of, (WEAPON, SHIELD))
        self.T = T[~item[T].any(1) & ~worn[T].any(1)]
        self.items = {}
        for k in (WEAPON, SHIELD):
            t = T[(of[T] == k).all(1)]
            if len(t):
                # Points all over it: its triangles' corners and middles.
                self.items[k] = t[np.linspace(0, len(t) - 1, min(len(t), 260)).astype(int)]
        # Either hand (not its forearm): a hand on a thing is not run through by it.
        bones = np.frombuffer(f.table, TABLE)
        main = V['b'][np.arange(v), V['w'].argmax(1)]
        self.palm = np.isin(of, (3, 5)) & (main != bones['root'][main])
        (v2, n2), raw2 = f.sizes[-1], f.lods[-1]
        self.V2 = np.frombuffer(raw2, VT, v2)
        T2 = np.frombuffer(raw2, '<u2', n2, v2 * 28).reshape(-1, 3).astype(int)
        self.of2 = self.part[self.V2['b'][np.arange(v2), self.V2['w'].argmax(1)]]
        self.T2 = T2[~np.isin(self.of2, (WEAPON, SHIELD))[T2].any(1) & ~on_him(self.V2)[T2].any(1)]
        # Which hand each is in: the nearer, at rest.
        P = V['p']
        self.side = {}
        for k, t in self.items.items():
            d = [np.linalg.norm(P[(of == s)][:, None, :] - P[t[:, 0]][None], axis=2).min() if (of == s).any() else 9 for s in (3, 5)]
            self.side[k] = (3, 5)[int(np.argmin(d))]

    def depth(self, M):
        """{item: (metres, part, share of it inside)}"""
        P, out = skin(self.V, M), {}
        for k, t in self.items.items():
            Q = np.concatenate([P[t].mean(1), P[t[:, 0]]])
            mine = self.T[~((self.of[self.T] == self.side[k]) | self.palm[self.T]).any(1)]
            far = np.linalg.norm(M[0][:, :3], axis=0).max()
            if far < 1e-3 or np.ptp(Q, axis=0).max() < 1e-3:
                continue
            w = np.abs(winding(Q, *(P[mine[:, i]] for i in range(3))))
            at = Q[w > 0.5]
            if not len(at):
                out[k] = (0.0, '', 0.0)
                continue
            u = np.unique(mine)
            d = np.linalg.norm(at[:, None] - P[u][None], axis=2)
            i = d.min(1).argmax()
            out[k] = (d.min(1)[i], PART[min(self.of[u[d[i].argmin()]], 9)], len(at) / len(Q))
        return out


def turn(v):
    """The rotation a vector is: its length the angle (radians), its way the axis."""
    a = np.linalg.norm(v)
    if a < 1e-9:
        return np.eye(3)
    x, y, z = np.asarray(v) / a
    K = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
    return np.eye(3) + math.sin(a) * K + (1 - math.cos(a)) * K @ K


def back(R):
    """The vector of a rotation."""
    u, _, vt = np.linalg.svd(R)
    R = u @ vt
    a = math.acos(max(-1.0, min(1.0, (np.trace(R) - 1) / 2)))
    v = np.array([R[2, 1] - R[1, 2], R[0, 2] - R[2, 0], R[1, 0] - R[0, 1]])
    return v * (a / max(1e-9, 2 * math.sin(a))) if a > 1e-6 else v / 2


class Mover:
    """Puts what a man holds clear of him: his wrist turned and his arm swung from the shoulder, as little as will do, a clip at a time
    so that nothing jumps."""
    # Metres kept free (a man of two metres'), more by the legs: he leans and turns in the game on top of his clip (skinned.cpp carry).
    ROOM, LEGS = 0.014, 0.040

    def __init__(self, man):
        self.m = man
        f, V, of = man.file, man.V, man.of
        self.k = f.height / 2.0
        table = np.frombuffer(f.table, TABLE)
        main = V['b'][np.arange(len(V)), V['w'].argmax(1)]
        self.hand, self.wrist, self.shoulder, self.arm, self.own = {}, {}, {}, {}, {}
        for side in set(man.side.values()):
            root = int(table['root'][table['part'] == side][0])
            bones = np.nonzero((table['part'] == side))[0]
            fingers = bones[bones != root]
            # His wrist: where the forearm's hold on the skin gives way to the hand's.
            a = np.where(V['b'] == root, V['w'], 0).sum(1)
            b = np.where(V['b'] == fingers[0], V['w'], 0).sum(1)
            w = np.minimum(a, b).astype(float)
            self.wrist[side] = (root, (V['p'] * w[:, None]).sum(0) / w.sum())
            self.hand[side] = fingers
            up = int(table['root'][table['part'] == side - 1][0])
            self.shoulder[side] = (up, table['j'][up].astype(float))
            self.arm[side] = np.nonzero(np.isin(table['part'], (side - 1, side)))[0]
        # His skin sampled evenly: three points a triangle.
        self.T = man.T
        self.bary = np.array([[1, 1, 1], [4, 1, 1], [1, 4, 1], [1, 1, 4]]) / np.array([[3], [6], [6], [6]])
        self.main = main

    def skin(self, M, P, parts):
        """Those parts of him: places all over them (a tree of them, and which part each is), and a plain surface to be inside of."""
        T = self.T[parts(self.m.of[self.T])]
        A, B, C = (P[T[:, i]] for i in range(3))
        at = np.concatenate([w[0] * A + w[1] * B + w[2] * C for w in self.bary])
        P2, T2 = skin(self.m.V2, M), self.m.T2[parts(self.m.of2[self.m.T2])]
        return cKDTree(at), np.concatenate([self.m.of[T[:, 0]]] * 4), [P2[T2[:, i]] for i in range(3)]

    def room(self, q, body):
        """How far each point is from his skin, less than nothing inside it; and from which part."""
        tree, of, faces = body
        if not len(of):
            return np.full(len(q), 9.0), np.zeros(len(q), int)
        d, i = tree.query(q)
        near = np.nonzero(d < 0.24 * self.k)[0]
        if len(near):
            d[near[np.abs(winding(q[near], *faces)) > 0.5]] *= -1
        return d, of[i]

    def solve(self, item, first, n, loop, slow=False):
        """The six turns (wrist, then arm) for each of the clip's poses; `slow`: found for every third and drawn smoothly between."""
        if slow and n > 12:
            at = np.unique(np.append(np.arange(0, n, 3), n - 1))
            X = self.some(item, first + at, loop)
            if loop:
                at, X = np.append(at, n), np.vstack([X, X[:1]])
            return CubicSpline(at, X, bc_type='periodic' if loop else 'natural')(np.arange(n))
        return self.some(item, first + np.arange(n), loop)

    def some(self, item, which, loop):
        n = len(which)
        m, side, k = self.m, self.m.side[item], self.k
        other = {3: 5, 5: 3}[side]
        t = m.items[item]
        t = t[np.linspace(0, len(t) - 1, min(len(t), 190)).astype(int)]
        frames = []
        for i in range(n):
            M = m.file.poses[which[i]].reshape(-1, 3, 4).astype(float)
            P = skin(m.V, M)
            Q = P[t].mean(1)
            f = dict(Q=Q, seen=np.ptp(Q, axis=0).max() > 1e-3)
            f['body'] = self.skin(M, P, lambda of: ~np.isin(of, (side, side - 1)).any(1))
            f['upper'] = self.skin(M, P, lambda of: (of == side - 1).all(1))
            f['wrist'] = M[self.wrist[side][0]] @ np.append(self.wrist[side][1], 1)
            f['shoulder'] = M[self.shoulder[side][0]] @ np.append(self.shoulder[side][1], 1)
            # His other hand on it: there it stays. And its foot, if it stands on the ground.
            palm = P[m.palm & (m.of == other)]
            f['gripped'] = np.nonzero(np.linalg.norm(Q[:, None] - palm[None], axis=2).min(1) < 0.03 * k)[0] if len(palm) else np.zeros(0, int)
            f['foot'] = Q[:, 2].argmin() if Q[:, 2].min() < 0.05 * k else None
            # (His forearm and fist: let them not go into him where they were not.)
            arm = P[np.nonzero(m.of == side)[0][::max(1, (m.of == side).sum() // 40)]]
            f['arm'], f['had'] = arm, np.minimum(self.room(arm, f['body'])[0], 0.004 * k)
            frames.append(f)

        def rest(x, f, near):
            W, A = turn(x[:3]), turn(x[3:])
            q = (f['Q'] - f['wrist']) @ W.T + f['wrist']
            r = [np.minimum(self.room(q, f['upper'])[0] - self.ROOM * k, 0) * 45]
            q = (q - f['shoulder']) @ A.T + f['shoulder']
            d, of = self.room(q, f['body'])
            want = np.where(of >= 6, self.LEGS, self.ROOM) * k
            grip = f['gripped']
            if len(grip):
                want[grip] = -1.0
                r.append(((q - f['Q'])[grip[::max(1, len(grip) // 6)]] * 20).ravel())
            r.append(np.minimum(d - want, 0) * 45)
            arm = (f['arm'] - f['shoulder']) @ A.T + f['shoulder']
            r.append(np.minimum(self.room(arm, f['body'])[0] - f['had'], 0) * 20)
            if f['foot'] is not None:
                r.append([(q[f['foot'], 2] - f['Q'][f['foot'], 2]) * 25])
            r += [x[:3] * 0.5 * (1 + 2 * (x[:3] @ x[:3])), x[3:] * 0.8 * (1 + 4 * (x[3:] @ x[3:])), (x - near) * 1.2]
            return np.concatenate([np.ravel(a) for a in r])

        def step(x, f, near, times):
            """A few steps downhill, none taken that is not down."""
            r = rest(x, f, near)
            best, mu = r @ r, 1e-2
            if best < 1e-5:
                return x
            for _ in range(times):
                J = np.stack([(rest(x + e, f, near) - r) / 0.01 for e in np.eye(6) * 0.01], 1)
                H, g = J.T @ J, J.T @ r
                for _ in range(4):
                    y = x - np.clip(np.linalg.solve(H + mu * np.diag(np.diag(H) + 1e-3), g), -0.25, 0.25)
                    r2 = rest(y, f, near)
                    if r2 @ r2 < best:
                        gain, x, r, best, mu = best - r2 @ r2, y, r2, r2 @ r2, mu * 0.3
                        break
                    mu *= 6
                else:
                    break
                if gain < 1e-3 * best:
                    break
            return x
        X = np.zeros((n, 6))
        for sweep in range(5):
            for i in (range(n) if sweep % 2 == 0 else range(n - 1, -1, -1)):
                if frames[i]['seen']:
                    a, b = ((i - 1) % n, (i + 1) % n) if loop else (max(i - 1, 0), min(i + 1, n - 1))
                    near = X[a] if sweep == 0 else (X[a] + X[b]) / 2
                    X[i] = step(near.copy(), frames[i], near, 5 if sweep == 0 else 3)
        Y = (np.roll(X, 1, 0) + 6 * X + np.roll(X, -1, 0)) / 8
        if not loop:
            Y[0], Y[-1] = X[0], X[-1]
        return Y

    def follow(self, item, like, first, weight):
        """What he holds, and his hand, as they lie on his forearm in the pose `like`: so much of the way (weight, a number a frame)."""
        root = self.wrist[self.m.side[item]][0]
        moved = np.concatenate([self.hand[self.m.side[item]], np.nonzero(self.m.part == item)[0]])
        four = lambda M: np.concatenate([M, np.tile([[[0, 0, 0, 1.0]]], (len(M), 1, 1))], 1)  # noqa: E731
        L = four(self.m.file.poses[like].reshape(-1, 3, 4).astype(float))
        rel = np.linalg.inv(L[root]) @ L[moved]
        at = np.append(self.wrist[self.m.side[item]][1], 1)
        for i, w in enumerate(weight):
            if w <= 0:
                continue
            M = four(self.m.file.poses[first + i].reshape(-1, 3, 4).astype(float))
            new = M[root] @ rel
            if w < 1:
                # Turned part of the way about the wrist, as one thing.
                h = self.hand[self.m.side[item]][0]
                j = list(moved).index(h)
                R = new[j][:3, :3] @ np.linalg.inv(M[h][:3, :3])
                v = back(R) * w
                wrist = (M[root] @ at)[:3]
                G = np.eye(4)
                G[:3, :3] = turn(v)
                G[:3, 3] = wrist - G[:3, :3] @ wrist
                new = G @ M[moved]
            M[moved] = new
            self.m.file.poses[first + i] = M[:, :3].astype('<f2')

    def move(self, item, first, X):
        """The clip's poses with those turns in them."""
        side = self.m.side[item]
        for i, x in enumerate(X):
            M = self.m.file.poses[first + i].reshape(-1, 3, 4).astype(float)
            wrist = M[self.wrist[side][0]] @ np.append(self.wrist[side][1], 1)
            shoulder = M[self.shoulder[side][0]] @ np.append(self.shoulder[side][1], 1)
            held = np.nonzero(self.m.part == item)[0]
            for R, at, bones in ((turn(x[:3]), wrist, np.concatenate([self.hand[side], held])), (turn(x[3:]), shoulder, np.concatenate([self.arm[side], held]))):
                M[bones] = np.einsum('ij,njk->nik', R, M[bones])
                M[bones, :, 3] += at - R @ at
            self.m.file.poses[first + i] = M.astype('<f2')


def ends(n, a, b):
    """One at a clip's ends, nothing in the midst of it: gone by frame a, back from frame b."""
    t = np.arange(n)
    x = np.clip(np.maximum((a - t) / a, (t - b) / (n - 1 - b)), 0, 1)
    return x * x * (3 - 2 * x)


CARRIED = {'walk': np.ones, 'run': np.ones, 'sprint': np.ones, 'flinch': np.ones, 'attack': lambda n: ends(n, 7, 50)}


def main():
    models = arg('--models', os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../game/web/models'))
    clips, over = tuple(arg('--clips', 'idle,stand,fidget').split(',')), float(arg('--over', 0.02))
    for u in [a for a in sys.argv[1:] if os.path.exists(os.path.join(models, a + '.bin'))]:
        path = os.path.join(models, u + '.bin')
        m = Man(path)
        if '--fix' in sys.argv:
            m.file.poses = m.file.poses.reshape(len(m.file.poses), m.file.bones, 3, 4).copy()
            v = Mover(m)
            for name, first, n, seconds, loop, *_ in m.file.clips:
                if not name.startswith(clips):
                    continue
                if u == 'archers' and name in CARRIED and '--recarry' in sys.argv:
                    # His bow on the march, and as he begins to draw and has done, as he has it standing.
                    v.follow(WEAPON, next(c[1] for c in m.file.clips if c[0] == 'idle'), first, CARRIED[name](n))
                for k in m.items:
                    some = range(0, n, 1 if n < 40 else 2)
                    deep = max(m.depth(m.file.poses[first + i].reshape(-1, 3, 4).astype(float)).get(k, (0,))[0] for i in some)
                    if deep < 0.006 * v.k:
                        continue
                    X = v.solve(k, first, n, loop, name.startswith(('idle', 'stand', 'fidget', 'celebrate')))
                    v.move(k, first, X)
                    print('%-16s %-8s %-6s his wrist turned up to %2.0f degrees, his arm %2.0f' % (
                        (u, name, 'shield' if k == SHIELD else 'weapon') + tuple(np.degrees(np.linalg.norm(X[:, i:i + 3], axis=1).max()) for i in (0, 3))), flush=True)
            m.file.write(path)
        for name, first, n, *_ in m.file.clips:
            if not name.startswith(clips):
                continue
            worst, bad = {}, {}
            some = range(n) if n < 70 else range(0, n, 2)
            for i in some:
                for k, d in m.depth(m.file.poses[first + i].reshape(-1, 3, 4).astype(float)).items():
                    bad[k] = bad.get(k, 0) + (d[0] > over)
                    if d[0] >= worst.get(k, (0,))[0]:
                        worst[k] = d + (i,)
            for k, (d, p, share, i) in worst.items():
                if d > over or '--all' in sys.argv:
                    print('%-16s %-8s %-6s %.3f m in his %-11s at pose %2d of %d, %2.0f%% of it; in %d%% of the clip' %
                          (u, name, 'shield' if k == SHIELD else 'weapon', d, p, i, n, share * 100, 100 * bad[k] / len(some)), flush=True)


if __name__ == '__main__':
    main()
