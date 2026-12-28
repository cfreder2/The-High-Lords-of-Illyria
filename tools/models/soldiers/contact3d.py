"""Every clip of a 3D character on one page, read from the very files the game loads: how its animations are judged.

    python3 tools/models/soldiers/contact3d.py UNIT OUT.png [--models game/web/models] [--clips a,b] [--cols 7] [--size 190] [--yaw 35] [--cut PARTS]

A row a clip, its moments left to right; seen from the front quarter. --cut: parts (export3d.py PARTS, by number) shrunk
into their joints, as the game does to a limb cut off.
"""
import math
import os
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw


def arg(name, default):
    return sys.argv[sys.argv.index(name) + 1] if name in sys.argv else default


def load(path):
    d = open(path, 'rb').read()
    version, bones, poses, clips, lods, height = struct.unpack_from('<5If', d, 4)
    at, C, L = 28, [], []
    for _ in range(clips):
        name, first, n, seconds, loop = struct.unpack_from('<16sIIfI', d, at)
        stride = struct.unpack_from('<f', d, at + 32)[0] if version >= 2 else 0.0
        C.append((name.rstrip(b'\0').decode(), first, n, seconds, loop, stride))
        at += 32 if version < 2 else 36 if version < 4 else 40
    sizes = [struct.unpack_from('<II', d, at + 8 * i) for i in range(lods)]
    at += 8 * lods
    kind = np.dtype([('p', '<f4', 3), ('n', 'i1', 4), ('uv', '<u2', 2), ('b', 'u1', 4), ('w', 'u1', 4)])
    for v, n in sizes:
        V = np.frombuffer(d, kind, v, at)
        at += v * 28
        T = np.frombuffer(d, '<u2', n, at).reshape(-1, 3)
        at += n * 2 + (-n * 2 % 4)
        L.append((V, T))
    P = np.frombuffer(d, '<f2', poses * bones * 12, at).astype(np.float32).reshape(poses, bones, 3, 4)
    at += poses * bones * 24
    parts = None
    if version >= 3:
        parts = np.frombuffer(d, np.dtype([('part', 'u1'), ('root', 'u1'), ('pad', '<u2'), ('at', '<f4', 3)]), bones, at)
    return dict(height=height, clips=C, lods=L, poses=P, parts=parts)


def pose_of(m, i, cut=()):
    P = m['poses'][i].copy()
    if cut:
        for b, r in enumerate(m['parts']):
            if r['part'] in cut:
                R, at = m['poses'][i][r['root']], m['parts'][r['root']]['at']
                P[b] = 0
                P[b][:, 3] = R[:, :3] @ at + R[:, 3]
    return P


def draw(m, P, tex, size, yaw, reach, lod=0, clear=False):
    V, T = m['lods'][lod]
    what = V['n'][T[:, 0], 3]                       # (hair3d.py: beards, hats and stubble only some men have are left out)
    T = T[(what < 2) | (what == 8) | (what > 11)]
    p = np.concatenate([V['p'], np.ones((len(V), 1), np.float32)], 1)
    w = V['w'].astype(np.float32) / 255
    q = np.einsum('vk,vkij,vj->vi', w, P[V['b']], p)
    c, s = math.cos(yaw), math.sin(yaw)
    # Seen from in front and to one side, a little from above.
    across, away = -q[:, 0] * s + q[:, 1] * c, q[:, 0] * c + q[:, 1] * s
    tilt = math.radians(12)
    up, away = q[:, 2] * math.cos(tilt) - away * math.sin(tilt), away * math.cos(tilt) + q[:, 2] * math.sin(tilt)
    k = size / reach
    x, y = size / 2 + across * k, size * 0.86 - up * k
    a, b, c3 = T[:, 0], T[:, 1], T[:, 2]
    face = (x[b] - x[a]) * (y[c3] - y[a]) - (x[c3] - x[a]) * (y[b] - y[a])
    n = np.cross(q[b] - q[a], q[c3] - q[a])
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
    uv = V['uv'][T].astype(np.float32).mean(1) / 65535
    h, wd = tex.shape[:2]
    col = tex[np.clip((uv[:, 1] * h).astype(int), 0, h - 1), np.clip((uv[:, 0] * wd).astype(int), 0, wd - 1)].astype(np.float32)
    team = col[:, 3] < 224
    col = col[:, :3].copy()
    col[team] = col[team].mean(1, keepdims=True) * np.array([0.35, 0.55, 1.5])
    lit = 0.45 + 0.75 * np.clip(n @ np.array([0.55, 0.35, 0.75]), 0, 1)
    col = np.clip(255 * (col / 255) ** 0.75 * lit[:, None], 0, 255).astype(int)
    im = Image.new('RGBA', (size, size)) if clear else Image.new('RGB', (size, size), (92, 104, 84))
    d = ImageDraw.Draw(im)
    if not clear:
        d.line((0, size * 0.86, size, size * 0.86), fill=(70, 80, 62))
    order = np.argsort(away[T].mean(1))
    pts = np.stack([x[T], y[T]], 2)
    for i in order:
        if face[i] < 0:
            t = pts[i]
            d.polygon([tuple(t[0]), tuple(t[1]), tuple(t[2])], fill=tuple(col[i]))
    return im


def main():
    unit, out = sys.argv[1], sys.argv[2]
    root = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..'))
    where = arg('--models', os.path.join(root, 'game', 'web', 'models'))
    m = load(os.path.join(where, unit + '.bin'))
    tex = np.asarray(Image.open(os.path.join(where, unit + '.webp')).convert('RGBA'))
    cols, size, yaw = int(arg('--cols', 7)), int(arg('--size', 190)), math.radians(float(arg('--yaw', 35)))
    only = arg('--clips', '')
    cut = {int(x) for x in arg('--cut', '').split(',') if x}
    clips = [c for c in m['clips'] if not only or c[0] in only.split(',')]
    rest = m['lods'][0][0]['p']
    reach = 1.35 * max(np.ptp(rest[:, 0]), np.ptp(rest[:, 1]) * 0.8, np.ptp(rest[:, 2]), m['height'])
    page = Image.new('RGB', (cols * size, len(clips) * size))
    for r, (name, first, n, seconds, loop, stride) in enumerate(clips):
        for k in range(cols):
            i = first + (n * k // cols if loop else round((n - 1) * k / (cols - 1)))
            page.paste(draw(m, pose_of(m, i, cut), tex, size, yaw, reach, 1 if size < 150 else 0), (k * size, r * size))
        ImageDraw.Draw(page).text((4, r * size + 4), '%s %s %.2fs' % (unit, name, seconds), fill=(255, 255, 210))
    page.save(out)
    print(out, page.size)


if __name__ == '__main__':
    main()
