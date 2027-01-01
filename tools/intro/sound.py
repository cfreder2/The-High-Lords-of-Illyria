#!/usr/bin/env python3
"""The sound of the intro film (tools/intro/film.py), to out/intro/intro.wav: the game's own recordings, and what they lack
(ice, a flute, a bell under water, the last chime) made here. The places in time are the film's. Maren's voice, once recorded,
goes in as docs/images/intro/voice/01.wav, 02.wav ... in the order of film.WORDS."""
import os, subprocess, wave
import numpy as np
from scipy import signal
from film import ART, LENGTH, OUT, ROOT, SCENES, WORDS, ease, ffmpeg, fleet
SR = 48000; N = int(LENGTH * SR); T = np.arange(N) / SR; mix = np.zeros((N, 2)); room = np.zeros((N, 2)); rng = np.random.default_rng(2)

def filt(x, hz, kind, order=2): return signal.sosfilt(signal.butter(order, hz, kind, fs=SR, output='sos'), x, axis=0)
def read(path):
    raw = subprocess.run([ffmpeg(), '-v', 'error', '-i', path, '-f', 'f32le', '-ac', '2', '-ar', str(SR), '-'], capture_output=True, check=True).stdout
    a = np.frombuffer(raw, np.float32).reshape(-1, 2).astype(float); return a / max(abs(a).max(), 1e-6)
def sfx(name): return read(ROOT + '/game/web/sfx/snd_' + name + '.mp3')
def add(a, at, g, wet=0, pan=0):
    a = a if a.ndim == 2 else np.stack([a, a], 1); a = a * np.array([1 - max(pan, 0), 1 + min(pan, 0)]); i = int(at * SR); a = a[:max(N - i, 0)]
    mix[i:i + len(a)] += a * g; room[i:i + len(a)] += a * g * wet
def bed(name, g):                            # a loop without a seam, as loud as g says at each moment
    w = sfx(name); X = SR * 3 // 2; step = len(w) - X; env = np.ones(len(w)); env[:X] = np.sin(np.linspace(0, np.pi / 2, X)); env[-X:] = np.cos(np.linspace(0, np.pi / 2, X)); o = np.zeros((N + len(w), 2))
    for i in range(0, N, step): o[i:i + len(w)] += w * env[:, None]
    mix[:] += o[:N] * g[:, None]
def during(a, b, i=1.0, o=1.0): return ease(T, a, a + i) * (1 - ease(T, b - o, b))
def struck(parts, secs, attack=.002):        # a struck body: (pitch, loudness, how long it rings)
    t = np.arange(int(secs * SR)) / SR; return sum(g * np.sin(2 * np.pi * f * t + i) * np.exp(-t / d) for i, (f, g, d) in enumerate(parts)) * np.clip(t / attack, 0, 1) * np.clip((secs - t) / .1, 0, 1)
def groan(at, f0, f1, L, g, wet=.8, wob=2.5):
    t = np.arange(int(L * SR)) / SR; f = f0 + (f1 - f0) * (t / L) ** 2 + wob * np.sin(t * 9); s = np.tanh(2.2 * np.sin(2 * np.pi * np.cumsum(f) / SR)) * (.6 + .4 * np.sin(t * 31 + 3 * np.sin(t * 5)))
    add(filt(s, 900, 'low') * np.sin(np.pi * t / L) ** 1.5, at, g, wet)
def inhale(end, L, g):                       # air drawn in, as a starved fire draws it
    n = int(L * SR); b = filt(filt(rng.normal(size=(n, 2)), 1500, 'low'), 160, 'high'); b *= (np.linspace(0, 1, n) ** 2.6)[:, None]; add(b / abs(b).max(), end - L, g)
def drone(a, b, g):
    k = np.clip((T - a) / (b - a), 0, 1) ** 1.5 * (T > a) * (T < b); mix[:] += ((np.sin(2 * np.pi * 41 * T) + .7 * np.sin(2 * np.pi * 43.3 * T) + .3 * np.sin(2 * np.pi * 82.5 * T)) * k * g)[:, None]
def dread(at, L, g, hz=36.7, peak=.12, roll=17):   # the darkness itself: "BRRRR", a deep throat, rolled, that opens and shuts
    n = int(L * SR); t = np.arange(n) / SR; u = t / L; fall = hz * (1 + .10 * np.exp(-t / .35)) * (1 - .10 * u); o = np.zeros((n, 2))
    for m, w in ((1, 1), (1.5, .55), (2, .8), (3, .35), (4.02, .22)):
        for k, d in enumerate((-.007, .004, .009)):
            ph = np.cumsum(fall * m * (1 + d + .002 * np.sin(2 * np.pi * (.31 + .1 * k) * t))) / SR + rng.random(); v = w * (2 * (ph % 1) - 1); o += np.stack([v * (1.2 - .4 * k), v * (.4 + .4 * k)], 1)
    r = roll * (1 + .12 * np.sin(2 * np.pi * .4 * t) - .25 * u); o *= (.38 + .62 * np.clip(.5 + .75 * np.sin(2 * np.pi * np.cumsum(r) / SR), 0, 1))[:, None]        # the rolled r
    grit = filt(rng.normal(size=(n, 2)), [60, 420], 'band'); o = o / abs(o).max() + .35 * grit / abs(grit).max() * o.std() * 3
    env = np.where(u < peak, (u / peak) ** 1.6, 1) * np.clip((1 - u) / (1 - peak), 0, 1) ** 1.1; dark, bright = filt(o, 190, 'low'), filt(o, 900, 'low')
    o = np.tanh(2.4 * (dark + bright * (env ** 2)[:, None] * .8)) * env[:, None]; sub = np.sin(2 * np.pi * np.cumsum(fall * .92) / SR) * env; add(filt(o, 30, 'high') + .7 * sub[:, None], at, g, .5)

def silence(a, b): mix[:] *= (1 - during(a, b, .03, .3))[:, None]; room[:] *= (1 - during(a, b, .03, .3))[:, None]

# 1, 2: wind over grass, one low note on a wooden flute; then hammers, which stop when greed comes
bed('amb_wind_valley_1', .20 * during(0, 25.2, 2.5, 1.6))
t = np.arange(int(5.2 * SR)) / SR; vib = 1 + .004 * np.sin(2 * np.pi * 4.6 * t) * np.clip((t - 1) / 1.5, 0, 1); ph = 2 * np.pi * np.cumsum(196 * vib) / SR
breath = filt(rng.normal(size=len(t)), [350, 1400], 'band'); fl = (np.sin(ph) + .22 * np.sin(2 * ph) + .09 * np.sin(3 * ph) + .35 * breath) * np.clip(t / .35, 0, 1) * np.clip((5.2 - t) / 1.8, 0, 1) ** 1.5; add(fl, .9, .045, .8)
for at, g in ((11.4, 1), (12.1, .8), (12.8, 1), (13.5, .7), (14.6, .6)):
    f = rng.uniform(.98, 1.02); add(filt(struck([(1310 * f, 1, .22), (2870 * f, .6, .14), (4420 * f, .35, .08), (620 * f, .5, .05)], .9), 3500, 'low'), at, .050 * g, 1.2, -.3 + .06 * (at - 11))
bed('amb_wind_mountain_1', .15 * during(18, 25, 4, 1) + .36 * during(24.2, 37.3, 1.6, 1.0))
# 2b: greed. Each picture comes in on a blow. Bread: feet scuffling in the mud. Coins, and a cart burning. Then the armies, and nothing
tread = filt(sfx('move_giant_tread_1'), 260, 'low')
for at, g in ((15.85, .50), (18.87, .62), (21.93, .95)): add(tread, at, g, .9)
dread(15.9, 5.0, .16, 36.7, .7, 15)
for i in range(7): add(filt(sfx('move_foot_wet_%d' % (i % 5 + 1)), 2600, 'low'), 16.0 + .40 * i + .07 * (i % 3), .17, .5, (-.35, .35)[i % 2])
for i in range(24):                          # coins: small, thin, and each a little off the last
    f = rng.uniform(.86, 1.2); at = 19.0 + 2.7 * (i / 24) + rng.uniform(0, .09); add(struck([(3150 * f, 1, .10), (5230 * f, .7, .08), (7910 * f, .45, .05), (10400 * f, .2, .03)], .5, .0006), at, .030 * rng.uniform(.5, 1), .5, rng.uniform(-.1, .5))
bed('amb_fire_1', .16 * during(18.8, 22.0, .3, .2)); add(sfx('move_foot_armor_2'), 19.5, .26, .6, -.3); add(sfx('move_foot_armor_4'), 20.7, .22, .6, -.2)
bed('amb_battle_far_1', .10 * during(16.5, 21.95, 4, .1) + .50 * during(21.9, 24.4, .05, .35)); bed('amb_rain_heavy_1', .16 * during(21.9, 24.4, .05, .35))
add(sfx('charge_impact_1'), 21.93, .62, .6); add(sfx('charge_impact_3'), 22.05, .40, .7, .3); add(filt(sfx('amb_thunder_1'), 900, 'low'), 22.0, .36, .6)
for at, n, g, w in ((22.25, 'weap_block_shield_1', .42, -.1), (22.55, 'weap_sword_armor_2', .32, .4), (22.8, 'weap_sword_armor_4', .24, -.5), (23.05, 'weap_block_shield_3', .46, .1), (23.35, 'weap_sword_armor_1', .30, .3), (23.6, 'weap_blunt_crush_2', .34, -.3), (23.9, 'weap_block_shield_4', .44, 0), (24.15, 'weap_sword_armor_5', .24, .5)): add(sfx(n), at, g, .5, w)
# 3: ice, far down. The wind stops; nothing; a drop; they answer
groan(28.4, 74, 52, 2.2, .16); groan(34.0, 62, 41, 2.6, .24); add(sfx('amb_cave_drip_2'), 38.0, .26, 1.6); groan(39.4, 55, 30, 3.4, .36); inhale(47.1, 8.0, .36); drone(39.6, 47.1, .13)
dread(39.5, 5.6, .50); dread(42.9, 4.2, .40, 32.7, .55, 20)      # it breaks out of the hole; it takes the king
# 4: the hole's own breath; the towns, a long way off; and the lamp goes out
hum = (np.sin(2 * np.pi * 55 * T) + .5 * np.sin(2 * np.pi * 82.4 * T + np.sin(T * .7))) * (.8 + .2 * np.sin(T * .9)); mix += (hum * .045 * during(49.6, 67.2, 3, 1.6))[:, None]
f = filt(sfx('amb_fire_roar_1'), 420, 'low'); f = np.tile(f, (int(16 * SR / len(f)) + 1, 1))[:16 * SR]; add(f * np.sin(np.linspace(0, np.pi, len(f)))[:, None] ** .7, 48.8, .10, .8); groan(56.5, 48, 33, 3.6, .20)
inhale(64.9, 7.0, .30); drone(56, 64.9, .10)
dread(55.2, 6.0, .26, 34.6, .35, 14); dread(60.8, 4.1, .34, 30.9, .80, 19)
# 5: the darkness comes into the towns; one bell, once, as if under water; then only breath
dread(69.0, 7.5, .34, 32.7, .62, 13); dread(74.2, 5.0, .30, 29.1, .5, 19)
b = struck([(147, 1, 2.6), (294.5, .55, 1.8), (352, .5, 1.6), (441, .3, 1.1), (590, .2, .7)], 7, .02); add(filt(b, 520, 'low') * (1 + .12 * np.sin(np.arange(len(b)) / SR * 8)), 68.3, .11, 1.1)
for i, at in enumerate((73.1, 73.8, 74.4, 74.9, 75.3, 75.6, 76.0, 76.3, 76.6)):       # each pair of eyes, a breath of ice
    n = int(1.1 * SR); w = filt(rng.normal(size=n), [1800, 5200], 'band') * np.exp(-np.arange(n) / SR / .28) * np.clip(np.arange(n) / 900, 0, 1); add(w / abs(w).max(), at, .035, 1.5, (-.5, .5, -.2, .3)[i % 4])
# 5b: the black sun comes up
dread(79.6, 6.4, .46, 36.7, .42, 16); inhale(82.0, 2.2, .20); bed('amb_subterranean_rumble_1', .20 * during(80, 94.8, 2, 2.4)); add(filt(sfx('amb_thunder_2'), 260, 'low'), 82.2, .34, .8); dread(84.7, 5.6, .30, 30.9, .35, 21)
bed('amb_wind_mountain_1', .12 * during(83, 92, 2, 1.5) + .05 * during(91, 105.6, 1.5, 1.2))
# 5c: a man's heart; the cold takes him, and it does not beat again
for at, g in ((86.9, .8), (87.15, .55), (87.8, .9), (88.05, .6)): add(filt(struck([(52, 1, .11), (78, .5, .07)], .6, .008), 200, 'low'), at, .55 * g, .15)
n = int(2.2 * SR); w = filt(rng.normal(size=n), [1500, 6200], 'band') * np.exp(-np.arange(n) / SR / .55) * np.clip(np.arange(n) / 700, 0, 1); add(w / abs(w).max(), 88.68, .10, 1.8); add(struck([(1870, 1, .5), (2790, .6, .35), (4410, .3, .2)], 2.2, .003), 88.7, .022, 2.0); dread(88.5, 2.9, .26, 30.9, .2, 21)
# 5d: stillness. What was loud when greed came is heard once more, slows, and stops; one coin is left turning. Then nobody comes to the child
tick = lambda at, g, d=1: add(struck([(3150 * d, 1, .16), (5230 * d, .7, .10), (7910 * d, .45, .06)], .7, .0006), at, g, 1.4, .3)
for i, at in enumerate((94.9, 95.0, 95.12, 95.28, 95.5, 95.85)): tick(at, .030 - .003 * i, .9 + .05 * (i * 3 % 5))
for i in range(12): tick(98.0 + 1.5 * (1 - (1 - i / 12) ** 1.7), .012 * (1 - i / 14), 1.1)                             # it settles
groan(96.2, 60, 48, 2.8, .07); inhale(100.4, 1.6, .05)
t = np.arange(int(4.2 * SR)) / SR; ph = 2 * np.pi * np.cumsum(196 * 2 ** (-t / 60) * (1 + .005 * np.sin(2 * np.pi * 4.1 * t))) / SR          # the flute of the first scene, a long way off
add((np.sin(ph) + .2 * np.sin(2 * ph) + .22 * filt(rng.normal(size=len(t)), [350, 1400], 'band')) * np.clip(t / .8, 0, 1) * np.clip((4.2 - t) / 2.6, 0, 1) ** 1.5, 101.0, .030, 1.6)
# 6: it goes out over the sea; then a slow drum, timber, oars, and the wind of open water
SEA, SHIPS, SUN = ({n: a for n, a, *_ in SCENES}[k] for k in ('call', 'fleet', 'title'))
dread(SEA + .2, 6.0, .24, 36.7, .20, 15)
big = filt(sfx('move_giant_tread_1'), 260, 'low'); big = big[:int(1.2 * SR)]; big = big * np.exp(-np.arange(len(big)) / SR / .35)[:, None]
for i in range(6): add(big / abs(big).max(), SHIPS + .2 + 1.75 * i, .32 + .03 * i, 1.1)
bed('amb_wind_mountain_1', .20 * during(SHIPS - .4, SUN + 2.5, 2, 2)); wash = filt(filt(rng.normal(size=(N, 2)), 700, 'low'), 90, 'high'); mix += wash * (.055 * during(SHIPS - .4, SUN + 2, 2, 2) * (.55 + .45 * np.sin(2 * np.pi * T / 4.6)))[:, None]
for i in range(8): groan(SHIPS + 1.4 + 2.6 * i, 150, 118 + 6 * (i % 4), .9, .045, 1, 9)
for i in range(13): add(filt(sfx('water_wade_%d' % (i % 4 + 1)), 1600, 'low'), SHIPS + 1.1 + 1.75 * i, .13, .6, (-.5, .5)[i % 2])
# 6b: each banner as it lights: a drum, and canvas filling. A horn from the first ship, and another that will not follow it. Then greed comes back, with its coins and its red sky
add(filt(sfx('state_war_horn_1'), 1500, 'low'), SHIPS + 4.6, .13, 1.6, -.2)
for i in range(8):
    at = SHIPS + fleet.COLOURS + .12 + i * fleet.EACH; add(big / abs(big).max(), at, .40 + .035 * i, 1.0, -.4 + .11 * i)
    n = int(.5 * SR); k = np.arange(n) / SR; w = filt(rng.normal(size=n), [140, 900], 'band') * np.exp(-k / .11) * np.clip(k / .02, 0, 1) * (1 + .6 * np.sin(2 * np.pi * 17 * k)); add(w / abs(w).max(), at, .17, .6, -.5 + .14 * i)
add(filt(sfx('state_rally_horn_2'), 1300, 'low'), SHIPS + fleet.APART - .3, .12, 1.6, .5)
at = SHIPS + fleet.APART; dread(at, 6.6, .42, 34.6, .55, 15); bed('amb_battle_far_1', .13 * during(at, SUN + .6, 3, 1.4)); add(filt(sfx('amb_thunder_1'), 700, 'low'), at + .4, .22, .8)
for i in range(16): tick(at + .5 + 3.4 * i / 16 + rng.uniform(0, .1), .020 * rng.uniform(.5, 1), rng.uniform(.86, 1.2))
# 7: the lamps go up; the sun; and one chime, left to ring out over the menu's field
c = struck([(523.3, 1, 3.4), (1046.8, .5, 2.4), (1569, .28, 1.6), (2637, .12, .8), (261.6, .45, 3.6)], 5.0, .004); add(c, SUN + 3.4, .085, 1.0); add(big / abs(big).max(), SUN + 3.4, .75, 1.2); dread(SUN + 3.3, 5.6, .22, 36.7, .06, 11)
for i, (at, *_) in enumerate(WORDS, 1):
    v = ART + 'voice/%02d.wav' % i
    if os.path.exists(v): add(read(v), at, .75, .10)

n = int(2.6 * SR); ir = rng.normal(size=(n, 2)) * np.exp(-np.arange(n) / SR / .62)[:, None]; ir = filt(ir, 3200, 'low'); ir /= np.sqrt((ir ** 2).sum(0))
for a, b in ((47.12, 48.9), (64.92, 66.4)): silence(a, b)     # when a lamp dies there is nothing
wet = np.stack([signal.fftconvolve(room[:, i], ir[:, i])[:N] for i in (0, 1)], 1); out = mix + .55 * wet
out = np.tanh(filt(out, 28, 'high') * 1.15) * (1 - ease(T, LENGTH - .6, LENGTH))[:, None]; os.makedirs(OUT, exist_ok=True)
with wave.open(OUT + 'intro.wav', 'wb') as o: o.setnchannels(2); o.setsampwidth(2); o.setframerate(SR); o.writeframes((np.clip(out, -1, 1) * 32000).astype('<i2').tobytes())
r = [20 * np.log10(np.sqrt((out[int(a * SR):int((a + 4) * SR)] ** 2).mean()) + 1e-6) for a in range(0, int(LENGTH) - 4, 4)]; print('loudness each 4 s (dB):', ' '.join('%.0f' % x for x in r), ' peak %.2f' % abs(out).max())
