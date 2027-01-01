#!/usr/bin/env python3
"""The beasts' and the walking dead's missing calls, made from rubberduck's two CC0 packs (opengameart.org/content/80-cc0-creature-sfx and
80-cc0-creture-sfx-2).   python3 make.py FOLDER_OF_THE_OGG_FILES   -> beast/*.wav, undead/*.wav in out/sound/free. Needs numpy, scipy, ffmpeg."""
import glob, os, shutil, subprocess, sys, wave
import numpy as np
from scipy import signal
HERE = os.path.dirname(os.path.abspath(__file__)); FF = (shutil.which('ffmpeg') or HERE + '/../../out/tools/ffmpeg/ffmpeg'); SR = 48000
OUT = HERE + '/../../out/sound/free/'
SRC = {os.path.basename(f)[:-4]: f for f in glob.glob(sys.argv[1] + '/**/*.ogg', recursive=True)}
def rd(n):
    x = np.frombuffer(subprocess.run([FF, '-nostdin', '-v', 'error', '-i', SRC[n], '-ac', '1', '-ar', str(SR), '-f', 'f32le', '-'], capture_output=True, check=True).stdout, np.float32).astype(float)
    e = np.sqrt(np.convolve(x ** 2, np.ones(480) / 480, 'same')); on = np.where(e > .02 * e.max())[0]; x = x[on[0]:on[-1] + 1]; return x / abs(x).max()
def play(n, a, b=None, cut=None, hard=.012, soft=.08):   # as from tape: its speed goes from a to b
    x = rd(n); b = a if b is None else b; x = x[:int(cut * len(x))] if cut else x; L = int(len(x) / ((a + b) / 2)); v = np.linspace(a, b, L); p = np.cumsum(v) - v[0]; y = np.interp(p[p < len(x) - 1], np.arange(len(x)), x)
    i, o = int(hard * SR), int(soft * SR); y[:i] *= np.linspace(0, 1, i); y[-o:] *= np.linspace(1, 0, o) ** 1.5; return y
def filt(x, hz, kind): return signal.sosfiltfilt(signal.butter(2, hz, kind, fs=SR, output='sos'), x)
def mix(*parts):                            # (sound, at, gain)
    n = max(int(t * SR) + len(x) for x, t, _ in parts); o = np.zeros(n)
    for x, t, g in parts: o[int(t * SR):int(t * SR) + len(x)] += x / np.sqrt((x ** 2).mean()) * .12 * g
    return o
def warm(x, k): return np.tanh(k * x / abs(x).max()) / np.tanh(k)
def save(name, x, body=45):
    os.makedirs(OUT + os.path.dirname(name), exist_ok=True)
    x = filt(x, body, 'high'); x = x / abs(x).max() * .84; x = np.concatenate([np.zeros(960), x, np.zeros(1440)])
    with wave.open(f'{OUT}{name}.wav', 'wb') as w: w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR); w.writeframes((x * 32767).astype('<i2').tobytes())
# a beast, badly hurt: a squeal that breaks; a deep cry; a whine that sinks
save('beast/wounded_1', mix((play('hurt_02', .78, .58), 0, 1), (play('die_02', .70, .55), .05, .55), (play('hurt_02', .66, .46), .52, .6)))
save('beast/wounded_2', warm(mix((play('howl', .72, .50), 0, 1), (play('hurt_05', .62, .50), 0, .8), (play('roar_06', .80, .62), .10, .45)), 1.3))
save('beast/wounded_3', mix((play('cute_03', .74, .50, soft=.2), 0, 1), (play('cute_02', .62, .44, soft=.2), .86, .6), (filt(play('breath', .5), 400, 'high'), .74, .22)))
# a beast, when the field is won: a trumpet, a screech, a roar
save('beast/victory_1', warm(mix((play('cute_04', .56, .74, soft=.15), 0, 1.3), (play('cute_04', .84, 1.11, soft=.15), .02, .5), (play('howl', .74, .92), .02, .6), (filt(play('scream_02', .72, .84, soft=.2), 900, 'high'), .03, .28)), 3.0), 140)
save('beast/victory_2', warm(mix((play('scream_01', .82, .62), 0, 1), (play('die_04', .80, .58), .04, .7), (play('hurt_02', 1.05, .70), .02, .45)), 1.5))
save('beast/victory_3', warm(mix((play('roar_05', .62, .50, soft=.25), 0, 1), (play('monster_20', .70, .52, soft=.25), .04, .9), (filt(play('scream_02', .56, .44, soft=.3), 1800, 'low'), .02, .7), (play('roar_02', .6, .5), .1, .5)), 1.9))
# the walking dead, when chosen: hollow, dry, rasping, low
save('undead/selected_1', warm(mix((filt(play('grunt_07', .74, .56, hard=.10, soft=.3), 1800, 'low'), 0, 1), (filt(play('breath_02', .30, .24, hard=.08, soft=.3), 2600, 'low'), .15, .35)), 2.2), 130)
save('undead/selected_2', mix((filt(play('snore_02', .68, .46, soft=.2), 250, 'high'), 0, 1), (play('bug_10', .5, .4), .30, .22)))
save('undead/selected_3', mix((play('hurt_01', .40, .30, hard=.08, soft=.3), 0, 1), (play('snore', .55, .42), .28, .5), (filt(play('breath', .36, .28, soft=.3), 300, 'high'), .55, .6)))
save('undead/selected_4', warm(mix((play('troll_02', .48, .36, hard=.06, soft=.3), 0, 1), (play('monster_20', .62, .48, hard=.1, soft=.35), .08, .5)), 1.6), 85)
