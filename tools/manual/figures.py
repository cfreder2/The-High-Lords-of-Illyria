#!/usr/bin/env python3
"""The manual's drawn figures (docs/manual/images), made from the game's own data.

  python3 tools/manual/figures.py

- units/<type>.png: each unit type standing at ease, drawn from its 3D model
  (game/web/models), dyed in the player's blue.
- formations/<name>.svg: each formation of twelve men seen from above, front
  up, laid out as game/src/battle_command.cpp lays them (formationLayout).

Needs Pillow and numpy. Run it again whenever the models or the formations change.
"""
import json
import math
import os
import sys

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
MODELS = os.path.join(ROOT, "game", "web", "models")
OUT = os.path.join(ROOT, "docs", "manual", "images")

sys.path.insert(0, os.path.join(ROOT, "tools", "models", "soldiers"))
import contact3d  # noqa: E402

TALL = 300                      # pixels, the longer side
# Long beasts read better from the side.
TURNED = {"light_cavalry", "heavy_cavalry", "wolf_riders", "spiders", "griffins", "pegasi", "elephants", "unicorns", "dragons", "catapult"}


def unit_picture(name):
    m = contact3d.load(os.path.join(MODELS, name + ".bin"))
    tex = np.asarray(Image.open(os.path.join(MODELS, name + ".webp")).convert("RGBA"))
    first = next((c[1] for c in m["clips"] if c[0] == "idle"), 0)
    rest = m["lods"][0][0]["p"]
    reach = 2.2 * max(np.ptp(rest[:, k]) for k in range(3))
    big = contact3d.draw(m, m["poses"][first], tex, 2400, math.radians(50 if name in TURNED else 25), reach, clear=True)
    big = big.crop(big.getbbox())
    k = TALL / max(big.size)
    picture = big.resize((round(big.width * k), round(big.height * k)), Image.LANCZOS)
    picture.save(os.path.join(OUT, "units", name + ".png"), optimize=True)
    return picture.size


# ---- Formations (a port of formationLayout, front = up) ----

def layout(kind, count, spacing=1.0):
    slots = []

    def rows(per_row, gap, depth, stagger):
        for i in range(count):
            row, in_row = i // per_row, min(per_row, count - (i // per_row) * per_row)
            col = (i % per_row) - (in_row - 1) / 2.0
            if row % 2 == 1 and (per_row - in_row) % 2 == 0:
                col += stagger
            slots.append([col * gap, -row * depth, 0.0, 1.0])

    if kind == "line":
        rows(count, spacing, spacing, 0)
    elif kind == "doubleline":
        rows(max(1, (count + 1) // 2), spacing, spacing, 0)
    elif kind == "box":
        if count < 4:
            rows(count, spacing, spacing, 0)
        else:
            # A hollow square, a man at each corner, front and flanks first, every side facing out.
            side = (count + 3) // 4
            half = side * spacing / 2
            out = [(0, 1), (1, 0), (0, -1), (-1, 0)]

            def at(s, k):
                t = -half + k * spacing
                x, y = [(t, half), (half, -t), (-t, -half), (-half, t)][s]
                fx, fy = out[s]
                if k == 0:
                    gx, gy = out[(s + 3) % 4]
                    n = math.hypot(fx + gx, fy + gy)
                    fx, fy = (fx + gx) / n, (fy + gy) / n
                return [x, y, fx, fy]

            for s in (0, 1, 3):
                for k in range(side):
                    slots.append(at(s, k))
            back = count - 3 * side
            for i in range(back):
                slots.append(at(2, i if back == side else (i * side + side // 2) // back % side))
            return slots, False  # centred on the square
    elif kind == "loose":
        rows(max(1, (count + 1) // 2), spacing * 2.2, spacing * 2.2, 0)
        for i, s in enumerate(slots):
            h = ((i * 2654435761) % 1000) / 1000.0
            s[0] += (h - 0.5) * spacing * 0.6
            s[1] += (math.fmod(h * 7.0, 1.0) - 0.5) * spacing * 0.8
    elif kind == "wedge":
        row = placed = 0
        while placed < count:
            in_row = min(row + 1, count - placed)
            for k in range(in_row):
                slots.append([(k - (in_row - 1) / 2.0) * spacing, -row * spacing, 0.0, 1.0])
                placed += 1
            row += 1
    elif kind == "vee":
        for i in range(count):
            k = (i + 1) // 2
            side = 0.0 if i == 0 else (-1.0 if i % 2 == 1 else 1.0)
            slots.append([side * k * spacing * 0.8, k * spacing * 0.8, 0.0, 1.0])
    elif kind == "encircle":
        arc = 3.84
        step = arc / (count - 1)
        radius = max(spacing * 2.5, spacing / (2 * math.sin(step / 2)))
        for i in range(count):
            a = -arc / 2 + step * i
            slots.append([math.sin(a) * radius, math.cos(a) * radius, math.sin(a), math.cos(a)])
        return slots, True
    elif kind == "crescent":
        arc = min(2.5, 0.42 * (count - 1))
        radius = spacing / (2 * math.sin(arc / (count - 1) / 2))
        for i in range(count):
            a = -arc / 2 + arc / (count - 1) * i
            fx, fy = -math.sin(a), math.cos(a) + 1
            n = math.hypot(fx, fy)
            slots.append([math.sin(a) * radius, -math.cos(a) * radius, fx / n, fy / n])
    elif kind == "circle":
        radius = spacing / (2 * math.sin(math.pi / count))
        for i in range(count):
            a = 2 * math.pi * i / count
            slots.append([math.sin(a) * radius, math.cos(a) * radius, math.sin(a), math.cos(a)])
        return slots, False
    mx = sum(s[0] for s in slots) / len(slots)
    my = sum(s[1] for s in slots) / len(slots)
    for s in slots:
        s[0] -= mx
        s[1] -= my
    return slots, False


FORMATIONS = ["line", "doubleline", "box", "wedge", "loose", "encircle", "vee", "crescent", "circle"]


def formation_svg(kind, count=12):
    slots, centred = layout(kind, count)
    xs = [s[0] for s in slots] + ([0] if centred else [])
    ys = [s[1] for s in slots] + ([0] if centred else [])
    pad = 1.4
    x0, x1, y0, y1 = min(xs) - pad, max(xs) + pad, min(ys) - pad, max(ys) + pad
    scale = 150 / max(x1 - x0, y1 - y0, 6)
    W, H = (x1 - x0) * scale, (y1 - y0) * scale + 26
    ox = lambda x: (x - x0) * scale
    oy = lambda y: (y1 - y) * scale + 20  # front (+y) up
    out = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W:.0f} {H:.0f}" width="{W:.0f}" height="{H:.0f}">',
           '<style>.m{fill:#3f6fe0;stroke:#141008;stroke-width:1.4}.f{stroke:#d6b46e;stroke-width:2.2;stroke-linecap:round}'
           '.a{fill:#b8941f;font:600 12px Georgia,serif;text-anchor:middle}</style>',
           f'<path class="f" d="M{W/2-14:.0f} 14 L{W/2:.0f} 4 L{W/2+14:.0f} 14" fill="none"/>',
           f'<text class="a" x="{W/2:.0f}" y="{H-2:.0f}" style="opacity:.0">.</text>']
    if centred:
        out.append(f'<circle cx="{ox(0):.1f}" cy="{oy(0):.1f}" r="{0.45*scale:.1f}" fill="none" stroke="#d9402f" stroke-width="2" stroke-dasharray="3 3"/>')
    r = 0.34 * scale
    for x, y, fx, fy in slots:
        cx, cy = ox(x), oy(y)
        out.append(f'<line class="f" x1="{cx:.1f}" y1="{cy:.1f}" x2="{cx + fx * r * 1.8:.1f}" y2="{cy - fy * r * 1.8:.1f}"/>')
        out.append(f'<circle class="m" cx="{cx:.1f}" cy="{cy:.1f}" r="{r:.1f}"/>')
    out.append("</svg>")
    os.makedirs(os.path.join(OUT, "formations"), exist_ok=True)
    with open(os.path.join(OUT, "formations", kind + ".svg"), "w") as f:
        f.write("\n".join(out) + "\n")


def main():
    names = sorted(n[:-4] for n in os.listdir(os.path.join(OUT, "units")) if n.endswith(".png"))
    for n in names:
        if os.path.exists(os.path.join(MODELS, n + ".bin")):
            print(n, unit_picture(n))
        else:
            print(n, "has no model: left as it is")
    for k in FORMATIONS:
        formation_svg(k)
    print("formations:", ", ".join(FORMATIONS))
    return 0


if __name__ == "__main__":
    sys.exit(main())
