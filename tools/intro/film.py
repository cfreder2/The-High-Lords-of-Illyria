#!/usr/bin/env python3
"""The game's intro film (docs/INTRO.md), animated from the painted layers in docs/images/intro.
   python3 tools/intro/film.py [--size 1920] [--from A --to B] [out.mp4]
   python3 tools/intro/film.py --stills 3,12.5,40 sheet.png     moments of it, side by side
   python3 tools/intro/film.py --game out/intro/intro.mp4       the finished film, made small, into the game (game/web/film/intro.mp4)
The sound is tools/intro/sound.py. Needs numpy, scipy, Pillow, and ffmpeg (on PATH or in out/tools/ffmpeg)."""
import os
os.environ.setdefault('OMP_NUM_THREADS', '1'); os.environ.setdefault('VECLIB_MAXIMUM_THREADS', '1')
import argparse, shutil, subprocess, sys
from multiprocessing import Pool
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont
from scipy.ndimage import gaussian_filter as blur, distance_transform_edt, map_coordinates

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '../..'))
ART, OUT = ROOT + '/docs/images/intro/', ROOT + '/out/intro/'
W, H, FPS = 1344, 756, 24                  # the paintings' own size; every scene is laid out in it
VW, VH = 1920, 1080
WARM = np.array([1, .66, .30], np.float32); COLD = np.array([.80, 1, .95], np.float32)
NIGHT = np.array([.50, .60, .82], np.float32); ICE = np.array([.30, .68, 1.0], np.float32); BLOOD = np.array([.62, .045, .03], np.float32); INK = np.array([.020, .020, .027], np.float32)
PEOPLES = {'white': '#F2F2EB', 'gold': '#EBBF26', 'red': '#CC261F', 'orange': '#EB7A1F',
           'green': '#29993D', 'tan': '#99663D', 'blue': '#335CD1', 'black': '#2A2A2C'}

LENGTH = 132.4
# name, begins, ends, seconds over which it dissolves in
SCENES = [('banner', 0, 11.5, 0), ('valley', 10.3, 25.2, 1.2), ('lake', 24, 48, 1.2), ('lich', 47.5, 68, .5),
          ('village', 67.5, 79.6, .5), ('town', 79.4, 87.4, .2), ('darkman', 86.7, 95.4, .6), ('still', 94.8, 100.8, .6),
          ('call', 99.6, 106.8, 1.0), ('fleet', 105.6, 124.0, 1.2), ('title', 123.4, LENGTH, .6)]
GREED = ['greed-bread', 'greed-coins', 'greed-clash']      # the three of greed, in turn
# Maren's words, exactly. Her recordings, when there are any, start where these do.
WORDS = [(1.5, 5.0, 'Illyria was once a prosperous land,'), (5.8, 8.8, 'where eight peoples lived together in harmony.'),
         (12.4, 15.8, 'However, greed entered their hearts,'),
         (18.2, 23.2, "and they began to take from one another."),
         (25.8, 28.2, 'A king rose to unite them,'), (28.8, 31.8, 'but in doing so, he lost his only son, Eric.'),
         (32.6, 36.2, 'He begged the gods of the lake to give him back.'), (38.8, 41.2, 'They answered.'),
         (49.8, 53.2, 'What rose from the water was no longer his son.'), (54.2, 56.4, 'It was the Dark Lich.'),
         (57.6, 64.2, "Eric saw the world for what it was, and vowed to finish his father's quest."),
         (69.6, 73.4, 'He sent the darkness into the towns,'), (86.9, 90.2, 'and into the souls of men.'),
         (91.4, 94.2, 'All it touched became still.'), (95.8, 99.4, "Greed released its hold on men's hearts."),
         (100.8, 104.6, 'Now the darkness is crossing the great sea.'),
         (107.4, 109.8, 'But all hope is not lost.'), (110.6, 115.8, 'Eight great nations have sent their mightiest heroes to stop it.'),
         (117.0, 121.8, 'Each has sworn to reclaim Illyria, under their own banner.')]

yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)

# ---- tools ---------------------------------------------------------------------------------------------------
def ease(t, a, b):
    k = np.clip((t - a) / (b - a), 0, 1); return k * k * (3 - 2 * k)

def rgb(h): return np.array([int(h[i:i + 2], 16) / 255 for i in (1, 3, 5)], np.float32)
def spot(x, y, rx, ry): return np.exp(-(((xx - x) / rx) ** 2 + ((yy - y) / ry) ** 2))
def paint(name): return np.asarray(Image.open(ART + name + '.jpg').convert('RGB'), np.float32) / 255

def fbm(seed, first=90, n=6, shape=(H, W)):
    rng = np.random.default_rng(seed); out = np.zeros(shape, np.float32)
    for i in range(n):
        a = blur(rng.normal(size=shape).astype(np.float32), first / 2 ** i, mode='wrap'); out += a / a.std() * .55 ** i
    return out / out.std()

def waves(seed):
    n = blur(np.random.default_rng(seed).normal(size=(H, W)).astype(np.float32), (1.1, 6), mode='wrap'); return n / n.std()

def glints(n, t): return np.clip(drift(n, t * 5, t) * drift(n, -t * 4, -t * .8)[::-1] - 1.3, 0, 2)

def cut(name, box=None):
    im = Image.open(ART + name + '.png').convert('RGBA')
    if box: im = im.crop(box)
    return im.crop(im.getchannel('A').point(lambda v: 255 * (v > 20)).getbbox())

def put(im, h, cx, foot, squash=1):        # a cut-out standing in the painting
    k = h / im.height; im = im.resize((round(im.width * k), round(h * squash)), Image.LANCZOS)
    o = Image.new('RGBA', (W, H)); o.paste(im, (int(cx - im.width / 2), int(foot - im.height)))
    return np.asarray(o, np.float32) / 255

def drift(noise, dx, dy=0):                # endless fog: noise that wraps, slid by parts of a pixel
    ix, iy = int(np.floor(dx)), int(np.floor(dy)); fx, fy = dx - ix, dy - iy
    a = np.roll(noise, (iy, ix), (0, 1)); b = np.roll(noise, (iy, ix + 1), (0, 1)); a = a * (1 - fx) + b * fx
    return a * (1 - fy) + np.roll(a, 1, 0) * fy

def camera(img, cx, cy, w):                # what a lens `w` painting-pixels wide sees
    HH, WW = img.shape[:2]; h = w * VH / VW
    x0, y0 = np.clip(cx - w / 2, 0, WW - w), np.clip(cy - h / 2, 0, HH - h); box = (x0, y0, x0 + w, y0 + h)
    im = Image.fromarray((np.clip(img, 0, 1) * 255 + .5).astype(np.uint8)).resize((VW, VH), Image.BICUBIC, box=box)
    return np.asarray(im, np.float32) / 255, box

def seen(box, x, y): k = VW / (box[2] - box[0]); return (x - box[0]) * k, (y - box[1]) * k, k

def stamp(img, rgba, x, y, h, gain=1, alpha=1):  # a small figure drawn on the finished frame, its foot at x, y; smooth at any speed
    hh, ww = rgba.shape[:2]; k = h / hh; w = ww * k; x0, y0 = x - w / 2, y - h
    ix, iy = int(np.floor(x0)) - 1, int(np.floor(y0)) - 1; pw, ph = int(w) + 4, int(h) + 4
    ax, ay, bx, by = max(ix, 0), max(iy, 0), min(ix + pw, VW), min(iy + ph, VH)
    if ax >= bx or ay >= by: return
    pre = (np.clip(np.dstack([rgba[..., :3] * rgba[..., 3:], rgba[..., 3]]), 0, 1) * 255).astype(np.uint8)
    p = Image.fromarray(pre).transform((pw, ph), Image.AFFINE, (1 / k, 0, (ix - x0) / k, 0, 1 / k, (iy - y0) / k), Image.BICUBIC)
    p = np.asarray(p, np.float32)[ay - iy:by - iy, ax - ix:bx - ix] / 255 * alpha
    img[ay:by, ax:bx] = img[ay:by, ax:bx] * (1 - p[..., 3:]) + p[..., :3] * gain

def light(img, x, y, r, strength, colour):   # a point of light on the finished frame
    R = int(r * 7); ax, ay, bx, by = max(int(x) - R, 0), max(int(y) - R, 0), min(int(x) + R, VW), min(int(y) + R, VH)
    if ax >= bx or ay >= by: return
    d = np.hypot(np.arange(ax, bx)[None, :] - x, np.arange(ay, by)[:, None] - y) / r
    g = np.exp(-(d / .8) ** 2) + .30 * np.exp(-d * 1.1) * np.clip(1.4 - d / 5, 0, 1)
    img[ay:by, ax:bx] += (g * strength)[..., None] * colour + (np.exp(-(d / .45) ** 2) * strength * .5)[..., None]

def over(img, a, colour): return img * (1 - a[..., None]) + colour * a[..., None]
def inked(T, t, soft=.13): return np.clip((t - T) / soft, 0, 1)
def stain(T, t, wide=.75): return np.clip((t - T + wide) / wide, 0, 1) ** 2

def pre(name):                             # a figure cut out of its painting, ready to lay
    a = np.asarray(Image.open(ART + name + '.png').convert('RGBA'), np.float32) / 255; return a
def lay(img, rgba, cx, cy, w, dx=0, dy=0, turn=0, at=(0, 0), alpha=1):    # a whole layer on the finished frame, through a lens of its own; turned about `at` and moved
    hh, ww = rgba.shape[:2]; h = w * VH / VW; cy = min(cy, hh - 8 - h / 2); k = w / VW; c, n = np.cos(turn), np.sin(turn); ox, oy = cx - w / 2 - dx - at[0], cy - h / 2 - dy - at[1]
    m = (np.clip(np.dstack([rgba[..., :3] * rgba[..., 3:], rgba[..., 3]]), 0, 1) * 255 + .5).astype(np.uint8)
    q = Image.fromarray(m).transform((VW, VH), Image.AFFINE, (k * c, k * n, c * ox + n * oy + at[0], -k * n, k * c, -n * ox + c * oy + at[1]), Image.BICUBIC)
    q = np.asarray(q, np.float32) / 255 * alpha; return img * (1 - q[..., 3:]) + q[..., :3]
def wide(n): return np.asarray(Image.fromarray(n.astype(np.float32)).resize((VW, VH), Image.BILINEAR))     # fog between two layers

def snow(img, t, s, gust, fade, seed=21, n=420):
    if fade <= 0: return img
    q = VW / 1280; im = Image.new('L', (VW, VH)); dr = ImageDraw.Draw(im); a, b = VW + 120 * q, VH + 60 * q
    for x, y, z, p, c in np.random.default_rng(seed).random((n, 5)):
        near = .25 + z * z * 1.9
        px = (x * a + (-150 * near * s + 13 * np.sin(s * (.8 + p) + p * 40)) * q) % a - 60 * q
        py = (y * b + (62 * near * s + 7 * np.sin(s * 1.3 + c * 30)) * q) % b - 30 * q
        L = near * 6.5 * gust * q; r = (.55 + near * .85) * q
        dr.line((px, py, px + L, py - L * .42), fill=int(70 + 120 * c), width=max(1, round(r * 1.1)))
        if L < 3 * r: dr.ellipse((px - r, py - r, px + r, py + r), fill=int(70 + 120 * c))
    return over(img, blur(np.asarray(im, np.float32) / 255, .8 * q) * fade * .75, np.array([.80, .86, .95], np.float32))

def core(x, y, rx, ry, soft=.55):          # 1 all over a thing, and gone smoothly about it: what is to be moved by itself
    d = np.hypot((xx - x) / rx, (yy - y) / ry); return 1 - ease(d, 1, 1 + soft)
def bent(v, dx, dy):                       # the painting, each part of it moved by dx, dy
    q = [yy[:v.shape[0], :v.shape[1]] - dy, xx[:v.shape[0], :v.shape[1]] - dx] if v.shape[:2] == (H, W) else [np.mgrid[0:v.shape[0], 0:v.shape[1]][0] - dy, np.mgrid[0:v.shape[0], 0:v.shape[1]][1] - dx]
    return np.dstack([map_coordinates(v[..., c], q, order=1, mode='nearest') for c in range(v.shape[2])])
def bits(img, box, t, seed, n, at, spread, speed, fall, life, big, colour, a=1, glow=0):   # things flung up from a place: crumbs, mud, sparks, spray
    q = VW / (box[2] - box[0]); im = Image.new('L', (VW, VH)); dr = ImageDraw.Draw(im)
    for p in np.random.default_rng(seed).random((n, 7)):
        L = life * (.6 + .7 * p[0]); u = (t / L + p[1]) % 1 * L; vx, vy = speed[0] + (p[2] - .5) * speed[2], speed[1] + (p[3] - .5) * speed[2]
        x = at[0] + (p[4] - .5) * spread[0] + vx * u; y = at[1] + (p[5] - .5) * spread[1] + vy * u + fall * u * u / 2
        px, py, _ = seen(box, x, y); z = big * (.4 + p[6]) * q; k = min(1, u / .08) * (1 - (u / L) ** 3)
        if -9 < px < VW + 9 and -9 < py < VH + 9: dr.ellipse((px - z, py - z * .8, px + z, py + z * .8), fill=int(255 * a * k))
    m = blur(np.asarray(im, np.float32) / 255, .7 * VW / 1280); img = over(img, m, np.array(colour, np.float32))
    return img + blur(m, 6 * VW / 1280)[..., None] * np.array(colour, np.float32) * glow if glow else img
def rain(img, t, seed, n, a):
    q = VW / 1280; im = Image.new('L', (VW, VH)); dr = ImageDraw.Draw(im)
    for x, y, z, c in np.random.default_rng(seed).random((n, 4)):
        v = 900 + 900 * z; py = (y * 900 + v * t) % 900 * q - 60 * q; px = (x * 1500 - .16 * v * t) % 1500 * q - 60 * q; L = (22 + 40 * z) * q
        dr.line((px, py, px - .16 * L, py + L), fill=int(60 + 110 * c), width=max(1, round((.5 + z) * q)))
    return img + (blur(np.asarray(im, np.float32) / 255, .5 * q) * a)[..., None] * np.array([.80, .58, .54])

def flicker(t): return .90 + .06 * np.sin(t * 7.3) + .045 * np.sin(t * 12.9 + 1) + .03 * np.sin(t * 23.1 + 2)

def dye(im, height):                       # white cloth as a grey the colours go on; and which of it is cloth
    im = im.resize((round(im.width * height / im.height), height), Image.LANCZOS); a = np.asarray(im, np.float32) / 255
    return a, ease(a[..., :3].mean(-1), .44, .60) * (a[..., 3] > .02)

def dyed(a, cloth, colour):
    o = a.copy(); lum = a[..., :3].mean(-1, keepdims=True) / .84
    o[..., :3] = a[..., :3] * (1 - cloth[..., None]) + np.clip(colour * lum ** 1.4, 0, 1) * cloth[..., None]; return o

# ---- the eight sigils ----------------------------------------------------------------------------------------
# The game's own (game/native/ui_banner.cpp, emblem): the same shapes, in the square -1..1, y down. In the order of PEOPLES.
def sigil(name, n=512):
    N = n * 3; y, x = np.mgrid[0:N, 0:N].astype(np.float32) / N * 2 - 1; ax = np.abs(x); lord = list(PEOPLES).index(name)
    def poly(x, y, *p):
        o = np.zeros(x.shape, bool)
        for (ax_, ay_), (bx_, by_) in zip(p, p[1:] + p[:1]):
            if ay_ != by_: o ^= ((ay_ > y) != (by_ > y)) & (x < (bx_ - ax_) * (y - ay_) / (by_ - ay_) + ax_)
        return o
    def disc(x, y, cx, cy, r): return (x - cx) ** 2 + (y - cy) ** 2 < r * r
    def box(x0, y0, x1, y1): return (x > x0) & (x < x1) & (y > y0) & (y < y1)
    def star(x, y, r, points, waist):
        a = np.arctan2(x, -y); step = 2 * np.pi / points; t = np.abs(a - step * np.round(a / step)); w = r * waist
        return np.hypot(x, y) * (r * np.sin(t) + w * np.sin(step / 2 - t)) < r * w * np.sin(step / 2)
    if lord == 0: m = box(-.72, .40, .72, .64) | poly(x, y, (-.72, .30), (-.84, -.38), (-.38, 0), (0, -.58), (.38, 0), (.84, -.38), (.72, .30)) | disc(ax, y, .84, -.46, .12) | disc(x, y, 0, -.68, .13)      # a crown
    elif lord == 1:                        # two peaks, the higher with snow on it
        snow = -.12 + .10 * np.abs(np.mod(np.abs(x + .2) * 5, 2) - 1); m = poly(x, y, (-.20, -.80), (.56, .66), (-.96, .66)) & (np.abs(y - snow) > .055)
        m |= poly(x, y, (.50, -.22), (.98, .66), (.02, .66)) & ~poly(x, y, (-.20, -.98), (.65, .66), (-1.05, .66))
    elif lord == 2: m = poly(x, y, (-.56, -.72), (.56, -.72), (.70, -.58), (.70, -.28), (.56, -.14), (-.56, -.14), (-.70, -.28), (-.70, -.58)) | box(-.11, -.16, .11, .66) | disc(x, y, 0, .72, .17)            # a hammer
    elif lord == 3:                        # two axes crossed
        m = np.zeros(x.shape, bool)
        for k in (-1, 1): al, of = (k * x - y) * .70710678, (k * x + y) * .70710678; m |= (np.abs(of) < .065) & (al > -.95) & (al < 1) | poly(al, of, (.50, 0), (.34, .40), (.58, .50), (.82, .48), (1.0, .34), (.84, 0))
    elif lord == 4:                        # a leaf
        t = (y + .10) / .78; half = .56 * (1 - t * t) * (1 + .25 * t); m = (np.abs(t) <= 1) & (ax <= half) & (ax > .035) & ((np.mod(y + ax * .9 + 3, .30) > .055) | (ax > half - .09)) | box(-.05, .60, .05, .95)
    elif lord == 5: m = disc(x, y, 0, 0, .38) | ~disc(x, y, 0, 0, .47) & star(x, y, .95, 12, .42)                                                                                                       # a sun
    elif lord == 6: m = disc(x, y, -.10, 0, .78) & ~disc(x, y, .22, -.10, .64) | star(x - .40, y + .12, .32, 5, .42)                                                                                # a crescent and a star
    else:                                  # the Dreadspire
        m = (poly(x, y, (0, -.98), (.26, -.34), (.34, .78), (-.34, .78), (-.26, -.34)) | poly(ax, y, (.56, -.52), (.70, .06), (.74, .78), (.40, .78), (.42, .06))) & ~(disc(x, y, 0, .42, .13) | box(-.13, .42, .13, .80) | box(-.045, -.22, .045, .08))
    return Image.fromarray((m * 255).astype(np.uint8)).resize((n, n), Image.LANCZOS)
def sigil_ink(name): return rgb('#2E241C' if name in ('white', 'gold') else '#F0E6D0')     # dark on a pale cloth, pale on a dark (as the game does)

def across(im, quad, shape):               # a picture laid on a cloth whose corners are at `quad` (top left, top right, foot right, foot left)
    n = im.width; A, B = [], []
    for (u, v), (x, y) in zip(((0, 0), (n, 0), (n, n), (0, n)), quad): A += [[x, y, 1, 0, 0, 0, -u * x, -u * y], [0, 0, 0, x, y, 1, -v * x, -v * y]]; B += [u, v]
    k = np.linalg.solve(np.array(A, float), np.array(B, float)); return np.asarray(im.transform((shape[1], shape[0]), Image.PERSPECTIVE, tuple(k), Image.BICUBIC), np.float32) / 255

# ---- 1. The banner -------------------------------------------------------------------------------------------
class banner:
    where = [(588, 182, 'white'), (742, 190, 'black'), (806, 262, 'blue'), (560, 296, 'green'),
             (808, 368, 'orange'), (572, 452, 'tan'), (742, 590, 'gold'), (580, 600, 'red')]
    def __init__(s):
        s.map = paint('map'); s.sea = ease(s.map[..., 2] - s.map[..., 0], .04, .16) * spot(672, 378, 720, 420)
        s.n1, s.n2 = waves(41), fbm(42, 110, 3)
        a, c = dye(cut('banner'), 420); s.pole = a.copy(); s.pole[..., 3] *= 1 - c; s.cloth, s.c = a, c
        s.dyes = [dyed(a, c, rgb(PEOPLES[n])) for *_, n in s.where]; on = np.argwhere(c > .5); (y0, x0), (y1, x1) = np.percentile(on, 1, 0), np.percentile(on, 99, 0); w = (x1 - x0) * .43; x, y = (x0 + x1) / 2, y0 + (y1 - y0) * .47
        for d, (*_, n) in zip(s.dyes, s.where):
            k = across(sigil(n), [(x - w, y - w), (x + w, y - w), (x + w, y + w), (x - w, y + w)], c.shape) * c; lum = np.clip(a[..., :3].mean(-1) / .84, 0, 1.1); d[..., :3] = d[..., :3] * (1 - k[..., None]) + sigil_ink(n) * lum[..., None] * k[..., None]
    def wave(s, d, t, p):
        h, w = d.shape[:2]; r = np.arange(h); amp = 9 * np.clip((r - 45) / 220, 0, 1)
        dx = amp * (np.sin(t * 2.1 + p - r * .022) + .5 * np.sin(t * 3.7 + p * 2 - r * .035))
        x = np.arange(w)[None, :] - dx[:, None]; i = np.clip(np.floor(x).astype(int), 0, w - 2); f = (x - i)[..., None]; R = r[:, None]
        q = np.dstack([d[..., :3], d[..., 3] * s.c]); q = q[R, i] * (1 - f) + q[R, i + 1] * f
        shade = 1 + .16 * np.cos(t * 2.1 + p - r * .022)[:, None, None] * np.clip((r - 45) / 200, 0, 1)[:, None, None]
        q[..., :3] = q[..., :3] * shade; a = q[..., 3:]; o = s.pole.copy()
        A = a + o[..., 3:] * (1 - a); o[..., :3] = (q[..., :3] * a + o[..., :3] * o[..., 3:] * (1 - a)) / np.maximum(A, 1e-3); o[..., 3:] = A; return o
    def frame(s, t):
        glint = glints(s.n1, t) * s.sea * .09
        cloud = np.clip(drift(s.n2, t * 16, t * 4) - .3, 0, 1) * .22
        m = s.map * np.array([1.10, 1.03, .90]) * (1.06 - cloud)[..., None] + glint[..., None] * np.array([1, .95, .8])
        z = ease(t, -5, 13); img, box = camera(m, 672, 374, 1330 - 150 * z)        # (no closer: all eight are to be seen)
        for i, (x, y, _) in sorted(enumerate(s.where), key=lambda e: e[1][1]):
            at = 1.0 + .45 * i; k = ease(t, at, at + .7)
            if k <= 0: continue
            px, py, q = seen(box, x, y); h = 132 * q
            d = np.hypot((np.arange(VW) - px - h * .09) / (h * .20), 0)      # its small shadow
            y0, y1 = max(int(py - h * .05), 0), min(int(py + h * .05), VH)
            if y1 > y0:
                sh = np.exp(-(d[None, :] ** 2 + ((np.arange(y0, y1)[:, None] - py) / (h * .018)) ** 2)); img[y0:y1] *= 1 - .5 * k * sh[..., None]
            stamp(img, s.wave(s.dyes[i], t, i * 1.7), px, py - (1 - k) * h * .16, h, 1.0, k)
        return img * ease(t, 0, 1.8)

# ---- 2. Too much to lose -------------------------------------------------------------------------------------
class valley:
    def __init__(s):
        s.v = paint('valley'); hh, ww = s.v.shape[:2]; s.Y, s.X = np.mgrid[0:hh, 0:ww].astype(np.float32)
        s.sky = np.clip((205 - s.Y) / 90, 0, 1); lum = s.v.mean(-1)
        s.wheat = blur(((s.v[..., 0] - s.v[..., 2] > .28) & (s.Y > 215) & (s.Y < 420) & (s.X < 1000)).astype(np.float32), 3)
        im = Image.open(ART + 'soldiers.png').convert('RGBA'); half = im.width // 2
        for box, h, cx in (((0, 0, half, im.height), 226, 988), ((half, 0, im.width, im.height), 226, 1385)):
            q = im.crop(box); q = q.crop(q.getchannel('A').point(lambda v: 255 * (v > 20)).getbbox()); k = h / q.height; q = q.resize((round(q.width * k), h), Image.LANCZOS)
            a = np.asarray(q, np.float32) / 255; x0 = int(cx - q.width / 2); y0 = 588 - h; x1 = min(x0 + q.width, ww); a = a[:, :x1 - x0]
            A = np.zeros((hh, ww), np.float32); A[y0:588, x0:x1] = a[..., 3]
            sh = np.roll(blur(A * np.clip((s.Y - 545) / 40, 0, 1), (3, 12)), (4, 10), (0, 1)); s.v *= 1 - .55 * sh[..., None]
            s.v[y0:588, x0:x1] = s.v[y0:588, x0:x1] * (1 - a[..., 3:]) + a[..., :3] * np.array([.80, .82, .88]) * a[..., 3:]
        s.n = fbm(51, 80, 5, (hh, ww))
    def frame(s, t):
        k = ease(t, .2, 7.0); w = 900; x0 = 593 * k; a = max(int(x0) - 12, 0); b = min(int(x0) + w + 14, s.v.shape[1])
        Y, X = s.Y[:, a:b], s.X[:, a:b]
        dx = s.sky[:, a:b] * (-t * 2.4) + s.wheat[:, a:b] * 1.5 * np.sin(X * .045 + Y * .02 - t * 2.6)
        xs = np.clip(X - dx, 0, s.v.shape[1] - 1.01); i = xs.astype(int); f = (xs - i)[..., None]; r = Y.astype(int)
        v = s.v[r, i] * (1 - f) + s.v[r, i + 1] * f
        gust = np.sin(X * .02 + Y * .01 - t * 1.4) * s.wheat[:, a:b] * .07; v = v * (1 + gust[..., None])
        shade = .20 * ease(t, 1.6, 5.4) * np.clip((X - 500) / 500, 0, 1) + np.clip(drift(s.n, t * 26)[:, a:b], 0, 2) * .06 * (Y > 205)
        v = v * (1 - shade[..., None]); red = ease(t, 1.9, 5.3); lum = v.mean(-1, keepdims=True)
        up = np.clip((250 - Y) / 70, 0, 1) * (.35 + .65 * np.clip((X - 350) / 650, 0, 1)) * red * np.clip(1.4 - np.abs(v[..., 2] - v[..., 0]) * 2, .3, 1)
        v = v * (1 - .90 * up[..., None]) + (lum ** 1.8 * 1.35) * np.array([1.0, .09, .055]) * up[..., None]                      # the sky
        v = v * (1 - .45 * red) + (v * .55 + lum * .45) * np.array([1.0, .80, .74]) * .45 * red                                  # and what lies under it
        img, _ = camera(v, x0 - a + w / 2, 366, w); return img

# ---- 3. The frozen lake --------------------------------------------------------------------------------------
def runs(seed, n1, n2, n3, amp):           # ink that falls from the top of the picture, wandering
    g = np.random.default_rng(seed); r = blur(g.normal(size=W), 34); r = r / r.std(); q = blur(g.normal(size=W), 5); r += .35 * q / q.std()
    r = r[np.clip(xx + 20 * n1 + 13 * n2 + 5 * fbm(31, 9, 3), 0, W - 1).astype(int)]
    return amp * r * np.clip(yy / 160, .3, 1) + .38 * n3 + .24 * n2

class lake:
    HUSH, ANSWER, OUTGOES = 12.8, 15.6, 23.1     # the wind stops; the ink comes; the lamp is gone
    def __init__(s):
        s.v = paint('lake'); s.king = put(cut('king'), 352, 590, 690); s.girl = put(cut('girl'), 282, 1040, 640); s.child = put(cut('bundle'), 95, 300, 655, .9)
        fx, fy = s.fl = (974, 456); s.glow = spot(975, 505, 330, 215); d = np.hypot(xx - fx, (yy - fy) * .8)
        s.halo = .42 * np.exp(-(d / 24) ** 2) + .15 * np.exp(-d / 85); s.flame = np.exp(-(((xx - fx) / 8) ** 2 + ((yy - fy) / 17) ** 2) ** 2)
        s.shadow = .55 * np.exp(-(((xx - 440) / 170) ** 2 + ((yy - 668 + (xx - 440) * .05) / 24) ** 2)) + .45 * spot(1085, 634, 75, 13) + .5 * spot(292, 652, 120, 14)
        n1, n2, n3 = fbm(3), fbm(5, 45), fbm(9, 130); s.n2 = n2; A = s.ANSWER; dist = np.hypot(xx - 815, (yy - 672) * 2.3)
        s.T = np.minimum(A + np.maximum(dist - 95, 0) / 190 + .55 * n1 * np.clip(dist / 200, .15, 1) + .22 * n2, A + 1.2 + yy / 175 + runs(12, n1, n2, n3, .62))
        s.Tk = A + 3.4 + (692 - yy) / 135 + .28 * n1 + .22 * n2; s.Tc = A + 2.6 + (655 - yy) / 90 + .2 * n2
        s.streak = np.exp(-((xx - fx + 5 * n2) / (13 + (yy - 600) * .11).clip(8)) ** 2) * np.clip((yy - 628) / 25, 0, 1) * np.exp(-(yy - 628).clip(0) / 95)
        s.water = np.clip((.20 - blur(s.v.mean(-1), 1.5)) / .08, 0, 1) * ((yy > 622) & (yy < 742) & (xx > 630) & (xx < 1010))
    def frame(s, t):
        A = s.ANSWER; f = flicker(t); q = np.clip((t - A - 3) / (s.OUTGOES - A - 3), 0, 1); f *= 1 - .45 * q - .16 * q * abs(np.sin(t * 9.7) * np.sin(t * 4.1)); f *= 1 - ease(t, s.OUTGOES, s.OUTGOES + .22)
        g = s.glow * f; b = s.v * (.80 + .20 * f) * (1 + 1.15 * g[..., None] * WARM)
        b = b + (.035 * np.sin(s.n2 * 5 + t * 1.5 + yy * .12) * s.water * (.35 + g))[..., None]; b = b * (1 - (s.shadow * (.55 + .45 * f))[..., None])
        k = inked(s.T, t); rim = np.clip(1 - np.abs(t - s.T - .10) / .13, 0, 1) * (.05 + .30 * g); b = b * (1 - .62 * stain(s.T, t)[..., None])
        sheen = .5 * s.streak * f * (.75 + .30 * np.sin(yy * .31 + t * 1.7 + s.n2 * 5) + .22 * np.sin(yy * .73 - t * 2.3 + s.n2 * 9 + xx * .05)) * (yy > 610)
        img = over(b, k, INK + sheen[..., None] * WARM) + rim[..., None] * np.array([.55, .58, .62])
        dim = .42 + .58 * (1 - ease(t, A + 2, A + 6))
        for who, T, near in ((s.child, s.Tc, .30), (s.king, s.Tk, .52), (s.girl, None, .95)):
            if who is s.king:              # he breathes
                sh = .9 * np.sin(t * 1.35) * np.clip((600 - yy) / 230, 0, 1); lo = np.floor(sh); r = (sh - lo)[..., None]
                iy = np.clip(yy + lo, 0, H - 2).astype(int); ix = xx.astype(int); who = who[iy, ix] * (1 - r) + who[iy + 1, ix] * r
            a, c = who[..., 3:], who[..., :3]; lit = c * NIGHT * dim * 1.05 * (1 - near * f * .5) + c * (np.array([1.0, .84, .62]) * near * f)
            if T is not None: lit = over(lit * (1 - .5 * stain(T, t, .5)[..., None]), inked(T, t, .16), INK)
            else: lit = over(lit, s.flame, 0) + s.flame[..., None] * c * f * 1.15
            img = img * (1 - a) + lit * a
        img = img + (s.halo * f * (.92 + .08 * np.sin(t * 17)))[..., None] * WARM
        z = ease(t, -4, 23); img, _ = camera(img, 660 + 170 * z, 385 + 85 * z, W / (1.02 + .22 * z))
        img = snow(img, t, t if t < s.HUSH else s.HUSH + (t - s.HUSH) * .07, 1 - ease(t, s.HUSH - .8, s.HUSH + 1.2) * .93, 1 - ease(t, A + 2, A + 5.5))
        return img * (1 - ease(t, s.OUTGOES + .1, s.OUTGOES + .8))

# ---- 4. The Dark Lich ----------------------------------------------------------------------------------------
class lich:
    INKED, OUTGOES = 8.0, 17.4
    def __init__(s):
        s.v = paint('lake-burning') * np.array([.80, .88, 1]); s.eric = put(cut('eric'), 268, 800, 612); s.linen = put(cut('linen-empty'), 150, 1085, 722, .45); s.lamp = put(cut('lamp-fallen'), 34, 560, 706)
        s.pale = 1.7 * spot(815, 665, 190, 60) + .38 * spot(815, 560, 270, 180); s.beam = np.exp(-((xx - 812) / (60 + (660 - yy).clip(0) * .22)) ** 2) * np.clip((672 - yy) / 40, 0, 1) * np.exp(-(660 - yy).clip(0) / 190)
        s.warm = spot(566, 694, 85, 40); s.fx, s.fy = 577, 692
        s.fire = np.clip((s.v[..., 0] - s.v[..., 2] - .06) / .2, 0, 1) * ((yy > 262) & (yy < 372)); s.far = blur(s.fire, (9, 20)) * 5
        n1, n2, n3 = fbm(63), fbm(65, 45), fbm(69, 130); s.n1, s.n2 = n1, n2; s.smoke = np.clip((300 - yy) / 40, 0, 1) * np.exp(-(300 - yy).clip(0) / 130) * (np.exp(-((xx - 330) / 170) ** 2) + np.exp(-((xx - 1010) / 170) ** 2))
        I = s.INKED; low = I + yy / 95 + runs(77, n1, n2, n3, .85)
        d = np.hypot((xx - 755) / 270, (yy - 676) / 105); m = ease(1.75 - d, 0, .7)    # last of all it closes in on the hole, and the lamp
        s.T = low * (1 - m) + (I + 11.0 - 1.75 * d + .16 * n1 + .16 * n2) * m
        s.rim = np.clip(s.eric[..., 3] - blur(s.eric[..., 3], 5), 0, 1) * 1.5 * np.clip((yy - 330) / 280, .25, 1)
    def frame(s, t):
        f = flicker(t) * .85; q = np.clip((t - s.INKED) / (s.OUTGOES - s.INKED), 0, 1); f *= (1 - .55 * q - .2 * q * abs(np.sin(t * 8.9) * np.sin(t * 3.7))) * (1 - ease(t, s.OUTGOES, s.OUTGOES + .2))
        p = (.80 + .20 * np.sin(t * .9)) * ease(t, .3, 4) * (1 - ease(t, 18.0, 19.9)); burn = 1 + .5 * np.sin(t * 9 + xx * .11) * np.sin(t * 5.3 + xx * .05)
        b = s.v * (1 + (s.pale * p)[..., None] * np.array([.7, 1, .9])) + (s.fire * (burn - .6) * .6 + s.far * .05 * burn)[..., None] * np.array([1, .34, .10]) + (np.exp(-(((yy - 292) / 46) ** 2)) * np.clip((305 - yy) / 12, 0, 1) * (.5 + .5 * np.clip(s.n1 * .4 + .5, 0, 1)) * .20 * ease(t, 1, 5))[..., None] * np.array([1, .10, .05])
        sm = np.clip(drift(s.n1, t * 9, -t * 6) * .5 + .55, 0, 1) * s.smoke * .55; b = over(b, sm, np.array([.030, .030, .040])); b = b * (1 + 2.3 * (s.warm * f)[..., None] * WARM)
        b = b * (1 - .5 * spot(800, 616, 42, 8)[..., None])
        for a, g in ((s.linen, np.array([.50, .60, .74]) * (.75 + .3 * p)), (s.lamp, np.array([.45, .42, .42]) + np.array([.6, .5, .35]) * f)):
            sh = np.roll(blur(a[..., 3], 4), 4, 0)[..., None]; b = b * (1 - .35 * sh) * (1 - a[..., 3:]) + a[..., :3] * g * a[..., 3:]
        k = inked(s.T, t, .15); rim = np.clip(1 - np.abs(t - s.T - .10) / .14, 0, 1) * (.05 + .22 * np.clip(s.pale * p, 0, 1))
        img = over(b * (1 - .62 * stain(s.T, t)[..., None]), k, INK) + rim[..., None] * np.array([.55, .62, .62])
        img = img + (s.beam * p * (.10 + .025 * drift(s.n2, 0, -t * 14)))[..., None] * COLD
        dark = ease(t, 11, 16); body = s.eric[..., :3] * np.array([.80, .95, 1.0]) * (1 - .72 * dark) * (.25 + .75 * ease(t, .6, 4)) + s.rim[..., None] * COLD * p * (.08 + .20 * dark)
        img = img * (1 - s.eric[..., 3:]) + body * s.eric[..., 3:] * (1 - ease(t, 18.2, 19.9))
        d = np.hypot(xx - s.fx, yy - s.fy); img = img + ((.22 * np.exp(-(d / 12) ** 2) + .10 * np.exp(-d / 45)) * f)[..., None] * WARM
        z = ease(t, -3, 20); img, _ = camera(img, 690 + 105 * z, 400 + 70 * z, W / (1.03 + .27 * z))
        img = snow(img, t, 40 - t * .16, 0, (1 - ease(t, 11, 15)) * .8, 33, 300)     # the snow is going up
        return img * ease(t, .2, 2.4) * (1 - ease(t, 19.4, 20.3))

# ---- 5. Into the towns ---------------------------------------------------------------------------------------
class village:
    # where eyes open in the dark: x, y, how large, when
    EYES = [(300, 640, 1.0, 5.6), (1010, 660, 1.25, 6.3), (610, 560, .75, 6.9), (180, 520, .7, 7.4), (820, 610, .9, 7.8), (1160, 540, .75, 8.1), (460, 470, .55, 8.5), (930, 480, .5, 8.8), (700, 430, .42, 9.1), (330, 410, .4, 9.3), (1090, 420, .42, 9.5)]
    def __init__(s):
        s.v = paint('village') * np.array([.74, .76, .84]); g = s.v.mean(-1, keepdims=True); s.v = s.v * .62 + g * .38
        sky = np.clip((330 - yy) / 160, 0, 1) * np.clip((s.v[..., 2] - .34) / .16, 0, 1); s.v = s.v * (1 - .90 * sky[..., None]) + g ** 1.7 * np.array([.95, .085, .055]) * .72 * sky[..., None]
        s.coal = blur(((s.v[..., 0] - s.v[..., 2] > .05) & (yy > 405) & (yy < 460) & (xx > 112) & (xx < 185)).astype(np.float32), 2)
        s.n1, s.n2 = fbm(81, 100, 5), fbm(82, 40, 5); s.fog = np.exp(-((yy - 380) / 70) ** 2) * np.exp(-((xx - 690) / 260) ** 2)
        s.T = 1.6 + (790 - yy) / 92 - 1.6 * np.clip(np.abs(xx - 700) / 700, 0, 1) ** 1.5 + .55 * s.n1 + .28 * s.n2 + .08 * fbm(84, 8, 3)
    def frame(s, t):
        v = s.v * (1 - (.75 * ease(t, .5, 3.5) * s.coal)[..., None]); v = over(v, np.clip(.30 + .22 * drift(s.n1, t * 11), 0, .7) * s.fog, np.array([.36, .22, .21]))
        k = inked(s.T, t, .16); rim = np.clip(1 - np.abs(t - s.T - .10) / .14, 0, 1) * .10; v = v * (1 - .22 * ease(t, 2, 8)) * (1 - .66 * stain(s.T, t, 1.1)[..., None])
        img, box = camera(over(v, k, INK) + rim[..., None] * np.array([.75, .22, .18]), 690 + 40 * ease(t, -2, 14), 400 + 20 * ease(t, -2, 14), W / (1.01 + .26 * ease(t, -2, 14)))
        for i, (x, y, q, at) in enumerate(s.EYES):
            on = ease(t, at, at + .35) * (1 - .95 * (abs((t * .31 + i * .37) % 1.0 - .5) < .022)); px, py, z = seen(box, x, y)
            for e in (-1, 1): light(img, px + e * 11 * q * z, py + e * .8 * np.sin(i * 2.1) * z, 4.6 * q * z, .95 * on, ICE)
        return img * ease(t, 0, 1.6) * (1 - ease(t, 11.2, 12.0))

# ---- 5b. The black sun comes up, and the men on the walls ----------------------------------------------------
class town:
    EYES = [(451.7, 420), (489.3, 420.7), (530, 425.7), (586.7, 431.7), (634, 435.7), (704.7, 431), (787, 440.7), (897, 444),
            (1015.5, 472), (1088.7, 476), (1157.5, 480), (1228.7, 486), (1294, 490.5)]
    PAD = 150
    def __init__(s):
        v = paint('dark-town'); g = v.mean(-1, keepdims=True); sky = blur(((yy < 330) & (g[..., 0] > .16) & (v[..., 2] > v[..., 0] + .012)).astype(np.float32), 5) * np.clip((340 - yy) / 120, 0, 1)
        s.v = (v * .80 + g * .14) * (1 - .82 * sky[..., None]) + g ** 1.15 * np.array([1.55, .16, .10]) * .82 * sky[..., None]                        # the menu's sky
        s.eyes = sum(spot(x, y, 4.2, 2.8) for x, y in s.EYES).clip(0, 1); s.n1, s.n2 = fbm(91, 90, 5), fbm(92, 60, 5); s.low = np.clip((yy - 330) / 200, 0, 1) * .55 + np.exp(-((yy - 640) / 90) ** 2) * .35
        s.flag = np.asarray(Image.open(ART + 'black-sun-banner.png').convert('RGBA'), np.float32) / 255; Y, X = np.mgrid[0:1024, 0:1024].astype(np.float32); s.FY, s.FX = Y, X
        s.free = np.clip((np.abs(X - 442 - (Y - 55) * .167) - 8) / 150, 0, 1) * np.clip((Y - 90) / 480, 0, 1); s.haze = fbm(95, 120, 5)
        s.hang = ease(yy, 125, 400) * np.clip((xx - 772) / 14, 0, 1) * np.clip((932 - xx) / 14, 0, 1) * (yy < 440) * np.clip((440 - yy) / 20, 0, 1)
        s.sun = blur((np.clip((g[..., 0] - .20) / .16, 0, 1) * (np.hypot(xx - 850, yy - 250) < 76) * (np.hypot(xx - 850, yy - 250) > 30) * (xx > 793) * (xx < 911)).astype(np.float32), 1.0)
        cloth = np.hypot((xx - 853) * 1.9, (yy - 262) * .95); s.reach = cloth + 30 * s.n1 + 24 * s.n2 + 11 * fbm(94, 22, 4) + 4 * fbm(93, 8, 3)
    def frame(s, t):
        dx = s.hang * (5.2 * np.sin(t * 2.1 - yy * .021) + 2.6 * np.sin(t * 3.4 - yy * .034 + xx * .02)); xs = np.clip(xx - dx, 0, W - 1.01); i = xs.astype(int); f = (xs - i)[..., None]; r = yy.astype(int)
        v = s.v[r, i] * (1 - f) + s.v[r, i + 1] * f; sun = s.sun[r, i] * (1 - f[..., 0]) + s.sun[r, i + 1] * f[..., 0]
        v = v * (1 + (s.hang * .30 * np.cos(t * 2.1 - yy * .021))[..., None]); v = v * (1 - .85 * s.eyes[..., None])
        fog = np.clip(drift(s.n1, t * 20, 0) * .5 + drift(s.n2, t * 34, -t * 3) * .3 + .25, 0, 1.2) * s.low; v = over(v, fog * .42, np.array([.17, .10, .105]))
        e = 20 + 190 * ease(t, 1.7, 4.0) + 1650 * ease(t, 3.4, 7.8) - s.reach; k = 1 - np.clip(e / 10, 0, 1); near = 1 - np.clip(e / 90, 0, 1); v = v * (1 - .55 * near[..., None])
        v = over(v, k, INK) + (np.clip(1 - np.abs(e - 4) / 7, 0, 1) * .10)[..., None] * np.array([.75, .22, .18])
        bone = sun * ease(t, .4, 2.0) * (1 - ease(t, 3.4, 4.6) * .85); v = v + (np.clip(bone, 0, 1) * k)[..., None] * np.array([.80, .74, .64]) + (bone * .16)[..., None]
        up = 1 - ease(t, .2, 3.4); z = ease(t, 2.6, 9.5); big = np.vstack([np.broadcast_to(INK, (s.PAD, W, 3)), v])                                     # it comes up as a drowned thing does
        img, box = camera(big, 853 - 25 * z, s.PAD + 268 + 118 * z - 112 * up, 700 + 300 * z)
        order = np.random.default_rng(4).permutation(len(s.EYES))
        for n, j in enumerate(order):
            on = ease(t, 5.4 + n * .17, 5.65 + n * .17) * (1 - .95 * (abs((t * .33 + j * .61) % 1.0 - .5) < .02))
            for q in (-2.0, 2.0): x, y, zz = seen(box, s.EYES[j][0] + q, s.PAD + s.EYES[j][1]); light(img, x, y, 2.2 * zz, .95 * on, ICE)
        A = 1 - ease(t, 2.9, 3.8)
        return img if A <= 0 else img * (1 - A) + s.raised(t, box) * A
    def raised(s, t, box):                 # the painted one, up out of the dark; it goes back to where the town's hangs
        p = t * 2.6 - s.FY * .011 - s.FX * .004; dx = s.free * (17 * np.sin(p) + 7 * np.sin(p * 1.9 + 1)); dy = s.free * 7 * np.sin(p * 1.3 + 2); a = np.dstack([s.flag[..., :3] * s.flag[..., 3:], s.flag[..., 3]])
        a = np.dstack([map_coordinates(a[..., c], [s.FY - dy, s.FX - dx], order=1) for c in range(4)]); a[..., :3] = a[..., :3] / np.maximum(a[..., 3:], 1e-3) * (1 + .30 * np.cos(p) * s.free)[..., None] * 1.12
        n = drift(s.haze, t * 22, -t * 30) * .5 + .5; low = np.clip(1.25 - np.hypot((xx - 672) / 760, (yy - 470) / 430), 0, 1); back = INK + (np.clip(n, 0, 1.4) * low ** 1.5 * .30 * ease(t, .1, 1.4))[..., None] * np.array([1, .085, .05])
        img = np.asarray(Image.fromarray((np.clip(back, 0, 1) * 255).astype(np.uint8)).resize((VW, VH), Image.BICUBIC), np.float32) / 255
        rise, away = 1 - (1 - np.clip(t / 1.9, 0, 1)) ** 3, ease(t, 2.4, 3.9); x1, y1, q = seen(box, 853, s.PAD + 262); h = VH * (1.52 + .05 * t) * (1 - away) + 250 * q * away
        cx, cy = VW * .5 * (1 - away) + x1 * away, VH * (.46 + 1.0 * (1 - rise)) * (1 - away) + y1 * away; stamp(img, a, cx - (.553 - .5) * h, cy + h * (1 - .455), h); foot = np.clip((np.arange(VH) / VH - .72) / .28, 0, 1)[:, None, None] * (1 - away); return img * (1 - .85 * foot)

# ---- 5c. And into the souls of men ---------------------------------------------------------------------------
class darkman:                             # a man; and then the cold has him
    EYES, TAKEN = [(610, 272), (735.5, 272)], 2.0
    def __init__(s):
        man = pre('dark-man-alone'); s.a = man[..., 3:]; s.street = paint('street-snow'); v = man[..., :3] * s.a + s.street * (1 - s.a); lum = v.mean(-1, keepdims=True); rime = np.minimum(v, np.dstack([blur(v[..., c], 7) for c in range(3)]) + .035); s.cold = v
        warm = (rime * .55 + rime.mean(-1, keepdims=True) * .45) * np.array([1.14, .98, .84]); iris = sum(np.exp(-(np.hypot(xx - x, yy - y) / 9.5) ** 6) for x, y in s.EYES).clip(0, 1); white = sum(np.exp(-(((xx - x) / 22) ** 2 + ((yy - y) / 9) ** 2) ** 3) for x, y in s.EYES).clip(0, 1)
        warm = warm * (1 - white[..., None]) + lum * np.array([.80, .72, .64]) * white[..., None]; warm = warm * (1 - iris[..., None]) + lum ** 1.5 * np.array([.50, .30, .16]) * iris[..., None]; s.warm = warm; s.iris, s.lum = iris, lum
        s.n1, s.n2 = fbm(521, 60, 5), fbm(522, 90, 5); s.man = np.maximum(core(675, 300, 190, 300, .3), core(675, 720, 420, 190, .3)); s.T = .35 + np.hypot((xx - 672) / 700, (yy - 272) / 420).clip(0, 1.2)[::1] * -1.35 + 1.55 + .14 * s.n1 + .06 * fbm(523, 9, 3)
    def frame(s, t):
        k = ease(t - s.T, 0, .55); edge = np.clip(1 - np.abs(t - s.T - .16) / .22, 0, 1); v = s.warm * (1 - k[..., None]) + s.cold * k[..., None] + (edge * .13)[..., None] * np.array([.55, .80, 1.0]) * (.4 + s.lum)
        still = 1 - ease(t, 1.5, 2.1); v = bent(v, 0, 1.7 * np.sin(t * 2.4) * still * s.man)                                     # he breathes, and then he does not
        on = ease(t, s.TAKEN, s.TAKEN + .28)
        v = v * (1 + (s.iris * on * .9)[..., None]); puff = np.exp(-((t - .95) / .5) ** 2) * .20; u = np.clip(t - .3, 0, 3); v = over(v, np.clip(puff * np.exp(-(((xx - 715 - 90 * u) / (70 + 90 * u)) ** 2 + ((yy - 440 + 60 * u) / (34 + 60 * u)) ** 2)) * np.clip(.6 + .8 * drift(s.n1, t * 30, -t * 16), 0, 2), 0, .5), np.array([.62, .62, .64]))
        z = ease(t, -1.5, 9.5); w = 1190 - 560 * z; h = w * VH / VW; cy = min(372 - 74 * z, H - 8 - h / 2)
        b = s.street * (1 - ease(t, .5, 2.6)) * np.array([1.05, .98, .90]) + s.street * ease(t, .5, 2.6); img = camera(blur(b, (1.2 + 1.6 * z, 1.2 + 1.6 * z, 0)), 672, 350 - 20 * z, 1290 - 250 * z)[0]      # the street is a long way behind him
        img = snow(over(img, np.clip(.20 + .24 * wide(drift(s.n2, t * 24)), 0, .55), np.array([.13, .16, .20])), t + 7, t + 7, .8 * still + .15, .55, 35, 220)
        img = lay(img, np.dstack([v, bent(s.a, 0, 1.7 * np.sin(t * 2.4) * still * s.man)]), 673, cy, w); box = (673 - w / 2, cy - h / 2, 673 + w / 2, cy + h / 2); near = 1 - .34 * on * (1 - spot(672, 300, 320, 260)[::VH // H or 1, ::1].mean()) ; img = img * near
        for x, y in s.EYES: px, py, q = seen(box, x, y); light(img, px, py, 6.5 * q, .40 * on * (1 + .5 * np.exp(-((t - s.TAKEN - .2) / .22) ** 2)), ICE)
        return snow(img, t, t, .8 * still + .15, .8, 34, 260)

# ---- 6. The call to arms -------------------------------------------------------------------------------------
class call:
    # where each ship is making for, and from which side
    FLEET = [(330, 150, 'white', 1), (366, 292, 'red', 1), (300, 432, 'green', 1), (376, 562, 'blue', 1),
             (1002, 128, 'gold', -1), (1058, 270, 'orange', -1), (978, 412, 'tan', -1), (1046, 552, 'black', -1)]
    def __init__(s):
        s.map = paint('map'); m = s.map; land = blur((m[..., 2] - m[..., 0]).astype(np.float32), 2) < .035; land &= (xx > 480) & (xx < 875) & (yy > 50) & (yy < 712)
        lake = np.hypot(xx - 667, yy - 377) < 60; land |= lake; from scipy.ndimage import binary_closing, binary_fill_holes
        land = binary_fill_holes(binary_closing(land, iterations=5)); s.d = distance_transform_edt(~land) - 4 * land
        n = fbm(101, 30, 4); s.reach = s.d - 34 * n * np.clip(s.d / 30, 0, 1) - 10 * fbm(102, 14, 3) * np.clip(s.d / 20, 0, 1)
        s.n1, s.n2 = waves(41), fbm(103, 100, 4); s.sea = (s.d > 0).astype(np.float32)
        a, c = dye(cut('ship'), 300); s.ships = [dyed(a, c, rgb(PEOPLES[n])) for *_, n, _ in s.FLEET]; s.lantern = (22 / 650, 462 / 681)
        s.ships = [x if d < 0 else x[:, ::-1] for x, (*_, d) in zip(s.ships, s.FLEET)]
    @staticmethod
    def box(t): z = ease(t, 0, 10.5); w = 820 + 516 * z; return 672, 378, w
    @classmethod
    def ship(c, i, t):
        x, y, _, d = c.FLEET[i]; far = 420 * (1 - ease(t, .5 + .22 * i, 17)); return x - d * (far - 8), y + 1.8 * np.sin(t * 1.5 + i * 2), d
    @classmethod
    def lamp(c, i, t, box):
        x, y, d = c.ship(i, t); h = 92; w = h * 650 / 681; return seen(box, x + d * (.5 - 22 / 650) * w, y - h * (1 - 462 / 681))
    def frame(s, t):
        L = 26 + 74 * ease(t, -2, 7.5); glint = glints(s.n1, t) * s.sea * .055
        m = (s.map * .45 + s.map.mean(-1, keepdims=True) * .55) * np.array([.58, .56, .62]) + glint[..., None] * np.array([1, .8, .75])
        e = L - s.reach + 2.5 * np.sin(s.n2 * 6 + t * 1.1); k = np.clip(e / 6, 0, 1); st = np.clip((e + 46) / 46, 0, 1) ** 2
        under = INK + (np.clip(s.map.mean(-1) - .38, 0, 1) * (s.d <= 0) * .22)[..., None] * np.array([.8, .9, 1])     # the mountains, only just
        rim = np.clip(1 - np.abs(e - 4) / 5, 0, 1) * .16; m = over(m * (1 - .6 * st[..., None]), k, under) + rim[..., None] * np.array([.5, .62, .75])
        img, box = camera(m, *s.box(t)); q = VW / (box[2] - box[0])
        return img

# ---- 6b. The fleet -------------------------------------------------------------------------------------------
def sky(name='red-sky'): return np.asarray(Image.open(ART + name + '.png').convert('RGB'), np.float32) / 255
class fleet:                               # as painted: eight ships, and a lamp on each
    # the middle of each, how far it reaches, its waterline, its lamp, and how large it rides
    SHIPS = [((365, 300), (190, 215), 470, (549, 319), 1.0), ((1010, 330), (118, 125), 425, (1131, 345), .62), ((690, 345), (62, 78), 405, (745, 357), .42), ((108, 350), (48, 58), 400, (129, 360), .32),
             ((1270, 355), (66, 48), 398, (1336, 367), .32), ((816, 365), (34, 34), 396, (848, 371), .24), ((588, 370), (22, 28), 393, (604, 373), .20), ((316, 372), (16, 14), 391, (327, 371), .14)]
    # each one's sail, and the colour that comes out on it, from COLOURS on, as WHEN orders them
    SAILS = [('blue', [(200, 103), (350, 128), (497, 158), (497, 220), (490, 290), (468, 372), (405, 340), (340, 335), (285, 345), (235, 373), (248, 290), (240, 200), (225, 150)]),
             ('gold', [(921, 214), (1080, 239), (1088, 300), (1075, 376), (1030, 352), (985, 350), (937, 376), (950, 310), (940, 260)]),
             ('green', [(634, 280), (738, 292), (741, 330), (733, 371), (700, 366), (670, 366), (646, 378), (653, 330)]), ('white', [(62, 302), (150, 310), (150, 345), (146, 375), (110, 366), (70, 376), (72, 340)]),
             ('orange', [(1231, 310), (1304, 318), (1307, 350), (1298, 377), (1265, 370), (1238, 380), (1244, 345)]), ('tan', [(790, 333), (836, 338), (837, 360), (832, 378), (812, 375), (796, 380), (799, 355)]),
             ('black', [(567, 343), (608, 346), (608, 365), (602, 378), (585, 374), (569, 380), (573, 360)]), ('red', [(291, 357), (328, 359), (328, 375), (324, 386), (308, 383), (295, 388)])]
    # the four corners of the cloth a sigil lies on: within the sail, as the wind has it
    QUADS = [[(262, 148), (452, 186), (446, 334), (272, 322)], [(955, 236), (1068, 256), (1062, 350), (960, 342)], [(655, 292), (728, 301), (726, 362), (661, 359)], [(80, 311), (142, 317), (139, 363), (82, 361)],
             [(1244, 318), (1299, 324), (1295, 367), (1247, 366)], [(798, 338), (833, 342), (831, 371), (801, 371)], [(573, 347), (606, 350), (603, 373), (575, 373)], [(296, 360), (326, 362), (323, 382), (298, 382)]]
    COLOURS, EACH = 11.3, .52; WHEN = (1, 6, 4, 0, 7, 5, 3, 2)
    def __init__(s):
        s.v = paint('fleet'); hh, ww = s.v.shape[:2]; s.Y, s.X = np.mgrid[0:hh, 0:ww].astype(np.float32); s.m = []
        for (x, y), (rx, ry), *_ in s.SHIPS: s.m.append(1 - ease((np.abs((s.X - x) / rx) ** 3 + np.abs((s.Y - y) / ry) ** 3) ** (1 / 3), 1, 1.45))
        for i, (x, y) in enumerate(((353, 50), (1003, 180), (687, 255), (105, 278), (1267, 291), (813, 323), (587, 333), (313, 347))):       # and its mast, to the very top
            q = s.SHIPS[i][4]; s.m[i] = np.maximum(s.m[i], (1 - ease(np.hypot(s.X - x, np.clip(y - s.Y, 0, None)) / (14 * q + 4), 1, 5)) * (s.Y < s.SHIPS[i][0][1]))
        s.m[7] = s.m[7] * (1 - s.m[0]); s.m[1] = s.m[1] * 1.0; every = np.max(s.m, 0); d = np.clip((s.Y - 392) / 248, 0, 1); s.d, s.dry = d, 1 - every; s.sky = np.clip((330 - s.Y) / 160, 0, 1); s.n = fbm(301, 80, 5, (hh, ww)); s.w = waves(302)
        red = np.clip((s.v[..., 0] - s.v[..., 1] * 1.55 - .05) / .10, 0, 1); lum = s.v.mean(-1, keepdims=True); s.sail, s.dyed = [], []
        for (name, p), (*_, q) in zip(s.SAILS, s.SHIPS):
            m = Image.new('L', (ww * 2, hh * 2)); ImageDraw.Draw(m).polygon([(x * 2, y * 2) for x, y in p], fill=255); m = np.asarray(m.resize((ww, hh), Image.LANCZOS), np.float32) / 255
            s.sail.append(blur(m, .5 + q) * (1 - red * (q > .5))); c = rgb(PEOPLES[name]); c = np.maximum(c * .88 + c.mean() * .12, .05); s.dyed.append(np.clip(c * (lum / .36) ** 1.45, 0, 1) * .80 + s.v * .20)     # old cloth, not new
            k = across(sigil(name, 256), s.QUADS[len(s.dyed) - 1], (hh, ww)) * np.clip(.72 + .9 * (lum[..., 0] / .30 - .6), .55, 1); s.dyed[-1] = over(s.dyed[-1], k * .92, sigil_ink(name) * np.clip(lum / .30, .35, 1.15) * (.4 if name in ('white', 'gold') else 1))     # worn where the cloth is
        s.lit = np.clip((s.v[..., 0] - s.v[..., 2] - .22) / .2, 0, 1) * (s.Y > 405) * (1 - every)
    def ride(s, i, t):                     # how a ship lies on the water now: aside, up, and its roll (parts of a radian)
        q = s.SHIPS[i][4]; w = 1.45 - .55 * q; return .5 * q * (t - 5), 11 * q ** .8 * np.sin(t * w + i * 1.9), .020 * np.sin(t * w * .8 + i * 2.7 + 1)
    def box(s, t): z = ease(t, 7, 27); w = 1130 - 30 * ease(t, -5, 27); return 575 + 330 * z, 322, w
    def view(s, t):
        cx, cy, w = s.box(t); hh, ww = s.v.shape[:2]; h = w * VH / VW; x0, y0 = np.clip(cx - w / 2, 0, ww - w), np.clip(cy - h / 2, 0, hh - h); return x0, y0, x0 + w, y0 + h
    def lamp(s, i, t):
        (cx, cy), _, wl, (x, y), q = s.SHIPS[i]; a, b, r = s.ride(i, t); x, y = x + a - r * (y - wl), y + b + r * (x - cx); px, py, _ = seen(s.view(t), x, y); return px, py, q * VH * .5
    def frame(s, t, ships=1, lamps=True):
        d = s.d; dx = d * 7 * np.sin(s.Y * .055 + s.X * .008 + t * 1.5) * s.dry + d * 2.5 * np.sin(s.X * .05 - t * 2.3) - s.sky * s.dry * (t - 5) * 1.25; dy = (.6 + 7 * d) * np.sin(s.X * (.040 - .022 * d) + s.Y * .03 - t * 1.9) * np.clip(d * 14, 0, 1) * s.dry
        for i, m in enumerate(s.m): (cx, cy), _, wl, _, _ = s.SHIPS[i]; a, b, r = s.ride(i, t); dx = dx + m * (a - r * (s.Y - wl)); dy = dy + m * (b + r * (s.X - cx))
        p = s.v
        for i, (m, c) in enumerate(zip(s.sail, s.dyed)):                       # the colours run down each sail, and burn as they come
            u = t - s.COLOURS - s.WHEN[i] * s.EACH
            if u > 0: y0, y1 = s.SAILS[i][1][0][1], s.SHIPS[i][2]; k = m * np.clip((u / .9 * (y1 - y0) * 1.3 - (s.Y - y0)) / (.3 * (y1 - y0)), 0, 1); p = over(p, k * .88, c * (1 + 1.3 * np.exp(-u / .55)))
        v = np.dstack([map_coordinates(p[..., c], [s.Y - dy, s.X - dx], order=1, mode='nearest') for c in range(3)]) * np.array([1.14, 1.08, 1.06])
        n = drift(s.n, -t * 11); v = v * (1 + .16 * np.clip(n, -1.5, 2) * s.sky)[..., None]; v = v + (s.lit * (.5 + .5 * np.sin(s.Y * .35 - t * 5 + s.n * 3)) * .22 * lamps)[..., None] * WARM
        v = over(v, np.clip(.16 + .22 * n, 0, .45) * np.exp(-((s.Y - 392) / 26) ** 2) * (1 - .8 * s.m[0]), np.array([.22, .075, .065])); cx, cy, w = s.box(t); img, box = camera(v, cx, cy, w); q = VW / w
        for i, (x, y, g) in enumerate(((560, 490, 1), (1135, 432, .5))):                                                         # the spray at the bows
            k = np.clip(.45 + .55 * np.sin(t * (1.45 - .55 * s.SHIPS[i][4]) + i * 1.9 - .9), 0, 1); img = bits(img, box, t, 70 + i, 60, (x + s.ride(i, t)[0], y), (70 * g, 16 * g), (22, -95 * g ** .5, 120 * g ** .5), 190, .95, 1.7 * g ** .5, (.62, .54, .54), .55 * k)
        for i in range(8):
            x, y, h = s.lamp(i, t); r = (3.2 + 7 * s.SHIPS[i][4]) * VW / 1920
            if lamps: light(img, x, y, r, .80 * (1 + .10 * np.sin(t * 9 + i * 3) + .06 * np.sin(t * 15 + i)), WARM)
        return img

# ---- 7. The title --------------------------------------------------------------------------------------------
class title:                               # the lamps go up and are the sun, over the menu's own field
    INKS = {'orange': ('#E08A2C', '#E08A2C'), 'bone': ('#E6DCC6', '#B9AA90'), 'ember': ('#F0A048', '#A81E12')}; INKED = os.environ.get('TITLE', 'bone')
    def __init__(s):
        s.sea = fleet(); s.t0 = {n: a for n, a, *_ in SCENES}; s.t0 = s.t0['title'] - s.t0['fleet']; s.start = [s.sea.lamp(i, s.t0 + .3) for i in range(8)]; s.c = (VW / 2, VH * .575); s.k = VW / 1920
        a = [np.arctan2(y - s.c[1], x - s.c[0]) for x, y, _ in s.start]; slots = sorted((-np.pi / 2 + i * np.pi / 4 for i in range(8)), key=lambda x: x % (2 * np.pi)); s.slot = [0] * 8
        for n, i in enumerate(np.argsort([x % (2 * np.pi) for x in a])): s.slot[i] = slots[n]
        k = sky(); f = np.asarray(Image.open(ART + 'battlefield.png'), np.float32) / 255; full = lambda im: np.asarray(im.resize((VW, VH), Image.BICUBIC), np.float32) / 255
        s.sky = full(Image.fromarray((k * 255).astype(np.uint8))) * np.clip(np.linspace(-.02, 2.0, VH), 0, 1)[:, None, None]; s.field = full(Image.fromarray((f * 255).astype(np.uint8)))
        big, small = ImageFont.truetype(FONT, round(98 * s.k)), ImageFont.truetype(FONT, round(76 * s.k)); parts = [(c.upper(), big if c.isupper() else small) for c in 'The High Lords of Illyria']      # as the menu sets it
        m = Image.new('L', (VW, VH)); d = ImageDraw.Draw(m); x = VW / 2 - sum(f.getlength(c) for c, f in parts) / 2
        for c, f in parts: d.text((x, VH * .165), c, font=f, fill=255, anchor='ls'); x += f.getlength(c)
        s.text = np.asarray(m, np.float32) / 255; s.glow = blur(s.text, 18 * s.k); X, Y = np.meshgrid(np.arange(VW, dtype=np.float32) - s.c[0], np.arange(VH, dtype=np.float32) - s.c[1]); s.r = np.hypot(X, Y) / s.k; s.a = np.arctan2(Y, X); s.Y = Y
        top, foot = (rgb(h) for h in s.INKS[s.INKED]); g = np.clip((np.arange(VH) / VH - .095) / .07, 0, 1)[:, None, None]; s.ink = top * (1 - g) + foot * g; s.n = fbm(401, 70, 5)
    def frame(s, t):
        gone = ease(t, .4, 2.6); img = s.sea.frame(s.t0 + t, 1, False) * (1 - gone) if gone < 1 else np.zeros((VH, VW, 3), np.float32); melt = ease(t, 3.2, 4.4)
        n = np.asarray(Image.fromarray(drift(s.n, t * 7)).resize((VW, VH), Image.BILINEAR)); img = img + s.sky * (np.clip(1 + .16 * n, .5, 1.5) * gone)[..., None]
        if melt > 0:
            q = np.pi / 4; da = np.abs((s.a + np.pi / 2 + q / 2) % q - q / 2); inner, tip = 96, 160 + 90 * melt; w = 22 * np.clip((tip - s.r) / (tip - inner), 0, 1); ray = np.clip(w - da * s.r + .5, 0, 1) * np.clip(s.r - inner + .5, 0, 1) * (s.r < tip - 1)
            disc = np.clip(80 * ease(t, 3.4, 4.6) - s.r + .5, 0, 1); g = np.clip(ray * melt + disc, 0, 1); hot = np.clip(1.05 - s.r / 330, 0, 1)[..., None]; col = rgb('#FFC46A') * hot + rgb('#C8341A') * (1 - hot)
            img = over(img, g, 0) + g[..., None] * col + ((.46 * np.exp(-s.r / 170)) * melt * (1 + .08 * np.sin(t * 1.6)))[..., None] * np.array([1, .36, .13])
        for i, (x, y, h) in enumerate(s.start):
            k = ease(t, .3 + .05 * i, 3.0 + .05 * i); a0 = np.arctan2(y - s.c[1], x - s.c[0]); r0 = np.hypot(x - s.c[0], y - s.c[1]); a = a0 + ((s.slot[i] - a0 + np.pi) % (2 * np.pi) - np.pi) * k; r = r0 * (1 - k) + 160 * s.k * k - 70 * s.k * np.sin(np.pi * k) * (r0 > 300 * s.k) * 0
            light(img, s.c[0] + r * np.cos(a), s.c[1] + r * np.sin(a) - 60 * s.k * np.sin(np.pi * k), 9 * s.k, .95 * (1 - melt), WARM)
        rise = ease(t, 1.4, 4.4); d = int((1 - rise) * VH * .34)                                                                     # the dead field, black against it
        f = s.field[:VH - d] if d else s.field; img[d:] = img[d:] * (1 - f[..., 3:]) + f[..., :3] * f[..., 3:]
        k = ease(t, 4.4, 6.0); return img * (1 - (s.glow * .55 * k)[..., None]) * (1 - (s.text * k)[..., None]) + (s.text * k)[..., None] * s.ink

# ---- the film ------------------------------------------------------------------------------------------------
KIND = dict(darkman=darkman, banner=banner, valley=valley, lake=lake, lich=lich, village=village, town=town, call=call, fleet=fleet, title=title); made = {}
FONT = OUT + 'illyria_serif.ttf'             # the menus' own letters, taken from where the game keeps them

def letters():
    os.makedirs(OUT, exist_ok=True); h = open(ROOT + '/game/native/third_party/illyria_serif.h').read()
    open(FONT, 'wb').write(bytes(int(x) for x in h[h.index('{') + 1:h.index('}')].replace('\n', '').split(',') if x.strip()))

class greed:                               # bread; coins; and then the armies
    def __init__(s):
        s.n1, s.n2 = fbm(511, 100, 5), fbm(512, 40, 4); s.figures(); s.road = paint('road-red'); s.field = paint('field-red')
        s.smoke = spot(880, 130, 190, 130) * (yy < 262); s.coin = np.clip((s.road.mean(-1) - .40) / .2, 0, 1) * (yy > 560); s.handr, s.handl = core(972, 650, 90, 55), core(368, 640, 90, 60)
        s.host = np.clip((yy - 200) / 80, 0, 1) * np.clip((560 - yy) / 90, 0, 1); s.up = np.clip((230 - yy) / 90, 0, 1)
        s.robber, s.old, s.blues = pre('robber'), pre('old-man'), pre('champion-blue'); s.shaken(); s.swordsman(); a = pre('purse'); s.bag = a.copy(); s.bag[418:] = 0; s.heap = a.copy(); s.heap[:596] = 0
        from scipy.ndimage import label; l, _ = label(a[..., 3] > .47); s.loose = []                      # each falling coin by itself
        for y, x in ((370, 620), (410, 735), (560, 650), (560, 732)):
            k = l[y, x]
            if k: Y, X = np.where(l == k); c = a[Y.min() - 1:Y.max() + 2, X.min() - 1:X.max() + 2].copy(); c[..., 3] *= l[Y.min() - 1:Y.max() + 2, X.min() - 1:X.max() + 2] == k; s.loose.append(c)
        for k in ('bag', 'heap'): g = getattr(s, k); m = l * (g[..., 3] > 0); keep = m == (l[200, 800] if k == 'bag' else -1); g[..., 3] *= (blur(keep.astype(np.float32), .7) > .2) if k == 'bag' else 1
    TORN = 1.72                            # they haul at it, and it tears
    def figures(s):
        s.street = blur(paint('street-red'), (1.1, 1.1, 0)) * .86; s.wl, s.wr = pre('woman-left'), pre('woman-right'); s.kid = put(cut('child'), 478, 588, 792)
    def bread(s, v, t, u):
        z = z_(u); go = u - s.TORN; tug = (15 * np.sin(u * 5.2) * (.7 + .3 * np.sin(u * 1.9 + 1)) + 1.8 * np.sin(u * 19)) * (1 - ease(go, -.05, .1)); apart = ease(go, 0, .16) * (58 - 16 * np.exp(-max(go - .16, 0) / .30) * np.cos(max(go - .16, 0) * 11)) if go > 0 else 3 * ease(u, .6, s.TORN)
        shake = 4 * np.exp(-max(go, 0) * 9) * (go > 0); img, _ = camera(s.street, 672 + 6 * z, 372 + shake * np.sin(u * 50), W / (1.03 + .08 * z)); img = over(img, np.clip(.16 + .22 * wide(drift(s.n1, t * 16)), 0, .45), np.array([.17, .10, .095]))
        kid = np.dstack([s.kid[..., :3] * .80, s.kid[..., 3:]]); img = lay(img, kid, 680 + 10 * z, 398 + 24 * z, W / (1.04 + .18 * z), .25 * tug, 2 * np.sin(u * 7), .022 * np.sin(u * 5.2 + .7), (588, 750))
        cx, cy, w = 694 + 6 * z + .5 * shake * np.sin(u * 61), 396 + 40 * z + 1.5 * np.sin(u * 5) + shake * np.sin(u * 47), W / (1.06 + .30 * z)
        img = lay(img, s.wr, cx, cy, w, tug + apart, 2.6 * np.sin(u * 5.2 + .6), tug / 620 + .030 * ease(go, 0, .2), (1000, 900)); img = lay(img, s.wl, cx, cy, w, tug - apart, 2.6 * np.sin(u * 5.2 + 1.2), tug / 620 - .030 * ease(go, 0, .2), (330, 900))
        h = w * VH / VW; cy = min(cy, H - 8 - h / 2); box = (cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2); img = bits(img, box, t, 5, 14, (706 + tug, 575), (60, 30), (0, -30, 130), 620, .9, 2.0, (.66, .52, .33), 1 if go < 0 else 0)
        if 0 < go < 1.2:                   # and the crumbs fly, once
            g = np.random.default_rng(15).random((46, 5)); im = Image.new('L', (VW, VH)); d = ImageDraw.Draw(im)
            for a, b, c, e, f in g: x, y, q = seen(box, 706 + tug + 30 * (a - .5) + (b - .5) * 560 * go, 560 + 40 * (e - .5) - (70 + 250 * c) * go + 450 * go * go); r = (.9 + 3.2 * f * f) * q; d.ellipse((x - r, y - r * .8, x + r, y + r * .8), fill=255)
            img = over(img, blur(np.asarray(im, np.float32) / 255, .7 * VW / 1280) * (1 - ease(go, .7, 1.2)), np.array([.70, .55, .35], np.float32))
        return img
    JERKS, BIG = (.22, .70, 1.16, 1.64, 2.10, 2.56), 1.0          # when he shakes him; and how large the two are in the painting
    def shaken(s):                         # the soldier with the old man by the hood: one painting; and how much of each shake each part of it takes
        g = Image.open(ART + 'shaken.png').convert('RGBA'); k = s.BIG; g = g.resize((round(g.width * k), round(g.height * k)), Image.LANCZOS); o = Image.new('RGBA', (W, H)); o.paste(g, s.STAND); s.two = np.asarray(o, np.float32) / 255
        x, y = (xx - s.STAND[0]) / k, (yy - s.STAND[1]) / k; arm = ease(x, 585, 705); man = ease(x, 628, 672); side = arm * (1 - ease(y, 270, 330)) + man * ease(y, 270, 330)
        f = Image.new('L', (W, H)); ImageDraw.Draw(f).polygon([(a * k + s.STAND[0], b * k + s.STAND[1]) for a, b in ((729, 535), (741, 537), (753, 541), (751, 560), (749, 575), (750, 592), (745, 596), (725, 600), (716, 598), (712, 585), (713, 571), (718, 559), (724, 547))], fill=255)
        s.hand = s.two.copy(); s.hand[..., 3] *= np.asarray(f.filter(ImageFilter.GaussianBlur(.8)), np.float32) / 255           # his own hand, to lie over the purse he holds
        s.take = (side * (1 - ease(y, 300, 585))).astype(np.float32); s.head = np.clip(1 - ease(np.hypot((x - 662) / 52, (y - 318) / 62), .8, 1.5), 0, 1)
    def jerk(s, u, late=0, hard=7.5, fast=19): return sum(np.exp(-(u - c - late) * hard) * np.sin((u - c - late) * fast) for c in s.JERKS if u > c + late)
    def shade(s, x, y, rx, ry, a): k = spot(x, y, rx, ry) * a; return np.dstack([np.zeros((H, W, 3), np.float32), k])       # where a man's feet darken the ground
    STAND, MOUTH, GROUND = (14, 10), (716, 592), 668        # where the purse in his hand spills, and the mud it falls on
    def coins(s, v, t, u):                 # he is shaken, and all he has falls out of him
        reach = s.handr * -10 * ease(np.sin(u * 2.9), -.6, .9) + s.handl * 9 * ease(np.sin(u * 2.5 + 1.4), -.6, .9); v = bent(s.road, reach + s.smoke * (5 * np.sin(yy * .035 + t * 1.6)), 2 * np.sin(u * 2.6) * s.handr)
        v = over(v, np.clip(drift(s.n1, -t * 20, t * 26) * .45 + .2, 0, .8) * s.smoke, np.array([.075, .045, .045])); v = v + (s.coin * np.clip(np.sin(s.n2 * 9 + xx * .21 + yy * .13 + t * 5.5) - .55, 0, 1) * 1.2)[..., None] * np.array([1, .66, .50])
        z = ease(u, -1.0, 4.2); img, box = camera(v, 672, 372, W / (1.03 + .10 * z)); x, y, q = seen(box, 918, 272); f = 1 + .3 * np.sin(t * 13) * np.sin(t * 7.7); light(img, x, y, 17 * q, .34 * f, np.array([1, .36, .10], np.float32)); img = bits(img, box, t, 6, 34, (915, 262), (50, 14), (-9, -62, 40), 0, 1.7, 1.1, (1.0, .45, .14), 1, .8)
        pull = s.jerk(u); nod = s.jerk(u, .07, 6, 17); cx, cy, w = 668 + 6 * z, 382 + 8 * z + 1.2 * pull, W / (1.04 + .11 * z); h = w * VH / VW; cy = min(cy, H - 8 - h / 2); box = (cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2)
        img = lay(img, s.shade(450, 636, 180, 16, .55), cx, cy, w); img = lay(img, s.shade(800, 644, 190, 18, .6), cx, cy, w)
        p = np.dstack([s.two[..., :3] * s.two[..., 3:], s.two[..., 3]]); p = bent(p, s.take * 21 * pull + s.head * 9 * nod, s.take * (-9 * abs(pull)) + s.head * 5 * nod); p = np.dstack([p[..., :3] / np.maximum(p[..., 3:], 1e-3), p[..., 3]])
        img = lay(img, p, cx, cy, w, 0, 0, -.007 * pull, (440, 640))
        mx, my = s.MOUTH; img = s.spill(img, box, u, 0); img = s.purse(img, box, mx - 7 + 2 * pull, my + 13 - 2.2 * pull, .05 + .10 * s.jerk(u, .03, 5.5, 17)); img = lay(img, s.hand, cx, cy, w, 0, 0, -.007 * pull, (440, 640)); return s.spill(img, box, u, 1)
    def purse(s, img, box, x, y, turn):    # small, open, upside down in his lap with his hand on it: (x, y) is its mouth
        if not hasattr(s, 'little'): g = s.bag[40:420, 480:1000]; s.little = Image.fromarray((np.clip(np.dstack([g[..., :3] * g[..., 3:], g[..., 3]]), 0, 1) * 255).astype(np.uint8))
        k = .25; g = s.little; c, n = np.cos(turn), np.sin(turn); q = VW / (box[2] - box[0]); e = 1 / (k * q); px, py, _ = seen(box, x + 66, y - 66); ax, ay = 395, 65          # it swings from its far end, where it is tied
        m = np.asarray(g.transform((VW, VH), Image.AFFINE, (e * c, e * n, ax - e * (c * px + n * py), -e * n, e * c, ay - e * (-n * px + c * py)), Image.BICUBIC), np.float32) / 255; return img * (1 - m[..., 3:]) + m[..., :3] * np.array([.66, .60, .58], np.float32)
    def spill(s, img, box, u, near):       # the coins: a burst at each shake, a few between; they fall, skip once in the mud, and lie there
        if not hasattr(s, 'falls'):
            g = np.random.default_rng(77); s.falls = []
            for c in s.JERKS:
                for i in range(24): s.falls.append((c + .03 + .13 * g.random() + (.28 * g.random() if i > 15 else 0), g.normal() * 95 - 34, -40 - 230 * g.random() ** 1.5, g.random(), g.random(), g.integers(len(s.loose)), g.random() < .55, g.random()))
        for c, vx, vy, a, b, kind, front, d in s.falls:
            T = u - c
            if T <= 0 or front != near: continue
            pull = s.jerk(c); x0, y0 = s.MOUTH[0] + 2 * pull + 12 * (a - .5), s.MOUTH[1] - 2 * pull + 6 * b; floor = s.GROUND - 16 + 30 * d; g = 1150; fall = (-vy + np.sqrt(vy * vy + 2 * g * (floor - y0))) / g
            if T < fall: x, y, flat = x0 + vx * T, y0 + vy * T + g * T * T / 2, .22 + .78 * abs(np.cos(T * (13 + 8 * a) + 6 * b)); spin = 300 * T * (a - .5)
            else:
                e = T - fall; hop = .22 + .10 * b; r = min(e, hop); x = x0 + vx * fall + vx * .5 * r; y = floor - (max(0, g * .5 * r * (hop - r))); flat = .34 + (.5 * abs(np.cos(e * 24)) if e < hop else 0); spin = 300 * fall * (a - .5) if e < hop else 0
            C = s.loose[kind]; im = Image.fromarray((np.clip(C, 0, 1) * 255).astype(np.uint8)); size = 17 + 5 * d; n = max(C.shape[:2]); im = im.resize((n, max(4, round(n * flat))), Image.LANCZOS).rotate(spin + 20 * (b - .5), expand=True, resample=Image.BICUBIC)
            px, py, q = seen(box, x, y); m = np.asarray(im, np.float32) / 255; stamp(img, m, px, py + im.height / n * size * q / 2, im.height / n * size * q, (.85 + .55 * flat) * (.8 if T > fall else 1.1), min(1, T / .04))
        return img
    def swordsman(s):                      # the red champion: his sword arm by itself, so that he can strike with it
        g = Image.open(ART + 'swordsman.png').convert('RGBA'); k = .71; f = Image.new('L', g.size); d = ImageDraw.Draw(f)
        d.polygon([(400, 10), (760, 10), (700, 130), (604, 196), (577, 232), (566, 246), (574, 283), (582, 318), (560, 330), (400, 330)], fill=255); f = np.asarray(f.filter(ImageFilter.GaussianBlur(1.0)), np.float32) / 255
        def place(m): a = np.asarray(g, np.float32).copy(); a[..., 3] *= m; im = Image.fromarray(a.astype(np.uint8)); im = im.resize((round(im.width * k), round(im.height * k)), Image.LANCZOS); o = Image.new('RGBA', (W, H)); o.paste(im, (47, 132)); return np.asarray(o, np.float32) / 255
        s.reds, s.arm = place(1 - f), place(f)
    SLAM = (.14, 1.28)                     # they meet; they break; they meet again
    def clash(s, v, t, u):
        a, b = s.SLAM; hit = sum(np.exp(-(u - c) * 5.5) * (u >= c) for c in (a, b)); gap = 78 * (1 - ease(u, 0, a)) + 46 * ease(u, b - .36, b - .14) * (1 - ease(u, b - .13, b)); shove = (9 * np.sin(u * 3.4 + .4) + 2.2 * np.sin(u * 15)) * (gap < 1)
        crowd = 4.5 * np.sin(xx * .022 + t * 3.1) * s.host; v = bent(s.field, crowd * .8 + s.up * 5 * np.sin(xx * .03 + yy * .02 - t * 4.2) * np.clip((yy - 40) / 60, 0, 1), 3 * np.sin(xx * .035 + t * 6) * s.host); v = v * (1 + np.clip(drift(s.n1, t * 30), -1, 2) * .13 * s.up)[..., None]
        z = z_(u); k = 6 * hit + 1.5; jx, jy = k * np.sin(u * 31), k * np.sin(u * 27 + 1); img, _ = camera(v, 672 + .5 * jx, 366 + .5 * jy, W / (1.06 + .18 * z)); img = over(img, np.clip(.18 + .30 * wide(drift(s.n2, t * 46)), 0, .6) * wide(np.exp(-((yy - 440) / 85) ** 2)), np.array([.36, .17, .13]))
        cx, cy, w = 680 + jx, 392 + jy, W / (1.16 + .50 * z); h = w * VH / VW; cy = min(cy, H - 8 - h / 2); img = lay(img, s.shade(500, 648, 190, 20, .6), cx, cy, w, -gap); img = lay(img, s.shade(850, 654, 190, 20, .6), cx, cy, w, gap)
        img = lay(img, s.blues, cx, cy, w, shove + gap + 9 * hit, 1.8 * np.sin(u * 12 + 1) - gap * .05, .0011 * gap + .022 * hit - .0016 * shove, (960, 650)); blow = sum(-.24 * ease(u, c - .42, c - .12) * (1 - ease(u, c - .12, c - .02)) + .30 * ease(u, c - .12, c + .02) * (1 - ease(u, c + .12, c + .55)) for c in (a, b, 2.45)) + .03 * np.sin(u * 7)       # drawn back; and down
        m, n = shove - gap - 9 * hit, 1.8 * np.sin(u * 13) - gap * .05; q = -.0011 * gap - .022 * hit - .0016 * shove; sx, sy = 47 + .71 * 604, 132 + .71 * 262; ax, ay = sx - 400, sy - 645; ax, ay = ax * np.cos(q) - ay * np.sin(q) - ax, ax * np.sin(q) + ay * np.cos(q) - ay
        for g in (-.05, 0) if abs(blow) > .03 else (0,): img = lay(img, s.arm, cx, cy, w, m + ax, n + ay, q + blow + g * np.sign(blow), (sx, sy), 1 if g == 0 else .30)
        img = lay(img, s.reds, cx, cy, w, m, n, q, (400, 645))
        box = (cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2); img = bits(img, box, t, 9, 40, (672, 620), (560, 40), (0, -210, 330), 640, .8, 2.3, (.06, .035, .03)); x, y, q = seen(box, 672 + shove, 372); light(img, x, y, 7 * q, .9 * hit, np.array([1, .72, .45], np.float32))
        for c, seed in ((a, 41), (b, 42)):                                                        # sparks off the steel, once for each blow
            if c < u < c + .5: img = bits(img, box, u - c + .001, seed, 26, (672 + shove, 372), (20, 30), (0, -60, 620), 520, .5, 1.3, (1.0, .74, .42), (1 - ease(u - c, .1, .5)), .9)
        return rain(img, t, 10, 260, .42) + .26 * np.exp(-max(u - a, 0) * 11) * (u >= a)
    def frame(s, t):
        names = GREED; span = 9.2 / len(names); i = min(int(t / span), len(names) - 1); u = t - i * span; n = names[i]
        img = getattr(s, n[6:])(None, t, u); return img * (1 if n == 'greed-clash' else ease(u, 0, .25)) * (1 - (ease(u, span - .10, span) if i < 2 else ease(u, 1.95, 2.4)))
class still(greed):                        # the same men, when it has touched them: they stand, and want nothing
    EYES = [(536.4, 108, 1), (557, 110.4, 1), (726, 191.8, .9), (747, 190, .9), (204.4, 273.2, .7), (221.5, 273.6, .7), (1097.4, 284.9, .7), (1115.4, 283, .7)]
    def __init__(s):
        super().__init__(); s.n3 = fbm(531, 26, 4); s.after = paint('road-still'); v = s.road.copy()
        for g, dx in ((s.old, 16), (s.robber, -158)): g = np.roll(g, dx, 1); v = v * (1 - g[..., 3:]) + g[..., :3] * g[..., 3:]
        s.before = v; s.turn = 1.35 + np.abs(xx - 640) / 900 + .10 * s.n3 + .12 * fbm(532, 70, 4)     # it goes outward from the two in the middle
    def cold(s, img, k, warm=None):
        lum = img.mean(-1, keepdims=True); c = np.clip(lum * 1.02 + .012, 0, 1) * np.array([.70, .88, 1.10]) + lum ** 2 * .25; k = np.full(img.shape[:2], k, np.float32) if warm is None else k * (1 - warm)
        return img * (1 - k[..., None]) + c * k[..., None]
    def frame(s, t):
        k = ease(t, 0, 1.0); rime = np.clip(s.n3 * .5 + s.before.mean(-1) * 1.6 - .55, 0, 1) * k * .16; v = s.cold(s.before, .93 * k) + rime[..., None] * np.array([.75, .9, 1.0])
        q = ease(t - s.turn, 0, .5); edge = np.clip(1 - np.abs(t - s.turn - .2) / .26, 0, 1); v = v * (1 - q[..., None]) + s.after * 1.12 * q[..., None] + (edge * .10)[..., None] * np.array([.55, .80, 1.0])
        v = over(v, np.clip(.06 + .20 * drift(s.n1, t * 9), 0, .4) * np.exp(-((yy - 470) / 120) ** 2) * q, np.array([.13, .16, .20])); z = ease(t, -1.0, 7.0); img, box = camera(v, 650, 366 - 34 * z, W / (1.04 + .36 * z))
        for i, (x, y, g) in enumerate(s.EYES): px, py, r = seen(box, x, y); light(img, px, py, 2.6 * g * r, .55 * ease(t, 2.3 + .22 * (i // 2), 2.7 + .22 * (i // 2)), ICE)
        return snow(img, t, 1.5 + .35 * t, .25, .8 * k, 35, 300) * ease(t, 0, .3) * (1 - ease(t, 4.9, 5.9))
def z_(u): return ease(u, -1.0, 4.4)
KIND['greed'] = greed; KIND['still'] = still
SCENES.insert(2, ('greed', 15.8, 25.0, .4))

def scene(name):
    if name not in made:
        while len(made) > 1: made.pop(next(iter(made)))
        made[name] = KIND[name]()
    return made[name]

def lines(text, font, most):
    if font.getlength(text) <= most: return [text]
    w = text.split(); i = min(range(1, len(w)), key=lambda i: max(font.getlength(' '.join(w[:i])), font.getlength(' '.join(w[i:])))); return [' '.join(w[:i]), ' '.join(w[i:])]

def frame(t):
    v = np.zeros((VH, VW, 3), np.float32)
    for name, a, b, into in SCENES:
        if a <= t < b or (name == 'title' and t >= a):
            k = 1 if not into else ease(t, a, a + into); v = v * (1 - k) + scene(name).frame(t - a).astype(np.float32) * k
    x = (np.arange(VW) - VW / 2) / VW; y = ((np.arange(VH) - VH / 2) / VH)[:, None]; v = v * (1 - 1.05 * np.clip(np.hypot(x, y) - .33, 0, 1) ** 1.3)[..., None]
    lum = v.mean(-1, keepdims=True); v = v + np.random.default_rng(int(t * FPS)).normal(size=(VH, VW, 1)).astype(np.float32) * .009 * np.clip(lum * 12, 0, 1)
    q = VW / 1280; font = ImageFont.truetype(FONT, round(29 * q))
    for a, b, text in WORDS:
        k = ease(t, a, a + .5) * (1 - ease(t, b, b + .5))
        if k > 0:
            v = v * (1 - k * .6 * np.clip((np.arange(VH) - VH * .76) / (VH * .24), 0, 1)[:, None, None]); m = Image.new('L', (VW, VH)); d = ImageDraw.Draw(m); L = lines(text, font, VW * .70)
            for i, s in enumerate(L): d.text((VW / 2, VH - 54 * q - (len(L) - 1 - i) * 39 * q), s, font=font, fill=255, anchor='mm')
            top = int(VH * .78); m = np.asarray(m, np.float32)[top:, :, None] / 255; s = blur(m[..., 0], 3 * q)[..., None]; v[top:] = v[top:] * (1 - .7 * k * s) * (1 - m * k) + rgb('#EFE8D6') * m * k
    return (np.clip(v, 0, 1) * 255 + .5).astype(np.uint8)

def one(i): return frame(i / FPS).tobytes()
def moment(t): return frame(t)
def size(w):
    global VW, VH; VW, VH = w, w * 9 // 16
BT709 = ['-colorspace', 'bt709', '-color_primaries', 'bt709', '-color_trc', 'bt709', '-color_range', 'tv']     # said outright, so that every player shows the same red
def ffmpeg(): return shutil.which('ffmpeg') or ROOT + '/out/tools/ffmpeg/ffmpeg'

if __name__ == '__main__':
    p = argparse.ArgumentParser(); p.add_argument('out', nargs='?', default=OUT + 'intro.mp4'); p.add_argument('--size', type=int, default=1920); p.add_argument('--stills'); p.add_argument('--game'); p.add_argument('--jobs', type=int, default=8)
    p.add_argument('--from', dest='a', type=float, default=0); p.add_argument('--to', type=float, default=LENGTH); o = p.parse_args(); os.makedirs(OUT, exist_ok=True)
    if o.game:                             # --game FILM.mp4: the finished film, made small enough to go with the game (game/native/film.h)
        d = ROOT + '/game/web/film'; os.makedirs(d, exist_ok=True); sys.exit(subprocess.call([ffmpeg(), '-v', 'error', '-y', '-i', o.game, '-c:v', 'libx264', '-preset', 'slow', '-crf', '26', '-g', '48', '-pix_fmt', 'yuv420p', *BT709, '-c:a', 'aac', '-b:a', '160k', '-movflags', '+faststart', d + '/intro.mp4']))
    size(o.size); letters()
    with Pool(o.jobs, size, (o.size,)) as pool:
        if o.stills:
            f = pool.map(moment, [float(x) for x in o.stills.split(',')], 1); n = 3; sheet = Image.new('RGB', (VW * n, VH * -(-len(f) // n)))
            for i, x in enumerate(f): sheet.paste(Image.fromarray(x), (i % n * VW, i // n * VH))
            sheet.save(o.out); sys.exit()
        snd = OUT + 'intro.wav'; add = ['-ss', str(o.a), '-i', snd] if os.path.exists(snd) else []
        e = subprocess.Popen([ffmpeg(), '-v', 'error', '-y', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', f'{VW}x{VH}', '-r', str(FPS), '-i', '-', *add, '-c:v', 'libx264', '-crf', '20', '-preset', 'medium', '-pix_fmt', 'yuv420p', '-vf', 'scale=out_color_matrix=bt709', *BT709,
                              '-c:a', 'aac', '-b:a', '192k', '-shortest', '-movflags', '+faststart', '-threads', '3', o.out], stdin=subprocess.PIPE)
        for x in pool.imap(one, range(round(o.a * FPS), round(o.to * FPS)), 3): e.stdin.write(x)
        e.stdin.close(); sys.exit(e.wait())
