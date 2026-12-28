"""The wizard's hat and beard, made to his own head: a felt hat, slouched and creased, that sits on his hood and hides its peak, and
a long beard of locks that grow from his jaw and lie over his scarf. (worn.py's, which these take the place of, are plain shapes.)

    $BPY -I tools/models/soldiers/wizard3d.py [--models game/web/models]

The last step for him, after lods3d.py: each level of detail has its own, made here, not cut down. Run again, it puts on new ones.
Also paints his face and hands, which his picture has purple, the colour of skin."""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np  # noqa: E402
from PIL import Image, ImageDraw, ImageFilter  # noqa: E402

from hair3d import OWN, SKIN, VT, ease, sheet, way  # noqa: E402
from stand3d import Bin  # noqa: E402

SIZE = 2048
HAT_AT, BEARD_AT, SLOT = (1024, 512), (1536, 0), 512     # their squares in his picture (export3d.py atlas)
# Of the hat's square, from the top: its crown, its band, its brim from above and from below.
CROWN, BAND, OVER, UNDER = (4, 292), (304, 364), (376, 436), (448, 508)
BASE = np.array([0.036, 0.004, 1.893])                    # the middle of the brim's hole, on his hood above his brows
TILT = math.radians(-7)                                   # the front of it up
ROUND = (0.158, 0.136)                                    # the hole, fore and aft and across


def noise(shape, cells, seed, wrap=True):
    """Smooth noise, 0 to 1, so many cells to it (down, across), its sides meeting."""
    r = np.random.default_rng(seed).random((cells[0] + 1, cells[1] + (not wrap)))
    if wrap:
        r = np.concatenate([r, r[:, :1]], 1)
    y, x = np.linspace(0, cells[0], shape[0], endpoint=False), np.linspace(0, cells[1], shape[1], endpoint=False)
    i, j, fy, fx = y.astype(int), x.astype(int), (y % 1)[:, None], (x % 1)[None]
    fy, fx = fy * fy * (3 - 2 * fy), fx * fx * (3 - 2 * fx)
    a = lambda di, dj: r[np.minimum(i + di, cells[0])][:, np.minimum(j + dj, r.shape[1] - 1)]
    return (a(0, 0) * (1 - fx) + a(0, 1) * fx) * (1 - fy) + (a(1, 0) * (1 - fx) + a(1, 1) * fx) * fy


def bumps(h):
    """A height, in pixels, as the two numbers of a normal the game's shader reads."""
    dx, dy = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) / 2, np.gradient(h, axis=0)
    k = 1 / np.sqrt(1 + dx * dx + dy * dy)
    return np.stack([0.5 - 0.5 * dx * k, 0.5 + 0.5 * dy * k], -1)


def paint_hat():
    S = SLOT
    y, x = np.mgrid[0:S, 0:S]
    fibre = 0.5 * noise((S, S), (128, 128), 1) + 0.3 * noise((S, S), (256, 256), 2) + 0.2 * noise((S, S), (64, 128), 3)
    broad = 0.6 * noise((S, S), (9, 7), 4) + 0.4 * noise((S, S), (24, 19), 5)
    c = np.array([0.105, 0.120, 0.265]) * (0.74 + 0.36 * fibre + 0.42 * (broad - 0.5))[..., None]
    worn = ease((broad + 0.25 * fibre - 0.70) / 0.22)[..., None]
    c = c * (1 - 0.45 * worn) + np.array([0.27, 0.29, 0.40]) * 0.45 * worn       # rubbed pale
    h = 1.3 * fibre + 5 * broad
    rough, metal = np.full((S, S), 0.93), np.ones((S, S))
    # The band: a strap of old leather between two cords of gold, with gold studs.
    a, b = BAND
    t = (y - a) / (b - a)
    band = (y >= a - 6) & (y < b + 6)
    leather = np.array([0.30, 0.175, 0.085]) * (0.65 + 0.7 * noise((S, S), (90, 60), 6))[..., None]
    cord = (t < 0.17) | (t > 0.83)
    ply = 0.5 + 0.5 * np.sin((x + (y - a) * 1.6) * 2 * np.pi / 10.667)
    gold = np.array([0.66, 0.47, 0.17]) * (0.42 + 0.75 * ply)[..., None]
    stud = np.hypot((x + 16) % 32 - 16, (t - 0.5) * (b - a)) / 8.0
    dome = np.clip(1 - stud ** 2, 0, 1)
    c = np.where(band[..., None], np.where(cord[..., None], gold, leather * (1 - 0.45 * ((stud > 1) & (stud < 1.35)))[..., None]), c)
    c = np.where((band & (stud <= 1))[..., None], np.array([0.72, 0.53, 0.21]) * (0.55 + 0.5 * dome)[..., None], c)
    h = np.where(band, np.where(cord, 3.0 * ply, 1.5 * fibre) + 6 * dome, h)
    rough = np.where(band, np.where(cord | (stud <= 1), 0.45, 0.75), rough)
    # The brim's edge is turned and stitched; under it, it is in shadow.
    for (a, b), dark in ((OVER, 1.0), (UNDER, 0.62)):
        on = (y >= a - 6) & (y < b + 5)
        t = (y - a) / (b - a)
        c = np.where(on[..., None], c * dark, c)
        stitch = on & (np.abs(t - 0.86) < 0.030) & (x % 12 < 8)
        c = np.where(stitch[..., None], np.array([0.42, 0.40, 0.44]) * dark, c)
        h = np.where(on, h + 4 * ease((t - 0.83) / 0.06) - 2.0 * stitch, h)
    c = np.where(((y > CROWN[1] - 26) & (y < CROWN[1] + 6))[..., None], c * (1 - 0.45 * ease((y - CROWN[1] + 26) / 26.0))[..., None], c)
    return c, bumps(h), rough, metal


def paint_beard():
    """Strands down it, across `u`; darker at the root. The game dyes it."""
    S = SLOT
    y, x = np.mgrid[0:S, 0:S]
    s = 0.55 * noise((S, S), (5, 64), 11) + 0.30 * noise((S, S), (9, 150), 12) + 0.15 * noise((S, S), (6, 256), 13)
    g = (0.36 + 0.55 * s) * (0.62 + 0.38 * ease(y / S / 0.30))
    return np.repeat(g[..., None], 3, 2) * (1.02, 1.0, 0.95), bumps(5.5 * s), np.full((S, S), 0.7), np.ones((S, S))


def crown_line(t):
    """Up the middle of the crown (from the brim's hole, in its own frame), and how wide it is there: slouched back, folded, its tip fallen."""
    x = -0.015 - 0.165 * ease((t - 0.25) / 0.75) - 0.075 * ease((t - 0.72) / 0.28)
    y = 0.026 * np.sin(4.2 * t) * t + 0.035 * ease((t - 0.7) / 0.3)
    z = 0.385 * np.sin(np.clip(t / 0.88, 0, 1) * math.pi / 2) ** 0.92 - 0.050 * ease((t - 0.84) / 0.16)
    wide = (1 - t) ** 0.80 * (1 + 0.10 * np.sin(np.clip(t, 0, 0.8) * 9.0)) + 0.055 * (1 - t) + 0.02
    return np.stack([x, y, z], -1), wide / 1.075


def tilt(p):
    c, s = math.cos(TILT), math.sin(TILT)
    return np.stack([p[..., 0] * c + p[..., 2] * s, p[..., 1], -p[..., 0] * s + p[..., 2] * c], -1) + BASE


def place(at, u, v):
    return np.stack([(at[0] + np.clip(u, 0, 1) * (SLOT - 1) + 0.5) / SIZE, (at[1] + v + 0.5) / SIZE], -1)


def hat(level, bone):
    n, up, out = ((49, 27, 7), (29, 15, 4), (17, 8, 3), (11, 5, 2))[level]
    th, t = np.linspace(0, 2 * math.pi, n), np.linspace(0, 1, up)
    P, wide = crown_line(t)
    d = np.gradient(crown_line(np.linspace(0, 1, 200))[0], axis=0)
    d = np.stack([np.interp(t, np.linspace(0, 1, 200), d[:, i]) for i in range(3)], -1)
    d[t < 0.12] = (0, 0, 1)
    d /= np.linalg.norm(d, axis=1, keepdims=True)
    side = np.cross((0, 0, 1.0), d) + (0, 1.0, 0)                        # across, and fore and aft of the line
    side -= d * (side * d).sum(1, keepdims=True)
    side /= np.linalg.norm(side, axis=1, keepdims=True)
    fore = np.cross(side, d)
    T, H = np.meshgrid(t, th, indexing='ij')
    # Creases: it is soft, and has been sat upon.
    crease = 1 + ease(T / 0.2) * (0.060 * np.sin(3 * H + 7 * T) + 0.045 * np.sin(5 * H - 11 * T + 1.3)) + 0.050 * np.sin(H * 2 + 31 * T) * ease((T - 0.25) / 0.2)
    r = wide[:, None] * crease
    crown = P[:, None] + fore[:, None] * (ROUND[0] * r * np.cos(H))[..., None] + side[:, None] * (ROUND[1] * r * np.sin(H))[..., None]
    v = CROWN[1] + (CROWN[0] - CROWN[1]) * T
    parts = [sheet(tilt(crown), place(HAT_AT, H / (2 * math.pi), v), True, 0, bone)]
    # The band, close about the foot of it.
    k, lift = np.linspace(0, 1, (3, 2, 2, 2)[level]), 0.052
    K, H = np.meshgrid(k, th, indexing='ij')
    p0, w0 = crown_line(K * lift / 0.40 * 0.62)
    r = w0 * (1.030 + 0.012 * np.sin(K * math.pi)) + 0.004
    low = p0 + np.stack([ROUND[0] * r * np.cos(H), ROUND[1] * r * np.sin(H), 0 * H], -1)
    parts.append(sheet(tilt(low), place(HAT_AT, H / (2 * math.pi), BAND[1] + (BAND[0] - BAND[1]) * K), True, 0, bone))
    # The brim, wavy with wear, drooping at the sides and behind; above and below it apart.
    k = np.linspace(0, 1, out)
    K, H = np.meshgrid(k, th, indexing='ij')
    wave = 0.016 * np.sin(2 * H + 0.6) + 0.013 * np.sin(3 * H + 2.0) + 0.007 * np.sin(5 * H)
    reach = 0.150 * (1 + 0.07 * np.sin(2 * H + 2.2) + 0.05 * np.sin(3 * H))
    fall = -0.030 * np.sin(H) ** 2 - 0.022 * (0.5 - 0.5 * np.cos(H)) + 0.006
    for under in (0, 1):
        r = 0.965 * (1 - K) + K
        q = np.stack([(ROUND[0] * r + reach * K) * np.cos(H), (ROUND[1] * r + reach * K) * np.sin(H), (wave + fall) * K ** 1.5 + 0.004 - under * 0.010 * (1 - K ** 6)], -1)
        a, b = (OVER, UNDER)[under]
        V, F = sheet(tilt(q), place(HAT_AT, H / (2 * math.pi), a + (b - a) * K), True, 0, bone)
        up_ = V['n'][:, 2].astype(int).sum() > 0
        if up_ == bool(under):
            V['n'][:, :3] *= -1
            F = F[:, ::-1]
        parts.append((V, F))
    # Its inside, dark, for who looks up into it.
    K, H = np.meshgrid(np.array([0.02, 1.0]), th, indexing='ij')
    q = np.stack([ROUND[0] * 0.97 * K * np.cos(H), ROUND[1] * 0.97 * K * np.sin(H), 0.045 - 0.043 * K ** 2], -1)
    V, F = sheet(tilt(q), place(HAT_AT, H / (2 * math.pi), UNDER[0] + 4 + 0 * K), True, 0, bone)
    if V['n'][:, 2].astype(int).sum() > 0:
        V['n'][:, :3] *= -1
        F = F[:, ::-1]
    parts.append((V, F))
    return parts


def tuck(V, main, head):
    """What of his hood would stand out through the hat, drawn in under it."""
    c, s = math.cos(TILT), math.sin(TILT)
    q = V['p'].astype(float) - BASE
    q = np.stack([q[:, 0] * c - q[:, 2] * s, q[:, 1], q[:, 0] * s + q[:, 2] * c], -1)
    fine = np.linspace(0, 0.8, 200)
    line, wide = crown_line(fine)
    at = np.clip(np.searchsorted(line[:, 2], q[:, 2]), 0, 199)
    x, y = (q[:, 0] - line[at, 0]) / ROUND[0], (q[:, 1] - line[at, 1]) / ROUND[1]
    far, most = np.hypot(x, y), 0.88 * wide[at]
    over = (main == head) & (q[:, 2] > -0.012) & (far > most)
    k = np.where(over, most / np.maximum(far, 1e-9), 1)
    q[:, 0], q[:, 1] = line[at, 0] + x * k * ROUND[0], line[at, 1] + y * k * ROUND[1]
    q = np.where(over[:, None], q, 0)
    V['p'] = np.where(over[:, None], tilt(q), V['p'])
    return int(over.sum())


def first_hit(P, T, c, ways):
    """How far from c the nearest of the triangles is, each of these ways."""
    a, b, d = P[T[:, 0]] - c, P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]]
    out = np.zeros(len(ways))
    for i, w in enumerate(ways):
        h = np.cross(w, d)
        det = (b * h).sum(1)
        f = np.where(np.abs(det) > 1e-12, 1 / np.where(np.abs(det) > 1e-12, det, 1), 0)
        u = -f * (a * h).sum(1)
        q = np.cross(-a, b)
        v, t = f * (q @ w), f * (d * q).sum(1)
        t = t[(f != 0) & (u >= -1e-4) & (v >= -1e-4) & (u + v <= 1.0001) & (t > 0.04)]
        out[i] = t.min() if len(t) else np.nan
    return out


class Front:
    """How far forward his breast and scarf come, over a net of places across and up."""

    def __init__(self, P, T):
        w = np.random.default_rng(3).dirichlet((1, 1, 1), 24)
        q = np.einsum('kc,tcx->tkx', w, P[T]).reshape(-1, 3)
        q = q[(np.abs(q[:, 1]) < 0.16) & (q[:, 2] > 1.25) & (q[:, 2] < 1.74)]
        self.x = np.full((34, 52), -1.0)
        np.maximum.at(self.x, (((q[:, 1] + 0.17) * 100).astype(int), ((q[:, 2] - 1.24) * 100).astype(int)), q[:, 0])
        for _ in range(2):                                                  # (and a little about each)
            p = np.pad(self.x, 1, mode='edge')
            self.x = np.max([p[i:i + 34, j:j + 52] for i in range(3) for j in range(3)], 0)

    def __call__(self, p):
        i, j = ((p[..., 1] + 0.17) * 100).astype(int), ((p[..., 2] - 1.24) * 100).astype(int)
        ok = (i >= 0) & (i < 34) & (j >= 0) & (j < 52)
        return np.where(ok, self.x[np.clip(i, 0, 33), np.clip(j, 0, 51)], -1)


def lock(line, thick, flat, sides, bone, die):
    """One lock along a line of places: widest a third of the way down, drawn to a point."""
    n = len(line)
    t = np.linspace(0, 1, n)
    d = np.gradient(line, axis=0)
    d /= np.linalg.norm(d, axis=1, keepdims=True)
    out = np.array([1.0, 0, 0]) * 0.8 + np.stack([0 * t, line[:, 1] * 5, 0 * t], -1)
    out -= d * (out * d).sum(1, keepdims=True)
    out /= np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-6)
    side = np.cross(d, out)
    r = thick * (0.10 + 0.90 * ease(t / 0.32)) * (1 - ease((t - 0.36) / 0.64) ** 1.5 * 0.95)
    th = np.linspace(0, 2 * math.pi, sides + 1)
    ring = side[:, None] * np.cos(th)[None, :, None] + out[:, None] * (flat * np.sin(th))[None, :, None]
    at = line[:, None] + ring * r[:, None, None]
    u = (die + 0.10 * np.abs((th / math.pi) - 1)) % 1.0 * np.ones((n, 1))        # (there and back: no seam)
    v = np.repeat((t * 0.96 + 0.02)[:, None] * (SLOT - 1), sides + 1, 1)
    return sheet(at, place(BEARD_AT, np.clip(u, 0.01, 0.99), v), True, OWN, bone)


def beard(level, bone, face, front):
    """Of locks: rows of them from his cheeks and jaw, the upper over the lower, and the moustache over all."""
    P, T = face
    c = np.array([0.085, 0.004, 1.800])
    dice = np.random.default_rng(8)
    many, sides, steps = ((17, 6, 11), (11, 5, 7), (7, 4, 5), (5, 3, 4))[level]
    fat = (1.0, 1.45, 2.2, 3.0)[level]
    parts = []
    rows = ((-56, 0.98, 0.012, 46), (-40, 0.90, 0.020, 58), (-25, 0.74, 0.026, 57)) if level < 3 else ((-50, 1.0, 0.012, 46), (-27, 0.8, 0.024, 58))
    for k, (el, long, proud, wide) in enumerate(rows):
        az = np.radians(np.linspace(-wide, wide, many - (k == 0) * 4 * (level < 2)))
        els = np.radians(el + 17.0 * (np.abs(az) / math.radians(64)) ** 1.6 * (1 + 0.5 * k))
        r = first_hit(P, T, c, way(az, els))
        r = np.where(np.isnan(r), np.nanmean(r), r)
        for a, e, far in zip(az, els, r):
            b = abs(a) / math.radians(64)
            jog = dice.uniform(-1, 1, 6)
            root = c + way(a, e) * (far - 0.004 - 0.006 * b)
            L = (0.285 * (1 - b ** 2.0) + 0.095) * long * (1 + 0.13 * jog[0])
            t = np.linspace(0, 1, steps)
            q = np.repeat(root[None], steps, 0)
            q[:, 2] -= L * (t - 0.10 * np.sin(t * math.pi) * (k > 0))
            q[:, 0] += (proud * (1 - 0.8 * b) + 0.012) * np.sin(np.clip(t * 2.2, 0, 1) * math.pi / 2) * (1 - 0.7 * b) - 0.012 * t
            q[:, 1] = root[1] * (1 + 0.10 * np.sin(t * math.pi) + 0.16 * math.sin(math.pi * min(b, 1)) * np.sin(t * 2.6) - 0.46 * ease(t)) + 0.014 * jog[1] * t
            wave = 0.0065 * np.sin(t * (7 + 2 * jog[2]) + 3 * jog[3])
            q[:, 1] += wave * ease(t * 3)
            q[:, 0] += 0.0045 * np.cos(t * 8 + 3 * jog[4]) * ease(t * 3)
            clear = front(q) + 0.013 + 0.006 * k
            q[:, 0] = np.maximum(q[:, 0], np.where(t > 0.12, clear, -1))
            if steps > 4:
                q[1:-1, 0] = (q[:-2, 0] + 2 * q[1:-1, 0] + q[2:, 0]) / 4
            parts.append(lock(q, 0.0165 * fat * (1 + 0.18 * jog[5]) * (1 - 0.25 * b), 0.62, sides, bone, dice.random()))
    # The moustache: from under his nose, out over the corners of his mouth and down.
    for side in (-1, 1):
        for j in range((4, 3, 1, 1)[level]):
            a = np.radians(side * (4 + 5.0 * j))
            e = math.radians(-13 - 1.5 * j)
            far = first_hit(P, T, c, way(np.array([a]), np.array([e])))[0]
            root = c + way(a, e) * ((far if far == far else 0.1) + 0.002)
            t = np.linspace(0, 1, steps)
            L = 0.125 - 0.018 * j
            q = np.stack([root[0] + 0.012 * np.sin(t * math.pi) - 0.014 * t, root[1] + side * (0.040 * np.sin(np.clip(t * 1.5, 0, 1) * math.pi / 2) + 0.004 * np.sin(7 * t)), root[2] - L * t ** 1.45 - 0.004 * t], -1)
            v = q - c                                                       # never into his cheek
            w = v / np.linalg.norm(v, axis=1, keepdims=True)
            hit = first_hit(P, T, c, w)
            need = np.where(np.isnan(hit), 0, hit) + 0.009
            q = np.where((np.linalg.norm(v, axis=1) < need)[:, None] & (t < 0.6)[:, None], c + w * need[:, None], q)
            q[:, 0] += 0.022 * ease((t - 0.25) / 0.4)                       # and over the beard
            parts.append(lock(q, 0.0085 * fat ** 0.8, 0.75, sides, bone, dice.random()))
    return parts


def flesh(page, V, T, bare):
    """His face and hands the colour of skin, by his own light and shade."""
    half = SIZE // 2
    on = Image.new('L', (SIZE, half))
    d = ImageDraw.Draw(on)
    uv = V['uv'].astype(float) / 65535 * (SIZE, SIZE)
    for t in T[bare[T].all(1)]:
        d.polygon([tuple(x) for x in uv[t]], fill=255, outline=255)
    on = np.asarray(on.filter(ImageFilter.MaxFilter(21)), float) / 255
    a = page[:half, :, :3].astype(float) / 255
    lum = a @ (0.30, 0.59, 0.11)
    # (Purple: red over green, and blue no less. Once painted it is so no longer.)
    ill = on * ease((a[..., 0] - a[..., 1] - 0.015) / 0.03) * ease((a[..., 0] - a[..., 2] + 0.06) / 0.04) * ease((0.17 - (a[..., 0] - a[..., 2])) / 0.05) * (page[:half, :, 3] > 230)
    ill = np.asarray(Image.fromarray((ill * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(1.2)), float)[..., None] / 255
    skin = np.clip(lum * 1.45 + 0.03, 0, 0.85)[..., None] * (1.27, 0.93, 0.76)
    page[:half, :, :3] = np.round(np.clip(a * (1 - ill) + skin * ill, 0, 1) * 255)
    return float(ill.mean())


def work(models):
    path = os.path.join(models, 'wizards.bin')
    file = Bin(path)
    part = np.frombuffer(file.table, np.dtype([('part', 'u1'), ('root', 'u1'), ('z', '<u2'), ('j', '<f4', 3)]))['part']
    head, hat_bone, beard_bone = int(np.flatnonzero(part == 1)[0]), file.bones - 2, file.bones - 1
    page = np.asarray(Image.open(os.path.join(models, 'wizards.webp')).convert('RGBA')).copy()
    lods, sizes, face, front = [], [], None, None
    for level, ((v, n), raw) in enumerate(zip(file.sizes, file.lods)):
        V, T = np.frombuffer(raw, VT, v).copy(), np.frombuffer(raw, '<u2', n, v * 28).reshape(-1, 3).astype(int)
        main = V['b'][np.arange(v), V['w'].argmax(1)]
        T = T[(main[T] < hat_bone).all(1)]                                  # (what he had on before)
        kept = np.unique(T)
        V, T, main = V[kept], np.searchsorted(kept, T), main[kept]
        if level == 0:
            P = V['p'].astype(float)
            face = P, T[(main[T] == head).all(1)]
            front = Front(P, T[(part[main[T]] == 0).all(1)])
            bare = (part[main] == 1) | (part[main] == 3) | (part[main] == 5)
            painted = flesh(page, V, T, bare)
        # His skin marked for the game to colour by the man: what of him is painted so.
        half = SIZE // 2
        px = (V['uv'].astype(float) / 65535 * SIZE).astype(int)
        t = page[:half][np.clip(px[:, 1], 0, half - 1), np.clip(px[:, 0], 0, SIZE - 1)] / 255.0
        skin = np.isin(part[main], (1, 3, 5)) & (t[:, 0] - t[:, 2] > 0.09) & (t[:, 0] - t[:, 1] > 0.04)
        V['n'][:, 3] = np.where(skin, SKIN, 0)
        tucked = tuck(V, main, head)
        for mv, mt in hat(level, hat_bone) + beard(level, beard_bone, face, front):
            T = np.concatenate([T, mt + len(V)])
            V = np.concatenate([V, mv])
        assert len(V) < 65536
        raw = V.tobytes() + T.astype('<u2').tobytes()
        lods.append(raw + b'\0' * (-len(raw) % 4))
        sizes.append((len(V), T.size))
        print('wizards level %d: %d triangles, %d of his hood tucked in, %d of skin' % (level, len(T), tucked, skin.sum()), flush=True)
    file.lods, file.sizes = lods, sizes
    file.write(path)
    for (x, y), made in ((HAT_AT, paint_hat()), (BEARD_AT, paint_beard())):
        c, b, rough, metal = made
        page[y:y + SLOT, x:x + SLOT] = np.round(np.clip(np.concatenate([c, np.ones((SLOT, SLOT, 1))], -1), 0, 1) * 255)
        page[y + half:y + half + SLOT, x:x + SLOT] = np.round(np.clip(np.concatenate([b, rough[..., None], metal[..., None]], -1), 0, 1) * 255)
    Image.fromarray(page).save(os.path.join(models, 'wizards.webp'), quality=92, method=6, exact=True)
    print('painted %.4f' % painted)


if __name__ == '__main__':
    work(sys.argv[sys.argv.index('--models') + 1] if '--models' in sys.argv else os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../game/web/models'))
