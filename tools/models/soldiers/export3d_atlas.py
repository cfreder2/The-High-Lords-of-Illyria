"""The one texture of a model export3d.py wrote: its body's and its items' pictures side by side, small enough to hold.

    python3 tools/models/soldiers/export3d_atlas.py UNIT [--work WORK] [--out game/web/models]

Upper half: colour; alpha 255 plain .. 191 the side's cloth (made grey, dyed when drawn). Never lower: the page reads the
picture through a canvas, which loses the colour under a clear pixel. Lower half: the normal map's x and y, roughness in
blue, and metal in alpha (255 none .. 191 metal).
"""
import glob
import json
import os
import sys

import numpy as np
from PIL import Image

Image.MAX_IMAGE_PIXELS = None


def arg(name, default):
    return sys.argv[sys.argv.index(name) + 1] if name in sys.argv else default


def main():
    unit = sys.argv[1]
    root = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..'))
    work = os.path.expanduser(arg('--work', os.environ.get('TRIPO_WORK') or '~/Downloads/tripo_work'))
    out = arg('--out', os.path.join(root, 'game', 'web', 'models'))
    with open(os.path.join(work, 'units', unit, 'atlas.json')) as fh:
        plan = json.load(fh)
    # "steel" in the unit's config: his body's colours but the side's cloth, times this (a darker harness than its model's)
    # (a config of nothing else serves a unit made another way: the hyena-folk, the catapult, the coded beasts).
    config = os.path.join(root, 'tools', 'models', 'soldiers', 'units', unit + '.json')
    steel = json.load(open(config)).get('steel') if os.path.exists(config) else None
    W, H = plan['size']
    page = np.zeros((H, W, 4), np.uint8)
    page[..., 3] = 255
    page[H // 2:, :, :3] = (128, 128, 200)
    for t in plan['textures']:
        x, y, w, h = t['slot']
        if 'flat' in t:
            # Plain colours side by side (linear, as Blender holds them).
            for i, c in enumerate(t['flat']):
                a, b = x + w * i // len(t['flat']), x + w * (i + 1) // len(t['flat'])
                page[y:y + h, a:b, :3] = np.round(255 * np.power(np.array(c), 1 / 2.2))
                page[H // 2 + y:H // 2 + y + h, a:b] = (128, 128, 200, 255)
            continue
        folder = os.path.dirname(t['color'])

        def read(path, mode):
            return np.asarray(Image.open(path).convert(mode).resize((w * 2, h * 2), Image.BOX), np.float32) / 255

        rgb = read(t['color'], 'RGB')
        mx, mn = rgb.max(2), rgb.min(2)
        team = np.zeros(mx.shape, np.float32)
        if t['team']:
            # The key blue, as unit.py mask_material finds it.
            d = np.maximum(mx - mn, 1e-6)
            r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
            hue = np.where(mx == b, 4 + (r - g) / d, np.where(mx == g, 2 + (b - r) / d, ((g - b) / d) % 6)) / 6
            team = ((abs(hue - t['hue']) < 0.07) & (d / np.maximum(mx, 1e-6) > 0.45) & (mx > 0.10)).astype(np.float32)
            rgb = np.where(team[..., None] > 0.5, mx[..., None], rgb)

        if steel and t is plan['textures'][0]:
            rgb = np.where(team[..., None] > 0.5, rgb, np.minimum(1.0, rgb * np.array(steel, np.float32)))

        def half(a):
            return a.reshape(h, 2, w, 2, -1).mean((1, 3))

        page[y:y + h, x:x + w, :3] = np.round(half(rgb) * 255)
        page[y:y + h, x:x + w, 3] = np.round(255 - 64 * half(team)[..., 0])
        # A model with only its colours (Tripo without PBR): plain, but for what the colours' own light and dark says.
        found = t.get('normal') or next(iter(glob.glob(os.path.join(folder, '*Normal*.png'))), None) if not t.get('bare') else None
        if found:
            normal = half(read(found, 'RGB'))
        else:
            tall = half(rgb.mean(2, keepdims=True))[..., 0]
            gy, gx = np.gradient(tall)
            n = np.stack([-gx * 2.0, gy * 2.0, np.ones_like(tall)], 2)
            normal = n / np.linalg.norm(n, axis=2, keepdims=True) * 0.5 + 0.5
        # (The archer's come packed in his blend, without these two: cloth, leather and wood.)
        rough, metal = (np.full((h, w), v, np.float32) if 'normal' in t or not found else half(read(glob.glob(os.path.join(folder, '*_%s.png' % k))[0], 'L'))[..., 0]
                        for k, v in (('roughness', 0.78), ('metallic', 0.0)))
        low = page[H // 2 + y:H // 2 + y + h, x:x + w]
        low[..., :2] = np.round(normal[..., :2] * 255)
        low[..., 2] = np.round(rough * 255)
        low[..., 3] = np.round(255 - 64 * metal)
        print('%s: %.0f%% the side\'s cloth, roughness %.2f, metal %.2f' % (os.path.basename(os.path.dirname(folder)), team.mean() * 100, rough.mean(), metal.mean()))
    path = os.path.join(out, unit + '.webp')
    Image.fromarray(page).save(path, quality=88, method=6, exact=True)
    print('%s: %dx%d, %.0f KB' % (path, W, H, os.path.getsize(path) / 1024))


main()
