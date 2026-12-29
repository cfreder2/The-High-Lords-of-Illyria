"""The ghost (tools/models/creatures/ghost.py builds her): her movements worked out by rule, for export3d.py. She never touches the
ground: she drifts, her hair and the shroud's tail trailing after in a slow wave; she strikes with both hands; and her end is to be
drawn up thin and fall as an empty cloth.
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy  # noqa: E402
import numpy as np  # noqa: E402
from mathutils import Matrix, Vector  # noqa: E402

from spider3d import bump, ease, turn  # noqa: E402

BLEND = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'out', 'models-lab', 'ghost', 'v1', 'ghost.blend')
ATTACK = 0.80
two = 2 * math.pi


def scene(work, top):
    import export3d as E
    bpy.ops.wm.open_mainfile(filepath=os.environ.get('GHOST_BLEND') or BLEND)
    s = bpy.context.scene
    arm = next(o for o in s.objects if o.type == 'ARMATURE')
    body = next(o for o in s.objects if o.type == 'MESH' and o.parent == arm)
    bones = {b.name: b for b in arm.data.bones}
    head = {n: b.head_local.copy() for n, b in bones.items()}
    arm['carve'] = {'Head': 1, 'LeftArm': 2, 'LeftForeArm': 3, 'RightArm': 4, 'RightForeArm': 5}
    model = E.Model([E.Part(body, arm, team=False)])
    order = [n for _, n in model.bones]
    parent = {n: b.parent.name if b.parent else None for n, b in bones.items()}
    names = [b.name for b in arm.data.bones]                  # (parents before children)

    def pose(T, bends):
        """T: her hips' move; bends: {bone: (pitch down, turn left, roll)} degrees, each on top of its parent's."""
        M = {}
        for n in names:
            p, t, r = bends.get(n, (0, 0, 0))
            M[n] = (M[parent[n]] if parent[n] else T) @ turn('Z', t, head[n]) @ turn('Y', p, head[n]) @ turn('X', r, head[n])
        return np.array([np.array(M[n])[:3] for n in order])

    def trail(u, back, wide, beat=1):
        """Hair and shroud: a wave that runs down them, `back` degrees blown behind."""
        w = lambda ph: math.sin(two * beat * u - ph)
        return {'Hair': (-0.10 * back + 5 * w(0.6), 7 * w(1.2), 0), 'HairTip': (-0.10 * back + 9 * w(1.7), 11 * w(2.4), 0),
                'Shroud': (0.35 * back + 2.5 * w(0.8), 0, wide * w(0.3)), 'Shroud1': (0.40 * back + 4 * w(1.7), 0, 1.5 * wide * w(1.3)), 'Shroud2': (0.45 * back + 6 * w(2.6), 0, 2 * wide * w(2.4))}

    def arms(l, r, u=0.0, stir=3.0):
        """Each arm (pitch: down; out: away from her), the elbow's bend and the hand's droop."""
        out = {}
        for n, (p, away, elbow, hand), sg, ph in (('Left', l, 1, 0.0), ('Right', r, -1, 1.9)):
            w = math.sin(two * u + ph)
            out[n + 'Arm'] = (p + stir * w, sg * away, 0)
            out[n + 'ForeArm'] = (elbow + 1.3 * stir * math.sin(two * u + ph - 0.7), 0, 0)
            out[n + 'Hand'] = (hand + 2.0 * stir * math.sin(two * u + ph - 1.4), 0, 0)
        return out

    def drift(lean, back, half, reach):
        def fn(u):
            T = Matrix.Translation((0, 0.03 * math.sin(two * u), 0.10 + 0.045 * math.sin(two * u + 1))) @ turn('Y', lean, head['Hips'])
            b = {'Spine1': (0.10 * lean, 3 * math.sin(two * u), 0), 'Neck': (-0.30 * lean, 0, 0), 'Head': (-0.35 * lean, 5 * math.sin(two * u + 0.8), 5 * math.sin(two * u)), **trail(u, back, half),
                 **arms(reach, reach, u)}
            return pose(T, b)
        return fn

    def idle(u):
        T = Matrix.Translation((0.02 * math.sin(two * u), 0.03 * math.sin(two * u + 0.8), 0.08 + 0.04 * math.sin(two * 2 * u)))
        look = bump(u, 0.55, 0.28)
        b = {'Spine1': (2 * math.sin(two * u), 4 * math.sin(two * u), 0), 'Neck': (7 - 5 * look, 10 * look, 0), 'Head': (9 - 6 * look, 16 * look, 13 * look - 4), **trail(u, 5, 2.5),
             **arms((38, 0, -14, 34), (44, 0, -20, 40), u, 4)}
        return pose(T, b)

    def attack(u):
        up, down = bump(u, 0.26, 0.26), ease((u - 0.36) / 0.16) * (1 - ease((u - 0.62) / 0.38))
        T = Matrix.Translation((-0.12 * up + 0.42 * down, 0, 0.10 + 0.20 * up - 0.06 * down)) @ turn('Y', -13 * up + 30 * down, head['Hips'])
        away = 26 * up - 6 * down
        a = (12 - 92 * up + 16 * down, away, -8 - 14 * up + 6 * down, -26 * up + 30 * down)
        b = {'Spine1': (-9 * up + 9 * down, 0, 0), 'Neck': (-8 * up - 12 * down, 0, 0), 'Head': (-12 * up - 14 * down, 0, 5 * down), **trail(u, 12 + 26 * down, 2), **arms(a, a, u, 1)}
        return pose(T, b)

    def flinch(u):
        a = math.sin(math.pi * u) ** 1.2
        T = Matrix.Translation((-0.20 * a, 0, 0.10 + 0.05 * a)) @ turn('Y', -12 * a, head['Hips'])
        return pose(T, {'Spine1': (-8 * a, 14 * a, 0), 'Head': (-14 * a, 18 * a, 10 * a), **trail(u, -22 * a, 3), **arms((14 - 20 * a, 20 * a, -8, 10), (14 - 8 * a, 30 * a, -8, 10), u, 1)})

    def wail(u):
        a = ease(min(1, u / 0.25)) * ease(min(1, (1 - u) / 0.25))
        T = Matrix.Translation((0, 0, 0.10 + 0.16 * a + 0.02 * math.sin(two * 2 * u)))
        r = (10 - 74 * a, 40 * a, -10 * a, -24 * a)
        return pose(T, {'Spine1': (-10 * a, 0, 0), 'Neck': (-14 * a, 0, 0), 'Head': (-20 * a, 6 * math.sin(two * 3 * u) * a, 0), **trail(u, 8, 3, 2), **arms(r, r, u, 4)})

    def dead(side, back):
        """Drawn up thin, her head thrown back; then nothing is in the cloth, and it comes down in a heap."""
        def fn(u):
            up, fall = ease(u / 0.34), ease((u - 0.34) / 0.46)
            tall, thin = 1 + 0.24 * up * (1 - fall) - 0.955 * fall, 1 - 0.34 * up * (1 - fall) + 0.34 * fall
            lay = turn('Y', back * fall, Vector()) @ turn('Z', side * fall, Vector())
            S = Matrix.Translation((0.25 * fall * (1 if back > 0 else -1), 0, 0.10 * (1 - fall) + 0.02)) @ Matrix.Diagonal((thin, thin, tall, 1)) @ lay
            r = (12 - 80 * up + 84 * fall, 26 * up, -8, -20 * up)
            return pose(S, {'Spine1': (-9 * up, 12 * fall, 0), 'Neck': (-16 * up + 10 * fall, 0, 0), 'Head': (-24 * up + 14 * fall, 22 * fall, 0), **trail(u, 10 * up, 3), **arms(r, r, u, 1)})
        return fn

    def burn(u):
        w = math.sin(two * 6 * u) * (1 - ease((u - 0.4) / 0.2))
        if u < 0.4:
            return pose(Matrix.Translation((0, 0.05 * w, 0.14)) @ turn('Z', 14 * w, head['Hips']), {'Spine1': (-8, 10 * w, 0), 'Head': (-20, 20 * w, 0), **trail(u, 6, 6, 4), **arms((-60, 30, -20, 0), (-50, 30, -20, 0), u, 9)})
        return dead(40, 30)(0.2 + 0.8 * (u - 0.4) / 0.6)

    out = 10, 0, -6, 12
    plan = [('idle', 4.0, True, 0.0, idle), ('walk', 2.2, True, 5.06, drift(13, 26, 2.5, out)), ('run', 1.5, True, 5.4, drift(24, 44, 3, (2, 0, -4, 4))),
            ('attack', ATTACK, False, 0.0, attack, 0.5 * ATTACK), ('flinch', 0.45, False, 0.0, flinch), ('die_back', 1.5, False, 0.0, dead(-50, -28)),
            ('die_front', 1.4, False, 0.0, dead(35, 30)), ('die_crumple', 1.4, False, 0.0, dead(110, 8)), ('die_burn', 2.2, False, 0.0, burn), ('celebrate', 2.6, True, 0.0, wail)]
    baked, clips = [], []
    for name, seconds, loop, stride, fn, *lands in plan:
        n, first = round(seconds * E.RATE), len(baked)
        baked += [fn(i / n) for i in range(n if loop else n + 1)]
        clips.append((name, first, len(baked) - first, seconds, loop, stride, *lands))
    return work, model, baked, clips, 2.0
