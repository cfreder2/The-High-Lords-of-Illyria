#!/usr/bin/env python3
"""The drums that stand where the game had horns, bells and fanfares made of bare tones: every stroke is a recording the game
already has (the big drum a giant's tread, the rim a shield struck), played in a pattern and set in an open space.
    PATH=<ffmpeg's folder>:$PATH python3 tools/sfx/war_drums.py [PREVIEW_DIR]
Writes the MP3s into game/web/sfx with their entries in recorded.json and stats.json, and the levels in sounds.json; then run
tools/sfx/script.py. When true horns are recorded they take these places (tools/sfx/convert.sh). Needs numpy, scipy, ffmpeg."""
import json, os, subprocess, sys
import numpy as np
from scipy import signal
from scipy.io import wavfile
ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
WEB = os.path.join(ROOT, "game/web")
sys.path.insert(0, os.path.join(ROOT, "tools/sound"))
from sound import read
SR = 48000
rng = np.random.default_rng(1230)


def filt(x, hz, kind, order=2):
    return signal.sosfilt(signal.butter(order, hz, kind, fs=SR, output="sos"), x, axis=0)


def take(name, secs, top):
    a, b = read(os.path.join(WEB, "sfx/snd_%s.mp3" % name))
    rate, x = (a, b) if np.ndim(a) == 0 else (b, a)
    x = np.asarray(x, float)
    x = x if x.ndim == 1 else x.mean(1)
    x = signal.resample_poly(x, SR, int(rate)) if rate != SR else x
    x = x[max(0, int(np.argmax(np.abs(x) > 0.15 * np.abs(x).max())) - int(0.003 * SR)):][:int(secs * SR)]
    x = filt(filt(x, 35, "high"), top, "low")
    n = len(x) // 2
    x[-n:] *= np.cos(np.linspace(0, np.pi / 2, n)) ** 2
    return x / np.abs(x).max()


BIG = [take("move_giant_tread_%d" % k, 0.42, 900) for k in (1, 2, 3, 5)]
RIM = [take("weap_block_shield_%d" % k, 0.22, 2200) for k in (1, 2, 4, 5)]
STEEL = [take("impact_arrow_armor_%d" % k, 0.2, 5000) for k in (1, 4)]


def played(hits, i, pitch, gain):
    """A stroke: one of the takes, slower for a bigger drum; a soft one is duller too, as a soft stroke is."""
    x = hits[i % len(hits)]
    x = np.interp(np.arange(0, len(x) - 1, pitch * rng.uniform(0.985, 1.015)), np.arange(len(x)), x)
    return (x if gain > 0.7 else filt(x, 500 + 1500 * gain, "low", 1)) * gain


# B: the big drum (lower than the tread it was); b: a lesser one; r: the rim, a shield; s: steel on steel, faint.
KINDS = {"B": (BIG, 0.78), "b": (BIG, 1.12), "r": (RIM, 1.0), "s": (STEEL, 0.9)}


def play(strokes, secs):
    x = np.zeros(int(secs * SR))
    for n, (at, kind, gain) in enumerate(strokes):
        hits, pitch = KINDS[kind]
        y = played(hits, n * 3 + n // 4, pitch, gain * rng.uniform(0.92, 1.0))
        i = int((at + rng.uniform(0, 0.008)) * SR)
        y = y[:len(x) - i]
        x[i:i + len(y)] += y
    return x


def space(x, secs, share, top, channels=1):
    """The strokes in the open among hills: a thick dark tail."""
    t = np.arange(int(secs * SR)) / SR
    out = []
    for _ in range(channels):
        ir = filt(rng.standard_normal(len(t)), top, "low") * np.exp(-t * 6.9 / secs) * np.clip(t / 0.02, 0, 1)
        wet = signal.fftconvolve(x, ir / np.sqrt((ir ** 2).sum()))
        out.append(np.pad(x, (0, len(wet) - len(x))) * (1 - share) + wet * share)
    return np.stack(out, 1) if channels > 1 else out[0]


def roll(a, b, g0, g1, kind="b", slow=0.13, fast=0.07):
    out, at = [], a
    while at < b:
        u = (at - a) / (b - a)
        out.append((at, kind, g0 + (g1 - g0) * u * u))
        at += slow + (fast - slow) * u
    return out


ONE = {  # id: (level, dB; the strokes; how long before its tail)
    # Won: three volleys, each heavier, and the shields beaten with the last.
    "snd_state_victory_fanfare": (-6, [[(0, "B", 0.8), (0.30, "b", 0.6), (0.45, "b", 0.6), (0.60, "B", 0.85), (1.2, "B", 0.85), (1.5, "b", 0.65), (1.65, "b", 0.65), (1.8, "B", 0.9),
                                        (1.8, "r", 0.35)] + roll(2.2, 2.75, 0.35, 0.8) + [(2.85, "B", 1.0), (2.85, "r", 0.6), (3.15, "r", 0.45), (3.15, "B", 0.9), (3.45, "B", 1.0), (3.45, "r", 0.65)]]),
    # Lost: four strokes, each softer and later than the last.
    "snd_state_defeat_drone": (-7, [[(0, "B", 1.0), (1.3, "B", 0.75), (2.8, "B", 0.5), (4.6, "B", 0.32)]]),
    "snd_state_war_horn": (-7, [[(0, "B", 1.0), (0.7, "B", 0.9), (1.4, "b", 0.7), (1.62, "b", 0.75), (1.84, "B", 1.0)]]),
    "snd_state_rally_horn": (-8, [[(0, "r", 0.7), (0.16, "r", 0.7), (0.32, "r", 1.0), (0.32, "b", 0.7)], [(0, "r", 0.75), (0.19, "r", 0.7), (0.30, "r", 0.7), (0.46, "r", 1.0), (0.46, "b", 0.7)]]),
    "snd_state_deploy_begin": (-7, [roll(0, 0.75, 0.2, 0.75) + [(0.84, "B", 1.0), (0.84, "r", 0.4)]]),
    "snd_state_results": (-11, [[(0, "B", 0.9)]]),
    "snd_state_alarm": (-7, [[(k * 0.5 + d, "r", g) for k in range(3) for d, g in ((0, 0.8), (0.13, 0.7), (0.26, 1.0))]]),
    "snd_conq_town_captured": (-8, [[(0, "b", 0.6), (0.15, "b", 0.65), (0.30, "B", 0.95), (0.75, "b", 0.65), (0.90, "b", 0.7), (1.05, "B", 1.0), (1.05, "r", 0.5)]]),
    "snd_conq_town_lost": (-8, [[(0, "B", 0.95), (1.05, "B", 0.6)]]),
    "snd_conq_lord_fallen": (-7, [[(0, "B", 1.0), (0.38, "b", 0.4), (1.2, "B", 0.7), (1.58, "b", 0.28), (2.6, "B", 0.42)]]),
    "snd_conq_day_tick": (-16, [[(0, "b", 0.45)], [(0, "B", 0.45)]]),
    "snd_conq_recruit": (-12, [[(0, "b", 0.7), (0.17, "r", 0.5), (0.19, "s", 0.12)], [(0, "b", 0.7), (0.15, "r", 0.45), (0.30, "s", 0.12)]]),
}
# The far drums: six bars at a slow march with room between them; a loop of twenty seconds (tests/test_sfx.cpp: 21 at most).
BEAT = 0.86
BARS = ["B...b...", "B...b.b.", "B.......", "B.b.b...", "B...b...", "B..bbb.."]


def write(rel, x, extra=None, rate="96k"):
    path = os.path.join(WEB, rel)
    if len(sys.argv) > 1:
        os.makedirs(sys.argv[1], exist_ok=True)
    tmp = os.path.join(sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "out"), os.path.basename(rel)[:-4] + ".wav")
    wavfile.write(tmp, SR, (np.clip(x, -1, 1) * 32767).astype(np.int16))
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", tmp, "-ar", str(SR), "-codec:a", "libmp3lame", "-b:a", rate, "-map_metadata", "-1", path], check=True)
    if len(sys.argv) < 2:
        os.remove(tmp)
    s = {"seconds": round(len(x) / SR, 3), "peak_db": round(20 * np.log10(np.abs(x).max()), 2), "lufs": -18.0, "dc": 0.0, "bytes": os.path.getsize(path), "recorded": True}
    s.update(extra or {})
    stats[rel] = s
    recorded.add(rel)


stats = json.load(open(os.path.join(WEB, "sfx/stats.json")))
recorded = set(json.load(open(os.path.join(WEB, "sfx/recorded.json"))))
sounds_path = os.path.join(WEB, "sfx/sounds.json")
levels = {}
for name, (level, variants) in ONE.items():
    levels[name] = level
    for n, strokes in enumerate(variants, 1):
        x = space(play(strokes, max(s[0] for s in strokes) + 0.6), 1.1, 0.07, 1400)
        x = np.tanh(x / np.abs(x).max() * 1.1)
        loud = np.nonzero(np.abs(x) > 0.002)[0][-1]
        x = x[:loud + 1]
        m = int(0.15 * SR)
        x[-m:] *= np.linspace(1, 0, m)
        write("sfx/%s_%d.mp3" % (name, n), x / np.abs(x).max() * 0.84)

strokes = [((bar * 4 + k / 2) * BEAT, c, (1.0 if c == "B" else 0.5) * (0.9 if bar % 2 else 1.0)) for bar, pat in enumerate(BARS) for k, c in enumerate(pat) if c != "."]
secs = len(BARS) * 4 * BEAT
far = filt(space(play(strokes, secs + 0.6), 2.4, 0.5, 700, 2), 650, "low")
whole = int(secs * SR)
tail = far[whole:]
far = far[:whole].copy()
far[:len(tail)] += tail  # (the last stroke's tail runs on under the first)
far = far / np.abs(far).max() * 0.6
lead = int(0.1 * SR)  # (the loop wrapped round both its ends, clear of the MP3's own padding)
write("sfx/snd_amb_war_drums_1.mp3", np.concatenate([far[-lead:], far, far[:lead]]), {"lufs": -24.0, "loop_start": 0.1, "loop_seconds": round(whole / SR, 4)})
levels["snd_amb_war_drums"] = -14

json.dump(dict(sorted(stats.items())), open(os.path.join(WEB, "sfx/stats.json"), "w"), indent=0)
json.dump(sorted(recorded), open(os.path.join(WEB, "sfx/recorded.json"), "w"), indent=0)
import re
text = open(sounds_path).read()
for name, level in levels.items():
    k = text.index('"%s"' % name)
    e = text.index('"files"', k)
    seg = re.sub(r'("level":\s*)-?[\d.]+', r"\g<1>%d" % level, text[k:e])
    text = text[:k] + seg + text[e:]
open(sounds_path, "w").write(text)
