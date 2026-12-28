"""Hair, so that no two men of a rank have the same: marks what in a finished model is hair and what is skin, for the game to
colour by the man (kSoldierFs), and adds what he may wear his own way: a beard, long hair, a cap, a hood, a coif, a hat (kSoldierVs
shows each man what is his).

    $BPY -I tools/models/soldiers/hair3d.py UNIT... [--models game/web/models]

After export3d.py and stand3d.py (and hats3d.py), on the .bin and its .webp; run again, it takes off what it put on before. It
writes the fourth number of a vertex's normal, nought till then: 1 his own hair; 2 a beard; 3 long hair; 4 a cap; 5 a hood; 6 a coif;
7 a hat; 8 his skin; 9 to 11 the fuzz of his own hair, by its height. Beards and hair are skins of it one above another, in which the
game leaves only the strands: of a beard's and of long hair's vertices the coordinates are no place in the picture, but how high
in the skins it is (0 to 1) and how thick it grows there."""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np  # noqa: E402
from PIL import Image  # noqa: E402
from scipy.spatial import cKDTree  # noqa: E402

from stand3d import Bin  # noqa: E402

VT = np.dtype([('p', '<f4', 3), ('n', 'i1', 4), ('uv', '<u2', 2), ('b', 'u1', 4), ('w', 'u1', 4)])
HEAD = 1                                       # carve.py's number for it
OWN, BEARD, LONG, CAP, HOOD, COIF, HAT, SKIN, FUZZ = 1, 2, 3, 4, 5, 6, 7, 8, 9
CROP = 0.89                                    # how near its middle kSoldierVs draws the hair in, cropped or under a cap
WORK = os.path.expanduser(os.environ.get('TRIPO_WORK') or '~/Downloads/tripo_work')
SLOT = (0.75, 0.25, 0.25)                      # where in the archers' picture the hats' is: its corner and its size, of the whole
# How each sits: metres to its own unit (fore and aft, across, up), where its crown comes (from the crown of his cropped head), how
# far forward, and whether it is turned about. (Of a man of two metres.)
HATS = {
    CAP: ('cap', (0.335, 0.350, 0.255), 0.012, 0.000, 1), HOOD: ('hood', (0.560, 0.520, 0.560), 0.034, 0.004, 1),
    COIF: ('coif', (0.375, 0.400, 0.330), 0.010, 0.000, 1), HAT: ('bycocket', (0.352, 0.352, 0.215), 0.040, 0.000, -1),
}
KINDS = {                                      # what each may have; `nose`: how high its tip is, where a lock before it hides it; `hair`: which of its colours are hair (r, g, b, height share of the head)
    'archers': dict(adds=(BEARD, LONG, HATS), wide=100, lip=-15, fuzz=True, open=True),
    'light_infantry': dict(adds=(BEARD,)), 'pikemen': dict(adds=(BEARD,)), 'warrior': dict(adds=(BEARD,), nose=1.856, fuzz=True, behind=0.09), 'journeyman': dict(adds=(BEARD,), nose=1.817, wide=62, fuzz=True),
    'berserker': dict(fuzz=True, open=True), 'giants': dict(lum=0.62, open=True), 'wizards': dict(last=True),
    'dwarf_grenadier': dict(hair=lambda r, g, b, up: (r - b > 0.19) & (up < 0.52), lum=0.7),
}


def picture(path):
    a = np.asarray(Image.open(path).convert('RGBA'), float) / 255
    h = a.shape[0] // 2
    return a[:h], a[h:2 * h]


def at(img, uv, whole):
    """The picture's mean about each uv (of the whole sheet, both halves of it)."""
    h, w = img.shape[:2]
    x, y = (uv[:, 0] * w).astype(int), (uv[:, 1] * whole).astype(int)
    return np.mean([img[np.clip(y + j, 0, h - 1), np.clip(x + i, 0, w - 1)] for i in (-3, 0, 3) for j in (-3, 0, 3)], 0)


def cast(P, T, c, ways):
    """How far from c the outermost of the triangles is, each of these ways; 0: none."""
    a, b, d = P[T[:, 0]] - c, P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]]
    out = np.zeros(len(ways))
    for i, w in enumerate(ways):
        h = np.cross(w, d)
        det = (b * h).sum(1)
        ok = np.abs(det) > 1e-12
        f = np.where(ok, 1 / np.where(ok, det, 1), 0)
        u = -f * (a * h).sum(1)
        q = np.cross(-a, b)
        v = f * (q @ w)
        t = f * (d * q).sum(1)
        t = t[ok & (u >= -1e-4) & (v >= -1e-4) & (u + v <= 1.0001) & (t > 0)]
        out[i] = t.max() if len(t) else 0
    return out


def way(az, el):
    return np.stack([np.cos(el) * np.cos(az), np.cos(el) * np.sin(az), np.sin(el)], -1)


def smooth(r, times, round_):
    for _ in range(times):
        up, down = np.vstack([r[:1], r[:-1]]), np.vstack([r[1:], r[-1:]])
        side = (np.roll(r, 1, 1) + np.roll(r, -1, 1)) if round_ else (np.hstack([r[:, :1], r[:, :-1]]) + np.hstack([r[:, 1:], r[:, -1:]]))
        r = 0.4 * r + 0.15 * (up + down + side)
    return r


def sheet(at, uv, closed, code, bone):
    """A grid of points (rows, columns, 3) as vertices and triangles, its normals its own; `closed`: its columns meet."""
    n, m = at.shape[:2]
    du = np.gradient(np.concatenate([at[:, -2:-1], at, at[:, 1:2]], 1), axis=1)[:, 1:-1] if closed else np.gradient(at, axis=1)
    nor = np.cross(du, np.gradient(at, axis=0))
    nor /= np.maximum(np.linalg.norm(nor, axis=-1, keepdims=True), 1e-9)
    mid = at.mean((0, 1))
    if ((at - mid) * nor).sum() < 0:
        nor = -nor
    V = np.zeros(n * m, VT)
    V['p'] = at.reshape(-1, 3)
    V['n'][:, :3] = np.round(nor.reshape(-1, 3) * 127)
    V['n'][:, 3] = code
    V['uv'] = np.round(np.clip(uv.reshape(-1, 2), 0, 1) * 65535)
    V['b'][:, 0], V['w'][:, 0] = bone, 255
    i = np.arange(n * m).reshape(n, m)
    q = np.stack([i[:-1, :-1], i[1:, :-1], i[1:, 1:], i[:-1, 1:]], -1).reshape(-1, 4)
    T = np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]])
    # Wound as its normals face.
    a, b, c = (V['p'][T[:, k]] for k in range(3))
    if (np.cross(b - a, c - a) * V['n'][T[:, 0], :3]).sum() < 0:
        T = T[:, ::-1]
    return V, T


def finer(P, N, D, T):
    """Each triangle cut in four."""
    e = np.sort(np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]]), 1)
    e, back = np.unique(e, axis=0, return_inverse=True)
    m = back.reshape(3, -1).T + len(P)
    half = lambda a: np.concatenate([a, (a[e[:, 0]] + a[e[:, 1]]) / 2])  # noqa: E731
    N = half(N)
    N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-9)
    return half(P), N, half(D), np.concatenate([np.stack([T[:, 0], m[:, 0], m[:, 2]], 1), np.stack([T[:, 1], m[:, 1], m[:, 0]], 1), np.stack([T[:, 2], m[:, 2], m[:, 1]], 1), m])


def block(P, N, uv, T, code, bone):
    """Those triangles alone, as vertices of the head's."""
    used = np.unique(T)
    V = np.zeros(len(used), VT)
    V['p'] = P[used]
    V['n'][:, :3] = np.round(N[used] * 127)
    V['n'][:, 3] = code
    V['uv'] = np.round(np.clip(uv[used], 0, 1) * 65535)
    V['b'][:, 0], V['w'][:, 0] = bone, 255
    return V, np.searchsorted(used, T)


def ease(x):
    x = np.clip(x, 0, 1)
    return x * x * (3 - 2 * x)


def extras(unit, P, N, uv, T, head, hair, albedo, normals, whole, height, bone, says, level, spots):
    """The things put on, at this level of detail."""
    k, adds, deg = height / 2.0, says.get('adds', ()), math.radians
    t = at(albedo, uv, whole)
    skin = (t[:, 0] - t[:, 2] > 0.09) & (t[:, 0] - t[:, 1] > 0.03) & (t[:, :3] @ (0.30, 0.59, 0.11) > 0.22) & (at(normals, uv, whole)[:, 3] > 0.7)
    nose = P[head & skin & ~hair & (np.abs(P[:, 1]) < 0.025 * k)]
    if 'nose' in says:
        nose = P[head & (np.abs(P[:, 1]) < 0.03 * k) & (np.abs(P[:, 2] - says['nose']) < 0.014 * k)]
    tip = spots.setdefault('tip', nose[nose[:, 0].argmax()] if len(nose) else None)
    out_ = []
    if says.get('fuzz') and level == 0:
        # A soft edge to the hair he has.
        rim = np.zeros(len(P), bool)
        own = T[hair[T].all(1)]
        mixed = T[hair[T].any(1) & ~hair[T].all(1)]
        rim[mixed.ravel()] = True
        _, spot = np.unique(np.round(P, 5), axis=0, return_inverse=True)
        rim = np.bincount(spot.reshape(-1), rim)[spot.reshape(-1)] > 0
        for i in range(3):
            up = np.where(rim, 0.0005, 0.0025 + 0.0030 * i)[:, None] * k
            out_.append(block(P + N * up - np.array([0, 0, 0.0012 * i * k]) * ~rim[:, None], N, uv, own, FUZZ + i, bone))
    if not adds or level > 2:                 # (of a crowd nobody sees it)
        return out_
    # The skull, about where it is widest: the middle of it, not of what hangs from it.
    c = np.array([tip[0] - 0.115 * k, 0.0, tip[2] + 0.02 * k])
    ht = T[head[T].any(1)]
    mid = spots.setdefault('mid', P[hair].mean(0) if hair.any() else c)
    drawn = np.where(hair[:, None], mid + (P - mid) * CROP, P)
    if BEARD in adds:
        def grows(p):
            """How thick a beard is there (0 to 1), and how long."""
            v = p - c
            az, el = np.arctan2(v[:, 1], v[:, 0]), np.arctan2(v[:, 2], np.hypot(v[:, 0], v[:, 1]))
            b = np.abs(az) / deg(says.get('wide', 92))
            # From under his nose, up to his ears, down round the jaw to his throat; not on his lips.
            upper = deg(says.get('lip', -18) - 2) - 0.07 * np.sin(np.clip(b / 0.4, 0, 1) * math.pi) + ease((b - 0.35) / 0.65) * deg(24)
            lower = deg(-66) + np.minimum(b, 1) ** 2 * deg(34)
            d = ease((upper - el) / deg(7)) * ease((el - lower) / deg(12)) * ease((1 - b) / 0.12)
            lip = np.hypot(az / deg(15), (el - deg(says.get('lip', -18) - 14)) / deg(2.6))
            d *= ease((lip - 0.7) / 0.5)
            chin = ease((deg(-30) - el) / deg(22)) * np.clip(1.15 - b * 1.3, 0, 1)
            return d, (0.007 + 0.021 * chin) * k
        face = (t[:, 0] - t[:, 2] > 0.05) | hair
        # (By their middles and the middles of their sides too: a big triangle of his cheek with all three corners off the beard left a notch in it.)
        F = ht[face[ht].all(1)]
        w = np.array([(1, 0, 0), (0, 1, 0), (0, 0, 1), (.5, .5, 0), (0, .5, .5), (.5, 0, .5), (1 / 3, 1 / 3, 1 / 3)])
        d = grows(np.einsum('kc,tcx->tkx', w, P[F]).reshape(-1, 3))[0].reshape(-1, len(w))
        F = F[(d > 0).any(1)]
        used = np.unique(F)
        p, n, a, F = P[used], N[used], np.zeros((len(used), 1)), np.searchsorted(used, F)
        for _ in range((2, 1, 0)[level]):
            p, n, a, F = finer(p, n, a, F)
        d, long_ = grows(p)
        F = F[(d[F] > 0.02).any(1)]
        layers = (14, 5, 2)[level]
        for i in range(layers):
            h = (i + 0.35) / layers
            up = n * (0.0012 * k + long_ * h * (0.35 + 0.65 * d))[:, None]
            up[:, 2] -= long_ * h * h * d * 0.75
            keep = F[(d[F] > h * 0.25).any(1)]
            out_.append(block(p + up, n, np.stack([0 * d + h, d], 1), keep, BEARD, bone))
    if LONG in adds:
        n, m = ((17, 33), (9, 17), (5, 9))[level]
        a, b = np.meshgrid(np.linspace(0, 1, n), np.linspace(0, 1, m), indexing='ij')
        # Parted at the crown, drawn back from the face behind the ears and down to the shoulders.
        front, brow = deg(82), 0.40
        az = front + b * (2 * math.pi - 2 * front)
        el = np.where(a < brow, deg(88) - a / brow * deg(88), 0.0)
        r = cast(drawn, ht, c, way(az, el).reshape(-1, 3)).reshape(n, m)
        r = smooth(np.where(r > 0, r, 0.1 * k), 2, False)
        fall = np.clip((a - brow) / (1 - brow), 0, 1)
        side = way(az, 0 * el)
        layers = (5, 3, 1)[level]
        for i in range(layers):
            h = (i + 0.5) / layers
            out = r + (0.006 + 0.016 * h + (0.0035 * np.sin(b * 41 + i * 1.7) + 0.0025 * np.sin(b * 73 + i * 2.9)) * (0.3 + a)) * k
            q = c + way(az, el) * out[..., None]
            q -= side * ((0.030 - 0.010 * h) * k * ease(fall * 1.6) * (0.4 + 0.6 * np.abs(np.cos(az))))[..., None]
            drop = 0.20 - 0.035 * h + 0.016 * np.sin(b * 23 + i * 2.1) + 0.010 * np.sin(b * 57 + i)
            q[..., 2] -= fall * drop * k * (0.42 + 0.58 * np.sin(b * math.pi) ** 0.6)
            thick = ease(np.minimum(b, 1 - b) / 0.10) * (1 - 0.95 * ease((fall - 0.30) / 0.70)) * ease(a / 0.10 + 0.25)
            got = sheet(q, np.stack([0 * a + h, thick], -1), False, LONG, bone)
            out_.append(got)
            if i == 0:
                out_.append(turned(got))
    if HATS in adds:
        art = spots.setdefault('hats', dict(np.load(os.path.join(WORK, 'hats', 'hats.npz'))))
        crown = spots.setdefault('crown', drawn[head][:, 2].max())
        skull = spots.setdefault('skull', (drawn, ht, (drawn[head][:, :2].max(0) + drawn[head][:, :2].min(0)) / 2))
        for code, (name, size, up, on, turn) in HATS.items():
            rows, F = art['%s%d' % (name, level)], art['%s%dt' % (name, level)]
            p, n = rows[:, :3] * (turn, turn, 1), rows[:, 3:6] * (turn, turn, 1)
            top = art[name + '0'][:, 2].max()
            q = (p - (0, 0, top)) * size * k + (skull[2][0] + on * k, 0.0, crown + up * k)
            n = n / size
            n /= np.linalg.norm(n, axis=1, keepdims=True)
            # Nothing of his head through it: let out where it is tight.
            v = q - c
            far = np.linalg.norm(v, axis=1)
            w = v / far[:, None]
            r = cast(skull[0], skull[1], c, w)
            need = r + np.where((n * w).sum(1) > 0, 0.016 if code == HOOD else 0.010, 0.004) * k
            inside = (r > 0) & (far < need) & (v[:, 2] > (-0.02 if code in (CAP, HAT) else -0.12) * k)
            q = np.where(inside[:, None], c + w * need[:, None], q)
            if code == CAP:
                # Its flaps lie along his cheeks: as it was modelled, on no head, they stand out like wings.
                loose = (r > 0) & (v[:, 2] < 0.045 * k) & (far > need + 0.012 * k)
                lay = ease((0.045 * k - v[:, 2]) / (0.05 * k))
                q = np.where(loose[:, None], c + w * (far + (need + 0.012 * k - far) * lay)[:, None], q)
            place = rows[:, 6:8] * (SLOT[2], SLOT[2] ) + SLOT[:2]
            out_.append(block(q, n, place, F, code, bone))
    return out_


def turned(got):
    """The same, seen from within."""
    V, T = got[0].copy(), got[1][:, ::-1]
    V['n'][:, :3] = -V['n'][:, :3]
    return V, T


def dress(unit, models):
    says = KINDS[unit]
    path = os.path.join(models, unit + '.bin')
    file = Bin(path)
    albedo, normals = picture(os.path.join(models, unit + '.webp'))
    whole = albedo.shape[0] * 2
    table = np.frombuffer(file.table, np.dtype([('part', 'u1'), ('root', 'u1'), ('z', '<u2'), ('j', '<f4', 3)]))
    bone = int(table['root'][table['part'] == HEAD][0])
    lods, sizes, spots = [], [], {}
    for level, ((v, n), raw) in enumerate(zip(file.sizes, file.lods)):
        V = np.frombuffer(raw, VT, v).copy()
        T = np.frombuffer(raw, '<u2', n, v * 28).reshape(-1, 3).astype(int)
        T = T[((V['n'][T, 3] < BEARD) | (V['n'][T, 3] == SKIN)).all(1)]             # (what was put on before)
        kept = np.unique(T)
        V, T = V[kept], np.searchsorted(kept, T)
        P, uv = V['p'].astype(float), V['uv'] / 65535.0
        main = V['b'][np.arange(len(V)), V['w'].argmax(1)]
        head = table['part'][main] == HEAD
        t = at(albedo, uv, whole)
        lum, metal = t[:, :3] @ (0.30, 0.59, 0.11), at(normals, uv, whole)[:, 3]
        top, low = P[head][:, 2].max(), P[head][:, 2].min()
        up = (P[:, 2] - low) / (top - low)
        if says.get('last'):
            hair = main == file.bones - 1
        else:
            hair = head & (metal > 0.7) & (t[:, 3] > 0.9) & (lum < says.get('lum', 0.30)) & (t[:, 0] - t[:, 2] < 0.45)
            if 'hair' in says:
                hair &= says['hair'](t[:, 0], t[:, 1], t[:, 2], up)
            if says.get('behind'):
                hair &= P[:, 0] < says['behind']                      # (the beard he is painted with is let be)
        # A place is hair if most about it is: no lone lock left behind when the rest is drawn in.
        _, spot = np.unique(np.round(P, 5), axis=0, return_inverse=True)
        spot = spot.reshape(-1)
        share = np.bincount(spot, hair) / np.bincount(spot)
        e = spot[np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]])]
        for _ in range(4):
            near = np.bincount(e[:, 0], share[e[:, 1]], len(share)) + np.bincount(e[:, 1], share[e[:, 0]], len(share))
            many = np.maximum(np.bincount(e[:, 0], minlength=len(share)) + np.bincount(e[:, 1], minlength=len(share)), 1)
            share = np.where(near / many > 0.62, 1.0, np.where(near / many < 0.2, 0.0, share))
        hair = (share[spot] > 0.5) & head
        if level == 0:
            spots['of'] = P, hair
        elif not says.get('last'):
            # The coarser levels go by the finest, so that nobody's hair changes colour as he comes nearer.
            fineP, fineHair = spots['of']
            near = np.array([((fineP - p) ** 2).sum(1).argmin() if h else 0 for p, h in zip(P, head)])
            hair = head & fineHair[near] & (metal > 0.5)
        # His skin, wherever it is bare, marked as the hair is: by what most about a place is, so that its colour has no holes.
        warm = (t[:, 0] - t[:, 2] > 0.10) & (t[:, 0] - t[:, 1] > 0.045) & (lum > 0.30) & (lum < 0.85) & (metal > 0.9) & (t[:, 3] > 0.97) & ~hair & (table['part'][main] < 6)
        share = np.bincount(spot, warm) / np.bincount(spot)
        for _ in range(3):
            near = np.bincount(e[:, 0], share[e[:, 1]], len(share)) + np.bincount(e[:, 1], share[e[:, 0]], len(share))
            share = np.where(near / many > 0.55, 1.0, np.where(near / many < 0.25, 0.0, share))
        bare = (share[spot] > 0.5) & ~hair & (metal > 0.7)
        if says.get('open'):
            bare |= head & ~hair & (metal > 0.7) & (t[:, 3] > 0.9)      # (all of a bare head is one or the other)
        if level == 0:
            spots['bare'] = P, bare
        else:
            near = cKDTree(spots['bare'][0]).query(P)[1]
            bare = spots['bare'][1][near] & ~hair
        V['n'][:, 3] = np.where(hair, OWN, np.where(bare, SKIN, 0))
        N = V['n'][:, :3] / np.maximum(np.linalg.norm(V['n'][:, :3].astype(float), axis=1, keepdims=True), 1e-9)
        for mv, mt in extras(unit, P, N, uv, T, head & (metal > 0.7) if unit != 'archers' else head, hair, albedo, normals, whole, file.height, bone, says, level, spots):
            T = np.concatenate([T, mt + len(V)])
            V = np.concatenate([V, mv])
        assert len(V) < 65536
        raw = V.tobytes() + T.astype('<u2').tobytes()
        lods.append(raw + b'\0' * (-len(raw) % 4))
        sizes.append((len(V), T.size))
        print('%s level %d: %d of hair, %d of skin, %d of %d added, %d triangles' % (unit, level, hair.sum(), bare.sum(), ((V['n'][:, 3] > 1) & (V['n'][:, 3] != SKIN)).sum(), len(V), len(T)), flush=True)
    file.lods, file.sizes = lods, sizes
    if HATS in says.get('adds', ()):
        # The hats' picture, in the corner that is free.
        path_ = os.path.join(models, unit + '.webp')
        page, hats = np.asarray(Image.open(path_).convert('RGBA')).copy(), np.asarray(Image.open(os.path.join(WORK, 'hats', 'hats.webp')).convert('RGBA'))
        side = hats.shape[1]
        x, y, half = int(SLOT[0] * page.shape[1]), int(SLOT[1] * page.shape[0]), page.shape[0] // 2
        new = page.copy()
        new[y:y + side, x:x + side], new[y + half:y + half + side, x:x + side] = hats[:side], hats[side:]
        if (np.abs(new.astype(int) - page) > 24).mean() > 1e-4:
            Image.fromarray(new).save(path_, quality=92, method=6, exact=True)
    file.write(path)


if __name__ == '__main__':
    models = sys.argv[sys.argv.index('--models') + 1] if '--models' in sys.argv else os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../game/web/models')
    asked = [a for k, a in enumerate(sys.argv[1:], 1) if not a.startswith('--') and sys.argv[k - 1] != '--models']
    for name in asked:
        if name not in KINDS:
            print('%s: nothing of his to dress' % name)
    for name in [a for a in asked if a in KINDS] if asked else KINDS:
        dress(name, models)
