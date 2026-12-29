#!/usr/bin/env python3
"""Hear and see the game, and get takes ready for it (.agents/skills/illyria-sound/SKILL.md).

    python3 tools/sound/sound.py scene melee              # play tools/sound/scenes/melee.txt: pictures, the mix, a timeline
    python3 tools/sound/sound.py scene a/script.txt --out out/sound/try2
    python3 tools/sound/sound.py window mix.wav 12 8 w.wav   # 8 s from 12 s, mono 24 kHz: small enough to listen to
    python3 tools/sound/sound.py cut take.wav soldier hold_line_1 hold_line_2 ...  # a take of several lines, one file each
    python3 tools/sound/sound.py cut take.wav soldier hold_line_1=2.1-4.0 ...      # by time, when a line has a pause in it
    python3 tools/sound/sound.py lines light_infantry idle "bored, quiet" "Line one." "Line two." "Line three."
    python3 tools/sound/sound.py measure FILE.wav ...     # seconds, level, peak, silence, clipping

`scene` needs the dev build (docs/PLAYTEST.md). It plays the sounds of game/web as they are now: no rebuild after a change.
Needs numpy and scipy. Nothing here writes into game/web but `lines` (voice/lines.json); the converters install sound.
"""
import collections
import json
import os
import re
import subprocess
import sys
import tempfile

import numpy as np
from scipy import signal
from scipy.io import wavfile

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
APP = os.path.join(ROOT, "build-play/game/native/Illyria.app/Contents/MacOS/Illyria")
LINES = os.path.join(ROOT, "game/web/voice/lines.json")
TAKES = os.path.join(ROOT, "out/sound/takes")


def read(path):
    if path.lower().endswith(".mp3"):  # (the game's own files: macOS decodes them, no ffmpeg needed)
        with tempfile.TemporaryDirectory() as d:
            wav = os.path.join(d, "x.wav")
            subprocess.run(["afconvert", "-f", "WAVE", "-d", "LEI16", path, wav], check=True)
            return read(wav)
    rate, x = wavfile.read(path)
    if x.dtype.kind == "i":
        x = x / float(np.iinfo(x.dtype).max + 1)
    x = x.astype(np.float64)
    return rate, x if x.ndim == 2 else x[:, None]


def write(path, rate, x):
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    wavfile.write(path, rate, (np.clip(x, -1, 1) * 32767).astype(np.int16))


def db(v):
    return 20 * np.log10(max(float(v), 1e-6))


def levels(rate, x, step=1.0):
    n = int(rate * step)
    return [db(np.sqrt(np.mean(x[i:i + n] ** 2))) for i in range(0, len(x), n)]


def scene(argv):
    out = argv[argv.index("--out") + 1] if "--out" in argv else None
    name = argv[0]
    script = name if os.path.exists(name) else os.path.join(ROOT, "tools/sound/scenes", name + ".txt")
    if not os.path.exists(script):
        sys.exit("no scene %s; there are: %s" % (name, ", ".join(sorted(f[:-4] for f in os.listdir(os.path.join(ROOT, "tools/sound/scenes"))))))
    if not os.path.exists(APP):
        sys.exit("no dev build at %s (docs/PLAYTEST.md, Running)" % APP)
    out = os.path.abspath(out or os.path.join(ROOT, "out/sound", os.path.basename(script)[:-4]))
    os.makedirs(out, exist_ok=True)
    wav, cues = os.path.join(out, "mix.wav"), os.path.join(out, "mix.cues.txt")
    with open(os.path.join(out, "game.log"), "w") as log:
        code = subprocess.run([APP, "--assets", os.path.join(ROOT, "game/web"), "--play", script, "--play-out", out, "--record", wav,
                               "--play-log", os.path.join(out, "play.log")], stdout=log, stderr=subprocess.STDOUT, timeout=600).returncode
    if code:
        said = open(os.path.join(out, "game.log")).read().strip().splitlines()[-3:]
        sys.exit("the game ended with %d (%s). In a command sandbox it cannot open its window: run this command outside it, with the owner's leave." %
                 (code, " / ".join(said) or "it said nothing"))
    rate, x = read(wav)
    seconds = collections.defaultdict(list)
    played, lost, wanted, marks = collections.Counter(), collections.Counter(), collections.Counter(), []
    for line in open(cues):
        at, kind, rest = line.rstrip("\n").split(" ", 2)
        what, _, came = rest.partition(" -> ")
        label = what.split(" ")[0]
        if kind == "mark":
            marks.append((float(at), rest))
            seconds[int(float(at))].append("[" + os.path.basename(rest) + "]")
        elif kind == "layer":
            seconds[int(float(at))].append("~" + rest.replace("snd_amb_", ""))
        elif came.startswith("played") or came.startswith("file") or came.startswith("placeholder"):
            played[label] += 1
            seconds[int(float(at))].append(label.replace("snd_", "") + ("(placeholder)" if came.startswith("placeholder") else ""))
        elif came.startswith("unrecorded"):
            wanted[label] += 1
            seconds[int(float(at))].append("SILENT:" + label)
        elif came.startswith("dropped"):
            lost[label + " " + came] += 1
    lv = levels(rate, x)
    text = ["# %s" % os.path.basename(script), "", "mix.wav: %.1f s, peak %.1f dB, %.2f%% of samples within 0.5 dB of the limiter's ceiling." %
            (len(x) / rate, db(np.abs(x).max()), 100 * np.mean(np.abs(x).max(axis=1) > 0.91)), "",
            "Times are seconds into mix.wav. A picture's name stands at the second it was taken.", "", "| s | dB | heard |", "|---:|---:|---|"]
    for i, v in enumerate(lv):
        c = collections.Counter(seconds[i])
        text.append("| %d | %.0f | %s |" % (i, v, ", ".join(k + (" x%d" % n if n > 1 else "") for k, n in c.items())))
    for title, c in (("Heard most", played), ("Lines wanted with no recording (silence in the game)", wanted), ("Dropped by the mixer", lost)):
        text += ["", "## " + title, ""] + ["- %s: %d" % kv for kv in c.most_common(25)]
    with open(os.path.join(out, "timeline.md"), "w") as f:
        f.write("\n".join(text) + "\n")
    print("%s: mix.wav, timeline.md, %d pictures" % (os.path.relpath(out, ROOT), sum(1 for m in marks if m[1].startswith("shot "))))


def window(argv):
    rate, x = read(argv[0])
    start, length = float(argv[1]), float(argv[2])
    m = x[int(start * rate):int((start + length) * rate)].mean(axis=1)
    if not len(m):
        sys.exit("nothing there: the file is %.1f s" % (len(x) / rate))
    write(argv[3], 24000, signal.resample_poly(m, 24000 // np.gcd(24000, rate), rate // np.gcd(24000, rate)))


def spans(rate, x, gap=0.35, floor=-42.0):
    """Where there is sound: runs above `floor` dB under the loudest, joined over silences shorter than `gap`."""
    hop = rate // 100
    m = np.abs(x).max(axis=1)
    e = np.array([np.sqrt(np.mean(m[i:i + hop] ** 2)) for i in range(0, len(m), hop)])
    on = np.flatnonzero(20 * np.log10(e + 1e-9) > 20 * np.log10(e.max() + 1e-9) + floor)
    runs = []
    for i in on:
        if runs and (i - runs[-1][1]) * 0.01 <= gap:
            runs[-1][1] = i
        else:
            runs.append([i, i])
    return [(a * 0.01, (b + 1) * 0.01) for a, b in runs if b - a >= 4]


def cut(argv):
    rate, x = read(argv[0])
    voice, names = argv[1], argv[2:]
    if all("=" in n for n in names):
        runs = [tuple(float(t) for t in n.split("=")[1].split("-")) for n in names]
        names = [n.split("=")[0] for n in names]
        return save_cuts(rate, x, voice, names, runs)
    for gap in (0.6, 0.5, 0.4, 0.3, 0.22, 0.15):  # the longest silence that parts them into as many as there are names
        runs = spans(rate, x, gap)
        if len(runs) == len(names):
            break
    else:
        sys.exit("%d lines named, but no silence parts the take so; its sounds: %s. Give the times (name=2.1-4.0), or make the take again "
                 "with more air between lines." % (len(names), ["%.2f-%.2f" % r for r in spans(rate, x)]))
    save_cuts(rate, x, voice, names, runs)


def save_cuts(rate, x, voice, names, runs):
    for name, (a, b) in zip(names, runs):
        path = os.path.join(TAKES, voice, name + ".wav")
        write(path, rate, x[max(0, int((a - 0.06) * rate)):int((b + 0.12) * rate)])
        print("%s  %.2f-%.2f" % (os.path.relpath(path, ROOT), a, b))
    print("Listen to each before it is installed: a cut can fall inside a line that pauses.")


def lines(argv):
    voice, situation, note, texts = argv[0], argv[1], argv[2], argv[3:]
    raw = open(LINES, encoding="utf-8").read()
    m = json.loads(raw)
    order = [s["id"] for s in m["situations"]]
    s = next((s for s in m["sets"] if s["id"] == voice), None)
    if not s or situation not in order:
        sys.exit("no voice %s, or no situation %s" % (voice, situation))
    if not 3 <= len(texts) <= 5 or any(not t or len(t) >= 60 for t in texts):
        sys.exit("three to five lines, each under 60 characters (tests/test_voice.cpp)")
    old = next((x for x in s["situations"] if x["id"] == situation), None)
    was = {l["file"]: l for l in old["lines"]} if old else {}
    new = []
    for n, t in enumerate(texts, 1):
        rel = "voice/%s/%s_%d.mp3" % (voice, situation, n)
        line = {"id": "%s.%s.%d" % (voice, situation, n), "text": t, "file": rel}
        if "placeholder" in was.get(rel, {}):
            line["placeholder"] = was[rel]["placeholder"]
        new.append(line)
    s["situations"] = sorted([x for x in s["situations"] if x["id"] != situation] + [{"id": situation, "note": note, "lines": new}],
                             key=lambda x: order.index(x["id"]))
    with open(LINES, "w", encoding="utf-8") as f:
        f.write(json.dumps(m, indent=1, ensure_ascii="\\u" in raw) + "\n")
    subprocess.run([sys.executable, os.path.join(ROOT, "tools/voice/script.py")], check=True)


def measure(argv):
    for path in argv:
        rate, x = read(path)
        s = spans(rate, x)
        print("%s: %.2f s, rms %.1f dB, peak %.1f dB, clipped %d, sound at %s" %
              (path, len(x) / rate, db(np.sqrt(np.mean(x ** 2))), db(np.abs(x).max()), int(np.sum(np.abs(x) >= 0.999)), " ".join("%.2f-%.2f" % r for r in s)))


if __name__ == "__main__":
    todo = {"scene": scene, "window": window, "cut": cut, "lines": lines, "measure": measure}
    if len(sys.argv) < 3 or sys.argv[1] not in todo:
        sys.exit(__doc__)
    todo[sys.argv[1]](sys.argv[2:])
