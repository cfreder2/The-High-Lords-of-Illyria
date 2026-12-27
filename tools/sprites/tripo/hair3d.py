"""Hair, so that no two men of a rank have the same: marks what in a finished model is hair, for the game to colour by the man
(kSoldierFs), and adds what he may wear his own way: a beard, long hair, a cap, a coif (kSoldierVs shows each man what is his).

    $BPY -I tools/sprites/tripo/hair3d.py UNIT... [--models game/web/models]

After export3d.py and stand3d.py, on the .bin and its .webp; run again, it takes off what it put on before. It writes the fourth
number of a vertex's normal, nought till then: 1 his own hair; 2 a beard; 3 long hair; 4 a cap; 5 a coif."""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np  # noqa: E402
from PIL import Image, ImageDraw  # noqa: E402

from stand3d import Bin  # noqa: E402

VT = np.dtype([('p', '<f4', 3), ('n', 'i1', 4), ('uv', '<u2', 2), ('b', 'u1', 4), ('w', 'u1', 4)])
HEAD = 1                                       # carve.py's number for it
OWN, BEARD, LONG, CAP, COIF = 1, 2, 3, 4, 5
CROP = 0.89                                    # how near its middle kSoldierVs draws the hair in, cropped or under a cap
KINDS = {                                      # what each may have; `nose`: how high its tip is, where a lock before it hides it; `hair`: which of its colours are hair (r, g, b, height share of the head)
    'archers': dict(adds=(BEARD, LONG, CAP, COIF), wide=100, lip=-15),
    'light_infantry': dict(adds=(BEARD,)), 'pikemen': dict(adds=(BEARD,)), 'warrior': dict(adds=(BEARD,), nose=1.856), 'journeyman': dict(adds=(BEARD,), nose=1.817, wide=70),
    'berserker': dict(), 'giants': dict(lum=0.62), 'wizards': dict(last=True),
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


def patch(uv, T, good, img, whole):
    """A square of the sheet inside what `good` marks, as wide as may be: (centre, half its side)."""
    h, w = img.shape[:2]
    m = Image.new('L', (w, h))
    d = ImageDraw.Draw(m)
    for t in T[good[T].all(1)]:
        d.polygon([(uv[i, 0] * w, uv[i, 1] * whole) for i in t], fill=255)
    a = np.asarray(m, float) / 255
    s = np.pad(a.cumsum(0).cumsum(1), ((1, 0), (1, 0)))
    for k in (96, 72, 56, 44, 32, 24, 16, 10, 7, 5):
        k = k * w // 1024 + 1
        tot = s[k:, k:] - s[:-k, k:] - s[k:, :-k] + s[:-k, :-k]
        y, x = np.unravel_index(tot.argmax(), tot.shape)
        if tot[y, x] > (0.97 if k > 12 else 0.8) * k * k:
            return np.array([(x + k / 2) / w, (y + k / 2) / whole]), np.array([k / 2 / w, k / 2 / whole]) * 0.94
    y, x = np.unravel_index(tot.argmax(), tot.shape)      # (mere specks of it: about the best of them)
    return np.array([(x + k / 2) / w, (y + k / 2) / whole]), np.array([k / 2 / w, k / 2 / whole]) * 0.94


def wear(spot, u, v):
    """Coordinates on a patch, 0 to 1 and back again."""
    c, half = spot
    fold = lambda x: np.abs((x % 2) - 1) * 2 - 1  # noqa: E731
    return np.stack([c[0] + half[0] * fold(u), c[1] + half[1] * fold(v)], -1)


def extras(unit, P, uv, T, head, hair, albedo, normals, whole, height, bone, says, fine, spots):
    """The things put on, at this level of detail."""
    k, adds = height / 2.0, says['adds']
    # The skull, about where it is widest: the middle of it, not of what hangs from it.
    t = at(albedo, uv, whole)
    skin = (t[:, 0] - t[:, 2] > 0.09) & (t[:, 0] - t[:, 1] > 0.03) & (t[:, :3] @ (0.30, 0.59, 0.11) > 0.22) & (at(normals, uv, whole)[:, 3] > 0.7)
    nose = P[head & skin & ~hair & (np.abs(P[:, 1]) < 0.025 * k)]
    if 'nose' in says:
        nose = P[head & (np.abs(P[:, 1]) < 0.03 * k) & (np.abs(P[:, 2] - says['nose']) < 0.014 * k)]
    tip = spots.setdefault('tip', nose[nose[:, 0].argmax()] if len(nose) else None)
    out_, c = [], np.array([tip[0] - 0.115 * k, 0.0, tip[2] + 0.02 * k])
    ht = T[head[T].any(1)]
    deg = math.radians
    mid = P[hair].mean(0) if hair.any() else c
    drawn = np.where(hair[:, None], mid + (P - mid) * CROP, P)
    # (What they are made of is chosen at the finest level, and is the same at them all.)
    strands = spots.setdefault('hair', None) or patch(uv, T, hair, albedo, whole)
    spots['hair'] = strands

    def ease(x):
        x = np.clip(x, 0, 1)
        return x * x * (3 - 2 * x)

    if BEARD in adds:
        n, m = fine(11, 17)
        a, b = np.meshgrid(np.linspace(0, 1, n), np.linspace(-1, 1, m), indexing='ij')
        az = b * deg(says.get('wide', 92))
        # From under his nose, up to his ears, down round the jaw to his throat.
        upper = deg(says.get('lip', -18)) - 0.09 * np.sin(np.clip(np.abs(b) / 0.4, 0, 1) * math.pi) + ease((np.abs(b) - 0.35) / 0.65) * deg(24)
        lower = deg(-68) + np.abs(b) ** 2 * deg(38)
        el = upper + (lower - upper) * a
        w = way(az, el)
        # (On his face, not on the hood or the helmet about it.)
        face = (t[:, 0] - t[:, 2] > 0.05) | hair
        r = cast(P, ht[face[ht].all(1)], c, w.reshape(-1, 3)).reshape(n, m)
        there = r > 0
        r = np.where(there, r, r[there].mean())
        for _ in range(40):
            r = np.where(there, r, smooth(r, 1, False))
        r = smooth(r, 1, False)
        edge = ease(np.minimum(a / 0.22, (1 - a) / 0.25)) * ease((1 - np.abs(b)) / 0.2)
        full = 0.016 * edge * (0.45 + 0.55 * ease(a / 0.6)) * (1 - 0.5 * np.abs(b)) - 0.004 * (1 - edge)
        q = c + w * (r + full * k)[..., None]
        q[..., 2] -= 0.026 * k * edge * ease((a - 0.35) / 0.5) * (1 - np.abs(b)) ** 0.7 * (1 + 0.30 * np.sin(b * 29) + 0.2 * np.sin(b * 53))
        out_.append(sheet(q, wear(strands, b * 1.6, a * 1.3), False, BEARD, bone))
    if LONG in adds:
        n, m = fine(15, 21)
        a, b = np.meshgrid(np.linspace(0, 1, n), np.linspace(0, 1, m), indexing='ij')
        # Parted at the crown, drawn back from the face and down to the shoulders.
        front = deg(70) + 0 * a
        az = front + b * (2 * math.pi - 2 * front)
        brow = 0.40
        el = np.where(a < brow, deg(88) - a / brow * deg(88), 0.0)
        r = cast(drawn, ht, c, way(az, el).reshape(-1, 3)).reshape(n, m)
        r = smooth(np.where(r > 0, r, 0.1 * k), 2, False)
        fall = np.clip((a - brow) / (1 - brow), 0, 1)
        lock = 0.006 * np.sin(b * 41) * (0.3 + a)
        out = r + (0.017 + lock) * k
        side = way(az, 0 * el)
        q = c + way(az, el) * out[..., None]
        q -= side * (0.028 * k * ease(fall * 1.6) * (0.4 + 0.6 * np.abs(np.cos(az))))[..., None]
        q[..., 2] -= fall * (0.185 + 0.022 * np.sin(b * 37) + 0.014 * np.sin(b * 83)) * k * (0.86 + 0.14 * np.sin(b * math.pi))
        q[..., 2] = np.where(a < brow, q[..., 2], q[..., 2])
        got = sheet(q, wear(strands, b * 5, a * 1.9), False, LONG, bone)
        out_.append(got)
        out_.append(turned(got))
    if CAP in adds or COIF in adds:
        body = ~head & (P[:, 2] < c[2])
        lum = t[:, :3] @ (0.30, 0.59, 0.11)
        metal = at(normals, uv + (0, 0), whole)[:, 3]
        wool = spots.get('wool') or patch(uv, T, body & (t[:, 3] > 0.98) & (metal > 0.95) & (lum > 0.13) & (lum < 0.45) & (np.abs(t[:, 0] - t[:, 2]) < 0.16), albedo, whole)
        spots['wool'] = wool
    if CAP in adds:
        n, m = fine(9, 25)
        a, b = np.meshgrid(np.linspace(0, 1, n), np.linspace(0, 1, m), indexing='ij')
        az = b * 2 * math.pi
        rim = deg(21) - deg(5) * np.cos(az)
        el = deg(89) + (rim - deg(89)) * a
        r = smooth(cast(drawn, ht, c, way(az, el).reshape(-1, 3)).reshape(n, m), 3, True)
        q = c + way(az, el) * (r + (0.012 + 0.016 * np.sin(a * math.pi)) * k)[..., None]
        q[..., 2] += 0.030 * k * (1 - a ** 2)
        q[..., 0] -= 0.012 * k * (1 - a)
        got = sheet(q, wear(wool, b * 6, a * 2), True, CAP, bone)
        out_.append(got)
        # Its brim turned up all round, and out to a peak before.
        last, down = q[-1], fine(5, 25)[0]
        s = np.linspace(0, 1, down)[:, None]
        flat = way(az[0], 0 * az[0])
        peak = np.maximum(np.cos(az[0]), 0) ** 6
        over = (0.004 + 0.018 * np.sin(s * 2.2) + 0.052 * peak * s) * k
        lift = (-0.014 * np.sin(s * math.pi) + 0.040 * s * s * (1 - 0.8 * peak)) * k
        rim_ = last[None] + flat[None] * over[..., None] + np.array([0, 0, 1.0]) * lift[..., None]
        got = sheet(rim_, wear(wool, b[:down] * 6, s + 0 * b[:down]), True, CAP, bone)
        out_.append(got)
        out_.append(turned(got))
    if COIF in adds:
        n, m = fine(11, 25)
        a, b = np.meshgrid(np.linspace(0, 1, n), np.linspace(-1, 1, m), indexing='ij')
        az = b * math.pi                      # (its seam at the back)
        s = np.abs(az)
        rim = deg(34) - ease((s - deg(38)) / deg(32)) * deg(80) + ease((s - deg(80)) / deg(60)) * deg(8)
        el = deg(89) + (rim - deg(89)) * a
        r = smooth(cast(drawn, ht, c, way(az, el).reshape(-1, 3)).reshape(n, m), 2, False)
        q = c + way(az, el) * (r + (0.009 - 0.007 * (a > 0.999)) * k)[..., None]
        out_.append(sheet(q, wear(wool, b * 4, a * 2.5), False, COIF, bone))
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
        T = T[V['n'][T, 3].max(1) < BEARD]             # (what was put on before)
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
        V['n'][:, 3] = np.where(hair, OWN, 0)
        if says.get('adds'):
            fine = (lambda a, b: (a, b)) if level == 0 else (lambda a, b: (a // 2 + 2, b // 2 + 2)) if level == 1 else (lambda a, b: (max(3, a // 4 + 1), b // 4 + 3))
            more = extras(unit, P, uv, T, head & (metal > 0.7) if unit != 'archers' else head, hair, albedo, normals, whole, file.height, bone, says, fine, spots)
            for mv, mt in more:
                T = np.concatenate([T, mt + len(V)])
                V = np.concatenate([V, mv])
        raw = V.tobytes() + T.astype('<u2').tobytes()
        lods.append(raw + b'\0' * (-len(raw) % 4))
        sizes.append((len(V), T.size))
        print('%s level %d: %d of hair, %d of %d added' % (unit, level, hair.sum(), (V['n'][:, 3] > 1).sum(), len(V)), flush=True)
    file.lods, file.sizes = lods, sizes
    file.write(path)


if __name__ == '__main__':
    models = sys.argv[sys.argv.index('--models') + 1] if '--models' in sys.argv else os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../game/web/models')
    for name in [a for a in sys.argv[1:] if a in KINDS] or KINDS:
        dress(name, models)
