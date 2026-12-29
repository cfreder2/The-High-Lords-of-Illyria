"""The bear (tools/models/creatures/bear.py builds it): a beast on four legs, its movements worked out by rule, for export3d.py.

As the spider's (spider3d.py), its clips are sums, not keys: the trunk moves and bends, and each leg is turned at its hip and
bent at its knee so that its paw is where it should be. It ambles as a bear does, the legs of a side nearly together; it gallops;
it strikes standing up on its hind legs, with one paw and its teeth.
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy  # noqa: E402
import numpy as np  # noqa: E402
from mathutils import Matrix, Vector  # noqa: E402

from spider3d import bump, ease, turn  # noqa: E402

BLEND = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'out', 'models-lab', 'creatures', 'v2', 'bear.blend')
SCALE, ATTACK = 1.12, 0.95                      # of the model as built (1.4 m at the hump); its blow, seconds
TRUNK = ('Hips', 'Spine', 'Spine1', 'Spine2', 'Neck', 'Head')
two = 2 * math.pi


def scene(work, top):
    import export3d as E
    bpy.ops.wm.open_mainfile(filepath=os.environ.get('BEAR_BLEND') or BLEND)
    s = bpy.context.scene
    arm = next(o for o in s.objects if o.type == 'ARMATURE')
    body = next(o for o in s.objects if o.type == 'MESH' and o.parent == arm)
    for pb in arm.pose.bones:
        pb.matrix_basis = Matrix()
    arm.location = (0, 0, 0)
    arm.scale = (SCALE,) * 3
    bpy.context.view_layer.update()
    W, bones = arm.matrix_world.copy(), arm.data.bones
    head = {b.name: W @ b.head_local for b in bones}
    tail = {b.name: W @ b.tail_local for b in bones}
    legs = []
    for side, y in (('Left', 1), ('Right', -1)):
        for end in ('Front', 'Hind'):
            n = side + end
            legs.append({'bones': (n + 'Upper', n + 'Lower', n + 'Paw'), 'hip': head[n + 'Upper'], 'joint': head[n + 'Lower'], 'foot': head[n + 'Paw'],
                         'side': y, 'fore': end == 'Front', 'by': 'Spine2' if end == 'Front' else 'Hips'})
    arm['carve'] = {'Head': 1, 'LeftFrontUpper': 2, 'LeftFrontLower': 3, 'RightFrontUpper': 4, 'RightFrontLower': 5,
                    'LeftHindUpper': 6, 'LeftHindLower': 7, 'RightHindUpper': 8, 'RightHindLower': 9}
    model = E.Model([E.Part(body, arm, team=False)])
    order = [n for _, n in model.bones]

    def leg_turns(l, T, foot, flat):
        """The three matrices of a leg whose hip T carries, whose ankle stands at `foot`, its paw turned `flat` (degrees, toes down) from as it stands."""
        hip, side = T @ l['hip'], (T.to_3x3() @ Vector((0, -1, 0))).normalized()      # (about -y, a turn lifts what points forward)
        fwd = (T.to_3x3() @ Vector((1, 0, 0))).normalized()
        up = side.cross(fwd) * 1.0
        if up.z < 0 and T.to_3x3().col[2].z > 0:
            up = -up
        a0, b0 = l['joint'] - l['hip'], l['foot'] - l['joint']
        A, B = math.hypot(a0.x, a0.z), math.hypot(b0.x, b0.z)
        d = foot - hip
        tx, tz, ty = d.dot(fwd), d.dot(up), d.dot(-side)
        D = min(max(math.hypot(tx, tz), abs(A - B) + 0.01), 0.999 * (A + B))
        base = math.atan2(tz, tx)
        gap = math.acos(max(-1, min(1, (A * A + D * D - B * B) / (2 * A * D))))
        a1 = base + (-gap if l['fore'] else gap)        # the elbow bends back, the knee forward
        k = (A * math.cos(a1), A * math.sin(a1))
        b1 = math.atan2(D * math.sin(base) - k[1], D * math.cos(base) - k[0])
        a, b = a1 - math.atan2(a0.z, a0.x), b1 - math.atan2(b0.z, b0.x)
        R = T.to_3x3().normalized().to_4x4()
        out = math.atan2(ty - (l['foot'].y - l['hip'].y), max(0.2, D))
        sway = Matrix.Rotation(out, 4, fwd)
        N = Vector((0, -1, 0))
        upper = Matrix.Translation(hip) @ sway @ R @ Matrix.Rotation(a, 4, N) @ Matrix.Translation(-l['hip'])
        knee = upper @ l['joint']
        lower = Matrix.Translation(knee) @ sway @ R @ Matrix.Rotation(b, 4, N) @ Matrix.Translation(-l['joint'])
        ankle = lower @ l['foot']
        yaw = Matrix.Rotation(math.atan2(fwd.y, fwd.x), 4, 'Z') if abs(fwd.z) < 0.9 else Matrix()
        paw = Matrix.Translation(ankle) @ yaw @ Matrix.Rotation(math.radians(flat), 4, 'Y') @ Matrix.Translation(-l['foot'])
        return upper, lower, paw

    def pose(T, bends=None, foot=None, jaw=0.0, flat=None, loose=False):
        """T: the hips' move; bends: {bone: (pitch down, turn left, roll)} degrees, each on top of those before it; foot(leg, where its ankle would be
        were it stuck to the trunk) -> where it is, in the world; flat(leg): its paw's pitch; loose: the paws go with the legs."""
        bends, M, at = bends or {}, {}, T
        for n in TRUNK:
            p, t, r = bends.get(n, (0, 0, 0))
            at = at @ turn('Z', t, head[n]) @ turn('Y', p, head[n]) @ turn('X', r, head[n])
            M[n] = at
        M['Jaw'] = M['Head'] @ turn('Y', jaw, head['Jaw'])
        p, t, r = bends.get('Tail', (0, 0, 0))
        M['Tail'] = M['Hips'] @ turn('Z', t, head['Tail']) @ turn('Y', p, head['Tail'])
        for l in legs:
            C = M[l['by']]
            where = foot(l, C @ l['foot']) if foot else l['foot']
            u, lo, paw = leg_turns(l, C, where, flat(l) if flat else 0.0)
            if loose:
                paw = lo
            for n, m in zip(l['bones'], (u, lo, paw)):
                M[n] = m
        return np.array([np.array(M[n])[:3] for n in order])

    hips = head['Hips']
    middle = Vector((0.0, 0.0, hips.z))
    rump = Vector((tail['LeftHindPaw'].x - 0.1, 0, 0))

    def stride(u, l, half, duty, lift, begins):
        q = (u + begins) % 1.0
        if q < duty:
            return Vector((half * (1 - 2 * q / duty), 0, 0)), 0.0, 1.0
        w = (q - duty) / (1 - duty)
        return Vector((half * (2 * ease(w) - 1), 0, lift * math.sin(math.pi * w))), 38 * math.sin(math.pi * min(1, w * 1.25)) * (1 - 0.6 * w), 0.0

    def walk(u):
        # The legs of a side go nearly together, hind a little before fore: its whole weight rolls from side to side.
        roll = math.sin(two * u)
        T = Matrix.Translation((0, 0.035 * roll, -0.03 + 0.014 * math.cos(two * 2 * u))) @ turn('X', -2.6 * roll, middle) @ turn('Z', 2.0 * math.cos(two * u), middle)
        bends = {'Spine1': (0, -2.2 * math.cos(two * u), 1.2 * roll), 'Spine2': (1.5 * math.sin(two * 2 * u), -2.4 * math.cos(two * u), 1.6 * roll),
                 'Neck': (5 + 2.0 * math.sin(two * 2 * u + 0.6), 3 * math.cos(two * u), 0), 'Head': (2 + 2.0 * math.sin(two * 2 * u + 1.1), 3 * math.cos(two * u + 0.5), -2 * roll),
                 'Tail': (0, 6 * roll, 0)}
        step = {}
        for l in legs:
            begins = (0.0 if l['side'] > 0 else 0.5) + (0.0 if not l['fore'] else -0.20)
            step[l['bones'][0]] = stride(u, l, 0.46, 0.54, 0.14, begins)
        return pose(T, bends, lambda l, c: l['foot'] + step[l['bones'][0]][0], 3, lambda l: step[l['bones'][0]][1])

    def run(u):
        # A gallop: the hind pair thrown forward past the fore, then the fore reaching while the back stretches.
        reach = math.cos(two * u)                 # 1 stretched out, -1 gathered
        T = Matrix.Translation((0, 0, 0.02 + 0.075 * math.sin(two * u + 0.9))) @ turn('Y', 8.0 * math.sin(two * u + 0.2), middle)
        bends = {'Spine': (5 * reach - 2, 0, 0), 'Spine1': (-6 * reach, 0, 0), 'Spine2': (-6 * reach, 0, 0), 'Neck': (-4 * math.sin(two * u + 0.2) + 4, 0, 0),
                 'Head': (-5 * math.sin(two * u + 0.2) + 2, 0, 0), 'Tail': (-14, 0, 0)}
        step = {}
        for l in legs:
            begins = (0.56 if l['fore'] else 0.06) + (0.09 if l['side'] > 0 else 0.0)
            step[l['bones'][0]] = stride(u, l, 0.52, 0.34, 0.26, begins)
        return pose(T, bends, lambda l, c: l['foot'] + step[l['bones'][0]][0], 10 + 5 * math.sin(two * u), lambda l: 1.2 * step[l['bones'][0]][1])

    def idle(u):
        b = math.sin(two * u)
        look, sniff = bump(u, 0.62, 0.20), bump(u, 0.24, 0.18)
        T = Matrix.Translation((0, 0.02 * math.sin(two * u + 1), -0.025 + 0.008 * b))
        bends = {'Spine1': (0.8 * b, 0, 0), 'Spine2': (0.8 * b, 5 * look, 0), 'Neck': (4 + 11 * sniff - 9 * look, 20 * look - 6 * sniff, 0),
                 'Head': (4 + 7 * sniff + 2.5 * math.sin(two * 5 * u) * sniff - 5 * look, 20 * look - 6 * sniff, 5 * look), 'Tail': (0, 5 * math.sin(two * 2 * u), 0)}
        return pose(T, bends, None, 2 + 4 * look)

    def upright(a, fwd=0.0):
        """It stands up by so much (0..1) on its hind legs: the move of its hips."""
        return Matrix.Translation((-0.06 * a + fwd, 0, 0.02 * a)) @ turn('Y', -58 * a, Vector((rump.x + 0.05, 0, hips.z * 0.80)))

    def attack(u):
        up = ease(u / 0.30) * (1 - ease((u - 0.52) / 0.30))
        cock = bump(u, 0.30, 0.22)
        blow = ease((u - 0.36) / 0.14) * (1 - ease((u - 0.62) / 0.30))
        T = upright(0.80 * up, 0.30 * blow + 0.10 * up * (1 - blow))
        bends = {'Spine1': (-3 * up + 9 * blow, 14 * blow - 9 * cock, 0), 'Spine2': (-5 * up + 12 * blow, 18 * blow - 12 * cock, 0),
                 'Neck': (22 * up, -14 * blow + 8 * cock, 0), 'Head': (22 * up - 8 * blow, -12 * blow + 8 * cock, 0)}

        def foot(l, c):
            if not l['fore']:
                return l['foot'] + Vector((0.12 * blow * (l['side'] < 0), 0, 0))
            free = l['foot'].lerp(c, min(1.0, 1.6 * up))
            if l['side'] < 0:                    # the right paw: drawn back and high, then across and down
                return free + Vector((-0.10 * cock + 0.58 * blow, -0.30 * cock + 0.32 * blow, 0.62 * cock + 0.10 * blow))
            return free + Vector((0.16 * up, 0.04 * up, 0.16 * up))
        return pose(T, bends, foot, 34 * max(cock, blow), lambda l: (-46 * cock + 24 * blow if l['side'] < 0 else -12 * up) if l['fore'] else 0.0)

    def flinch(u):
        a = math.sin(math.pi * u) ** 1.2
        T = Matrix.Translation((-0.14 * a, 0, -0.07 * a)) @ turn('Y', -5 * a, middle)
        return pose(T, {'Spine2': (0, 9 * a, 5 * a), 'Neck': (-9 * a, 20 * a, 0), 'Head': (-7 * a, 22 * a, 9 * a)}, None, 24 * a)

    def rear(u):
        a = ease(min(1, u / 0.22)) * ease(min(1, (1 - u) / 0.22))
        w = math.sin(two * 3 * u)
        T = upright(a)
        bends = {'Spine1': (-4 * a, 3 * w * a, 0), 'Spine2': (-4 * a, 4 * w * a, 0), 'Neck': (16 * a, 5 * w * a, 0), 'Head': (12 * a + 4 * w * a, 7 * w * a, 0)}

        def foot(l, c):
            if not l['fore']:
                return l['foot']
            return l['foot'].lerp(c, min(1.0, 1.5 * a)) + Vector((0.26, 0.03 * l['side'], 0.20 + 0.10 * w * l['side'])) * a
        return pose(T, bends, foot, (26 + 8 * w) * a, lambda l: -30 * a if l['fore'] else 0.0)

    def dead(roll, how):
        """Struck, it sags at the knees, goes over on its side (roll: which) or down on its chest, and its legs lie as they fall."""
        thick = 0.36 * SCALE

        def fn(u):
            hit = bump(u, 0.10, 0.10)
            sag = ease((u - 0.08) / 0.30)
            over = ease((u - 0.26) / 0.34)
            still = 1 - ease((u - 0.70) / 0.25)
            s = 1 if roll > 0 else -1
            if roll:
                down = -0.30 * hips.z * sag - (0.70 * hips.z - thick) * over + 0.05 * math.sin(math.pi * ease((u - 0.58) / 0.16))
                T = Matrix.Translation((0.10 * sag * (how == 'fore') - 0.10 * hit, -0.42 * s * over, down)) @ turn('X', (roll - 4 * s) * over, middle)
                bends = {'Spine2': (6 * hit, 0, 4 * s * over), 'Neck': (-16 * hit + 10 * over, 8 * s * over, 0), 'Head': (-12 * hit + 8 * over, -6 * s * over, 6 * s * over)}

                def foot(l, c):
                    tw = 0.03 * math.sin(two * 6 * u + l['side']) * still * over
                    drawn = c + (T.to_3x3() @ Vector((0.10 if l['fore'] else -0.02, 0.0, 0.14)))
                    p = l['foot'].lerp(drawn, ease((u - 0.24) / 0.30)) + Vector((tw, 0, tw))
                    return Vector((p.x, p.y, max(p.z, 0.10)))
                return pose(T, bends, foot, 20 * hit + 10 * over, loose=u > 0.42)
            # Down on its chest where it stood, the fore legs gone from under it, its chin on the ground.
            T = Matrix.Translation((0.16 * over - 0.08 * hit, 0, -(hips.z - 0.44 * SCALE) * (0.5 * sag + 0.5 * over))) @ turn('Y', 5 * sag * (1 - over), middle) @ turn('X', 5 * over, middle)
            bends = {'Spine2': (4 * over, 5 * over, 0), 'Neck': (-12 * hit + 8 * over, 9 * over, 0), 'Head': (-10 * hit - 6 * over, 9 * over, 8 * over)}

            def foot(l, c):
                go = Vector((0.34, 0.13 * l['side'], 0)) if l['fore'] else Vector((-0.16, 0.20 * l['side'], 0))
                return l['foot'] + go * ease((u - 0.12) / 0.4)
            return pose(T, bends, foot, 18 * hit + 6 * over)
        return fn

    def burn(u):
        v = max(0.0, (u - 0.46) / 0.54)
        if v > 0:
            return dead(86, 'back')(0.12 + 0.88 * v)
        shake = math.sin(two * 8 * u) * ease(u / 0.06)
        T = Matrix.Translation((0, 0.05 * shake, 0.03 * abs(shake))) @ turn('Z', 8 * shake, middle) @ turn('Y', -7 * abs(math.sin(two * 3 * u)), middle)
        return pose(T, {'Spine2': (0, 11 * shake, 6 * shake), 'Neck': (-10, 16 * shake, 0), 'Head': (-12, 18 * shake, 12 * shake)},
                    lambda l, c: l['foot'] + Vector((0, 0, max(0.0, 0.16 * math.sin(two * 6 * u + 1.7 * l['side'] + 2.4 * l['fore'])))), 30)

    plan = [('idle', 4.0, True, 0.0, idle), ('walk', 0.68, True, 0.92 / 0.54, walk), ('run', 0.48, True, 1.04 / 0.34, run),
            ('attack', ATTACK, False, 0.0, attack, 0.48 * ATTACK), ('flinch', 0.45, False, 0.0, flinch), ('die_back', 1.7, False, 0.0, dead(86, 'back')),
            ('die_front', 1.7, False, 0.0, dead(-86, 'fore')), ('die_crumple', 1.6, False, 0.0, dead(0, 'flat')), ('die_burn', 2.6, False, 0.0, burn),
            ('celebrate', 2.4, True, 0.0, rear)]
    baked, clips = [], []
    for name, seconds, loop, stride_m, fn, *lands in plan:
        n, first = round(seconds * E.RATE), len(baked)
        baked += [fn(i / n) for i in range(n if loop else n + 1)]
        clips.append((name, first, len(baked) - first, seconds, loop, stride_m, *lands))
    height = max((body.matrix_world @ v.co).z for v in body.data.vertices)
    return work, model, baked, clips, height
