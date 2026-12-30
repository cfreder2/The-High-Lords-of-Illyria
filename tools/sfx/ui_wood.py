#!/usr/bin/env python3
"""The menu's own sounds and the orders', cut from recordings the game already has: the button is an arrow's knock into wood
with its crack taken off (a thumb on a heavy oak board), a switch two of those, a squad chosen a softer one, an order a
tap on a skin (a giant's tread, small and short) and one refused two dull ones; the page a satchel's canvas and strap drawn
aside. Writes takes for convert.sh:
    python3 tools/sfx/ui_wood.py OUT && tools/sfx/convert.sh OUT      (needs numpy, scipy; convert.sh needs ffmpeg)"""
import os, sys
import numpy as np
from scipy import signal
from scipy.io import wavfile
ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools/sound"))
from sound import read
SR = 48000


def take(name):
    a, b = read(os.path.join(ROOT, "game/web/sfx", name + ".mp3"))
    rate, x = (a, b) if np.ndim(a) == 0 else (b, a)
    x = np.asarray(x, float)
    x = x if x.ndim == 1 else x.mean(1)
    return signal.resample_poly(x, SR, int(rate)) if rate != SR else x


def band(x, lo, hi, order=2):
    x = signal.sosfilt(signal.butter(order, lo, "high", fs=SR, output="sos"), x)
    return signal.sosfilt(signal.butter(order, hi, "low", fs=SR, output="sos"), x)


def ramp(x, up, down):
    n, m = int(up * SR), int(down * SR)
    x[:n] *= np.sin(np.linspace(0, np.pi / 2, n)) ** 2
    x[-m:] *= np.cos(np.linspace(0, np.pi / 2, m)) ** 2
    return x


def main(out):
    os.makedirs(out, exist_ok=True)

    def save(name, x):
        wavfile.write(os.path.join(out, name + ".wav"), SR, (x / np.abs(x).max() * 0.7 * 32767).astype(np.int16))

    for n, src in enumerate((1, 2, 5), 1):
        x = take("snd_impact_arrow_wood_%d" % src)
        start = max(0, int(np.argmax(np.abs(x) > 0.25 * np.abs(x).max())) - int(0.004 * SR))
        x = band(x[start:start + int(0.12 * SR)], 130, 1100)
        save("snd_ui_click_%d" % n, ramp(x, 0.004, 0.07))
    for n, (src, at) in enumerate(((1, 0.02), (3, 0.05), (5, 0.02)), 1):
        x = band(take("snd_weap_satchel_throw_%d" % src), 350, 3000)[int(at * SR):][:int(0.26 * SR)]
        x = np.tanh(x / np.percentile(np.abs(x), 97) * 0.8)  # (its few snaps held down to the rustle)
        save("snd_ui_page_turn_%d" % n, ramp(band(x, 300, 2600), 0.03, 0.14))

    def knock(name, secs, lo, hi, pitch=1.0):
        x = take(name)
        x = x[max(0, int(np.argmax(np.abs(x) > 0.25 * np.abs(x).max())) - int(0.004 * SR)):]
        x = np.interp(np.arange(0, len(x) - 1, pitch), np.arange(len(x)), x)[:int(secs * SR)]
        x = ramp(band(x, lo, hi), 0.004, secs * 0.6)
        return x / np.abs(x).max()

    def after(a, b, at):
        x = np.zeros(int(at * SR) + len(b))
        x[:min(len(a), len(x))] += a[:len(x)]
        x[int(at * SR):] += b
        return x

    wood, tread = "snd_impact_arrow_wood_%d", "snd_move_giant_tread_%d"
    for n, src in enumerate((3, 4, 1), 1):
        save("snd_ui_select_%d" % n, knock(wood % src, 0.08, 150, 750))
    for n, (a, b) in enumerate(((1, 2), (5, 3)), 1):
        save("snd_ui_toggle_%d" % n, after(knock(wood % a, 0.09, 130, 900) * 0.6, knock(wood % b, 0.11, 130, 900, 0.88), 0.07))
    for n, src in enumerate((1, 3, 5), 1):
        save("snd_ui_order_confirm_%d" % n, knock(tread % src, 0.16, 70, 700, 1.5))
    for n, (a, b) in enumerate(((2, 1), (3, 5)), 1):
        save("snd_ui_order_refuse_%d" % n, after(knock(tread % a, 0.13, 70, 600, 1.5), knock(tread % b, 0.17, 60, 500, 1.15), 0.12))


main(sys.argv[1])
