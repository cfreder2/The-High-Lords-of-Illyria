"""The wights' hair, so that no two in a band look alike: the mane the model came with is made one choice of several, over a bare scalp.

    $BPY -I tools/models/soldiers/wighthair3d.py [--models game/web/models] [--unit wight]

The very last step, after lods3d.py, at every level of detail; not twice on one file. It writes the fourth number of a vertex's normal, as
hair3d.py does: 12 the whole mane; 13 a few wet strands; 14 what is left on one side of his head; 15 a thin curtain about a bald crown;
16 a matted crop; 17 a beard. Which of them a man has, kSoldierVs settles by his own die (or none: he is bald)."""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np  # noqa: E402
from scipy.spatial import cKDTree  # noqa: E402

from hair3d import HEAD, VT, cast, picture, way  # noqa: E402
from stand3d import Bin  # noqa: E402

MANE, STRANDS, SIDE, CURTAIN, CROP, BEARD = 12, 13, 14, 15, 16, 17
SKULL, HALF = np.array([0.058, 0.0, 1.985]), np.array([0.106, 0.080, 0.100])        # its middle and half its length, breadth and height
ROWS, COLS = 30, 48
DEG = math.pi / 180


def arg(name, default):
    return sys.argv[sys.argv.index(name) + 1] if name in sys.argv else default


def window(img, good, side):
    """The corner (x, y) of the squarest piece of the picture that is all good."""
    c = np.cumsum(np.cumsum(np.pad(good.astype(float), ((1, 0), (1, 0))), 0), 1)
    full = c[side:, side:] - c[:-side, side:] - c[side:, :-side] + c[:-side, :-side]
    y, x = np.unravel_index(np.argmax(full), full.shape)
    print('  a piece of %d, %.0f%% good, at %d, %d' % (side, 100 * full[y, x] / side ** 2, x, y))
    return x, y


def make(P, N, uv, T, code, bone):
    V = np.zeros(len(P), VT)
    V['p'], V['uv'] = P, np.round(np.clip(uv, 0, 1) * 65535)
    V['n'][:, :3] = np.round(N * 127)
    V['n'][:, 3] = code
    V['b'][:, 0], V['w'][:, 0] = bone, 255
    return V, np.asarray(T)


def normals(P, T):
    n = np.zeros_like(P)
    f = np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]])
    for k in range(3):
        np.add.at(n, T[:, k], f)
    return n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)


class Scalp:
    """How far out from the middle of his skull his skin is, every way: where the mane hid nothing, by what is there about it."""

    def __init__(self, P, T):
        self.az, self.el = np.arange(COLS) * 2 * math.pi / COLS - math.pi, np.linspace(90, -68, ROWS) * DEG
        A, E = np.meshgrid(self.az, self.el)
        w = way(A, E).reshape(-1, 3)
        guess = 1 / np.linalg.norm(w / HALF, axis=1)
        for s in np.linspace(0, 1, 60):                          # his neck, below and behind
            c = np.array([0.012, 0, 1.79]) * (1 - s) + np.array([0.040, 0, 1.95]) * s - SKULL
            b, q = w @ c, c @ c - 0.056 ** 2
            d = b * b - q
            guess = np.maximum(guess, np.where(d > 0, b + np.sqrt(np.maximum(d, 0)), 0))
        r = cast(P, T, SKULL, w)
        known = (r > guess * 0.72) & (r < guess * 1.32)
        off = np.where(known, r - guess, 0.0).reshape(ROWS, COLS)
        self.known = known.reshape(ROWS, COLS)
        for _ in range(900):
            up, down = np.vstack([off[:1], off[:-1]]), np.vstack([off[1:], off[-1:]])
            mean = (up + down + np.roll(off, 1, 1) + np.roll(off, -1, 1)) / 4
            off = np.where(self.known, off, mean * 0.985)
        off[0] = off[0].mean()
        self.r = guess.reshape(ROWS, COLS) + off

    def out(self, az, el):
        x = (az + math.pi) / (2 * math.pi) * COLS
        y = np.clip((90 - el / DEG) / 158 * (ROWS - 1), 0, ROWS - 1.001)
        i, j = int(y), int(math.floor(x))
        u, v = y - i, x - j
        g = lambda a, b: self.r[a, b % COLS]
        return (g(i, j) * (1 - v) + g(i, j + 1) * v) * (1 - u) + (g(i + 1, j) * (1 - v) + g(i + 1, j + 1) * v) * u

    def mesh(self, level, patch, bone):
        step = (1, 2, 3, 4)[level]
        rows, cols = sorted(set(range(0, ROWS, step)) | {ROWS - 1}), list(range(0, COLS, step))
        A, E = np.meshgrid(self.az[cols], self.el[rows])
        k = self.known[np.ix_(rows, cols)]
        r = self.r[np.ix_(rows, cols)] * np.where(k, 0.972, 1.0)     # (its edge goes in under the skin he has)
        P = SKULL + way(A, E) * r[..., None]
        n, m = len(rows), len(cols)
        T = []
        for i in range(n - 1):
            for j in range(m):
                q = (i * m + j, i * m + (j + 1) % m, (i + 1) * m + (j + 1) % m, (i + 1) * m + j)
                if not all(k.reshape(-1)[list(q)]):
                    T += [(q[0], q[3], q[2]), (q[0], q[2], q[1])]
        T, P = np.array(T), P.reshape(-1, 3)
        u = np.stack([np.abs(A.reshape(-1)) / math.pi, (math.pi / 2 - E.reshape(-1)) / 2.8], 1)
        return make(P, normals(P, T), patch[0] + u * patch[1], T, 0, bone)

    def ear(self, side, level, patch, bone):
        n, m = ((7, 10), (4, 7), (3, 5), (3, 4))[level]
        a, b = np.meshgrid(np.linspace(0, math.pi, n), np.arange(m) * 2 * math.pi / m, indexing='ij')
        rim = 1 - 0.55 * np.exp(-((a - math.pi * 0.0) / 0.55) ** 2)                 # hollow in its middle
        q = np.stack([np.sin(a) * np.cos(b) * 0.0185, np.cos(a) * 0.0085 * rim, np.sin(a) * np.sin(b) * 0.033 * (1 + 0.18 * np.sin(b))], -1).reshape(-1, 3)
        lean = 0.45
        q = np.stack([q[:, 0] * math.cos(lean) - q[:, 1] * math.sin(lean), q[:, 0] * math.sin(lean) + q[:, 1] * math.cos(lean), q[:, 2]], 1)
        q[:, 0] -= q[:, 2] * 0.25
        c = SKULL + way(np.array(96 * DEG), np.array(-17 * DEG)) * (self.out(96 * DEG, -17 * DEG) + 0.006)
        T = [t for i in range(n - 1) for j in range(m) for t in ((i * m + j, i * m + (j + 1) % m, (i + 1) * m + j), (i * m + (j + 1) % m, (i + 1) * m + (j + 1) % m, (i + 1) * m + j))]
        P, T = (c + q) * (1, side, 1), np.array(T)
        mid = P.mean(0)
        f = np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]])
        if (f * (P[T].mean(1) - mid)).sum() < 0:
            T = T[:, ::-1]
        return make(P, normals(P, T), patch[0] + np.clip(0.3 + q[:, [0, 2]] * 6, 0, 1) * patch[1], T, 0, bone)

    def lock(self, rng, level, code, patch, bone, az, el, over, fall, wide, lift=0.004, drift=0.0, wild=0.006):
        """One lock: from its root over his head, `over` radians down, then hanging `fall` metres."""
        n = (7, 4, 3, 2)[level]
        wide *= (1, 1.25, 1.9, 2.6)[level]
        line, r0 = [], None
        a = over * 0.1
        ripe, turn = rng.uniform(0, 6.28), rng.uniform(-1, 1)
        reach = over * 0.11 + fall
        for s in np.linspace(0, 1, n) * reach:
            e = el - min(s / 0.11, over)
            z = az + drift * min(s / 0.11, over)
            low = max(s - over * 0.11, 0)
            r = self.out(z, e) + lift * min(1, s / 0.02) + wide * 0.35
            q = SKULL + way(np.array(z), np.array(e)) * r
            if low:
                out = way(np.array(z), np.array(0.0))
                q = q - np.array([0, 0, low]) + out * low * (0.10 - 0.35 * low)
            sway = wild * (s / max(reach, 1e-6)) * math.sin(ripe + s * 46)
            line.append(q + way(np.array(z + math.pi / 2), np.array(0.0)) * (sway + 0.012 * turn * s / max(reach, 1e-6)))
        line = np.array(line)
        go = np.gradient(line, axis=0)
        go /= np.maximum(np.linalg.norm(go, axis=1, keepdims=True), 1e-9)
        out = line - SKULL
        out -= (out * go).sum(1)[:, None] * go
        out /= np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-9)
        side = np.cross(go, out)
        t = np.linspace(0, 1, n)
        w = wide * np.minimum(1, 0.55 + t * 3) * (1 - 0.92 * t ** 2.2)
        P = np.stack([line - side * w[:, None], line + out * (w * 0.45)[:, None], line + side * w[:, None], line - out * (w * 0.3)[:, None]], 1).reshape(-1, 3)
        T = []
        for i in range(n - 1):
            for k in range(4):
                p, q = i * 4 + k, i * 4 + (k + 1) % 4
                T += [(p, q, p + 4), (q, q + 4, p + 4)]
        T = np.array(T)
        f = np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]])
        if (f * (P[T].mean(1) - line[np.repeat(np.arange(n - 1), 8)])).sum() < 0:
            T = T[:, ::-1]
        u0, across = rng.uniform(0, 0.8), np.tile([0, 0.1, 0.2, 0.1], n)
        return make(P, normals(P, T), patch[0] + np.stack([u0 + across, np.repeat(t, 4)], 1) * patch[1], T, code, bone)


def under(P, T, V, level, patch, head):
    """What the mane hid that was never made: the back of his neck, the slope of his shoulders and the hinge of his jaw. Plain
    round forms run together and smoothed, a little within the skin he has, and moving as the skin nearest them does."""
    import bmesh
    import bpy
    from mathutils import Matrix, Vector
    bm = bmesh.new()

    def ball(c, half):
        bmesh.ops.create_icosphere(bm, subdivisions=4, radius=1, matrix=Matrix.Translation(c) @ Matrix.Diagonal((*half, 1)))

    def limb(a, b, ra, rb):
        for t in np.linspace(0, 1, 14):
            ball(Vector(a).lerp(Vector(b), t), [ra + (rb - ra) * t] * 3)
    limb((-0.005, 0, 1.68), (0.040, 0, 1.92), 0.066, 0.050)
    ball((0.010, 0, 1.615), (0.128, 0.205, 0.125))
    ball((0.098, 0, 1.895), (0.062, 0.050, 0.046))
    for k in (-1, 1):
        limb((0.0, k * 0.02, 1.80), (-0.012, k * 0.215, 1.69), 0.046, 0.052)
        ball((-0.055, k * 0.10, 1.63), (0.066, 0.085, 0.10))
    me = bpy.data.meshes.new('under')
    bm.to_mesh(me)
    bm.free()
    ob = bpy.data.objects.new('under', me)
    bpy.context.scene.collection.objects.link(ob)
    m = ob.modifiers.new('one', 'REMESH')
    m.mode, m.voxel_size = 'VOXEL', 0.008
    m = ob.modifiers.new('soft', 'SMOOTH')
    m.factor, m.iterations = 0.5, 14
    m = ob.modifiers.new('few', 'DECIMATE')
    m.ratio = (0.12, 0.045, 0.018, 0.008)[level]
    e = ob.evaluated_get(bpy.context.evaluated_depsgraph_get()).to_mesh()
    e.calc_loop_triangles()
    G = np.array([v.co[:] for v in e.vertices])
    N = np.array([v.normal[:] for v in e.vertices])
    F = np.array([t.vertices[:] for t in e.loop_triangles])
    bpy.data.objects.remove(ob)
    c = G[F].mean(1)
    F = F[(c[:, 2] > 1.50) & ((c[:, 0] < 0.055) | (c[:, 2] > 1.76))]
    used = np.unique(F)
    G, N, F = G[used], N[used], np.searchsorted(used, F)
    turn = np.arctan2(G[:, 1], -G[:, 0] + 0.02) / math.pi
    W, F = make(G, N, patch[0] + np.stack([np.abs(turn), (G[:, 2] - 1.5) / 0.46], 1) * patch[1], F, 0, head)
    low = np.unique(T)
    low = low[(P[low, 2] < 1.82) & (P[low, 2] > 1.45)]
    near = low[cKDTree(P[low]).query(G)[1]]
    body = G[:, 2] < 1.835
    W['b'][body], W['w'][body] = V['b'][near[body]], V['w'][near[body]]
    return W, F


def grown(s, level, patch, bone):
    """Every kind of hair there is, a list of locks."""
    rng, got = np.random.default_rng(7), []
    share = (1, 1, 0.6, 0.4)[level]

    def some(n, code, pick):
        for i in range(n):
            put = pick(i / n)                                    # (drawn at every level alike, so that he keeps his locks as he goes away)
            if i % 10 < share * 10:
                got.append(s.lock(np.random.default_rng(code * 1000 + i), level, code, patch, bone, **put))
    u = rng.uniform
    sign = lambda: 1 if u() < 0.5 else -1
    some(18, STRANDS, lambda t: dict(az=sign() * u(58, 178) * DEG, el=u(22, 72) * DEG, over=u(0.5, 1.2), fall=u(0.05, 0.24), wide=u(0.0035, 0.0075), wild=0.012, drift=u(-.15, .15)))
    some(58, SIDE, lambda t: dict(az=u(48, 176) * DEG, el=u(18, 84) * DEG, over=u(0.7, 1.35), fall=u(0.04, 0.17), wide=u(0.008, 0.014), wild=0.008, lift=u(.003, .010)))
    some(74, CURTAIN, lambda t: dict(az=sign() * u(72, 180) * DEG, el=u(8, 38) * DEG, over=u(0.3, 0.7), fall=u(0.16, 0.36), wide=u(0.006, 0.011), wild=0.010, lift=u(.002, .012)))
    some(120, CROP, lambda t: dict(az=sign() * u(0, 1) ** 0.75 * 180 * DEG if t < 0.35 else sign() * u(66, 180) * DEG, el=u(52, 88) * DEG if t < 0.35 else u(-22, 56) * DEG,
                                   over=u(0.28, 0.50), fall=u(0.0, 0.02), wide=u(0.009, 0.016), lift=u(.004, .015), wild=0.012, drift=u(-.5, .5)))
    some(44, BEARD, lambda t: dict(az=sign() * u(0, 1) ** 0.8 * 74 * DEG, el=u(-50, -40) * DEG, over=0.06, fall=u(0.03, 0.14), wide=u(0.0045, 0.009), lift=0.001, wild=0.008))
    return got


def main():
    models = arg('--models', os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../game/web/models'))
    unit = arg('--unit', 'wight')
    path = os.path.join(models, unit + '.bin')
    file = Bin(path)
    albedo, other = picture(os.path.join(models, unit + '.webp'))
    high, wide = albedo.shape[:2]
    whole = high * 2
    table = np.frombuffer(file.table, np.dtype([('part', 'u1'), ('root', 'u1'), ('z', '<u2'), ('j', '<f4', 3)]))
    bone = int(table['root'][table['part'] == HEAD][0])
    lum = albedo[:, :, :3] @ (0.30, 0.59, 0.11)
    cool = albedo[:, :, 2] > albedo[:, :, 0] * 1.03
    x, y = window(albedo, (lum > 0.27) & (lum < 0.62) & cool, 52)
    skin = np.array([x + 3, y + 3]) / (wide, whole), np.array([46, 46]) / (wide, whole)
    fine, lods, sizes = None, [], []
    for level, ((v, n), raw) in enumerate(zip(file.sizes, file.lods)):
        V = np.frombuffer(raw, VT, v).copy()
        T = np.frombuffer(raw, '<u2', n, v * 28).reshape(-1, 3).astype(int)
        assert V['n'][:, 3].max() < MANE, 'done already'
        P, uv = V['p'].astype(float), V['uv'] / 65535.0
        if level == 0:
            # How dark each triangle is within (its corners lie on the picture's seams): and so each corner, by those about it.
            seen = []
            for w in ((1, 1, 1), (4, 1, 1), (1, 4, 1), (1, 1, 4), (4, 4, 1), (1, 4, 4), (4, 1, 4)):
                q = (uv[T] * (np.array(w) / sum(w))[None, :, None]).sum(1)
                seen.append(lum[np.clip((q[:, 1] * whole).astype(int), 0, high - 1), np.clip((q[:, 0] * wide).astype(int), 0, wide - 1)] < 0.17)
            black = np.mean(seen, 0)
            dark = np.bincount(T.ravel(), np.repeat(black, 3), len(P)) / np.maximum(np.bincount(T.ravel(), minlength=len(P)), 1) > 0.5
            dark &= (P[:, 2] > 1.54) & (np.abs(P[:, 1]) < 0.26) & ((P[:, 0] < 0.128) | (P[:, 2] > 2.035))
            main_ = table['part'][V['b'][np.arange(len(V)), V['w'].argmax(1)]]
            dark &= (main_ < 2) | (P[:, 2] > 1.70)
            _, spot = np.unique(np.round(P, 5), axis=0, return_inverse=True)
            spot = spot.reshape(-1)
            share = np.bincount(spot, dark) / np.bincount(spot)
            e = spot[np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]])]
            many = np.maximum(np.bincount(e.ravel(), minlength=len(share)), 1)
            for _ in range(4):
                near = np.bincount(e[:, 0], share[e[:, 1]], len(share)) + np.bincount(e[:, 1], share[e[:, 0]], len(share))
                share = np.where(near / many > 0.60, 1.0, np.where(near / many < 0.25, 0.0, share))
            hair = share[spot] > 0.5
            # And whatever scraps would be left hanging by themselves about his head.
            from scipy.sparse import coo_matrix
            from scipy.sparse.csgraph import connected_components
            left = spot[T[~(hair[T].sum(1) >= 1)]]
            e = np.concatenate([left[:, [0, 1]], left[:, [1, 2]]])
            _, lump = connected_components(coo_matrix((np.ones(len(e)), (e[:, 0], e[:, 1])), (len(share), len(share))), False)
            size = np.bincount(lump, minlength=lump.max() + 1)
            low = np.full(len(size), 9.0)
            np.minimum.at(low, lump[spot], P[:, 2])
            hair |= (size[lump[spot]] < 90) & (low[lump[spot]] > 1.60) & (P[:, 0] < 0.13)
            mid = P[T].mean(1)
            mane = hair[T].any(1) | ((black > 0.4) & (mid[:, 2] > 1.54) & (np.abs(mid[:, 1]) < 0.26) & ((mid[:, 0] < 0.128) | (mid[:, 2] > 2.035)))
            fine = cKDTree(mid), mane
            bare = T[~mane]
            scalp = Scalp(P, bare[(P[bare][:, :, 2].min(1) > 1.70)])
            yes = np.zeros((high, wide), bool)
            strand = T[hair[T].all(1)]
            for a in np.linspace(0, 1, 9):
                for b in np.linspace(0, 1 - a, 7):
                    q = (uv[strand] * np.array([a, b, 1 - a - b])[None, :, None]).sum(1)
                    yes[np.clip((q[:, 1] * whole).astype(int), 0, high - 1), np.clip((q[:, 0] * wide).astype(int), 0, wide - 1)] = True
            x, y = window(albedo, (lum < 0.16) & (lum > 0.02) & ~(albedo[:, :, 0] > albedo[:, :, 2] * 1.25), 72)
            lock = np.array([x + 3, y + 3]) / (wide, whole), np.array([66, 66]) / (wide, whole)
        else:
            mane = fine[1][fine[0].query(P[T].mean(1))[1]]
        parts = []
        for tris, code in ((T[~mane], None), (T[mane], MANE)):
            used = np.unique(tris)
            W = V[used].copy()
            if code:
                W['n'][:, 3] = code
            parts.append((W, np.searchsorted(used, tris)))
        head = scalp.mesh(level, skin, bone)
        parts += [under(P, T[~mane], V, level, skin, bone), head, scalp.ear(1, level, skin, bone), scalp.ear(-1, level, skin, bone)] + grown(scalp, level, lock, bone)
        base = np.cumsum([0] + [len(p[0]) for p in parts])
        V, T = np.concatenate([p[0] for p in parts]), np.concatenate([p[1] + b for p, b in zip(parts, base)])
        assert len(V) < 65536
        raw = V.tobytes() + T.astype('<u2').tobytes()
        lods.append(raw + b'\0' * (-len(raw) % 4))
        sizes.append((len(V), T.size))
        print('%s level %d: %d triangles of mane, %d in all' % (unit, level, mane.sum(), len(T)))
    file.lods, file.sizes = lods, sizes
    file.write(path)


if __name__ == '__main__':
    main()
