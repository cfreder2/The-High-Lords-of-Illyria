"""The coarser levels of a finished model, cut down so that they still wear their picture: each edge drawn in to one of its own ends, so
that no place in the picture is ever a mean of two; held at the seams of the picture, at open edges and wherever its colours part (a
belt, a shield's rim, a tunic's hem). Where a triangle left cannot carry its piece of the picture, it takes the one spot in it that is
as what it stands for is on the whole.

    python3 tools/models/soldiers/lods3d.py [UNIT...] [--models game/web/models] [--out DIR] [--check]

The last step of all, after export3d.py, stand3d.py, hair3d.py, grip3d.py, clear3d.py and arms3d.py: every level below the finest is made
afresh, the second from the finest and the others from the second. --check: only says how far each level's colours are from the finest's."""
import glob
import heapq
import os
import struct
import sys

import numpy as np
from PIL import Image
from scipy.spatial import cKDTree

VT = np.dtype([('p', '<f4', 3), ('n', 'i1', 4), ('uv', '<u2', 2), ('b', 'u1', 4), ('w', 'u1', 4)])
KEEP = (0.56, 0.28)                 # how much of it the two below keep (of himself: not of what only some wear)
MOST = (0.007, 0.012, 0.022)                 # and no cut moves his outline farther than this, of his length: he keeps more than his share sooner
TORN = 0.004                        # drawing a corner off its piece of the picture is as bad as moving it so far, of his height
SPECK = 0.02                        # a loose piece no longer than this, of his height, may go altogether
HEAD, WEAPON, SHIELD = 1, 23, 24    # skinned.h Part


def optional(code):
    """What only some men wear (hair3d.py): beards, long hair, hats; and the fuzz of a man's own hair."""
    return ((code >= 2) & (code <= 7)) | (code >= 9)


class File:
    def __init__(self, path):
        d = open(path, 'rb').read()
        assert d[:4] == b'ISKN' and struct.unpack_from('<I', d, 4)[0] == 4, path
        _, self.bones, self.poses, clips, lods, self.height = struct.unpack_from('<5If', d, 4)
        at = 28 + 40 * clips
        self.clips = d[28:at]
        sizes = [struct.unpack_from('<II', d, at + 8 * i) for i in range(lods)]
        at += 8 * lods
        self.lods = []
        for v, n in sizes:
            V = np.frombuffer(d, VT, v, at).copy()
            T = np.frombuffer(d, '<u2', n, at + v * 28).reshape(-1, 3).astype(np.int64)
            at += v * 28 + n * 2 + (-n * 2 % 4)
            self.lods.append((V, T))
        self.rest = d[at:]
        table = np.frombuffer(self.rest[-16 * self.bones:], np.dtype([('part', 'u1'), ('root', 'u1'), ('z', '<u2'), ('j', '<f4', 3)]))
        self.part = table['part']

    def write(self, path):
        with open(path, 'wb') as fh:
            fh.write(b'ISKN' + struct.pack('<5If', 4, self.bones, self.poses, len(self.clips) // 40, len(self.lods), self.height) + self.clips)
            for V, T in self.lods:
                assert len(V) < 65536
                fh.write(struct.pack('<II', len(V), T.size))
            for V, T in self.lods:
                raw = V.tobytes() + T.astype('<u2').tobytes()
                fh.write(raw + b'\0' * (-len(raw) % 4))
            fh.write(self.rest)


class Picture:
    """The colours of a model's sheet (its upper half), a little blurred, as they are seen from where a coarse level is; the side's cloth
    counts as a colour of its own."""

    def __init__(self, path):
        im = Image.open(path).convert('RGBA')
        w, h = im.size
        a = np.asarray(im.crop((0, 0, w, h // 2)).resize((w // 4, h // 8), Image.BOX), np.float32) / 255
        cloth = np.clip((1 - a[..., 3]) * 4, 0, 1)[..., None]
        self.a = np.concatenate([a[..., :3] * (1 - 0.6 * cloth), cloth * 0.7], 2)

    def at(self, uv):
        h, w = self.a.shape[:2]
        x = np.clip((uv[..., 0] * w).astype(int), 0, w - 1)
        y = np.clip((uv[..., 1] * 2 * h).astype(int), 0, h - 1)
        return self.a[y, x]


BARY = np.array([[1 / 3, 1 / 3, 1 / 3], [.6, .2, .2], [.2, .6, .2], [.2, .2, .6], [.45, .45, .1], [.1, .45, .45], [.45, .1, .45]])


def surface(V, T, pic, height):
    """Points all over it, and the colour and the place in the picture of each."""
    P, uv = V['p'][T].astype(np.float64), V['uv'][T] / 65535.0
    n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
    area = np.linalg.norm(n, axis=1) / 2
    # (With each its way of facing, as so many metres more: the back of a shield is near its front and nothing like it.)
    n = np.repeat(n / np.maximum(area[:, None] * 2, 1e-12), len(BARY), 0) * 0.12 * height
    p = np.concatenate([np.einsum('kc,tcx->tkx', BARY, P).reshape(-1, 3), n], 1)
    u = np.einsum('kc,tcx->tkx', BARY, uv).reshape(-1, 2)
    return p, pic.at(u), u, np.repeat(area / len(BARY), len(BARY))


def astray(V, T, pic, fine, height):
    """How far its colours are from the finest level's where it lies, on the mean by area (0: the same)."""
    p, c, _, a = surface(V, T, pic, height)
    _, near = fine[0].query(p, k=4)
    return float((np.linalg.norm(c - fine[1][near].mean(1), axis=1) * a).sum() / a.sum())


class Cut:
    def __init__(self, V, T, pic, part, height):
        self.V, self.T = V, T.copy()
        _, self.spot = np.unique(V['p'], axis=0, return_inverse=True)
        self.spot = self.spot.reshape(-1)
        n = self.spot.max() + 1
        self.P = np.zeros((n, 3))
        self.P[self.spot] = V['p'] / height                       # (as if all were a metre tall)
        self.alive = np.ones(len(T), bool)
        self.faces = [set() for _ in range(n)]
        for f, t in enumerate(self.T):
            for w in t:
                self.faces[self.spot[w]].add(f)
        self.W = np.zeros((n, part.size), np.float32)
        for k in range(4):
            np.add.at(self.W, (self.spot, V['b'][:, k]), V['w'][:, k] / 255.0)
        self.W /= np.maximum(self.W.sum(1, keepdims=True), 1e-6)
        self.uv = V['uv'].astype(np.int64)
        self.quadrics(pic, part)
        self.stamp = np.zeros(n, int)
        self.heap = []
        for a, b in self.edges:
            self.offer(a, b)

    def quadrics(self, pic, part):
        S = self.spot[self.T]
        p = self.P[S]
        n = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
        area = np.linalg.norm(n, axis=1) / 2
        n /= np.maximum(area[:, None] * 2, 1e-12)
        main = part[self.V['b'][np.arange(len(self.V)), self.V['w'].argmax(1)]][self.T[:, 0]]
        # What a man is known by from afar is dearer: his head.
        dear = np.where(main == HEAD, 4.0, 1.0)
        c = pic.at(np.einsum('kc,tcx->tkx', BARY, self.V['uv'][self.T] / 65535.0)).mean(1)
        self.Q = np.zeros((len(self.P), 4, 4))

        def add(i, normal, through, weight):
            q = np.append(normal, -normal @ through)
            self.Q[i] += weight * np.outer(q, q)

        about = {}
        for f in range(len(S)):
            for k in range(3):
                add(S[f, k], n[f], p[f, 0], area[f] * dear[f])
                a, b = S[f, k], S[f, (k + 1) % 3]
                about.setdefault((min(a, b), max(a, b)), []).append((f, k))
        self.edges = [e for e in about if e[0] != e[1]]
        for (a, b), at in about.items():
            if a == b:
                continue
            hold = 0.0
            if len(at) == 1:
                hold = 1.5
            else:
                (f, k), (g, j) = at[:2]
                hold = 2.5 * max(0.0, float(np.linalg.norm(c[f] - c[g])) - 0.08)
                ends = lambda f, k: {self.spot[w]: tuple(self.uv[w]) for w in (self.T[f, k], self.T[f, (k + 1) % 3])}
                if ends(f, k) != ends(g, j):
                    hold += 0.12
            if hold <= 0:
                continue
            along = self.P[b] - self.P[a]
            size = np.linalg.norm(along)
            if size < 1e-9:
                continue
            for f, _ in at[:2]:
                side = np.cross(along / size, n[f])
                for i in (a, b):
                    add(i, side, self.P[a], hold * size * size * dear[f])

    def cost(self, a, b):
        """Of drawing a in to b."""
        q = np.append(self.P[b], 1.0)
        far = self.P[a] - self.P[b]
        bend = np.abs(self.W[a] - self.W[b]).sum()                # (moved by other bones: his joints would tear)
        return float(q @ (self.Q[a] + self.Q[b]) @ q) + float(far @ far) ** 2 * 0.02 + float(far @ far) * bend * 2e-4

    def off(self, a, b):
        """How far, at the most, the faces about a are from b's place: what drawing it there does to his outline."""
        worst = 0.0
        for f in self.faces[a] - self.faces[b]:
            p = self.P[self.spot[self.T[f]]]
            n = np.cross(p[1] - p[0], p[2] - p[0])
            long = np.sqrt(n @ n)
            if long > 1e-12:
                worst = max(worst, abs(float(n @ (self.P[b] - p[0]))) / long)
        return worst

    def offer(self, a, b):
        for x, y in ((a, b), (b, a)):
            heapq.heappush(self.heap, (self.cost(x, y), int(x), int(y), int(self.stamp[x]), int(self.stamp[y]), True))

    def moved(self, a, b, strict):
        """What each corner at a becomes at b; None if a may not go there."""
        shared = self.faces[a] & self.faces[b]
        if not shared:
            return None
        around = lambda i: {int(self.spot[w]) for f in self.faces[i] for w in self.T[f]} - {i}
        if len(around(a) & around(b)) > len(shared):
            return None                                           # (it would fold)
        whole = around(a) | around(b)
        if len(whole) <= 4 and np.linalg.norm(np.ptp(self.P[list(whole)], 0)) > SPECK:
            return None                                           # (a whole piece of him would be gone)
        to = {}
        for f in shared:
            t = self.T[f]
            wa = next(w for w in t if self.spot[w] == a)
            wb = next(w for w in t if self.spot[w] == b)
            to[int(wa)] = int(wb)
        by_uv = {tuple(self.uv[w]): v for w, v in to.items()}
        P = self.P
        for f in self.faces[a] - shared:
            t = self.T[f]
            s = [int(x) for x in self.spot[t]]
            k = s.index(a)
            w = int(t[k])
            if w not in to:
                v = by_uv.get(tuple(self.uv[w]))
                if v is None:
                    if strict:
                        return None                               # it would leave its own piece of the picture
                    here = {int(x) for g in self.faces[b] for x in self.T[g] if self.spot[x] == b}
                    v = min(here, key=lambda x: float(((self.uv[x] - self.uv[w]) ** 2).sum()))
                to[w] = v
            q0, q1, q2 = P[s[k]], P[s[(k + 1) % 3]], P[s[(k + 2) % 3]]
            old, new = np.cross(q1 - q0, q2 - q0), np.cross(q1 - P[b], q2 - P[b])
            long = np.sqrt((old @ old) * (new @ new))
            if long <= 0 or old @ new < 0.25 * long:
                return None                                       # it would turn over
        return to

    def run(self, target, most):
        """The cheapest first, of all of him: one that must leave its piece of the picture is dearer, but no more than that, or whatever
        has no seams (a hat, a sword) would go in place of what has."""
        left, waiting = int(self.alive.sum()), []
        while left > target and self.heap:
            item = heapq.heappop(self.heap)
            dear, a, b, sa, sb, strict = item
            if self.stamp[a] != sa or self.stamp[b] != sb:
                continue
            # (Where much cannot be cut - a haft bound with cord, a mane - the rest would be cut to nothing for it: an axe's blade, a leg.)
            if self.off(a, b) > most:
                continue
            to = self.moved(a, b, strict)
            if to is None:
                if strict:
                    area = sum(np.linalg.norm(np.cross(*(self.P[self.spot[self.T[f][1:]]] - self.P[self.spot[self.T[f][0]]]))) for f in self.faces[a]) / 2
                    heapq.heappush(self.heap, (2 * dear + area * TORN ** 2, a, b, sa, sb, False))
                else:
                    waiting.append(item)
                continue
            for f in list(self.faces[a]):
                t = self.T[f]
                if b in self.spot[t]:
                    self.alive[f] = False
                    left -= 1
                    for w in t:
                        self.faces[self.spot[w]].discard(f)
                else:
                    for k in range(3):
                        if self.spot[t[k]] == a:
                            t[k] = to[int(t[k])]
                    self.faces[b].add(f)
            self.faces[a] = set()
            self.Q[b] += self.Q[a]
            self.stamp[a] += 1
            self.stamp[b] += 1
            for i in {int(self.spot[w]) for f in self.faces[b] for w in self.T[f]} - {b}:
                self.offer(b, i)
        self.heap += waiting
        heapq.heapify(self.heap)
        return left

    def left(self):
        return self.T[self.alive]


def pieces(V, T):
    """Which loose piece each triangle is of."""
    _, spot = np.unique(V['p'], axis=0, return_inverse=True)
    S = spot.reshape(-1)[T]
    own = np.arange(S.max() + 1)
    while True:
        low = np.minimum.reduceat(own[S].min(1)[np.argsort(S.reshape(-1), kind='stable') // 3], np.flatnonzero(np.diff(np.sort(S.reshape(-1)), prepend=-1)))
        new = own.copy()
        new[np.unique(S)] = np.minimum(new[np.unique(S)], low)
        if (new == own).all():
            break
        own = new
    return own[S[:, 0]]


def strings(V, T, height):
    """Which triangles are of a long thing of next to none (a bowstring): it cannot be made of fewer."""
    which, out = pieces(V, T), np.zeros(len(T), bool)
    for w in np.unique(which):
        of = which == w
        p = V['p'][T[of]].reshape(-1, 3)
        if of.sum() <= 60 and np.linalg.norm(np.ptp(p, 0)) > 0.3 * height:
            out |= of
    return out


def packed(V, T):
    kept, to = np.unique(T, return_inverse=True)
    return V[kept], to.reshape(-1, 3)


def true_colours(V, T, pic, fine, height):
    """Each triangle that shows another piece of the picture than it lies on takes one spot of it: the likest to what is there."""
    p, c, _, _ = surface(V, T, pic, height)
    k = len(BARY)
    near = fine[0].query(p, k=3)[1]
    want = fine[1][near].mean(1).reshape(-1, k, 4)
    mean = want.mean(1)
    mine = np.linalg.norm(c.reshape(-1, k, 4) - want, axis=2).mean(1)
    flat = np.linalg.norm(want - mean[:, None], axis=2).mean(1)
    bad = np.flatnonzero(mine > flat + 0.045)
    if not len(bad):
        return V, T, 0
    V, T, add = V, T.copy(), []
    for f in bad:
        about = near.reshape(-1, k * 3)[f]
        best = about[np.linalg.norm(fine[1][about] - mean[f], axis=1).argmin()]
        corners = V[T[f]].copy()
        corners['uv'] = np.round(fine[2][best] * 65535).astype(int)
        T[f] = np.arange(3) + len(V) + 3 * len(add)
        add.append(corners)
    return np.concatenate([V] + add), T, len(bad)


def work(path, out, check):
    f = File(path)
    pic = Picture(path[:-4] + '.webp')
    own = lambda V, T: T[~optional(V['n'][T, 3]).any(1)]
    V0, T0 = f.lods[0]
    p, c, u, _ = surface(V0, own(V0, T0), pic, f.height)
    fine = cKDTree(p), c, u
    said = ['%d: %.3f' % (len(own(V, T)), astray(V, own(V, T), pic, fine, f.height)) for V, T in f.lods]
    name = os.path.basename(path)[:-4]
    if check:
        return '%-16s %s' % (name, '   '.join(said))
    V, base = V0, own(V0, T0)
    levels = f.lods[:1]
    big = max(f.height, np.ptp(V0['p'][base.reshape(-1)], 0).max()) / f.height      # (a spider is wide and low)
    aims = [len(own(*f.lods[1])) / len(base)] + list(KEEP)         # (the medium one as large as export3d.py made it; the others shares of that)
    for level, share in enumerate(aims):
        lines = strings(V, base, f.height) if level < 2 else np.zeros(len(base), bool)
        # He, his weapon and his shield each by itself, or the one would be cut to nothing to spare the others.
        main = f.part[V['b'][np.arange(len(V)), V['w'].argmax(1)]][base[:, 0]]
        what = np.where(lines, -1, np.where((main == WEAPON) | (main == SHIELD), main.astype(int), 0))
        # And each loose piece of any size: a haft that cannot be cut would have all that was meant for the axe's head.
        loose = pieces(V, base)
        for w in np.unique(loose):
            of = (loose == w) & (what >= 0)
            if of.sum() >= 24 and np.linalg.norm(np.ptp(V['p'][base[of]].reshape(-1, 3), 0)) > 0.06 * f.height:
                what[of] = 1000 + w
        left = [base[lines]]
        for w in np.unique(what[what >= 0]):
            of, size = base[what == w], lambda t: np.ptp(V['p'][t].reshape(-1, 3), 0)
            for more in np.arange(share, min(1, share + 0.4), 0.12):
                cut = Cut(V, of, pic, f.part, f.height)
                cut.run(int(len(of) * more), MOST[level] * big)
                now = cut.left()
                if len(now) and (size(of) - size(now)).max() < 0.02 * f.height * big * max(level, 1):
                    break                                         # (else it has lost an end: a blade is flat, and goes inward unseen)
            left.append(now if len(now) else of)
        v, t = packed(V, np.concatenate(left))
        if level == 0:
            whole = v, t
        v, t, spots = true_colours(v, t, pic, fine, f.height)
        v, t = packed(v, t)
        said.append('-> %d (%d in one colour): %.3f' % (len(t), spots, astray(v, t, pic, fine, f.height)))
        if level < 2 and len(f.lods) > level + 1:
            # What only some wear stays as hair3d.py made it for this level.
            W, S = f.lods[level + 1]
            S = S[optional(W['n'][S, 3]).all(1)]
            if len(S):
                w, s = packed(W, S)
                t = np.concatenate([t, s + len(v)])
                v = np.concatenate([v, w])
        levels.append((v, t))
        if level == 0:
            V, base = whole
    f.lods = levels
    f.write(os.path.join(out, name + '.bin'))
    return '%-16s %s' % (name, '   '.join(said))


def main():
    args = sys.argv[1:]
    here = os.path.dirname(os.path.abspath(__file__))
    models = args[args.index('--models') + 1] if '--models' in args else os.path.join(here, '../../../game/web/models')
    out = args[args.index('--out') + 1] if '--out' in args else models
    asked = [a for i, a in enumerate(args) if not a.startswith('--') and (i == 0 or args[i - 1] not in ('--models', '--out'))]
    paths = [os.path.join(models, a + '.bin') for a in asked] or [p for p in sorted(glob.glob(os.path.join(models, '*.bin'))) if open(p, 'rb').read(4) == b'ISKN']
    from concurrent.futures import ProcessPoolExecutor
    with ProcessPoolExecutor(8) as pool:
        for said in pool.map(work, paths, [out] * len(paths), ['--check' in args] * len(paths)):
            print(said, flush=True)


if __name__ == '__main__':
    main()
