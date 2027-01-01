"""The twins of The Long Walk, a girl and a boy of nine, 1.3 m tall: sculpted as the bear and the ghost are (bear.py, whose tools these
are), but garment by garment, each its own solid, so that wool lies over wool and nothing is grown together. The same face and the same
hair; he in a long tunic, trousers and a cloak with its hood thrown back, she in a long dress with a shawl and two plaits; and one strip
of red cloth torn in two, half at his left wrist, half at her right.

    $BPY -I tools/models/creatures/twins.py girl|boy [clay]      -> out/models-lab/twins/twin_WHO.blend (twins3d.py makes them move)
"""
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
OUT = os.environ.setdefault('CREATURE_OUT', os.path.normpath(os.path.join(HERE, '..', '..', '..', 'out', 'models-lab', 'twins')))
WHO = sys.argv[1] if len(sys.argv) > 1 and sys.argv[1] in ('girl', 'boy') else 'girl'
import bpy  # noqa: E402
import numpy as np  # noqa: E402
from mathutils import Vector  # noqa: E402
from PIL import Image  # noqa: E402
from scipy import ndimage  # noqa: E402

import bear as K  # noqa: E402
from bear import S, U, fbm, log, nrm, smoothstep, vnoise  # noqa: E402

PRE = 'mixamorig:'
A = lambda *v: np.array(v, float)  # noqa: E731

# ------------------------------------------------------------------------------------------------------------------ measures
SHOULDER, ELBOW, WRIST = A(-0.005, 0.118, 0.992), A(-0.008, 0.246, 0.838), A(0.008, 0.352, 0.694)
HIP, KNEE, ANKLE, TOE = A(0.0, 0.066, 0.650), A(0.008, 0.068, 0.360), A(-0.010, 0.068, 0.075), A(0.070, 0.073, 0.022)
ALONG = nrm(WRIST - ELBOW)                                  # down his left forearm
FORE = nrm(A(1, 0, 0) - ALONG * ALONG[0])                   # where his thumb is
PALM = np.cross(ALONG, FORE) * 1.0                          # the way his palm looks: in, toward him
if PALM[1] > 0:
    PALM = -PALM
mirror = lambda p, s: np.asarray(p, float) * [1, s, 1]  # noqa: E731
EYE, BALL = A(0.0630, 0.0315, 1.1640), 0.0168

# What he wears about his trunk: height, middle, half its depth, half its width.
TUNIC = [(0.440, 0.000, 0.158, 0.180), (0.56, 0.000, 0.136, 0.160), (0.66, 0.000, 0.115, 0.136), (0.745, 0.000, 0.088, 0.106), (0.80, 0.002, 0.091, 0.110),
         (0.88, 0.006, 0.096, 0.114), (0.95, 0.004, 0.090, 0.112), (1.000, -0.002, 0.070, 0.088), (1.030, -0.004, 0.052, 0.058), (1.060, -0.004, 0.047, 0.050)]
DRESS = [(0.115, 0.000, 0.212, 0.226), (0.30, 0.000, 0.184, 0.200), (0.48, 0.000, 0.152, 0.172), (0.62, 0.000, 0.120, 0.142), (0.745, 0.000, 0.084, 0.100), (0.80, 0.002, 0.087, 0.104),
         (0.88, 0.006, 0.093, 0.110), (0.95, 0.004, 0.088, 0.110), (1.000, -0.002, 0.069, 0.086), (1.030, -0.004, 0.052, 0.058), (1.060, -0.004, 0.047, 0.050)]
CLOAK = [(0.220, -0.045, 0.205, 0.232), (0.45, -0.035, 0.180, 0.212), (0.70, -0.022, 0.146, 0.190), (0.86, -0.012, 0.112, 0.150), (0.95, -0.006, 0.092, 0.112), (1.00, -0.004, 0.074, 0.084)]

# What hangs: each ring of it from the top down, round him (the chains of bones twins3d.py swings).
AROUND = 12
SKIRT = {'boy': (0.700, 0.575, 0.445), 'girl': (0.700, 0.560, 0.415, 0.268, 0.120)}[WHO]
BEHIND = [math.radians(x) for x in (112, 135, 158, 180, 202, 225, 248)]      # the cloak's chains, from his left round to his right
FALLS = (0.900, 0.680, 0.450, 0.225)
PLAIT = [A(-0.030, 0.080, 1.120), A(0.012, 0.093, 1.060), A(0.070, 0.082, 1.000), A(0.108, 0.070, 0.930), A(0.116, 0.066, 0.845)]


def at_height(table, z):
    t = np.array(table)
    return [np.interp(z, t[:, 0], t[:, k]) for k in (1, 2, 3)]


def ring(table, z, a):
    cx, rx, ry = at_height(table, z)
    c, s = math.cos(a), math.sin(a)
    r = 1 / math.hypot(c / rx, s / ry)
    return A(cx + r * c, r * s, z)


def chains():
    """{chain: its points at rest, from the top down}: of each, all but the last is where a bone begins."""
    out = {}
    for k in range(AROUND):
        out['Skirt%02d' % k] = [ring(TUNIC if WHO == 'boy' else DRESS, z, 2 * math.pi * k / AROUND) for z in SKIRT]
    if WHO == 'boy':
        for k, a in enumerate(BEHIND):
            out['Cloak%d' % k] = [ring(CLOAK, z, a) for z in FALLS]
    else:
        for s, n in ((1, 'L'), (-1, 'R')):
            out['Plait' + n] = [mirror(PLAIT[k], s) for k in (1, 3, 4)]
    return out


def bones():
    B = [('Hips', (0, 0, 0.690), (0, 0, 0.765), None), ('Spine', (0, 0, 0.765), (0, 0, 0.840), 'Hips'), ('Spine1', (0, 0, 0.840), (0, 0, 0.915), 'Spine'),
         ('Spine2', (0, 0, 0.915), (-0.004, 0, 1.020), 'Spine1'), ('Neck', (-0.004, 0, 1.035), (0.004, 0, 1.095), 'Spine2'), ('Head', (0.004, 0, 1.095), (0.004, 0, 1.290), 'Neck')]
    for s, n in ((1, 'Left'), (-1, 'Right')):
        m = lambda p: tuple(mirror(p, s))  # noqa: E731,B023
        knuckle, finger, tip = WRIST + ALONG * 0.066, WRIST + ALONG * 0.094, WRIST + ALONG * 0.124
        B += [(n + 'Shoulder', m((-0.002, 0.030, 1.000)), m(SHOULDER), 'Spine2'), (n + 'Arm', m(SHOULDER), m(ELBOW), n + 'Shoulder'), (n + 'ForeArm', m(ELBOW), m(WRIST), n + 'Arm'),
              (n + 'Hand', m(WRIST), m(knuckle), n + 'ForeArm'), (n + 'HandMiddle1', m(knuckle), m(finger), n + 'Hand'), (n + 'HandMiddle2', m(finger), m(tip), n + 'HandMiddle1'),
              (n + 'HandThumb1', m(WRIST + ALONG * 0.022 + FORE * 0.018), m(WRIST + ALONG * 0.060 + FORE * 0.040), n + 'Hand'),
              (n + 'UpLeg', m(HIP), m(KNEE), 'Hips'), (n + 'Leg', m(KNEE), m(ANKLE), n + 'UpLeg'), (n + 'Foot', m(ANKLE), m(TOE), n + 'Leg'), (n + 'ToeBase', m(TOE), m(TOE + A(0.05, 0, 0)), n + 'Foot'),
              ('Brow' + n, m((0.080, 0.022, 1.192)), m((0.100, 0.022, 1.192)), 'Head'), ('Lip' + n, m((0.078, 0.017, 1.112)), m((0.098, 0.017, 1.112)), 'Head'),
              ('Lid' + n, m((EYE[0], EYE[1], EYE[2])), m((EYE[0] + 0.02, EYE[1], EYE[2])), 'Head')]
    for c, pts in chains().items():
        up = 'Hips' if c.startswith('Skirt') else 'Spine2' if c.startswith('Cloak') else 'Head'
        for i in range(len(pts) - 1):
            n = '%s_%d' % (c, i)
            B.append((n, tuple(pts[i]), tuple(pts[i + 1]), up))
            up = n
    return B


# ------------------------------------------------------------------------------------------------------------------- solids
def prims_sdf(P, prims):
    d = np.full(len(P), 1.0)
    low, high = P.min(0), P.max(0)
    for pr in prims:
        m = pr.k + 0.02
        if np.any(pr.hi + m < low) or np.any(pr.lo - m > high):
            continue
        near = np.all((P > pr.lo - m) & (P < pr.hi + m), 1)
        if near.any():
            v = pr.eval(P[near])
            d[near] = K.smin(d[near], v, pr.k) if pr.op == 'u' else K.smax(d[near], -v, pr.k)
    return d


def about(P, table):
    """How far outside what is worn about the trunk; and the way round."""
    cx, rx, ry = at_height(table, P[:, 2])
    x, y = P[:, 0] - cx, P[:, 1]
    q = np.hypot(x / rx, y / ry)
    return np.hypot(x, y) * (1 - 1 / np.maximum(q, 0.05)), np.arctan2(y / ry, x / rx)


def chain(pts, r0, r1, k):
    pts = np.array(pts, float)
    n = len(pts) - 1
    return [U('rc', k, a=tuple(pts[i]), b=tuple(pts[i + 1]), r1=r0 + (r1 - r0) * i / n, r2=r0 + (r1 - r0) * (i + 1) / n) for i in range(n)]


def folds(a, z, n, deep, seed, wander=2.2):
    """Cloth falling in folds: round ridges and sharper hollows, that wander and run together."""
    way = np.stack([np.cos(a) * 1.7, np.sin(a) * 1.7, z * 1.6], 1)
    ph = a * n + wander * (fbm(way * 1.3, 3, seed) - 0.5) * 3
    w = np.sin(ph) + 0.35 * np.sin(2.1 * ph + 9 * fbm(way, 2, seed + 3))
    return deep * (np.where(w > 0, w, 1.25 * w) - 0.1)


def sleeves(P, r):
    """His two sleeves, r at shoulder, elbow and wrist; creased where they bend."""
    Q = np.c_[P[:, 0], np.abs(P[:, 1]), P[:, 2]]
    d = K.smin(K.sd_round_cone(Q, SHOULDER, ELBOW, r[0], r[1]), K.sd_round_cone(Q, ELBOW, WRIST, r[1], r[2]), 0.015)
    t = (Q - ELBOW) @ ALONG
    far = np.abs(t)
    crease = np.sin(t * 260 + 7 * fbm(Q * 16, 2, 31) + Q[:, 0] * 60) * 0.0026 * np.exp(-(far / 0.085) ** 2)
    crease += np.sin(t * 190 + 9 * fbm(Q * 12, 2, 33)) * 0.0022 * smoothstep(0.06, 0.15, t)
    d = d - crease
    end = (Q - WRIST) @ ALONG
    d = K.smax(d, end - 0.004, 0.006)
    return K.smax(d, -np.maximum(K.sd_round_cone(Q, WRIST - ALONG * 0.03, WRIST + ALONG * 0.05, 0.027, 0.027), -end - 0.025), 0.003)


def gown(P):
    """The tunic or the dress: trunk, sleeves and skirts, hollow below."""
    table = TUNIC if WHO == 'boy' else DRESS
    z = P[:, 2]
    d0, a = about(P, table)
    f = 0.0014 * np.exp(-((z - 0.775) / 0.045) ** 2) * np.sin(a * 18 + 4 * fbm(P * 9, 2, 8)) + 0.006 * (fbm(P * [14, 14, 9], 3, 12) - 0.5)
    body = K.smax(np.maximum(d0 - f, z - 1.058), 0.732 - z, 0.003)
    return K.smin(body, sleeves(P, (0.050, 0.040, 0.037)), 0.030)


def skirt_at(a, z):
    """Where the skirts hang, at this way round and this height."""
    cx, rx, ry = at_height(TUNIC if WHO == 'boy' else DRESS, z)
    low = smoothstep(0.745, SKIRT[-1], z)
    c, s = np.cos(a), np.sin(a)
    r = 1 / np.hypot(c / rx, s / ry) + folds(a, z, 9 if WHO == 'boy' else 11, 0.0022 + (0.009 if WHO == 'boy' else 0.0135) * low, 5, 1.6)
    r = r + 0.0022 * np.sin(a * 31) * smoothstep(0.66, 0.74, z)
    return np.stack([cx + r * c, r * s, z + low ** 3 * (0.006 * np.sin(a * 5 + 1) + 0.008 * (vnoise(np.c_[c * 5, s * 5, 0 * c], 3) - 0.5))], 1)


SIDE = math.radians(106)


def cloak_at(a, z):
    """And where his cloak does: a runs from his left round behind him to his right; it narrows a little downward."""
    fall = smoothstep(0.95, 0.25, z)
    b = math.pi + (a - math.pi) * (1 + 0.05 * np.sin(z * 14) - 0.03 * fall)
    cx, rx, ry = at_height(CLOAK, z)
    c, s = np.cos(b), np.sin(b)
    r = 1 / np.hypot(c / rx, s / ry) + folds(b, z, 9, 0.0015 + 0.0165 * fall, 15, 1.6)
    return np.stack([cx + r * c, r * s, z + fall ** 3 * (0.010 * np.sin(b * 6) + 0.012 * (vnoise(np.c_[b * 7, b * 0, b * 0], 5) - 0.5))], 1)


def facing(at, a, z, e=0.002):
    """The way out of such a cloth."""
    n = np.cross(at(a + e * 8, z) - at(a - e * 8, z), at(a, z + e) - at(a, z - e))
    return nrm(n)


def cloth(at, a, z, closed, thick):
    """It as a mesh, an outside and an inside joined round its edges."""
    G, H = np.meshgrid(a, z)
    P = at(G.ravel(), H.ravel())
    V = np.concatenate([P, P - facing(at, G.ravel(), H.ravel()) * thick])
    n, m = G.shape
    i = np.arange(n * m).reshape(n, m)
    if closed:
        i = np.c_[i, i[:, 0]]
    q = np.stack([i[1:, :-1], i[1:, 1:], i[:-1, 1:], i[:-1, :-1]], -1).reshape(-1, 4)       # (z goes down the rows)
    Q = [q, q[:, ::-1] + n * m]
    rims = [i[-1][::-1], i[0]] + ([] if closed else [i[:, 0][::-1], i[:, -1]])
    for e in rims:
        Q.append(np.stack([e[:-1], e[1:], e[1:] + n * m, e[:-1] + n * m], 1)[:, ::-1])
    Q = np.concatenate(Q)
    return V, np.concatenate([Q[:, [0, 1, 2]], Q[:, [0, 2, 3]]])


def grown(P, more):
    d, a = about(P, TUNIC if WHO == 'boy' else DRESS)
    d = np.where(P[:, 2] < 0.745, d + (0.745 - P[:, 2]) * 0.6, d)
    Q = np.c_[P[:, 0], np.abs(P[:, 1]), P[:, 2]]
    arm = K.sd_round_cone(Q, SHOULDER, ELBOW, 0.050, 0.043)
    return K.smin(d, arm, 0.045) - more, a


def shawl(P):
    """Hers: wool over both shoulders, one end across the other on her breast, a point of it behind; fringed."""
    x, y, z = P.T
    d, a = grown(P, 0.016)
    front = smoothstep(-0.02, 0.03, x)
    # One end over the other, from her right shoulder to her left side; and the folds that run with it.
    over = (y * 0.78 + (z - 0.93) * 0.62)
    d = d - front * 0.007 * smoothstep(0.006, -0.006, over - 0.006 * np.sin(z * 50))
    run = over * 150 + 5 * fbm(P * 8, 2, 21)
    rest = (z + 0.6 * np.abs(y)) * 120 + 6 * fbm(P * 7, 2, 23)
    d = d - 0.0032 * (front * np.sin(run) + (1 - front) * np.sin(rest)) * smoothstep(1.03, 0.98, z) - 0.006 * (fbm(P * 11, 3, 25) - 0.5)
    low = 0.862 - 0.125 * (1 - front) * np.clip(1 - np.abs(y) / 0.125, 0, 1) - 0.050 * front * np.clip(1 - np.abs(y + 0.010) / 0.085, 0, 1)
    low = low + (0.007 * np.sin(a * 44 + 4 * vnoise(P * 20, 2)) + 0.006 * np.sin(a * 9)) * smoothstep(-0.026, -0.010, d)   # (at the edge only: not under it)
    d = K.smax(d, low - z, 0.004)
    roll = np.abs(np.hypot((x + 0.002) / 1.02, y) - 0.060 - 0.10 * np.maximum(1.022 - z, 0))
    collar = np.hypot(roll, (z - 1.020 + 0.20 * np.maximum(x, 0) * 1.3) * 0.85) - 0.0165
    d = np.maximum(d, z - 1.022 - 0.060 * smoothstep(0.066, 0.100, np.abs(y)))
    d = K.smin(d, collar - 0.0025 * np.sin(a * 11 + z * 90), 0.012)
    return K.smin(d, prims_sdf(P, [U('el', 0, c=(0.116, 0.030, 0.905), r=(0.018, 0.024, 0.020)), *chain([(0.118, 0.040, 0.900), (0.126, 0.052, 0.862), (0.124, 0.058, 0.822)], 0.011, 0.008, 0.008),
                                   *chain([(0.120, 0.026, 0.895), (0.127, 0.022, 0.855), (0.124, 0.014, 0.828)], 0.010, 0.008, 0.008)]), 0.006)


def cloak(P):
    """His: close about the shoulders, open before, and hanging behind his arms to his calves."""
    x, y, z = P.T
    d, _ = grown(P, 0.013)
    d = d - 0.0022 * np.sin((z + 0.5 * np.abs(y)) * 130 + 7 * fbm(P * 7, 2, 43)) - 0.005 * (fbm(P * 10, 3, 45) - 0.5)
    low = 0.872 + 0.040 * smoothstep(-0.07, 0.0, x) + 0.025 * smoothstep(0.0, 0.08, x) + 0.006 * np.sin(y * 70) * smoothstep(-0.026, -0.010, d)
    d = K.smax(d, low - z, 0.006)
    gap = 0.010 + 0.80 * np.maximum(0.985 - z, 0)
    d = K.smax(d, np.minimum(gap - np.abs(y), (x - 0.010) * 1.5), 0.006)
    return np.maximum(d, z - 1.030 - 0.050 * smoothstep(0.066, 0.100, np.abs(y)))


def solids():
    """Every piece: name -> (its distance, the box it is in, how fine, how many triangles, its sheet, the bones it may hang on)."""
    out = {}
    trunk = ['Hips', 'Spine', 'Spine1', 'Spine2']
    arms = [n + k for n in ('Left', 'Right') for k in ('Shoulder', 'Arm', 'ForeArm')]
    # ---- the face: hers and his are one
    F = [U('el', 0, c=(0.000, 0, 1.200), r=(0.090, 0.0755, 0.086)), U('el', 0.030, c=(0.022, 0, 1.148), r=(0.0650, 0.0610, 0.0720)), U('el', 0.020, c=(0.062, 0, 1.0880), r=(0.0185, 0.0190, 0.0145))]
    for s in (1, -1):
        F.append(U('el', 0.022, c=(0.045, s * 0.031, 1.1290), r=(0.0365, 0.0300, 0.0310)))
        F.append(U('el', 0.018, c=(0.068, s * 0.030, 1.1960), r=(0.0125, 0.0230, 0.0080)))
        F.append(S('el', 0.012, c=(0.0960, s * 0.0325, 1.1660), r=(0.0165, 0.0180, 0.0125)))
    F += [U('rc', 0.012, a=(0.0815, 0, 1.1720), b=(0.0905, 0, 1.1480), r1=0.0055, r2=0.0068), U('el', 0.006, c=(0.0925, 0, 1.1445), r=(0.0082, 0.0082, 0.0070))]
    for s in (1, -1):
        F.append(U('el', 0.005, c=(0.0860, s * 0.0080, 1.1420), r=(0.0070, 0.0050, 0.0048)))
        F.append(S('el', 0.002, c=(0.0920, s * 0.0045, 1.1368), r=(0.0045, 0.0024, 0.0020)))
    F += [U('el', 0.010, c=(0.0770, 0, 1.1120), r=(0.0090, 0.0230, 0.0130)), U('el', 0.0045, c=(0.0822, 0, 1.1158), r=(0.0056, 0.0165, 0.0033)), U('el', 0.0045, c=(0.0815, 0, 1.1076), r=(0.0060, 0.0130, 0.0038)),
          S('el', 0.0020, c=(0.0920, 0, 1.1118), r=(0.0105, 0.0195, 0.0007)), S('el', 0.008, c=(0.0905, 0, 1.0985), r=(0.0080, 0.0160, 0.0030)), S('el', 0.004, c=(0.0930, 0, 1.1255), r=(0.0060, 0.0026, 0.0060))]
    for s in (1, -1):
        e = mirror(EYE, s)
        F.append(U('el', 0.005, c=tuple(e), r=(0.0186, 0.0192, 0.0184)))
        F.append(S('el', 0.0012, c=(0.0900, e[1] + s * 0.0006, e[2] - 0.0006), r=(0.0340, 0.0150, 0.0090), R=K.rot_x(-s * 5)))
        F.append(U('el', 0.005, c=(-0.004, s * 0.0735, 1.1540), r=(0.0120, 0.0055, 0.0170), R=K.rot_z(s * 18)))
        F.append(S('el', 0.004, c=(0.0010, s * 0.0810, 1.1570), r=(0.0065, 0.0050, 0.0110)))
    F.append(U('rc', 0.016, a=(-0.008, 0, 0.985), b=(-0.002, 0, 1.100), r1=0.0370, r2=0.0330))
    out['face'] = (lambda P: prims_sdf(P, F), ((-0.10, -0.10, 0.985), (0.12, 0.10, 1.30)), 0.0023, 3000, 'head', ['Neck', 'Head', 'Spine2'])
    for s, n in ((1, 'L'), (-1, 'R')):
        e = mirror(EYE, s)
        out['eye' + n] = (lambda P, e=e: np.linalg.norm((P - e), axis=1) - BALL - 0.0010 * smoothstep(0.0085, 0.0, np.hypot(P[:, 1] - e[1], P[:, 2] - e[2])) * (P[:, 0] > e[0]), (e - 0.02, e + 0.02), 0.0020, 220, 'head', ['Head'])
    hair, _ = HAIR
    out['hair'] = (lambda P: prims_sdf(P, hair), ((-0.15, -0.14, 1.03), (0.13, 0.14, 1.345)), 0.0032, 3800, 'head', ['Head'])
    if WHO == 'girl':
        for s, n in ((1, 'L'), (-1, 'R')):
            P0 = plait_prims(s)
            out['plait' + n] = (lambda P, P0=P0: prims_sdf(P, P0), ((-0.07, min(0, s * 0.14), 0.77), (0.16, max(0, s * 0.14), 1.16)), 0.0030, 900, 'head', None)
    # ---- what they wear
    out['gown'] = (gown, ((-0.16, -0.42, 0.66), (0.16, 0.42, 1.075)), 0.0050, 2000, 'body', trunk + arms)
    rows = np.r_[0.757, 0.735, np.linspace(0.705, SKIRT[-1], 7 if WHO == 'boy' else 13)]
    out['skirt'] = (skirt_at, cloth(skirt_at, np.linspace(0, 2 * math.pi, 84, endpoint=False), rows, True, 0.008), None, None, 'body', None)
    sash = 0.0075 if WHO == 'boy' else 0.0095

    def belt(P):
        d, a = about(P, TUNIC if WHO == 'boy' else DRESS)
        z = P[:, 2] - 0.752 + 0.010 * np.cos(a)
        half = 0.0135 if WHO == 'boy' else 0.019
        d = np.maximum(np.abs(d - 0.002) - sash - (0.0015 * np.sin(z * 420 + 3 * np.sin(3 * a)) if WHO == 'girl' else 0), np.abs(z) - half)
        if WHO == 'boy':
            return K.smin(d, prims_sdf(P, [U('el', 0, c=(0.101, 0.000, 0.744), r=(0.006, 0.019, 0.019)), S('el', 0.002, c=(0.108, 0.000, 0.744), r=(0.008, 0.011, 0.011)), *chain([(0.102, -0.022, 0.742), (0.108, -0.034, 0.715), (0.112, -0.036, 0.672)], 0.0085, 0.0075, 0.004)]), 0.003)
        return K.smin(d, prims_sdf(P, [U('el', 0, c=(0.085, 0.052, 0.744), r=(0.020, 0.018, 0.020)), *chain([(0.090, 0.056, 0.735), (0.108, 0.064, 0.690), (0.122, 0.066, 0.630), (0.130, 0.070, 0.575)], 0.011, 0.013, 0.006),
                                       *chain([(0.088, 0.048, 0.735), (0.108, 0.044, 0.690), (0.124, 0.040, 0.645)], 0.010, 0.012, 0.006)]), 0.006)
    out['belt'] = (belt, ((-0.13, -0.14, 0.55), (0.16, 0.14, 0.80)), 0.0040, 520, 'body', None)
    if WHO == 'girl':
        out['shawl'] = (shawl, ((-0.17, -0.34, 0.70), (0.18, 0.34, 1.07)), 0.0050, 2200, 'body', trunk + [n + k for n in ('Left', 'Right') for k in ('Shoulder', 'Arm')])
    else:
        out['fall'] = (cloak_at, cloth(cloak_at, np.linspace(SIDE, 2 * math.pi - SIDE, 50), np.linspace(0.975, FALLS[-1], 17), False, 0.0085), None, None, 'body', None)
        out['cloak'] = (cloak, ((-0.17, -0.34, 0.80), (0.16, 0.34, 1.06)), 0.0050, 1700, 'body', ['Spine1', 'Spine2'] + [n + k for n in ('Left', 'Right') for k in ('Shoulder', 'Arm')])
        H = []
        for s in (1, -1):
            H += chain([(0.078, s * 0.020, 0.985), (0.060, s * 0.058, 1.008), (0.006, s * 0.088, 1.030), (-0.058, s * 0.070, 1.046), (-0.088, 0, 1.046)], 0.0150, 0.0240, 0.012)
        H += [U('el', 0.030, c=(-0.100, 0, 0.995), r=(0.034, 0.078, 0.058)), U('el', 0.025, c=(-0.112, 0, 0.930), r=(0.018, 0.030, 0.050)), S('el', 0.012, c=(-0.060, 0, 1.075), r=(0.046, 0.055, 0.050))]

        def hood(P, H=H):
            a = np.arctan2(P[:, 1], P[:, 0])
            return prims_sdf(P, H) - 0.0026 * np.sin(a * 5 + P[:, 2] * 110 + 6 * fbm(P * 10, 2, 51)) - 0.006 * (fbm(P * 13, 3, 53) - 0.5)
        out['hood'] = (hood, ((-0.17, -0.14, 0.86), (0.12, 0.14, 1.10)), 0.0045, 1100, 'body', ['Spine2'])
        out['clasp'] = (lambda P: prims_sdf(P, [U('el', 0, c=(0.0930, 0, 0.9790), r=(0.0065, 0.0165, 0.0165)), S('el', 0.002, c=(0.1000, 0, 0.9790), r=(0.0050, 0.0100, 0.0100)), U('el', 0.002, c=(0.0965, 0, 0.9790), r=(0.0045, 0.0050, 0.0050))]),
                        ((0.06, -0.03, 0.95), (0.12, 0.03, 1.01)), 0.0020, 160, 'body', ['Spine2'])
    for s, n, side in ((1, 'L', 'Left'), (-1, 'R', 'Right')):
        m = lambda p: tuple(mirror(p, s))  # noqa: E731,B023
        L = [U('rc', 0, a=m(HIP), b=m(KNEE), r1=0.054, r2=0.046), U('rc', 0.012, a=m(KNEE), b=m(ANKLE), r1=0.046, r2=0.034), U('el', 0.02, c=m((-0.018, 0.068, 0.275)), r=(0.036, 0.036, 0.070))]

        def leg(P, L=L):
            return prims_sdf(P, L) - 0.0030 * np.sin(P[:, 2] * 150 + 8 * fbm(P * 11, 2, 61) + P[:, 0] * 50) * np.exp(-((P[:, 2] - 0.33) / 0.10) ** 2) - 0.004 * (fbm(P * 14, 2, 63) - 0.5)
        out['leg' + n] = (leg, ((-0.08, min(0, s * 0.145), 0.13), (0.085, max(0, s * 0.145), 0.66)), 0.0055, 420, 'body', [side + 'UpLeg', side + 'Leg'])
        T = [U('rc', 0, a=m((-0.012, 0.068, 0.215)), b=m((-0.014, 0.068, 0.085)), r1=0.0490, r2=0.0400), U('el', 0.014, c=m((-0.030, 0.068, 0.038)), r=(0.036, 0.034, 0.040)),
             U('rc', 0.022, a=m((0.000, 0.069, 0.050)), b=m((0.078, 0.074, 0.030)), r1=0.0390, r2=0.0330), U('el', 0.012, c=m((0.086, 0.072, 0.022)), r=(0.036, 0.0355, 0.026))]

        def boot(P, T=T, s=s):
            d = prims_sdf(P, T)
            d = d - 0.0028 * np.sin(P[:, 2] * 210 + P[:, 0] * 90 + 5 * fbm(P * 14, 2, 71)) * smoothstep(0.05, 0.09, P[:, 2]) * smoothstep(0.19, 0.15, P[:, 2])
            r = np.hypot(P[:, 0] + 0.012, P[:, 1] - s * 0.068)
            top = np.hypot(r - 0.0475, (P[:, 2] - 0.222) * 0.55) - 0.0085 - 0.0015 * np.sin(np.arctan2(P[:, 1] - s * 0.068, P[:, 0]) * 7)
            d = K.smin(np.maximum(d, P[:, 2] - 0.232), top, 0.004)
            sole = np.maximum(np.abs(P[:, 2] - 0.007) - 0.007, prims_sdf(np.c_[P[:, :2], np.full(len(P), 0.026)], T) - 0.0035)
            return np.maximum(np.minimum(d, sole), 0.0005 - P[:, 2])
        out['boot' + n] = (boot, ((-0.085, min(s * 0.012, s * 0.13), -0.006), (0.135, max(s * 0.012, s * 0.13), 0.25)), 0.0038, 640, 'body', [side + 'Leg', side + 'Foot', side + 'ToeBase'])
        H = [U('rc', 0, a=m(WRIST - ALONG * 0.030), b=m(WRIST + ALONG * 0.012), r1=0.0195, r2=0.0180)]
        for t, r in ((0.030, 0.0145), (0.052, 0.0130)):
            for w in (-0.0125, 0.0, 0.0125):
                H.append(U('el', 0.014, c=m(WRIST + ALONG * t + FORE * w * (0.8 + 6 * t)), r=(r, r * 0.92, r)))
        for k, (w, long) in enumerate(((0.0225, 0.050), (0.0075, 0.056), (-0.0075, 0.053), (-0.0215, 0.042))):
            p = WRIST + ALONG * (0.062 - 0.004 * abs(k - 1.2)) + FORE * w
            q = p + ALONG * long * 0.52 + PALM * 0.004 + FORE * w * 0.06
            H += [U('rc', 0.0030, a=m(p), b=m(q), r1=0.0082 - 0.0006 * (k == 3), r2=0.0072), U('rc', 0.002, a=m(q), b=m(q + ALONG * long * 0.46 + PALM * 0.011), r1=0.0072, r2=0.0060 - 0.0005 * (k == 3))]
        p = WRIST + ALONG * 0.022 + FORE * 0.016 + PALM * 0.004
        H += [U('rc', 0.010, a=m(p), b=m(p + ALONG * 0.024 + FORE * 0.019 + PALM * 0.004), r1=0.0120, r2=0.0090), U('rc', 0.003, a=m(p + ALONG * 0.024 + FORE * 0.019 + PALM * 0.004), b=m(p + ALONG * 0.049 + FORE * 0.025 + PALM * 0.008), r1=0.0088, r2=0.0066)]
        lo, hi = mirror(WRIST + [-0.055, -0.045, -0.130], s), mirror(WRIST + [0.075, 0.105, 0.030], s)
        out['hand' + n] = (lambda P, H=H: prims_sdf(P, H), (np.minimum(lo, hi), np.maximum(lo, hi)), 0.0024, 760, 'body', [side + k for k in ('ForeArm', 'Hand', 'HandMiddle1', 'HandMiddle2', 'HandThumb1')])
    # ---- the strip of red cloth
    s = 1 if WHO == 'boy' else -1
    mid, along, fore = mirror(WRIST - ALONG * 0.026, s), mirror(ALONG, s), mirror(FORE, s)
    up = -mirror(PALM, s)
    tie = mid + up * 0.046
    R = [U('el', 0, c=tuple(tie), r=(0.0105, 0.0105, 0.0105)), *chain([tie, tie + up * 0.016 + fore * 0.012 + A(0, 0, -0.010), tie + up * 0.014 + fore * 0.022 + A(0, 0, -0.040), tie + up * 0.010 + fore * 0.022 + A(0, 0, -0.068)], 0.0062, 0.0085, 0.003),
         *chain([tie, tie + up * 0.014 - fore * 0.012 + A(0, 0, -0.012), tie + up * 0.012 - fore * 0.016 + A(0, 0, -0.046)], 0.0062, 0.0080, 0.003)]

    def band(P):
        q = P - mid
        t = q @ along
        r = np.linalg.norm(q - t[:, None] * along, axis=1)
        d = np.maximum(np.abs(r - 0.0405 - 0.0012 * np.sin(t * 620)) - 0.0042, np.abs(t) - 0.0155)
        return K.smin(d, prims_sdf(P, R), 0.004)
    out['band'] = (band, (mid - 0.095, mid + 0.095), 0.0030, 460, 'body', [('Left' if s > 0 else 'Right') + 'ForeArm'])
    return out


# --------------------------------------------------------------------------------------------------------------------- hair
SKULL_C, SKULL_R = A(-0.004, 0, 1.200), A(0.0960, 0.0820, 0.0920)


def on_skull(way, k=1.0):
    way = nrm(np.asarray(way, float))
    return SKULL_C + way * SKULL_R * k


def make_hair():
    """The locks, and their middle lines (for the strands painted on them)."""
    rng = np.random.default_rng(29)
    P, lines = [], []

    def lock(pts, r0, r1, k):
        P.extend(chain(pts, r0, r1, k))
        lines.append(np.array(pts))
    P.append(U('el', 0.0, c=tuple(SKULL_C + [-0.004, 0, 0.002]), r=tuple(SKULL_R * [0.985, 0.985, 0.985])))
    if WHO == 'boy':
        P.append(S('el', 0.010, c=(0.086, 0, 1.135), r=(0.082, 0.064, 0.070)))
        P.append(S('el', 0.010, c=(0.020, 0, 1.085), r=(0.100, 0.110, 0.056)))
        crown = nrm(A(-0.30, 0.10, 1.0))
        for layer, (n, lift) in enumerate(((32, 1.01), (30, 1.04), (20, 1.07))):
            for i in range(n):
                a = 2 * math.pi * (i + 0.5 * (layer % 2) + rng.uniform(-0.28, 0.28)) / n
                front, back = max(0, math.cos(a)), max(0, -math.cos(a))
                # How far down it hangs: over his brow, his ears, his nape.
                end = math.radians(78 + 32 * (1 - front) ** 0.8 + 14 * back - 15 * layer + rng.uniform(-9, 9) + 9 * front)
                sweep = 0.34 * math.cos(a) + rng.uniform(-0.16, 0.16)
                pts = []
                for q in np.linspace(0.05, 1, 6):
                    th, az = end * q, a + sweep * q * q
                    way = A(math.sin(th) * math.cos(az), math.sin(th) * math.sin(az), math.cos(th))
                    way = nrm(way + crown * (1 - q) * 0.55)
                    pts.append(on_skull(way, lift + 0.05 * math.sin(q * 3.0) * (0.5 + rng.uniform(0, 0.4)) + 0.035 * layer * q * q * (1 + back)))
                pts[-1] = pts[-1] + nrm(pts[-1] - SKULL_C) * rng.uniform(-0.002, 0.007)
                lock(pts, 0.0128, 0.0018 + rng.uniform(0, 0.0015), 0.0040)
    else:
        P.append(S('el', 0.010, c=(0.088, 0, 1.140), r=(0.078, 0.062, 0.067)))
        P.append(S('el', 0.010, c=(0.055, 0, 1.085), r=(0.085, 0.110, 0.050)))
        P.append(U('el', 0.020, c=(-0.032, 0, 1.138), r=(0.062, 0.073, 0.046)))
        for s in (1, -1):
            root = nrm((mirror(PLAIT[0], s) - SKULL_C) / SKULL_R)
            for layer, (n, lift) in enumerate(((12, 1.005), (11, 1.030))):
                for i in range(n):
                    t = min(1, max(0, (i + 0.5 * layer + rng.uniform(-0.2, 0.2)) / (n - 0.5)))
                    from_ = nrm(A(0.80 - 2.05 * t + 0.10 * t * t, s * (0.055 + 0.02 * rng.random()), 0.72 + 1.0 * math.sin(math.pi * min(1, t * 0.95)) ** 0.9 - 3.9 * max(0, t - 0.62)))
                    sag = A(0.30 * (1 - t) ** 2, s * 0.75, -0.02 - 0.15 * t)
                    pts = []
                    for q in np.linspace(0, 1, 7):
                        way = from_ * (1 - q) ** 2 + 2 * q * (1 - q) * nrm(from_ + sag) + root * q * q
                        pts.append(on_skull(way, lift + 0.030 * math.sin(math.pi * q) * rng.random() + 0.010 * rng.random()))
                    lock(pts, 0.0058 + 0.0042 * min(1, 2.5 * t), 0.0085, 0.0022)
            # Loose at the temple: a journey's worth of hair come down.
            for a, b in ((0.0, 0.0), (0.010, -0.020)):
                lock([on_skull((0.78, s * 0.42, 0.62), 1.03), (0.066 - a, s * 0.066, 1.205), (0.062 - a, s * 0.0755, 1.165), (0.052 - a, s * 0.0765, 1.125 + b), (0.058 - a, s * 0.071, 1.095 + b)], 0.0062, 0.0024, 0.003)
    return P, lines


def plait_prims(s):
    """Three strands over and under each other, bound near the end, a tuft below."""
    pts = np.array([mirror(p, s) for p in PLAIT])
    n = 26
    t = np.linspace(0, 1, n)
    from scipy.interpolate import CubicSpline
    line = CubicSpline(np.linspace(0, 1, len(pts)), pts)
    P, lines = [], HAIR[1]
    for j in range(3):
        path = []
        for u in t * 0.90:
            c, d = line(u), nrm(line(u, 1))
            out = nrm(c - A(0, 0, c[2]))
            side = nrm(np.cross(d, out))
            ph = 2 * math.pi * (u * 4.6 + j / 3)
            w = 0.0125 * (1 - 0.35 * u)
            path.append(c + side * w * math.sin(ph) + out * 0.0068 * math.sin(2 * ph))
        P += chain(path, 0.0108, 0.0072, 0.0022)
        lines.append(np.array(path))
    a, b = line(0.90), line(1.0)
    P.append(U('el', 0.001, c=tuple(line(0.895)), r=(0.0120, 0.0120, 0.0085)))
    for j in range(5):
        an = 2 * math.pi * j / 5
        e = b + A(0.007 * math.cos(an), 0.008 * math.sin(an), -0.030 - 0.006 * (j % 2))
        P += chain([a, (a + b) / 2 + A(0.005 * math.cos(an), 0.006 * math.sin(an), -0.004), e], 0.0062, 0.0020, 0.0025)
        lines.append(np.array([a, e]))
    return P


HAIR = ([], [])
HAIR = make_hair()


# ------------------------------------------------------------------------------------------------------------------ meshing
def inside_grid(f, lo, hi, h):
    """The surface f = 0 as a net of quads, a vertex a cell it goes through, drawn onto it."""
    lo, hi = np.array(lo, float), np.array(hi, float)
    n = np.ceil((hi - lo) / h).astype(int) + 1
    ax = [lo[k] + np.arange(n[k]) * h for k in range(3)]
    D = np.empty(n)
    for i in range(0, n[0], 8):
        G = np.stack(np.meshgrid(ax[0][i:i + 8], ax[1], ax[2], indexing='ij'), -1).reshape(-1, 3)
        D[i:i + 8] = f(G).reshape(-1, n[1], n[2])
    D[[0, -1]], D[:, [0, -1]], D[:, :, [0, -1]] = (np.maximum(D[[0, -1]], h / 4), np.maximum(D[:, [0, -1]], h / 4), np.maximum(D[:, :, [0, -1]], h / 4))
    neg = D < 0
    cells = tuple(k - 1 for k in n)
    add, num = np.zeros(cells + (3,)), np.zeros(cells)
    edges = []
    for k in range(3):
        a, b = [slice(None)] * 3, [slice(None)] * 3
        a[k], b[k] = slice(0, -1), slice(1, None)
        cut = np.nonzero(neg[tuple(a)] != neg[tuple(b)])
        da, db = D[tuple(a)][cut], D[tuple(b)][cut]
        at = np.stack(cut, 1).astype(float)
        at[:, k] += da / (da - db)
        p, q = [x for x in range(3) if x != k]
        for dp in (0, -1):
            for dq in (0, -1):
                c = np.stack(cut, 1)
                c[:, p] += dp
                c[:, q] += dq
                np.add.at(add, tuple(c.T), at)
                np.add.at(num, tuple(c.T), 1)
        edges.append((k, np.stack(cut, 1), da < 0))
    index = np.full(cells, -1)
    has = num > 0
    index[has] = np.arange(has.sum())
    V = lo + (add[has] / num[has][:, None]) * h
    Q = []
    for k, c, out in edges:
        p, q = (k + 1) % 3, (k + 2) % 3
        corner = []
        for dp, dq in ((0, 0), (-1, 0), (-1, -1), (0, -1)):
            e = c.copy()
            e[:, p] += dp
            e[:, q] += dq
            corner.append(index[tuple(e.T)])
        quad = np.stack(corner, 1)
        Q.append(np.where(out[:, None], quad, quad[:, ::-1]))
    return V, np.concatenate(Q)


def gradient(f, P, e=0.0006):
    g = np.zeros_like(P)
    for i in range(3):
        o = np.zeros(3)
        o[i] = e
        g[:, i] = (f(P + o) - f(P - o)) / (2 * e)
    return g


def in_blocks(f, P, size=0.025, most=5000):
    """f over many points, those near each other together (so that what is far from them is passed over)."""
    key = np.floor(P / size).astype(int)
    order = np.lexsort(key.T)
    out = None
    for i in range(0, len(P), most):
        o = order[i:i + most]
        r = f(P[o])
        if out is None:
            out = np.zeros((len(P),) + r.shape[1:])
        out[o] = r
    return out


def onto(f, V, times=3, step=0.006, e=0.0006):
    for _ in range(times):
        d, g = f(V), gradient(f, V, e)
        move = -(d / np.maximum((g * g).sum(1), 0.25))[:, None] * g
        far = np.linalg.norm(move, axis=1, keepdims=True)
        V = V + move * np.minimum(1, step / np.maximum(far, 1e-9))
    return V


def mesh(name, piece):
    if piece[2] is None:
        return piece[1]
    f, (lo, hi), h, want, *_ = piece
    V, Q = inside_grid(f, lo, hi, h)
    for it in range(4):                             # evened out along the surface, and back to it
        E = np.sort(np.concatenate([Q[:, [0, 1]], Q[:, [1, 2]], Q[:, [2, 3]], Q[:, [3, 0]]]), 1)
        M, deg = K.adjacency(len(V), np.unique(E, axis=0))
        n, go = nrm(gradient(f, V, 0.3 * h) + 1e-9), (M @ V) / deg[:, None] - V
        V = onto(f, V + 0.5 * (go - (go * n).sum(1, keepdims=True) * n), 1, 0.4 * h, 0.3 * h)
    me = K.mesh_from_arrays(name, V, Q)
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    total = 2 * len(Q)
    if total > want:
        K.apply_modifier_copy(ob, 'DECIMATE', decimate_type='COLLAPSE', ratio=want / total, use_collapse_triangulate=True)
    V, F, _ = K.mesh_arrays(ob.data)
    bpy.data.objects.remove(ob)
    fn = np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]])
    wrong = (nrm(fn) * nrm(gradient(f, V[F].mean(1), 0.3 * h) + 1e-9)).sum(1) < -0.2
    log('%-8s %7d -> %5d triangles, %d turned over' % (name, total, len(F), wrong.sum()))
    return V, F


# ----------------------------------------------------------------------------------------------------------------- hanging
def weights(name, V, F, allowed):
    """{bone: how much} for a piece's vertices."""
    B = {n: (np.array(a), np.array(b)) for n, a, b, _ in bones()}
    W = {}

    def near(names, power=5, soft=0.012):
        D = np.stack([K.seg_dist(V, *B[n])[0] for n in names], 1)
        side = np.array([1 if n.startswith('Left') else -1 if n.startswith('Right') else 0 for n in names])
        D = D + np.where(side[None] * V[:, 1:2] < -0.004, 9.0, 0.0)
        w = 1 / np.maximum(D, soft) ** power
        return w / w.sum(1, keepdims=True)

    def smoothed(w, times):
        E = np.unique(np.sort(np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]), 1), axis=0)
        M, deg = K.adjacency(len(V), E)
        for _ in range(times):
            w = 0.5 * w + 0.5 * (M @ w) / deg[:, None]
        return w

    def hung(rings, names, a):
        """Down the chains: each ring's height where one bone goes into the next, and round them by the angle a (in chains)."""
        z, n = V[:, 2], len(rings) - 1
        level = np.interp(-z, [-r for r in rings], np.arange(n + 1))
        out = np.zeros((len(V), len(names) * n))
        lo = np.clip(np.floor(a).astype(int), -99, 99)
        t = a - lo
        t = t * t * (3 - 2 * t)
        for i in range(n):
            # (bone i holds from ring i to ring i + 1, and gives way to the next about it)
            k = smoothstep(i - 0.22, i + 0.22, level) if i else np.ones(len(V))
            k = k * (1 - smoothstep(i + 0.78, i + 1.22, level) if i < n - 1 else 1)
            for which, share in ((lo, 1 - t), (lo + 1, t)):
                c = which % len(names) if len(names) == AROUND else np.clip(which, 0, len(names) - 1)
                np.add.at(out, (np.arange(len(V)), c * n + i), k * share)
        return out, ['%s_%d' % (c, i) for c in names for i in range(n)]

    if name.startswith('plait'):
        n = name[-1]
        names = ['Head', 'Plait%s_0' % n, 'Plait%s_1' % n]
        z = V[:, 2]
        a, b = smoothstep(1.085, 1.045, z), smoothstep(0.955, 0.905, z)
        return names, np.stack([1 - a, a * (1 - b), a * b], 1)
    if name == 'belt':
        names = ['Hips', 'Spine']
        k = smoothstep(0.735, 0.775, V[:, 2]) * 0.6
        W = np.stack([1 - k, k], 1)
        front = [c for c in range(AROUND)]
        H, hn = hung(SKIRT, ['Skirt%02d' % c for c in front], np.arctan2(V[:, 1], V[:, 0]) * AROUND / (2 * math.pi))
        low = smoothstep(0.725, 0.665, V[:, 2])[:, None]
        return names + hn, np.concatenate([W * (1 - low), H * low], 1)
    if name == 'skirt':
        H, hn = hung(SKIRT, ['Skirt%02d' % c for c in range(AROUND)], np.arctan2(V[:, 1], V[:, 0]) * AROUND / (2 * math.pi))
        low = smoothstep(0.735, 0.675, V[:, 2])[:, None]
        return ['Hips'] + hn, np.concatenate([1 - low, H * low], 1)
    if name == 'fall':
        a = np.degrees(np.arctan2(V[:, 1], V[:, 0] + 0.02)) % 360
        H, hn = hung(FALLS, ['Cloak%d' % c for c in range(len(BEHIND))], np.interp(a, np.degrees(BEHIND), np.arange(len(BEHIND))))
        low = smoothstep(0.935, 0.865, V[:, 2])[:, None]
        return ['Spine2'] + hn, np.concatenate([1 - low, H * low], 1)
    w = near(allowed, 5 if name not in ('gown', 'shawl', 'cloak') else 4)
    if name in ('gown', 'shawl', 'cloak'):
        arm = [i for i, n in enumerate(allowed) if n.endswith('Arm')]
        reach = np.abs(V[:, 1])
        table = TUNIC if WHO == 'boy' else DRESS
        out = about(V, table)[0]
        w[:, arm] *= smoothstep(-0.020, 0.022, out - 0.6 * np.maximum(0.93 - V[:, 2], 0) * (reach < 0.15))[:, None] + 1e-6
        w /= w.sum(1, keepdims=True)
        w = smoothed(w, 5)
    elif name.startswith(('boot', 'leg', 'hand')):
        w = smoothed(w, 2)
    names = list(allowed)
    if name == 'face':
        z = V[:, 2]
        k = smoothstep(1.030, 1.085, z - 0.25 * np.maximum(V[:, 0] - 0.02, 0) * 0 + 0.35 * np.maximum(V[:, 0] - 0.030, 0))
        c = smoothstep(1.030, 1.005, z)
        w = np.stack([(1 - k) * (1 - c), k, (1 - k) * c], 1)
        for n, p in B.items():
            if n.startswith(('Brow', 'Lip')):
                r = (0.018, 0.017, 0.0085) if n.startswith('Brow') else (0.016, 0.0125, 0.0085)
                g = 0.9 * np.exp(-(((V - p[0] - [0.010, 0, 0]) / r) ** 2).sum(1)) * (V[:, 0] > 0.045)
                w = np.concatenate([w * (1 - g[:, None]), g[:, None]], 1)
                names.append(n)
        # The upper lids, for a blink.
        for n in ('Left', 'Right'):
            e = B['Lid' + n][0]
            r = np.linalg.norm(V - e, axis=1)
            g = smoothstep(0.0205, 0.0180, r) * smoothstep(0.0010, 0.0045, V[:, 2] - e[2]) * (V[:, 0] > e[0] + 0.004)
            w = np.concatenate([w * (1 - g[:, None]), g[:, None]], 1)
            names.append('Lid' + n)
    return names, w


# ---------------------------------------------------------------------------------------------------------------- painting
C = lambda h: np.array([int(h[i:i + 2], 16) for i in (0, 2, 4)]) / 255  # noqa: E731
WOOL = {'boy': C('8f7a58'), 'girl': C('715249')}[WHO]                       # oatmeal; madder long faded
OVER = {'boy': C('4d5237'), 'girl': C('a3977f')}[WHO]                       # moss; undyed grey-cream
RED, SKIN, LOCK = C('9e2a20'), C('d9a68a'), C('6a4630')


def toward(c, to, k):
    return c + (np.asarray(to) - c) * np.asarray(k)[:, None]


def weave(P, size):
    """Coarse wool: threads over and under, uneven. How high, 0 to 1."""
    a = np.arctan2(P[:, 1], P[:, 0]) * 0.13
    u, v = (a * 0.8 + P[:, 1] * 0.3) / size, P[:, 2] / size
    wob = 0.9 * fbm(P * 45, 2, 81)
    return 0.5 + 0.25 * np.sin(2 * math.pi * (u + wob)) * np.sin(2 * math.pi * (v + wob)) + 0.25 * np.sin(math.pi * (u + v) + 2 * wob)


PATCH = {'girl': [((0.150, 0.085, 0.36), 0.040, 0.050), ((-0.13, -0.10, 0.50), 0.042, 0.036)], 'boy': [((0.118, -0.070, 0.575), 0.034, 0.038), ((-0.02, 0.246, 0.800), 0.026, 0.030)]}[WHO]


def patches(P):
    """Mended places: (how much of one this is, how near its stitches)."""
    m, st = np.zeros(len(P)), np.zeros(len(P))
    for c, w, h in PATCH:
        q = P - c
        a = np.arctan2(c[1], c[0])
        u, v = (-math.sin(a) * q[:, 0] + math.cos(a) * q[:, 1]) / w, q[:, 2] / h
        near = np.linalg.norm(q, axis=1) < 0.085
        d = np.maximum(np.abs(u + 0.10 * v), np.abs(v - 0.08 * u))
        m = np.maximum(m, near * smoothstep(1.02, 0.97, d))
        run = np.where(np.abs(u) > np.abs(v), v, u)
        st = np.maximum(st, near * smoothstep(0.09, 0.05, np.abs(d - 0.90)) * (np.sin(run * 24) > -0.1))
    return m, st


def strands(P, lines):
    """Along which lock, and how far across it: for the hairs."""
    best, along, across = np.full(len(P), 9.0), np.zeros(len(P)), np.zeros(len(P))
    way = np.zeros((len(P), 3))
    for i, l in enumerate(lines):
        lo, hi = l.min(0) - 0.03, l.max(0) + 0.03
        if np.any(hi < P.min(0)) or np.any(lo > P.max(0)):
            continue
        m = np.flatnonzero(np.all((P > lo) & (P < hi), 1))
        if not len(m):
            continue
        run = 0.0
        for a, b in zip(l[:-1], l[1:]):
            d, t = K.seg_dist(P[m], a, b)
            w = d < best[m]
            k = m[w]
            ab = b - a
            L = np.linalg.norm(ab)
            out = nrm(a - SKULL_C * [1, 0, 1])
            side = nrm(np.cross(ab / L, out))
            best[k], along[k], across[k], way[k] = d[w], run + t[w] * L + 0.77 * i, (P[k] - a) @ side + 0.131 * i, ab / L
            run += L
    return best, along, across


def paint(name, P, N, AO):
    """(colour, roughness, metal, how high the small relief is in metres) at places on a piece."""
    n = len(P)
    x, y, z = P.T
    shade = 0.50 + 0.52 * np.clip(AO, 0, 1)
    metal = np.zeros(n)
    dirt = fbm(P * 7, 4, 90)
    mud = np.clip(smoothstep(0.34, 0.02, z + 0.22 * (dirt - 0.5)), 0, 1)
    if name == 'face':
        c = np.tile(SKIN, (n, 1)) * (0.94 + 0.10 * fbm(P * 60, 3, 3))[:, None]
        ay = np.abs(y)
        front = smoothstep(0.02, 0.06, x)
        g = lambda py, pz, ry, rz: front * np.exp(-((ay - py) / ry) ** 2 - ((z - pz) / rz) ** 2)  # noqa: E731
        c = toward(c, C('c96a55'), 0.52 * g(0.044, 1.134, 0.020, 0.016) + 0.42 * g(0, 1.145, 0.011, 0.010) * (x > 0.085) + 0.25 * smoothstep(0.068, 0.078, ay) * (x < 0.02))
        c = toward(c, C('ecc5ab'), 0.35 * g(0, 1.215, 0.045, 0.020) + 0.25 * g(0.0, 1.170, 0.006, 0.020))
        c = toward(c, C('b57a66'), 0.40 * g(0.030, 1.153, 0.015, 0.005) + 0.25 * g(0.030, 1.181, 0.018, 0.006) + 0.30 * smoothstep(1.085, 1.05, z))
        freckle = vnoise(P * 420, 7) * smoothstep(0.45, 0.6, vnoise(P * 130, 9))
        c = toward(c, C('a8684a'), 0.42 * smoothstep(0.56, 0.72, freckle) * np.clip(g(0.024, 1.145, 0.026, 0.014) * 1.4, 0, 1))
        # Lips, and the line between them.
        lip = front * smoothstep(1.12, 0.85, np.hypot(y / 0.0190, (z - 1.1118) / np.where(z > 1.1118, 0.0072 - 0.0016 * np.exp(-(y / 0.003) ** 2), 0.0082))) * (x > 0.07)
        c = toward(c, C('b25f54'), 0.72 * lip)
        part = front * smoothstep(0.0013, 0.0004, np.abs(z - 1.1118 - 0.9 * y * y * 3)) * smoothstep(0.0205, 0.0165, ay)
        c = toward(c, C('5a2620'), 0.85 * part)
        nostril = front * np.exp(-((ay - 0.0052) / 0.0026) ** 2 - ((z - 1.1385) / 0.0020) ** 2) * (x > 0.088)
        c = toward(c, C('5b2c22'), 0.8 * nostril)
        # Brows: fine hairs, raised a little at their inner ends.
        t = (ay - 0.0125) / 0.034
        mid = 1.1925 + 0.0045 * np.sin(np.clip(t, 0, 1) * 2.3) - 0.0035 * np.clip(t, 0, 1) ** 2
        brow = front * smoothstep(-0.05, 0.10, t) * smoothstep(1.05, 0.70, t) * smoothstep(1.0, 0.35, np.abs(z - mid) / (0.0040 - 0.0016 * np.clip(t, 0, 1)))
        c = toward(c, LOCK * 0.72, brow * (0.45 + 0.5 * vnoise(np.c_[ay * 900 + z * 700, z * 300, x * 0], 4)))
        # The rims of the lids: wet pink within, lashes above.
        for s in (1, -1):
            e = mirror(EYE, s)
            q = np.hypot((y - e[1] - s * 0.0006) / 0.0150, (z - e[2] + 0.0006) / 0.0090)
            lash = front * smoothstep(1.26, 1.06, q) * (x > 0.060)
            c = toward(c, C('2e1a12'), lash * np.where(z > e[2] - 0.001, 0.90, 0.30))
            c = toward(c, C('a8665a'), front * smoothstep(1.02, 0.90, q) * 0.5)
        # A smear of the road on a cheek and the brow.
        c = toward(c, C('7a5a44'), 0.34 * smoothstep(0.50, 0.68, fbm(P * 32, 3, 17)) * np.maximum(g(0.046, 1.118, 0.016, 0.014) * (y > 0), 0.8 * g(0.030, 1.222, 0.02, 0.012) * (y < 0)))
        c *= (0.72 + 0.30 * np.clip(AO, 0, 1))[:, None]
        return c, np.full(n, 0.62) - 0.16 * lip, metal, 0.00008 * vnoise(P * 900, 5) + 0.0003 * brow
    if name.startswith('eye'):
        e = mirror(EYE, 1 if name.endswith('L') else -1)
        r = np.hypot(y - e[1], z - e[2] + 0.0002)
        ang = np.arctan2(z - e[2], y - e[1])
        c = np.tile(C('e2d9cf'), (n, 1))
        c = toward(c, C('b98f80'), 0.45 * smoothstep(0.008, 0.013, r))
        ir = C('6d7a52') * (0.72 + 0.55 * vnoise(np.c_[np.cos(ang) * 9, np.sin(ang) * 9, r * 260], 6))[:, None]
        ir = toward(ir, C('8a6a3a'), smoothstep(0.0056, 0.0036, r))
        k = smoothstep(0.0091, 0.0085, r)
        c = c * (1 - k[:, None]) + ir * k[:, None]
        c = toward(c, C('1d1a14'), 0.85 * k * smoothstep(0.0070, 0.0088, r))
        c = toward(c, C('0b0908'), smoothstep(0.0042, 0.0036, r))
        c *= (1 - 0.45 * smoothstep(0.0030, 0.0095, z - e[2]))[:, None]                    # (the lid's own shade)
        glint = smoothstep(0.0017, 0.0010, np.hypot(y - e[1] + 0.0022, z - e[2] - 0.0030))
        return toward(c, C('fffaf0'), glint), np.full(n, 0.18), metal, np.zeros(n)
    if name.startswith(('hair', 'plait')):
        d, l, w = in_blocks(lambda p: np.stack(strands(p, HAIR[1]), 1), P).T
        hair = 0.6 * vnoise(np.c_[w * 900, l * 26, l * 0], 2) + 0.4 * vnoise(np.c_[w * 2100, l * 40, l * 0], 3)
        tone = vnoise(np.c_[w * 170, l * 8, l * 0], 8)
        c = np.tile(LOCK, (n, 1)) * (0.50 + 0.72 * hair)[:, None]
        c = toward(c, C('94683f'), 0.34 * smoothstep(0.45, 0.8, tone) + 0.14 * smoothstep(1.22, 1.29, z))
        c = toward(c, C('35231a'), 0.45 * smoothstep(0.55, 0.15, tone))
        if name.startswith('plait'):
            band = smoothstep(0.0095, 0.0080, np.abs(z - 0.864))
            c = toward(c, C('8d7c60'), band)
        c *= (0.42 + 0.62 * np.clip(AO, 0, 1))[:, None]
        return c, np.full(n, 0.60), metal, 0.00042 * hair
    if name.startswith('hand'):
        c = np.tile(SKIN, (n, 1)) * (0.92 + 0.12 * fbm(P * 70, 3, 3))[:, None]
        s = 1 if name.endswith('L') else -1
        t = (P - mirror(WRIST, s)) @ mirror(ALONG, s)
        c = toward(c, C('c4705a'), 0.34 * smoothstep(0.05, 0.11, t) + 0.25 * np.exp(-((t - 0.064) / 0.007) ** 2))
        c = toward(c, C('6d503c'), 0.35 * smoothstep(0.48, 0.70, fbm(P * 40, 3, 19)))
        nail = smoothstep(0.100, 0.106, t) * ((N @ -mirror(PALM, s)) > 0.45)
        c = toward(c, C('e0b9a4'), 0.55 * nail)
        return c * (0.60 + 0.42 * np.clip(AO, 0, 1))[:, None], np.full(n, 0.62), metal, 0.0001 * vnoise(P * 700, 5)
    if name.startswith('boot'):
        grain = fbm(P * [60, 60, 40], 3, 5)
        c = np.tile(C('5a3d28'), (n, 1)) * (0.72 + 0.50 * grain)[:, None]
        c = toward(c, C('876445'), 0.45 * smoothstep(0.52, 0.72, fbm(P * 24, 3, 6)) * (z > 0.02))
        c = toward(c, C('8f7f6a'), 0.75 * smoothstep(0.205, 0.212, z) * (0.7 + 0.3 * grain))                      # (fleece turned over at the top)
        bind = smoothstep(0.0062, 0.0050, np.minimum(np.abs(z - 0.105 - 0.10 * x), np.abs(z - 0.155 + 0.09 * x)))
        c = toward(c, C('33231a'), 0.85 * bind)
        c = toward(c, C('2b1e16'), smoothstep(0.017, 0.013, z))
        c = toward(c, C('6a543c'), 0.70 * smoothstep(0.10, 0.02, z + 0.07 * (dirt - 0.5)) * (0.5 + 0.8 * fbm(P * 28, 3, 7)))
        return c * shade[:, None], np.full(n, 0.72), metal, 0.0006 * grain + 0.0016 * bind
    if name == 'belt' and WHO == 'boy' or name == 'clasp':
        c = np.tile(C('4a2f1f'), (n, 1)) * (0.75 + 0.45 * fbm(P * 50, 3, 5))[:, None]
        m = np.ones(n) if name == 'clasp' else ((np.hypot(y, z - 0.744) < 0.0205) & (x > 0.094)).astype(float)
        c = toward(c, C('8a6d3e') * 0.95, m)
        return c * shade[:, None], 0.68 - 0.22 * m, 0.85 * m, 0.0004 * fbm(P * 90, 2, 6)
    if name == 'band':
        th = weave(P, 0.0042)
        c = np.tile(RED, (n, 1)) * (0.72 + 0.42 * th)[:, None]
        c = toward(c, C('6b3a2c'), 0.35 * smoothstep(0.5, 0.75, dirt))
        return c * shade[:, None], np.full(n, 0.86), metal, 0.0005 * th
    # Wool, and the leggings' coarse linen.
    size = {'gown': 0.0085, 'skirt': 0.0085, 'shawl': 0.0125, 'cloak': 0.0095, 'fall': 0.0095, 'hood': 0.0095, 'belt': 0.008}.get(name, 0.0075)
    th = weave(P, size)
    base = WOOL if name in ('gown', 'skirt') else OVER if name in ('shawl', 'cloak', 'fall', 'hood') else C('6f6148') if name == 'belt' else {'boy': C('4b3c2e'), 'girl': C('453f3a')}[WHO]
    c = np.tile(base, (n, 1)) * (0.76 + 0.24 * th + 0.24 * (fbm(P * 20, 3, 4) - 0.5))[:, None]
    grey = c.mean(1, keepdims=True)
    c = c + (grey * [1.16, 1.06, 0.90] - c) * (0.42 * smoothstep(0.42, 0.75, fbm(P * 4.5, 4, 14)))[:, None]   # (faded by weather)
    high = 0.0007 * th
    if name in ('gown', 'skirt'):
        # A band of another wool at the hem and the cuffs, mended places, and the collar's edge.
        hem = smoothstep(SKIRT[-1] + 0.040, SKIRT[-1] + 0.036, z)
        cuff = smoothstep(-0.034, -0.030, (np.c_[x, np.abs(y), z] - WRIST) @ ALONG) * (np.abs(y) > 0.25)
        trim = np.maximum(hem, cuff)
        c = toward(c, C('5a4630' if WHO == 'boy' else '4a3731') * (0.75 + 0.4 * th.mean()), 0.85 * trim * (0.7 + 0.3 * th))
        m, st = patches(P)
        c = toward(c, C('6b5a44' if WHO == 'boy' else '8d7a62'), 0.9 * m * (0.65 + 0.35 * weave(P + 0.3, 0.006)))
        c = toward(c, C('d2c3a2'), 0.8 * st)
        high = high + 0.0012 * m + 0.0008 * st
    if name == 'shawl':
        # Two darker stripes along its edge, and the fringe.
        edge = z - (0.862 - 0.125 * smoothstep(0.03, -0.02, x) * np.clip(1 - np.abs(y) / 0.125, 0, 1) - 0.050 * smoothstep(-0.02, 0.03, x) * np.clip(1 - np.abs(y + 0.010) / 0.085, 0, 1))
        for e, w in ((0.030, 0.0050), (0.044, 0.0025)):
            c = toward(c, C('5d4a3a'), 0.75 * smoothstep(w + 0.0015, w, np.abs(edge - e)))
        a = np.arctan2(y, x)
        fr = smoothstep(0.016, 0.010, edge)
        c *= (1 - 0.45 * fr * (np.sin(a * 44 + 4 * vnoise(P * 20, 2)) > 0.1))[:, None]
    if name == 'fall':
        c = toward(c, C('39301f'), 0.55 * smoothstep(FALLS[-1] + 0.10, FALLS[-1], z + 0.05 * (dirt - 0.5)))
    stain = smoothstep(0.52, 0.72, fbm(P * 6.3, 4, 44))
    c = toward(c, c * [0.60, 0.54, 0.46], 0.62 * stain)
    c = toward(c, C('5d4a34') * 0.95, 0.72 * mud * (0.45 + 0.75 * fbm(P * 21, 3, 46)))
    return c * shade[:, None], np.full(n, 0.90), metal, high


# ---------------------------------------------------------------------------------------------------------------- together
def unwrap(made, order, sheet):
    """Each corner's place in its sheet: three numbers a triangle."""
    if sheet == 'body':
        return smart([made[n] for n in order])
    out = []
    for n in order:
        V, F = made[n]
        if n == 'face':
            # Rolled off him like a label, the seam behind; its rows by how far it is down his face.
            u = np.arctan2(V[:, 1], V[:, 0] + 0.012) / (2 * math.pi) + 0.5
            u = 0.5 + (u - 0.5) * (1 + 0.55 * np.cos((u - 0.5) * math.pi) ** 2) / 1.0
            v = (V[:, 2] - 0.985 - 0.28 * smoothstep(1.10, 1.06, V[:, 2]) * (V[:, 0] - 0.05)) / 0.30
            t = np.stack([u[F], np.clip(v[F], 0, 1)], -1)
            wide = np.ptp(t[..., 0], axis=1) > 0.5
            t[wide] = np.where(t[wide] * [1, 0] > [0.5, 9], t[wide] - [1, 0], t[wide])
            lo, hi = t.reshape(-1, 2).min(0), t.reshape(-1, 2).max(0)
            out.append((t - lo) / (hi - lo) * [0.70, 0.57] + [0.005, 0.425])
        elif n.startswith('eye'):
            e = mirror(EYE, 1 if n.endswith('L') else -1)
            t = (V[F][..., 1:] - e[1:]) / 0.042 + 0.5
            out.append(np.clip(t, 0, 1) * 0.125 + [0.715 + (0.14 if n.endswith('L') else 0), 0.87])
        else:
            out.append(None)
    rest = [n for n, t in zip(order, out) if t is None]
    t = smart([made[n] for n in rest])
    i = 0
    for k, n in enumerate(order):
        if out[k] is None:
            m = len(made[n][1])
            out[k] = t[i:i + m] * [0.99, 0.415] + 0.003
            i += m
    return np.concatenate(out)


def smart(parts):
    """Blender's own unwrapping of them all, laid out as smoother bodies than they are, so that the pieces are few and large."""
    V, F, off = [], [], 0
    for v, f in parts:
        E = np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]])
        M, deg = K.adjacency(len(v), E)
        for _ in range(8):
            v = v + 0.5 * ((M @ v) / deg[:, None] - v)
        V.append(v)
        F.append(f + off)
        off += len(v)
    me = K.mesh_from_arrays('flat', np.concatenate(V), np.concatenate(F))
    ob = bpy.data.objects.new('flat', me)
    bpy.context.scene.collection.objects.link(ob)
    bpy.context.view_layer.objects.active = ob
    ob.select_set(True)
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.uv.smart_project(angle_limit=math.radians(78), island_margin=0.004, area_weight=0.0, scale_to_bounds=True)
    bpy.ops.object.mode_set(mode='OBJECT')
    uv = np.zeros(len(me.loops) * 2)
    me.uv_layers.active.data.foreach_get('uv', uv)
    bpy.data.objects.remove(ob)
    return uv.reshape(-1, 3, 2)


def bake(pieces, made, order, uv, AO, px):
    """The sheet's pictures: colour, normals, roughness and metal."""
    tri, bary = K.rasterize(uv, px)
    img = {'color': np.zeros((px, px, 3)), 'normal': np.zeros((px, px, 3)), 'roughness': np.full((px, px), 0.8), 'metallic': np.zeros((px, px))}
    cov, at = tri >= 0, 0
    for n in order:
        V, F = made[n]
        f = pieces[n][0]
        m = cov & (tri >= at) & (tri < at + len(F))
        ti, bw = tri[m] - at, bary[m].astype(float)
        if not len(ti):
            at += len(F)
            continue
        VN = K.vertex_normals(V, F)
        P = (V[F[ti]] * bw[:, :, None]).sum(1)
        flat = nrm((VN[F[ti]] * bw[:, :, None]).sum(1))
        ao = (AO[n][F[ti]] * bw).sum(1)
        if pieces[n][2] is None:
            Q = P
            cx, rx, ry = at_height(CLOAK if n == 'fall' else TUNIC if WHO == 'boy' else DRESS, P[:, 2])
            fine = facing(f, np.arctan2(P[:, 1], P[:, 0] - cx) % (2 * math.pi), P[:, 2])
            fine = fine * np.sign((fine * flat).sum(1, keepdims=True) + 1e-9)
        else:
            Q = in_blocks(lambda p: onto(f, p, 2, 0.006), P)
            fine = nrm(in_blocks(lambda p: gradient(f, p, 0.0007), Q) + 1e-9)
        fine = np.where((fine * flat).sum(1, keepdims=True) > 0.25, fine, flat)
        c, rough, metal, high = paint(n, Q, fine, ao)
        e = 0.0008
        slope = np.stack([(paint_height(n, Q + o * e, fine, ao) - high) / e for o in np.eye(3)], 1)
        fine = nrm(fine - 1.0 * (slope - (slope * fine).sum(1, keepdims=True) * fine))
        # Into the picture's own axes: its right, its up, and out of the skin.
        t = uv[at:at + len(F)]
        a, b = V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]]
        p, q = t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]
        det = p[:, 0] * q[:, 1] - p[:, 1] * q[:, 0]
        det = np.where(np.abs(det) < 1e-12, 1e-12, det)[:, None]
        T, B = (a * q[:, 1:] - b * p[:, 1:]) / det, (b * p[:, :1] - a * q[:, :1]) / det
        T, B = T[ti], B[ti]
        T = nrm(T - (T * flat).sum(1, keepdims=True) * flat)
        B = nrm(B - (B * flat).sum(1, keepdims=True) * flat)
        img['color'][m], img['roughness'][m], img['metallic'][m] = np.clip(c, 0, 1), rough, metal
        img['normal'][m] = np.stack([(fine * T).sum(1), (fine * B).sum(1), np.maximum((fine * flat).sum(1), 0.2)], 1)
        at += len(F)
        log('painted', n, m.sum())
    img['normal'] = nrm(img['normal'] + [0, 0, 1e-6]) * 0.5 + 0.5
    iy, ix = ndimage.distance_transform_edt(~cov, return_distances=False, return_indices=True)
    return {k: v[iy, ix] for k, v in img.items()}


def paint_height(n, P, N, AO):
    return paint(n, P, N, AO)[3]


def main():
    K.reset_scene()
    os.makedirs(OUT, exist_ok=True)
    clay = 'clay' in sys.argv
    pieces = solids()
    made = {n: mesh(n, p) for n, p in pieces.items()}
    # What lies well within another solid is never seen: the skull under the hair, the gown's shoulders under the shawl.
    for n, covers in (('face', ('hair', 'hood')), ('gown', ('shawl', 'cloak')), ('hair', ('face',)), ('eyeL', ('face',)), ('eyeR', ('face',))):
        V, F = made[n]
        gone = np.zeros(len(F), bool)
        for c in covers:
            if c in pieces:
                deep = pieces[c][0](V) < (-0.0055 if n in ('gown', 'face') else -0.004)
                if n == 'face' and c == 'hair':
                    deep &= V[:, 0] < 0.075
                gone |= deep[F].all(1)
        F = F[~gone]
        kept, back = np.unique(F, return_inverse=True)
        made[n] = V[kept], back.reshape(-1, 3)
    for n, (V, F) in made.items():                  # (no triangle twice: Blender would drop one, and the count be out)
        F = F[(F[:, 0] != F[:, 1]) & (F[:, 1] != F[:, 2]) & (F[:, 2] != F[:, 0])]
        made[n] = V, F[np.sort(np.unique(np.sort(F, 1), axis=0, return_index=True)[1])]
    log('%d triangles' % sum(len(f) for _, f in made.values()))
    every = [n for n in made]
    VV, FF = np.concatenate([made[n][0] for n in every]), np.concatenate([made[n][1] + o for n, o in zip(every, np.cumsum([0] + [len(made[n][0]) for n in every]))])
    ao = K.vertex_ao(VV, K.vertex_normals(VV, FF), FF, extra_ground=False, rays=12 if clay else 40, maxd=0.16)
    ao = np.where(ao < 0.08, 0.5, ao)
    AO, i = {}, 0
    for n in every:
        V, F = made[n]
        M, deg = K.adjacency(len(V), np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]))
        a = ao[i:i + len(V)]
        for _ in range(2):
            a = 0.5 * a + 0.5 * (M @ a) / deg
        AO[n] = a
        i += len(V)
    ad = bpy.data.armatures.new('twin_rig')
    arm = bpy.data.objects.new('twin_rig', ad)
    bpy.context.scene.collection.objects.link(arm)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='EDIT')
    for n, h, t, up in bones():
        b = ad.edit_bones.new(PRE + n)
        b.head, b.tail = Vector(h), Vector(t)
        if up:
            b.parent = ad.edit_bones[PRE + up]
    bpy.ops.object.mode_set(mode='OBJECT')
    for sheet in ('head', 'body'):
        order = [n for n in every if pieces[n][4] == sheet]
        uv = unwrap(made, order, sheet)
        V, F, hold, off = [], [], {}, 0
        for n in order:
            v, f = made[n]
            names, w = weights(n, v, f, pieces[n][5])
            w = np.where(w < 0.02, 0, w)
            w = w / w.sum(1, keepdims=True)
            for k, b in enumerate(names):
                hold.setdefault(b, []).extend((off + i, w[i, k]) for i in np.flatnonzero(w[:, k]))
            V.append(v)
            F.append(f + off)
            off += len(v)
        me = K.mesh_from_arrays(sheet, np.concatenate(V), np.concatenate(F))
        layer = me.uv_layers.new(name='uv')
        layer.data.foreach_set('uv', uv.reshape(-1))
        ob = bpy.data.objects.new(sheet, me)
        bpy.context.scene.collection.objects.link(ob)
        ob.parent = arm
        ob.modifiers.new('rig', 'ARMATURE').object = arm
        for b, _, _, _ in bones():
            if b in hold:
                g = ob.vertex_groups.new(name=PRE + b)
                for i, x in hold[b]:
                    g.add([int(i)], float(x), 'REPLACE')
        mat = bpy.data.materials.new(sheet)
        mat.use_nodes = True
        nt, bsdf = mat.node_tree, mat.node_tree.nodes['Principled BSDF']
        if clay:
            bsdf.inputs['Base Color'].default_value = (0.42, 0.36, 0.30, 1)
        else:
            pics = bake(pieces, made, order, uv, AO, 2048)
            folder = os.path.join(OUT, '%s_%s' % (WHO, sheet))
            os.makedirs(folder, exist_ok=True)
            for k, a in pics.items():
                path = os.path.join(folder, {'color': 'color', 'normal': 'made_Normal', 'roughness': 'made_roughness', 'metallic': 'made_metallic'}[k] + '.png')
                Image.fromarray(np.round(np.clip(a, 0, 1) * 255).astype(np.uint8)).save(path)
                im = bpy.data.images.load(path)
                tx = nt.nodes.new('ShaderNodeTexImage')
                tx.image = im
                if k == 'color':
                    nt.links.new(tx.outputs['Color'], bsdf.inputs['Base Color'])
                elif k == 'normal':
                    im.colorspace_settings.name = 'Non-Color'
                    nm = nt.nodes.new('ShaderNodeNormalMap')
                    nt.links.new(tx.outputs['Color'], nm.inputs['Color'])
                    nt.links.new(nm.outputs['Normal'], bsdf.inputs['Normal'])
                else:
                    im.colorspace_settings.name = 'Non-Color'
                    nt.links.new(tx.outputs['Color'], bsdf.inputs['Roughness' if k == 'roughness' else 'Metallic'])
        me.materials.append(mat)
    if not clay:
        bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, 'twin_%s.blend' % WHO), compress=True)
    cam, sun, rim = K.setup_render((520, 760), 16)
    bpy.context.scene.render.threads = 3
    views = [('front', 0, 6, VV), ('quarter', -40, 10, VV), ('side', 90, 6, VV), ('back', 180, 10, VV), ('face', 0, 0, VV[VV[:, 2] > 1.0]), ('face34', -38, 4, VV[VV[:, 2] > 1.0])]
    shots = []
    for nm, az, el, pts in views:
        path = os.path.join(OUT, '_%s_%s.png' % (WHO, nm))
        K.render_view(path, pts[::3], az, el, cam, sun, rim)
        shots.append(Image.open(path).convert('RGB'))
    page = Image.new('RGB', (520 * len(shots), 760))
    for i, s in enumerate(shots):
        page.paste(s, (520 * i, 0))
    page.save(os.path.join(OUT, '_%s.png' % WHO))


if __name__ == '__main__':
    main()
