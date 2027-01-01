"""The giant spider (Tripo's giant_spider, 66 bones): eight legs that each find their own footing, for export3d.py.

Its clips are sums, not keys: the body moves, and each leg is turned about its hip and bent at its knee so that its foot is
where it should be: planted, swung forward, raised to strike, or drawn in under a dead one.
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy  # noqa: E402
import numpy as np  # noqa: E402
from mathutils import Matrix, Vector  # noqa: E402

LONG, ATTACK, HEIGHT = 2.49, 0.60, 1.30        # metres foot to foot along it; its blow; its height


def ease(x):
    x = min(1.0, max(0.0, x))
    return x * x * (3 - 2 * x)


def bump(u, at, wide):
    return ease(1.0 - abs(u - at) / wide)


def turn(axis, deg, about=Vector()):
    return Matrix.Translation(about) @ Matrix.Rotation(math.radians(deg), 4, axis) @ Matrix.Translation(-about)


def scene(work, top):
    import export3d as E
    bpy.ops.wm.open_mainfile(filepath=os.path.join(top, 'models', 'giant_spider.blend'))
    s = bpy.context.scene
    arm = next(o for o in s.objects if o.type == 'ARMATURE')
    body = next(o for o in s.objects if o.type == 'MESH' and o.parent == arm)
    root = bpy.data.objects['rig_root']
    for pb in arm.pose.bones:
        pb.matrix_basis = Matrix()
    root.matrix_world = Matrix()
    bpy.context.view_layer.update()

    def points():
        co = np.empty(len(body.data.vertices) * 3)
        body.data.vertices.foreach_get('co', co)
        W = np.array(body.matrix_world)
        return co.reshape(-1, 3) @ W[:3, :3].T + W[:3, 3]
    # (Its head is toward +x as Tripo made it. Turned a quarter round, as it once was here, it went sideways.)
    face = Matrix()
    root.matrix_world = face
    bpy.context.view_layer.update()
    p = points()
    k = LONG / np.ptp(p[:, 0])
    root.matrix_world = Matrix.Translation((-k * (p[:, 0].max() + p[:, 0].min()) / 2, -k * (p[:, 1].max() + p[:, 1].min()) / 2, -k * p[:, 2].min())) @ Matrix.Scale(k, 4) @ face
    bpy.context.view_layer.update()
    W, bones = arm.matrix_world.copy(), arm.data.bones
    head = {b.name: W @ b.head_local for b in bones}
    tail = {b.name: W @ b.tail_local for b in bones}
    legs = []
    for b in bones:
        if b.children or tail[b.name].z > 0.12 * LONG:
            continue
        chain = [b]
        while chain[0].parent and len(chain[0].parent.children) == 1:
            chain.insert(0, chain[0].parent)
        if math.hypot(tail[b.name].x, tail[b.name].y) < 0.25 * LONG:
            continue
        chain = [c.name for c in chain]
        if len(chain) > 7:
            chain = chain[-7:]
        knee = max(range(1, len(chain) - 1), key=lambda i: head[chain[i]].z)
        foot = tail[chain[-1]].copy()
        if foot.z < 0:                         # (Tripo's last bones run on through the ground)
            h = head[chain[-1]]
            foot = h + (foot - h) * (h.z / (h.z - foot.z))
        legs.append({'bones': chain, 'knee': knee, 'hip': head[chain[0]], 'joint': head[chain[knee]], 'foot': foot, 'side': 1 if foot.y > 0 else -1})
    if len(legs) != 8:
        raise SystemExit('%d legs found' % len(legs))
    for side in (1, -1):
        mine = sorted([l for l in legs if l['side'] == side], key=lambda l: -l['foot'].x)
        for i, l in enumerate(mine):
            l['n'] = i
            l['set'] = (i + (side < 0)) % 2     # two sets of four, moved by turns
    trunk = {n for l in legs for n in l['bones']}
    # Its parts: the front pair and the next are its arms, the rest its legs (carve.py).
    says = {}
    for l in legs:
        first = {(1, 0): 2, (-1, 0): 4, (1, 1): 15, (-1, 1): 17, (1, 2): 19, (-1, 2): 21, (1, 3): 6, (-1, 3): 8}[l['side'], l['n']]
        says[l['bones'][0]], says[l['bones'][l['knee']]] = first, first + 1
    fangs = [b.name for b in bones if b.name not in trunk and not b.children and tail[b.name].x > 0]
    arm['carve'] = says
    model = E.Model([E.Part(body, arm, team=True)])
    order = [n for _, n in model.bones]
    # (The whole of its body is one bone, which no cut can part: its fore part goes as its head, the fangs with it.)
    middle = Vector((0, 0, head['tripo::0_Left_Limb_0'].z))
    of = {n: (l, l['bones'].index(n) >= l['knee']) for l in legs for n in l['bones']}

    def leg_turns(l, T, foot):
        """The two matrices of a leg whose hip T carries and whose foot stands at `foot`."""
        hip = T @ l['hip']
        flat = lambda v: Vector((v.x, v.y, 0))
        out0, out1 = flat(l['foot'] - l['hip']), flat(foot - hip)
        way0 = math.atan2(out0.y, out0.x)
        way1 = math.atan2(out1.y, out1.x) if out1.length > 0.05 else way0
        a0 = l['joint'] - l['hip']
        r0 = Vector((math.cos(way0), math.sin(way0), 0))
        kx, kz = a0.dot(r0), a0.z
        fx, fz = out0.length, l['foot'].z - l['hip'].z
        A, B = math.hypot(kx, kz), math.hypot(fx - kx, fz - kz)
        tx, tz = out1.length, foot.z - hip.z
        D = min(max(math.hypot(tx, tz), abs(A - B) + 0.01), 0.999 * (A + B))
        base = math.atan2(tz, tx)
        up = math.acos(max(-1, min(1, (A * A + D * D - B * B) / (2 * A * D))))
        a1 = base + up
        k1 = (A * math.cos(a1), A * math.sin(a1))
        b1 = math.atan2(D * math.sin(base) - k1[1], D * math.cos(base) - k1[0])
        a, b = a1 - math.atan2(kz, kx), b1 - math.atan2(fz - kz, fx - kx)
        side = Vector((math.sin(way0), -math.cos(way0), 0))     # about it, up is positive
        spin = Matrix.Rotation(way1 - way0, 4, 'Z')
        upper = Matrix.Translation(hip) @ spin @ Matrix.Rotation(a, 4, side) @ Matrix.Translation(-l['hip'])
        knee = upper @ l['joint']
        lower = Matrix.Translation(knee) @ spin @ Matrix.Rotation(b, 4, side) @ Matrix.Translation(-l['joint'])
        return upper, lower

    def pose(T, foot, bite=0.0):
        """T: the body's move; foot(leg) -> where its foot is, in the world; bite: the fangs' (degrees)."""
        T2 = {id(l): leg_turns(l, T, foot(l)) for l in legs}
        rows = []
        for n in order:
            if n in of:
                l, below = of[n]
                rows.append(T2[id(l)][1 if below else 0])
            elif n in fangs and bite:
                rows.append(T @ turn('Y', bite, head[n]))
            else:
                rows.append(T)
        return np.array([np.array(m)[:3] for m in rows])

    two = 2 * math.pi

    def gait(half, duty, lift, bob, sway):
        def fn(u):
            T = Matrix.Translation((0, 0, bob * math.cos(two * 2 * u))) @ turn('Z', sway * math.sin(two * u), middle) @ turn('X', 0.6 * sway * math.cos(two * u), middle)

            def foot(l):
                q = (u + 0.5 * l['set'] + 0.04 * l['n']) % 1.0
                if q < duty:
                    return l['foot'] + Vector((half * (1 - 2 * q / duty), 0, 0))
                w = (q - duty) / (1 - duty)
                return l['foot'] + Vector((half * (2 * ease(w) - 1), 0, lift * math.sin(math.pi * w)))
            return pose(T, foot, 6 * math.sin(two * 2 * u))
        return fn

    def idle(u):
        T = Matrix.Translation((0, 0, 0.025 * math.sin(two * u))) @ turn('Z', 2.0 * math.sin(two * u + 1), middle)

        def foot(l):                           # it feels the ground with one foreleg, then the other
            t = bump(u, 0.25 if l['side'] > 0 else 0.72, 0.13) if l['n'] == 0 else 0.0
            return l['foot'] + Vector((0.12 * t, 0, 0.26 * t + 0.05 * t * math.sin(two * 6 * u)))
        return pose(T, foot, 10 * math.sin(two * 3 * u) * bump(u, 0.5, 0.4))

    def attack(u):
        up, down = bump(u, 0.28, 0.28), bump(u, 0.56, 0.22)
        T = Matrix.Translation((-0.20 * up + 0.50 * down, 0, 0.18 * up - 0.10 * down)) @ turn('Y', -30 * up + 14 * down, middle)

        def foot(l):
            if l['n'] == 0:
                return l['foot'] + Vector((-0.10 * up + 0.35 * down, -0.25 * l['side'] * up, 1.15 * up))
            if l['n'] == 1:
                return l['foot'] + Vector((0.20 * down, 0, 0.45 * up))
            return l['foot']
        return pose(T, foot, 42 * up - 18 * down)

    def flinch(u):
        a = math.sin(math.pi * u) ** 1.2
        T = Matrix.Translation((-0.22 * a, 0, -0.16 * a)) @ turn('Y', -9 * a, middle)
        return pose(T, lambda l: l['foot'] + Vector((-0.05 * a, 0, (0.30 * a if l['n'] == 0 else 0))), 25 * a)

    def rear(u):
        a = ease(math.sin(math.pi * u) * 1.4)
        T = Matrix.Translation((-0.10 * a, 0, 0.16 * a)) @ turn('Y', -24 * a, middle)

        def foot(l):
            if l['n'] < 2:
                w = math.sin(two * 3 * u + 1.5 * l['side'] + l['n'])
                return l['foot'] + Vector((0.05 * w * a, 0.10 * w * a, (1.05 - 0.45 * l['n'] + 0.18 * w) * a))
            return l['foot']
        return pose(T, foot, 30 * a)

    low = head['tripo::0_Left_Limb_0'].z

    def dead(roll, how):
        """It is struck, its legs give, it goes over on its back and they fold in over it, twitching."""
        def fn(u):
            hit = bump(u, 0.10, 0.10)
            over = ease((u - 0.16) / 0.38)
            curl = ease((u - 0.38) / 0.42)
            twitch = 0.05 * math.sin(two * 9 * u) * bump(u, 0.80, 0.16)
            sink = low * 0.45 * ease((u - 0.1) / 0.25)
            hop = 0.30 * math.sin(math.pi * over)
            T = Matrix.Translation((-0.15 * hit * (how != 'fore') + 0.30 * ease(u * 2) * (how == 'fore'), 0.35 * over * (-1 if roll > 0 else 1), -sink + hop)) @ turn('X', roll * over, middle)
            if how == 'fore':
                T = T @ turn('Y', 26 * bump(u, 0.25, 0.22), middle)

            def foot(l):
                home = l['foot'].copy()
                if roll:
                    # In its own frame: the feet drawn in toward the middle, under (now over) the belly.
                    inn = Vector((l['hip'].x + 0.30 * (l['foot'].x - l['hip'].x), 0.24 * l['foot'].y, -0.10 - 0.10 * (l['n'] % 2) + twitch * (1 if l['set'] else -1)))
                    mine = T @ home.lerp(inn, curl)
                    w = ease((u - 0.12) / 0.22)
                    f = home.lerp(mine, w)
                else:                           # flat on its belly, the legs splayed, then half drawn in
                    out = Vector((home.x * (1.12 - 0.42 * curl), home.y * (1.12 - 0.42 * curl), twitch if twitch > 0 else 0))
                    f = home.lerp(out, ease(u / 0.3))
                return Vector((f.x, f.y, max(f.z, 0.0)))
            return pose(T, foot, 30 * hit)
        return fn

    def burn(u):
        shake = math.sin(two * 7 * u) * (1 - ease((u - 0.45) / 0.2))
        v = max(0.0, (u - 0.42) / 0.58)
        if u < 0.42:
            T = Matrix.Translation((0, 0.05 * shake, 0.06 * abs(shake))) @ turn('Z', 9 * shake, middle) @ turn('Y', -10 * abs(math.sin(two * 2.5 * u)), middle)
            return pose(T, lambda l: l['foot'] + Vector((0, 0, max(0.0, 0.35 * math.sin(two * 5 * u + 1.7 * l['n'] + l['side'])))), 25)
        return dead(180, 'back')(0.10 + 0.90 * v)

    plan = [('idle', 2.6, True, 0.0, idle), ('walk', 0.80, True, 0.62 / 0.55, gait(0.31, 0.55, 0.20, 0.015, 2.0)),
            ('run', 0.42, True, 0.90 / 0.50, gait(0.45, 0.50, 0.28, 0.03, 3.5)), ('attack', ATTACK, False, 0.0, attack), ('flinch', 0.40, False, 0.0, flinch),
            ('die_back', 1.4, False, 0.0, dead(180, 'back')), ('die_front', 1.3, False, 0.0, dead(-180, 'fore')), ('die_crumple', 1.3, False, 0.0, dead(0, 'flat')),
            ('die_burn', 2.2, False, 0.0, burn), ('celebrate', 2.0, True, 0.0, rear)]
    baked, clips = [], []
    for name, seconds, loop, stride, fn in plan:
        n, first = round(seconds * E.RATE), len(baked)
        baked += [fn(i / n) for i in range(n if loop else n + 1)]
        clips.append((name, first, len(baked) - first, seconds, loop, stride))
    return work, model, baked, clips, HEIGHT
