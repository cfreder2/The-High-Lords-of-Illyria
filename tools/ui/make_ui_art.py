#!/usr/bin/env python3
"""Paints the HUD's pictures into game/native/ui_art.h (drawn by the engine: overlay.h, widgets.cpp), so there is no picture
file to load: the faces on the squads' cards, cut from the unit pictures of the manual (docs/manual/images/units), and the
engraved signs of the orders, the sky, the sun, the moon and a coin.   python3 tools/ui/make_ui_art.py [sheet.png]"""
import math, pathlib, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

ROOT = pathlib.Path(__file__).resolve().parents[2]
UNITS = ROOT / "docs/manual/images/units"
FACE, SIGN, SKY = 96, 72, 112
SS = 6
# file, and the part of its picture the card shows (left, top, side; shares of the picture's width and height, of its width)
TYPES = ["light_infantry", "heavy_infantry", "archers", "pikemen", "light_cavalry", "heavy_cavalry", "dwarves", "wolf_riders", "giants", "minotaurs", "spiders",
         "griffins", "pegasi", "elephants", "unicorns", "wizards", "dragons", "devils", "demons", "undead", "archons", "hero", "dwarf_grenadier", "journeyman",
         "warrior", "berserker", "catapult", "hyena"]
WHOLE = {"light_cavalry", "heavy_cavalry", "wolf_riders", "spiders", "griffins", "pegasi", "elephants", "unicorns", "dragons", "catapult", "demons"}
rng = np.random.default_rng(7)

def cloud(n, cell, seed):
    r, out, amp, tot = np.random.default_rng(seed), np.zeros((n, n)), 1.0, 0.0
    while cell >= 2:
        k = max(2, n // cell + 2)
        g = Image.fromarray((r.random((k, k)) * 255).astype(np.uint8)).resize((n, n), Image.BICUBIC)
        out += np.asarray(g) / 255.0 * amp; tot += amp; amp *= 0.55; cell //= 2
    return out / tot

def face(name):
    im = Image.open(UNITS / f"{name}.png").convert("RGBA")
    im = im.crop(im.getbbox())
    w, h = im.size
    if name in WHOLE:
        side = max(w, h) * 1.04
        if name in ("heavy_cavalry", "wolf_riders", "pegasi"):  # (a long lance: the horse and the man, not the lance's head)
            side = w * (1.32 if name != "wolf_riders" else 1.1)
            box = (w / 2 - side / 2, h - side, w / 2 + side / 2, h)
        else:
            box = (w / 2 - side / 2, h / 2 - side / 2, w / 2 + side / 2, h / 2 + side / 2)
    else:
        # The head and shoulders: found from the feet's middle up, past whatever is held over the head.
        a = np.asarray(im)[:, :, 3] > 100
        widths = a.sum(axis=1)
        top = next((y for y in range(h) if widths[y] > w * 0.15), 0)
        side = min(w * 1.0, (h - top) * 0.52)
        band = a[top: top + int(side * 0.35)]
        cols = np.nonzero(band)[1]
        cx = float(np.median(cols)) if len(cols) else w / 2
        cx = min(max(cx, side / 2), w - side / 2)
        box = (cx - side / 2, top - side * 0.06, cx + side / 2, top + side * 0.94)
    cut = im.transform((FACE * 2, FACE * 2), Image.EXTENT, box, Image.BICUBIC).resize((FACE, FACE), Image.LANCZOS)
    p = np.asarray(cut).astype(float)
    # Lit from the upper left and darkening to the foot, as a portrait is.
    y, x = np.mgrid[0:FACE, 0:FACE] / FACE
    p[:, :, :3] *= (1.12 - 0.42 * y ** 2 - 0.10 * x)[:, :, None]
    return np.clip(p, 0, 255).astype(np.uint8)

def engrave(draw_fn, n=SIGN, metal=((250, 226, 170), (122, 84, 40))):
    """A shape (drawn white on black) cast in old gold: rounded, lit from the upper left, pitted, with its own shadow."""
    big = Image.new("L", (n * SS, n * SS), 0)
    draw_fn(ImageDraw.Draw(big), lambda *v: [c * n * SS / 100 for c in v], n * SS / 100)
    m = np.asarray(big.resize((n, n), Image.LANCZOS)) / 255.0
    soft = np.asarray(big.filter(ImageFilter.GaussianBlur(SS * 1.5)).resize((n, n), Image.LANCZOS)) / 255.0
    gy, gx = np.gradient(soft)
    lit = np.clip(0.55 - 2.6 * (gx + gy) + 0.25 * (soft - 0.7), 0, 1)
    lit = np.clip(lit * (0.80 + 0.4 * cloud(n, 16, 3)), 0, 1)[:, :, None]
    hi, lo = np.array(metal[0], float), np.array(metal[1], float)
    rgb = lo * 0.75 + (hi - lo * 0.75) * lit
    sh = np.asarray(Image.fromarray((np.roll(np.roll(m, 2, 0), 2, 1) * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(1.6))) / 255.0 * 0.85
    a = m + sh * (1 - m)
    out = rgb * (m / np.maximum(a, 1e-4))[:, :, None]
    return np.dstack([np.clip(out, 0, 255), a * 255]).astype(np.uint8)

def star(cx, cy, r0, r1, n, turn=0):
    return [c for i in range(2 * n) for c in (cx + (r0 if i % 2 == 0 else r1) * math.cos(turn + math.pi * i / n), cy + (r0 if i % 2 == 0 else r1) * math.sin(turn + math.pi * i / n))]

def flame(d, P, u, cx, cy, s):
    pts = [(0, -34), (9, -20), (20, -10), (24, 6), (18, 20), (4, 27), (-12, 24), (-22, 10), (-19, -5), (-9, -12), (-8, -2), (-2, -12)]
    d.polygon(P(*[c for x, y in pts for c in (cx + x * s, cy + y * s)]), fill=255)
    d.polygon(P(*[c for x, y in [(1, 2), (8, 12), (3, 22), (-6, 20), (-8, 11)] for c in (cx + x * s, cy + y * s)]), fill=0)

def s_banner(d, P, u):
    d.line(P(26, 8, 26, 94), fill=255, width=int(6 * u)); d.ellipse(P(20, 3, 32, 15), fill=255)
    d.polygon(P(30, 16, 84, 16, 84, 66, 70, 58, 57, 70, 44, 58, 30, 66), fill=255)
    d.line(P(57, 24, 57, 52), fill=0, width=int(5 * u)); d.line(P(45, 36, 69, 36), fill=0, width=int(5 * u))
def s_disband(d, P, u):  # two men gone their own ways: a broken sword
    d.polygon(P(18, 88, 12, 82, 40, 54, 46, 60), fill=255); d.line(P(16, 62, 38, 84), fill=255, width=int(7 * u))
    d.polygon(P(56, 50, 48, 42, 84, 8, 92, 8, 92, 16), fill=255); d.polygon(P(46, 60, 40, 54, 46, 50, 48, 56, 52, 54), fill=255)
def s_fireball(d, P, u):
    flame(d, P, u, 58, 48, 1.15); 
    for x0, y0, x1, y1 in ((8, 88, 34, 66), (6, 66, 26, 56), (26, 94, 42, 76)): d.line(P(x0, y0, x1, y1), fill=255, width=int(5 * u))
def s_firearrow(d, P, u):
    d.line(P(10, 90, 66, 34), fill=255, width=int(6 * u))
    for k in (0, 9, 18): d.line(P(10 + k, 90 - k, 8 + k, 74 - k), fill=255, width=int(4 * u)); d.line(P(10 + k, 90 - k, 26 + k, 92 - k), fill=255, width=int(4 * u))
    flame(d, P, u, 72, 30, 0.85)
def s_satchel(d, P, u):
    d.rounded_rectangle(P(20, 38, 80, 90), radius=9 * u, fill=255); d.arc(P(30, 14, 70, 62), 180, 360, fill=255, width=int(6 * u))
    d.polygon(P(20, 44, 80, 44, 66, 66, 34, 66), fill=0); d.polygon(P(24, 42, 76, 42, 64, 61, 36, 61), fill=255); d.ellipse(P(45, 55, 55, 65), fill=0)
def s_detonate(d, P, u):
    d.polygon(P(*star(50, 52, 46, 22, 9, 0.2)), fill=255); d.polygon(P(*star(50, 52, 17, 9, 7)), fill=0)
def s_hold(d, P, u):  # a bow, unstrung hand: barred
    d.arc(P(8, 10, 72, 90), -72, 72, fill=255, width=int(8 * u)); d.line(P(50, 13, 50, 87), fill=255, width=int(3 * u))
    d.line(P(14, 84, 88, 16), fill=0, width=int(16 * u)); d.line(P(14, 84, 88, 16), fill=255, width=int(8 * u))
def s_rally(d, P, u):  # a war horn
    pts = []
    for i in range(13):
        t = i / 12; a = math.pi * (0.95 - 0.95 * t); r = 34; pts.append((50 + r * math.cos(a), 34 + r * math.sin(a), 3 + 15 * t))
    for (x0, y0, w0), (x1, y1, w1) in zip(pts, pts[1:]): d.line(P(x0, y0, x1, y1), fill=255, width=int((w0 + w1) * u)); d.ellipse(P(x1 - w1, y1 - w1, x1 + w1, y1 + w1), fill=255)
    d.ellipse(P(64, 10, 104, 34), fill=255); d.ellipse(P(71, 15, 97, 28), fill=0); d.line(P(34, 58, 30, 66), fill=0, width=int(4 * u)); d.line(P(60, 58, 66, 70), fill=0, width=int(4 * u))
def s_bless(d, P, u):
    d.rectangle(P(44, 22, 56, 92), fill=255); d.rectangle(P(26, 40, 74, 52), fill=255)
    for i in range(9):
        a = math.pi * (1 + i / 8); d.line(P(50 + 24 * math.cos(a), 26 + 18 * math.sin(a), 50 + 42 * math.cos(a), 26 + 25 * math.sin(a)), fill=255, width=int(3.5 * u))
def s_bury(d, P, u):
    d.line(P(76, 14, 44, 56), fill=255, width=int(7 * u)); d.line(P(66, 6, 88, 22), fill=255, width=int(7 * u))
    d.polygon(P(32, 46, 56, 64, 44, 82, 24, 92, 14, 84, 18, 64), fill=255); d.line(P(42, 60, 26, 80), fill=0, width=int(3 * u))
def s_tomb(d, P, u):
    d.pieslice(P(18, 6, 82, 70), 180, 360, fill=255); d.rectangle(P(18, 38, 82, 92), fill=255)
    d.pieslice(P(31, 20, 69, 58), 180, 360, fill=0); d.rectangle(P(31, 38, 69, 92), fill=0); d.rectangle(P(40, 42, 45, 92), fill=255); d.rectangle(P(55, 42, 60, 92), fill=255); d.rectangle(P(8, 88, 92, 95), fill=255)
def s_boat(d, P, u):
    d.polygon(P(6, 62, 94, 62, 80, 84, 22, 84), fill=255); d.line(P(50, 8, 50, 64), fill=255, width=int(5 * u)); d.polygon(P(54, 12, 86, 50, 54, 54), fill=255); d.polygon(P(45, 20, 45, 54, 18, 52), fill=255)
def s_search(d, P, u):  # an open eye
    d.polygon(P(*[c for i in range(25) for c in (50 + 46 * math.cos(math.pi * i / 12), 50 + 27 * math.sin(math.pi * i / 12) * abs(math.sin(math.pi * i / 12)) ** 0.3)]), fill=255)
    d.ellipse(P(32, 32, 68, 68), fill=0); d.ellipse(P(39, 39, 61, 61), fill=255)
def s_help(d, P, u):
    d.polygon(P(38, 6, 62, 6, 56, 64, 44, 64), fill=255); d.ellipse(P(39, 74, 61, 96), fill=255)
def s_flag(d, P, u):
    d.line(P(24, 8, 24, 94), fill=255, width=int(7 * u)); d.polygon(P(28, 12, 88, 18, 72, 34, 88, 52, 28, 52), fill=255)
def s_shield(d, P, u):
    d.polygon(P(50, 6, 86, 18, 82, 58, 50, 95, 18, 58, 14, 18), fill=255); d.line(P(50, 18, 50, 80), fill=0, width=int(5 * u)); d.line(P(26, 40, 74, 40), fill=0, width=int(5 * u))
def s_split(d, P, u):  # one road become two
    d.line(P(50, 94, 50, 62), fill=255, width=int(11 * u)); d.ellipse(P(44, 54, 56, 66), fill=255)
    for s in (-1, 1):
        d.line(P(50, 60, 50 + 27 * s, 30), fill=255, width=int(11 * u)); d.polygon(P(50 + 41 * s, 8, 50 + 42 * s, 40, 50 + 13 * s, 20), fill=255)
def s_idle(d, P, u):  # an hour glass
    d.rectangle(P(20, 6, 80, 17), fill=255); d.rectangle(P(20, 83, 80, 94), fill=255); d.polygon(P(28, 19, 72, 19, 53, 50, 72, 81, 28, 81, 47, 50), fill=255); d.polygon(P(38, 25, 62, 25, 55, 34, 45, 34), fill=0)
# What a town's buildings become (docs/BUILDING_TREES.md).
def s_house(d, P, u):
    d.polygon(P(4, 50, 50, 10, 96, 50, 88, 58, 50, 25, 12, 58), fill=255); d.polygon(P(20, 56, 50, 30, 80, 56, 80, 92, 20, 92), fill=255); d.rectangle(P(42, 64, 58, 92), fill=0)
def s_keep(d, P, u):
    d.polygon(P(18, 92, 24, 34, 76, 34, 82, 92), fill=255)
    d.polygon(P(14, 36, 14, 8, 28, 8, 28, 18, 43, 18, 43, 8, 57, 8, 57, 18, 72, 18, 72, 8, 86, 8, 86, 36), fill=255)
    d.pieslice(P(38, 58, 62, 82), 180, 360, fill=0); d.rectangle(P(38, 70, 62, 92), fill=0)
def s_bowmen(d, P, u):  # a bow and the arrow on it
    d.arc(P(-6, 6, 62, 94), -80, 80, fill=255, width=int(8 * u)); d.line(P(34, 8, 22, 50, 34, 92), fill=255, width=int(3 * u))
    d.line(P(20, 50, 88, 50), fill=255, width=int(5 * u)); d.polygon(P(98, 50, 82, 41, 82, 59), fill=255)
def s_shoe(d, P, u):  # a horseshoe
    d.arc(P(16, 8, 84, 84), 130, 410, fill=255, width=int(17 * u)); d.polygon(P(20, 62, 38, 62, 42, 92, 24, 92), fill=255); d.polygon(P(80, 62, 62, 62, 58, 92, 76, 92), fill=255)
    for a in (160, 205, 250, 290, 335, 380): d.ellipse(P(*[c for c in (50 + 25.5 * math.cos(math.radians(a)) - 3, 46 + 29.5 * math.sin(math.radians(a)) - 3, 50 + 25.5 * math.cos(math.radians(a)) + 3, 46 + 29.5 * math.sin(math.radians(a)) + 3)]), fill=0)
def s_anvil(d, P, u):
    d.polygon(P(4, 30, 30, 26, 92, 26, 92, 46, 66, 54, 62, 70, 78, 80, 78, 92, 24, 92, 24, 80, 40, 70, 38, 54, 26, 48, 10, 40), fill=255)
def s_wheel(d, P, u):
    d.ellipse(P(6, 6, 94, 94), fill=255); d.ellipse(P(19, 19, 81, 81), fill=0)
    for i in range(4):
        a = math.pi * i / 4; d.line(P(50 - 36 * math.cos(a), 50 - 36 * math.sin(a), 50 + 36 * math.cos(a), 50 + 36 * math.sin(a)), fill=255, width=int(8 * u))
    d.ellipse(P(36, 36, 64, 64), fill=255); d.ellipse(P(45, 45, 55, 55), fill=0)
def s_swords(d, P, u):
    for s in (-1, 1):
        d.polygon(P(50 + 40 * s, 6, 50 + 42 * s, 16, 50 - 18 * s, 78, 50 - 26 * s, 70), fill=255); d.line(P(50 - 34 * s, 60, 50 - 10 * s, 84), fill=255, width=int(7 * u)); d.line(P(50 - 24 * s, 74, 50 - 38 * s, 90), fill=255, width=int(8 * u))
def s_crown(d, P, u):
    d.polygon(P(8, 30, 30, 52, 50, 16, 70, 52, 92, 30, 84, 76, 16, 76), fill=255); d.rectangle(P(16, 80, 84, 90), fill=255)
    for x, y in ((8, 26), (50, 12), (92, 26)): d.ellipse(P(x - 7, y - 7, x + 7, y + 7), fill=255)
def s_scales(d, P, u):
    d.line(P(50, 8, 50, 86), fill=255, width=int(6 * u)); d.line(P(14, 24, 86, 24), fill=255, width=int(6 * u)); d.rectangle(P(30, 84, 70, 93), fill=255)
    for x in (18, 82):
        d.line(P(x, 24, x - 15, 58), fill=255, width=int(3 * u)); d.line(P(x, 24, x + 15, 58), fill=255, width=int(3 * u)); d.pieslice(P(x - 18, 40, x + 18, 74), 0, 180, fill=255)
def s_drum(d, P, u):
    d.polygon(P(14, 40, 86, 40, 80, 84, 20, 84), fill=255); d.ellipse(P(14, 28, 86, 54), fill=255); d.ellipse(P(20, 74, 80, 94), fill=255); d.ellipse(P(20, 32, 80, 50), fill=0)
    for x in (22, 42, 62): d.line(P(x, 56, x + 9, 84, x + 18, 56), fill=0, width=int(3 * u))
    d.line(P(12, 6, 46, 38), fill=255, width=int(6 * u)); d.line(P(88, 6, 56, 38), fill=255, width=int(6 * u))
def s_chevrons(d, P, u):
    for y in (8, 34, 60): d.polygon(P(50, y, 88, y + 22, 88, y + 38, 50, y + 16, 12, y + 38, 12, y + 22), fill=255)
def s_armour(d, P, u):
    d.polygon(P(24, 10, 38, 8, 50, 24, 62, 8, 76, 10, 94, 32, 80, 44, 76, 92, 24, 92, 20, 44, 6, 32), fill=255); d.line(P(50, 30, 50, 90), fill=0, width=int(3 * u)); d.line(P(28, 62, 72, 62), fill=0, width=int(3 * u))
def s_pikes(d, P, u):
    for x0, x1 in ((18, 34), (50, 50), (82, 66)): d.line(P(x1, 95, x0, 24), fill=255, width=int(5 * u)); d.polygon(P(x0 - 8, 28, x0, 3, x0 + 8, 28), fill=255)
def s_lance(d, P, u):
    d.polygon(P(94, 4, 24, 84, 14, 76), fill=255); d.line(P(8, 92, 30, 68), fill=255, width=int(7 * u)); d.polygon(P(24, 52, 46, 76, 34, 80, 20, 66), fill=255); d.polygon(P(66, 24, 30, 16, 44, 30, 34, 44, 54, 38), fill=255)
def s_barrel(d, P, u):
    d.polygon(P(26, 10, 74, 10, 84, 50, 74, 92, 26, 92, 16, 50), fill=255)
    for y in (26, 74): d.line(P(18, y, 82, y), fill=0, width=int(4 * u))
    d.ellipse(P(42, 42, 58, 58), fill=0)
def s_engine(d, P, u):
    d.line(P(8, 78, 92, 78), fill=255, width=int(8 * u)); d.line(P(30, 78, 52, 34, 74, 78), fill=255, width=int(7 * u)); d.line(P(78, 66, 22, 20), fill=255, width=int(7 * u)); d.ellipse(P(8, 6, 32, 30), fill=255)
    for x in (22, 78): d.ellipse(P(x - 12, 72, x + 12, 96), fill=255); d.ellipse(P(x - 4, 80, x + 4, 88), fill=0)
SIGNS = [("Banner", s_banner), ("Disband", s_disband), ("Fireball", s_fireball), ("FireArrow", s_firearrow), ("Satchel", s_satchel), ("Detonate", s_detonate), ("Hold", s_hold), ("Rally", s_rally),
         ("Bless", s_bless), ("Bury", s_bury), ("Tomb", s_tomb), ("Boat", s_boat), ("Search", s_search), ("Help", s_help), ("Flag", s_flag), ("Shield", s_shield), ("Idle", s_idle), ("Split", s_split),
         ("House", s_house), ("Keep", s_keep), ("Bow", s_bowmen), ("Shoe", s_shoe), ("Anvil", s_anvil), ("Wheel", s_wheel), ("Swords", s_swords), ("Crown", s_crown), ("Scales", s_scales), ("Drum", s_drum),
         ("Chevrons", s_chevrons), ("Armour", s_armour), ("Pikes", s_pikes), ("Lance", s_lance), ("Barrel", s_barrel), ("Engine", s_engine)]

def sky(kind):
    n = SKY
    y, x = np.mgrid[0:n, 0:n] / n
    top, low, c1 = {"day": ((58, 96, 128), (176, 190, 180), (226, 220, 200)), "dusk": ((72, 40, 58), (214, 112, 52), (244, 176, 96)), "night": ((9, 12, 26), (30, 40, 66), (58, 70, 98))}[kind]
    t = np.clip(y * 1.45, 0, 1)[:, :, None]
    rgb = np.array(top, float) * (1 - t) + np.array(low, float) * t
    c = np.clip((cloud(n, 40, 11) - 0.5) * 3.4 - np.abs(y - 0.42) * 1.2, 0, 1)[:, :, None] * 0.75
    rgb = rgb * (1 - c) + np.array(c1, float) * c
    if kind == "night":
        r = np.random.default_rng(5)
        for _ in range(34):
            sx, sy = int(r.integers(6, n - 6)), int(r.integers(6, n * 0.6)); rgb[sy, sx] = (232, 226, 208)
    rgb *= (0.86 + 0.28 * cloud(n, 8, 31))[:, :, None]  # (brush and canvas)
    r = np.hypot(x - 0.5, y - 0.5) * 2
    rgb *= np.clip(1.25 - 0.75 * r ** 3, 0, 1)[:, :, None]
    a = np.clip((1 - r) * n / 2 + 0.5, 0, 1)
    return np.dstack([np.clip(rgb, 0, 255), a * 255]).astype(np.uint8)

def hills():  # two ridges, laid over the sun: it goes down behind them
    n = SKY
    y, x = np.mgrid[0:n, 0:n] / n
    rgb, a = np.zeros((n, n, 3)), np.zeros((n, n))
    for base, tall, tint, seed in ((0.70, 0.12, 1.0, 21), (0.80, 0.10, 0.62, 22)):
        ridge = base - tall * (cloud(n, 32, seed)[n // 2] - 0.4)
        m = np.clip((y - ridge[None, :]) * n, 0, 1)
        rgb = rgb * (1 - m[:, :, None]) + np.array((112, 106, 62), float) * tint * (0.6 + 0.8 * cloud(n, 16, seed + 5))[:, :, None] * m[:, :, None]
        a = np.maximum(a, m)
    r = np.hypot(x - 0.5, y - 0.5) * 2
    rgb *= np.clip(1.25 - 0.75 * r ** 3, 0, 1)[:, :, None]
    return np.dstack([np.clip(rgb, 0, 255), a * np.clip((1 - r) * n / 2 + 0.5, 0, 1) * 255]).astype(np.uint8)

def ring():  # an iron band about the sky, with four rivets
    n = SKY + 24
    y, x = (np.mgrid[0:n, 0:n] + 0.5) / n * 2 - 1
    r = np.hypot(x, y); inner = SKY / n - 0.025
    a = np.clip((1 - r) * n / 2, 0, 1) * np.clip((r - inner) * n / 2, 0, 1)
    k = (r - inner) / (1 - inner); round_ = np.cos((k - 0.5) * math.pi)
    lit = 0.42 + 0.38 * round_ * (-(x + y) / np.maximum(r, 1e-3)) * np.sign(k - 0.5) * 0.9 + 0.22 * round_
    rgb = np.array((158, 146, 126), float) * (np.clip(lit, 0.08, 1.2) * (0.6 + 0.8 * cloud(n, 16, 41)))[:, :, None]
    for i in range(8):
        cx, cy, R = math.cos(math.pi * (i / 4 + 0.125)) * (1 + inner) / 2, math.sin(math.pi * (i / 4 + 0.125)) * (1 + inner) / 2, 0.055
        q = np.hypot(x - cx, y - cy) / R; dome = np.clip(0.55 - ((x - cx) + (y - cy)) / R * 0.45, 0, 1); m = np.clip((1 - q) * 6, 0, 1)[:, :, None]
        rgb = rgb * (1 - m) + np.array((206, 192, 166), float) * dome[:, :, None] * m
    return np.dstack([np.clip(rgb, 0, 255), a * 255]).astype(np.uint8)

def orb(kind, n=48):
    y, x = (np.mgrid[0:n, 0:n] + 0.5) / n * 2 - 1
    r = np.hypot(x, y); R = 0.52
    body = np.clip((R - r) * n / 2, 0, 1); glow = np.clip(1 - r, 0, 1) ** 2 * (0.75 if kind == "sun" else 0.4)
    c = cloud(n, 16, 51)
    if kind == "sun": rgb = np.array((255, 214, 120), float)[None, None] * (0.86 + 0.3 * c)[:, :, None]
    else: rgb = np.array((226, 222, 204), float)[None, None] * (0.62 + 0.62 * c)[:, :, None]
    a = body + (1 - body) * glow
    return np.dstack([np.clip(rgb, 0, 255), a * 255]).astype(np.uint8)

def coin(w=44, h=28):
    W, H = w * SS, h * SS
    top = Image.new("L", (W, H), 0); ImageDraw.Draw(top).ellipse((SS, SS, W - SS, H * 0.74), fill=255)
    side = Image.new("L", (W, H), 0); d = ImageDraw.Draw(side); d.ellipse((SS, H * 0.24, W - SS, H - SS), fill=255); d.rectangle((SS, H * 0.37, W - SS, H * 0.62), fill=255)
    face_ = Image.new("L", (W, H), 0); d = ImageDraw.Draw(face_); d.ellipse((W * 0.16, H * 0.12, W * 0.84, H * 0.64), outline=255, width=SS * 2); d.line((W * 0.5, H * 0.24, W * 0.5, H * 0.52), fill=255, width=SS * 3); d.line((W * 0.36, H * 0.38, W * 0.64, H * 0.38), fill=255, width=SS * 2)
    g = lambda im: np.asarray(im.resize((w, h), Image.LANCZOS)) / 255.0
    t, s, f = g(top), g(side), g(face_)
    y, x = np.mgrid[0:h, 0:w] / np.array([h, w])[:, None, None]
    wear = 0.72 + 0.5 * cloud(max(w, h), 12, 61)[:h, :w]
    edge = np.array((120, 78, 26), float) * ((0.55 + 0.75 * (1 - x)) * (0.8 + 0.3 * (np.arange(w) // 2 % 2))[None, :])[:, :, None]
    gold = np.array((222, 172, 78), float) * ((1.12 - 0.35 * x - 0.35 * y) * wear)[:, :, None]
    gold = gold * (1 - 0.42 * f[:, :, None]) + np.roll(np.roll(f, 1, 0), 1, 1)[:, :, None] * 26
    rgb = edge * (1 - t[:, :, None]) + gold * t[:, :, None]
    return np.dstack([np.clip(rgb, 0, 255), np.maximum(s, t) * 255]).astype(np.uint8)

def quantise(pictures, name, out):
    """All of them on one palette of 256 colours with alpha, one byte a point."""
    flat = np.concatenate([p.reshape(-1, 4) for p in pictures])
    flat = flat.copy(); flat[flat[:, 3] < 6] = 0
    side = int(math.ceil(math.sqrt(len(flat)))); pad = np.zeros((side * side, 4), np.uint8); pad[: len(flat)] = flat
    q = Image.fromarray(pad.reshape(side, side, 4), "RGBA").quantize(256, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.NONE)
    pal = np.frombuffer(q.palette.palette, np.uint8).reshape(-1, 4); idx = np.asarray(q).reshape(-1)[: len(flat)]
    pal = np.vstack([pal, np.zeros((256 - len(pal), 4), np.uint8)])
    out.append(f"inline constexpr unsigned char k{name}Palette[1024] = {{" + ",".join(map(str, pal.reshape(-1))) + "};")
    out.append(f"inline constexpr unsigned char k{name}Pixels[{len(idx)}] = {{")
    for i in range(0, len(idx), 200): out.append(",".join(map(str, idx[i:i + 200])) + ",")
    out.append("};")
    back, at = [], 0
    for p in pictures: n = p.shape[0] * p.shape[1]; back.append(pal[idx[at:at + n]].reshape(p.shape)); at += n
    return back

faces = [face(t) for t in TYPES]
signs = [engrave(f) for _, f in SIGNS]
extra = [("SkyDay", sky("day")), ("SkyDusk", sky("dusk")), ("SkyNight", sky("night")), ("Hills", hills()), ("Ring", ring()), ("Sun", orb("sun")), ("Moon", orb("moon")), ("Coin", coin())]
out = ["// Made by tools/ui/make_ui_art.py: do not edit. The HUD's pictures (ui_art.cpp), a byte a point into a palette of RGBA.", "#pragma once", '#include "ui_pic.h"', "namespace illyria::native::art {",
       f"inline constexpr int kFace = {FACE}, kFaces = {len(TYPES)}, kSign = {SIGN};",
]
(ROOT / "game/native/ui_pic.h").write_text("// Made by tools/ui/make_ui_art.py: do not edit. The names of the HUD's pictures (ui_art.h, which only ui_art.cpp takes in).\n#pragma once\nnamespace illyria::native::art {\nenum class Pic { "
                                           + ", ".join([n for n, _ in SIGNS] + [n for n, _ in extra]) + ", Count };\n}  // namespace illyria::native::art\n")
back = quantise(faces, "Face", out) 
back2 = quantise(signs + [p for _, p in extra], "Pic", out)
out.append("struct Size { int w, h; };")
out.append("inline constexpr Size kPicSize[] = {" + ", ".join(f"{{{p.shape[1]}, {p.shape[0]}}}" for p in signs + [p for _, p in extra]) + "};")
out.append("}  // namespace illyria::native::art")
(ROOT / "game/native/ui_art.h").write_text("\n".join(out) + "\n")
if len(sys.argv) > 1:
    sh = Image.new("RGB", (34 * 84, 420), (46, 40, 33))
    for i, p in enumerate(back): sh.paste(Image.fromarray(p, "RGBA"), (i % 14 * 100 + 2, i // 14 * 100 + 2), Image.fromarray(p, "RGBA"))
    x = 4
    for i, p in enumerate(back2):
        im = Image.fromarray(p, "RGBA"); r = 0 if i < len(signs) else 1
        if i == len(signs): x = 4
        sh.paste(im, (x, 205 + r * 80), im); x += im.size[0] + 8
    sh.save(sys.argv[1])
