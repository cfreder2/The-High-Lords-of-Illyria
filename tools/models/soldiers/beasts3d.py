"""Each beast its own way of moving, and a body made over where Tripo's was wrong.

A mount's clips are a horse's (cavalry.horse_clips). A config that says what the beast is ("mount": {"kind": ...}) has that
kind's in their place: a wolf lopes with his head low, a griffin treads like a cat, an elephant never gallops, a dragon
crawls. What a kind leaves out it does as the horse does.

shape(): "mount": {"shape": {"legs": how long its legs are of what they were, "thick": {part of a bone's name: how far its
skin stands from that bone, of what it did}}}, before the skeleton is read.

After a rebuild (unit.py build, export3d.py, export3d_atlas.py) a beast still wants lods3d.py: without it he has three levels of detail
and not four. One with a rider first has clear3d.py --fix and arms3d.py (pegasi: arms3d.py --reach before them)."""
import math

import bpy
import numpy as np
from mathutils import Matrix, Vector

TWO = 2 * math.pi


def wave(x):
    return math.sin(TWO * x)


def ease(u):
    u = min(1.0, max(0.0, u))
    return u * u * (3 - 2 * u)


def bump(u, at, wide):
    return ease(1.0 - abs(u - at) / wide)


def held(u, a, b, c, d):
    """Nought till a, one from b to c, nought again at d."""
    return ease((u - a) / (b - a)) * (1 - ease((u - c) / (d - c)))


GAITS = {
    # Low and long, a paw hardly lifted; the hind foot falls where the fore one was.
    'prowl': dict(starts={'HL': 0.0, 'FL': 0.22, 'HR': 0.5, 'FR': 0.72}, duty=0.62, half=24.0, centre={'F': 0.02, 'H': 0.03}, sink=4.0, tip=16.0,
                  fore=dict(F=20.0, K=50.0, P=34.0), hind=dict(H=9.0, T=20.0, K=28.0, P=20.0)),
    # A heavy beast's four beats, the legs near straight, three feet down.
    'tread': dict(starts={'HL': 0.0, 'FL': 0.22, 'HR': 0.5, 'FR': 0.72}, duty=0.64, half=19.0, centre={'F': 0.0, 'H': 0.0}, sink=3.0, tip=10.0,
                  fore=dict(F=18.0, K=40.0, P=18.0), hind=dict(H=8.0, T=14.0, K=22.0, P=12.0)),
    # The same hurried: an elephant's fastest, never off the ground.
    'amble': dict(starts={'HL': 0.0, 'FL': 0.20, 'HR': 0.5, 'FR': 0.70}, duty=0.50, half=23.0, centre={'F': 0.02, 'H': 0.0}, sink=6.0, tip=14.0,
                  fore=dict(F=28.0, K=58.0, P=24.0), hind=dict(H=12.0, T=22.0, K=32.0, P=16.0)),
    # Diagonal pairs.
    'trot': dict(starts={'HL': 0.0, 'FR': 0.0, 'HR': 0.5, 'FL': 0.5}, duty=0.42, half=23.0, centre={'F': 0.02, 'H': 0.02}, sink=9.0, tip=22.0,
                 fore=dict(F=34.0, K=76.0, P=40.0), hind=dict(H=14.0, T=34.0, K=44.0, P=28.0)),
    # Hind feet together, then fore: a great cat's, and a dragon's when it must.
    'bound': dict(starts={'HL': 0.0, 'HR': 0.05, 'FL': 0.40, 'FR': 0.47}, duty=0.34, half=30.0, centre={'F': 0.04, 'H': 0.06}, sink=12.0, tip=26.0,
                  fore=dict(F=42.0, K=84.0, P=40.0), hind=dict(H=22.0, T=46.0, K=54.0, P=28.0)),
}


def shape(arm, body, says):
    """The model made over: its legs shorter, its skin further from its bones. In the world, standing."""
    W, Wi = np.array(body.matrix_world), np.array(body.matrix_world.inverted())
    me = body.data
    co = np.empty(len(me.vertices) * 3)
    me.vertices.foreach_get('co', co)
    P = co.reshape(-1, 3) @ W[:3, :3].T + W[:3, 3]
    M = arm.matrix_world
    thick = says.get('thick', {})
    names = [g.name for g in body.vertex_groups]
    bones = arm.data.bones
    move = np.zeros_like(P)
    for gi, n in enumerate(names):
        k = next((f for part, f in thick.items() if part in n), None)
        if k is None or n not in bones:
            continue
        a, b = np.array(M @ bones[n].head_local), np.array(M @ bones[n].tail_local)
        at, ws = [], []
        for v in me.vertices:
            for g in v.groups:
                if g.group == gi and g.weight > 0.001:
                    at.append(v.index)
                    ws.append(g.weight)
        if not at:
            continue
        q = P[at]
        t = np.clip(((q - a) @ (b - a)) / max(1e-9, float((b - a) @ (b - a))), 0, 1)
        off = q - (a + t[:, None] * (b - a))
        fx, fy, fz = k if isinstance(k, (list, tuple)) else (k, k, k)
        move[at] += np.array(ws)[:, None] * off * (np.array([fx, fy, fz]) - 1)
    P = P + move
    low = P[:, 2].min()
    hip = says.get('hip', 0.45) * np.ptp(P[:, 2])
    f = says.get('legs', 1.0)

    def down(z):
        z = z - low
        return np.where(z < hip, z * f, z - hip * (1 - f))
    P[:, 2] = down(P[:, 2])
    me.vertices.foreach_set('co', (P @ Wi[:3, :3].T + Wi[:3, 3]).ravel())
    me.update()
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='EDIT')
    Mi = M.inverted()
    for b in arm.data.edit_bones:
        b.use_connect = False
    ends = {b.name: (M @ b.head, M @ b.tail) for b in arm.data.edit_bones}
    for b in arm.data.edit_bones:
        h, t = (Mi @ Vector((v.x, v.y, float(down(np.array(v.z))))) for v in ends[b.name])
        b.head, b.tail = h, t
    bpy.ops.object.mode_set(mode='OBJECT')
    bpy.context.view_layer.update()
    return 'made over: legs %.2f, %d of %d points moved' % (f, int((np.abs(move).sum(1) > 1e-4).sum()), len(P))


def clips(H, kind, base, tune, beat):
    """base with this kind's own in their places. H.strides is set for its gaits."""
    import cavalry as C
    C.GAITS.update(GAITS)
    L, out = H.length, dict(base)
    fore, hind = C.fore, C.hindleg

    def gait(clip, name, body):
        g = C.Gait(H, name, body, tune.get(name))
        H.strides[clip] = g.stride
        return g

    if kind == 'wolf':
        prowl = gait('walk', 'prowl', lambda p: dict(dz=0.008 * math.cos(TWO * 2 * p), pitch=1.0 * wave(2 * p + 0.1), flex=2.0 * wave(2 * p)))
        lope = gait('run', 'bound', lambda p: dict(dz=0.060 * math.cos(TWO * (p - 0.88)), pitch=5.0 * math.cos(TWO * (p - 0.08)), flex=13.0 * math.cos(TWO * (p - 0.86))))

        def walk(u):
            return dict(prowl.pose(u), neck=-26 + 4 * wave(2 * u), head=20 - 3 * wave(2 * u), look=5 * wave(u), tail=14, swish=12 * wave(u + 0.2), ears=-6 + 6 * wave(u))

        def run(u):
            r = math.cos(TWO * (u - 0.08))
            return dict(lope.pose(u), neck=-30 - 8 * r, head=27 + 7 * r, tail=72 + 10 * wave(u - 0.2), wave=(9.0, TWO * u), ears=-30)

        def snap(u):                        # crouched, and up and forward with his jaws, then shaking what he has
            crouch, leap, shake = bump(u, 0.22, 0.22), bump(u, 0.50, 0.20), bump(u, 0.74, 0.18)
            return dict(pitch=-5 * crouch + 13 * leap, pivot='hip', dx=-0.05 * L * crouch + 0.11 * L * leap, dz=-0.035 * L * crouch, neck=-22 * crouch + 6 * leap - 14 * shake,
                        head=16 * crouch - 22 * leap, look=26 * shake * wave(5 * u), tail=20 + 30 * leap, ears=-34,
                        legs={'FL': ('blend', ('plant', 0.0), ('fk', fore(34, 24, 40, 20)), min(1.0, 1.6 * leap)), 'FR': ('blend', ('plant', 0.0), ('fk', fore(22, 24, 52, 20)), min(1.0, 1.6 * leap))})

        def howl(u):
            a = held(u, 0.08, 0.30, 0.78, 0.98)
            return dict(dz=0.0, neck=40 * a, head=26 * a + 3 * a * wave(6 * u), tail=10 + 14 * a, ears=-34 * a, swish=10 * wave(2 * u))
        out.update(walk=(1.25, walk), run=(0.5, run), attack=(1.0, snap), celebrate=(2.4, howl))

    elif kind == 'griffin':
        prowl = gait('walk', 'prowl', lambda p: dict(dz=0.010 * math.cos(TWO * 2 * p), pitch=1.2 * wave(2 * p + 0.1), flex=3.0 * wave(2 * p)))
        trot = gait('run', 'trot', lambda p: dict(dz=0.050 * math.cos(TWO * 2 * (p - 0.34)), pitch=3.0 + 1.5 * wave(2 * p), flex=3.0 * wave(2 * p)))

        def walk(u):                        # a cat behind, and a bird before: the head goes forward by jerks and is held level between
            jerk = ((2 * u) % 1.0)
            j = ease(jerk / 0.35) - ease((jerk - 0.35) / 0.65)
            return dict(prowl.pose(u), neck=-4 - 12 * j, head=8 + 9 * j, look=9 * wave(u * 1.0), tail=18, swish=24 * wave(u))

        def run(u):
            return dict(trot.pose(u), neck=-16 + 4 * wave(2 * u), head=16 - 4 * wave(2 * u), tail=48 + 8 * wave(2 * u), wave=(9.0, TWO * u), ears=-10)

        def idle(u):                        # a bird's quick looks about
            q = 24 * held(u, 0.10, 0.13, 0.30, 0.33) - 26 * held(u, 0.40, 0.43, 0.62, 0.65) + 12 * held(u, 0.76, 0.79, 0.90, 0.93)
            return dict(dz=-0.005 * wave(u), neck=4 * wave(u) + 7 * held(u, 0.40, 0.43, 0.62, 0.65), head=-12 * held(u, 0.10, 0.13, 0.30, 0.33) + 8 * held(u, 0.76, 0.79, 0.90, 0.93), look=q, tail=8, swish=30 * wave(2 * u))
        out.update(walk=(1.1, walk), run=(0.68, run), idle=(4.0, idle))

    elif kind == 'unicorn':
        gallop = gait('run', 'gallop', lambda p: dict(dz=0.085 * math.cos(TWO * (p - 0.90)), pitch=6.5 * math.cos(TWO * (p - 0.06)), flex=5.0 * math.cos(TWO * (p - 0.88))))
        high = C.Gait(H, 'walk', lambda p: dict(dz=0.018 * math.cos(TWO * 2 * (p - 0.08)), pitch=1.0 + 0.8 * wave(2 * p + 0.1)),
                      dict(fore=dict(F=34.0, K=84.0, P=40.0), hind=dict(H=12.0, T=28.0, K=40.0, P=30.0), **tune.get('walk', {})))
        H.strides['walk'] = high.stride

        def walk(u):                        # proud: the knees high, the neck arched, the horn before him
            n = math.cos(TWO * 2 * (u - 0.30))
            return dict(high.pose(u), neck=7 + 4 * n, head=-15 - 3 * n, tail=22, swish=12 * wave(u + 0.1), ears=6)

        def run(u):                         # the horn levelled
            r = math.cos(TWO * (u - 0.06))
            return dict(gallop.pose(u), neck=-20 - 9 * r, head=-2 + 6 * r, tail=70 + 8 * wave(u - 0.2), wave=(10.0, TWO * u), ears=-24)
        out.update(walk=(1.25, walk), run=(0.5, run))

    elif kind == 'pegasus':
        gallop = gait('run', 'gallop', lambda p: dict(dz=0.095 * math.cos(TWO * (p - 0.90)), pitch=6.0 * math.cos(TWO * (p - 0.06)), flex=4.5 * math.cos(TWO * (p - 0.88))))

        def run(u):                         # half borne by his wings
            r = math.cos(TWO * (u - 0.06))
            return dict(gallop.pose(u), neck=-22 - 8 * r, head=20 + 6 * r, tail=66 + 8 * wave(u - 0.2), wave=(9.0, TWO * u), ears=-18)
        out.update(run=(0.5, run))           # (he rears as he always did: his lance is clear of him so)

    elif kind == 'elephant':
        tread = gait('walk', 'tread', lambda p: dict(dz=0.014 * math.cos(TWO * 2 * p), pitch=0.6 * wave(2 * p), dy=0.045 * wave(p + 0.1), roll=1.6 * wave(p + 0.1)))
        amble = gait('run', 'amble', lambda p: dict(dz=0.035 * math.cos(TWO * 2 * p), pitch=1.4 * wave(2 * p), dy=0.06 * wave(p + 0.1), roll=2.4 * wave(p + 0.1)))

        def walk(u):                        # he rolls from side to side, and everything that hangs swings after
            return dict(tread.pose(u), neck=-3 + 3 * wave(2 * u), head=2 * wave(2 * u + 0.2), look=3 * wave(u), tail=4, swish=20 * wave(u - 0.12), ears=10 * wave(2 * u), trunk=6 + 8 * wave(2 * u))

        def run(u):                         # the trunk up out of the way, the ears wide
            return dict(amble.pose(u), neck=6 + 4 * wave(2 * u), head=5 - 4 * wave(2 * u), tail=34, swish=14 * wave(u), ears=-24 + 8 * wave(2 * u), trunk=48 + 10 * wave(2 * u))

        def idle(u):
            return dict(dz=-0.006 * wave(u), dy=0.05 * wave(u), roll=1.2 * wave(u), neck=3 * wave(u + 0.2), look=10 * bump(u, 0.6, 0.3), ears=20 * wave(3 * u), swish=26 * wave(u - 0.1), tail=3, trunk=8 + 34 * bump(u, 0.45, 0.25))

        def gore(u):                        # the head down and back, then up and across with the tusks, his weight behind them
            low, toss = bump(u, 0.24, 0.24), held(u, 0.34, 0.50, 0.60, 0.92)
            return dict(pitch=-4 * low + 9 * toss, pivot='hip', dx=-0.03 * L * low + 0.07 * L * toss, dz=-0.012 * L * low, neck=-24 * low + 26 * toss, head=-16 * low + 16 * toss, look=-20 * low + 30 * toss,
                        ears=-34 * (low + toss), tail=10 + 24 * toss, swish=16 * wave(2 * u), trunk=30 * low + 100 * toss,
                        legs={'FL': ('blend', ('plant', 0.0), ('fk', fore(20, 24, 50, 10)), min(1.0, 1.3 * bump(u, 0.52, 0.18)))})

        def trumpet(u):
            a = held(u, 0.06, 0.24, 0.76, 0.98)
            return dict(pitch=19 * a, pivot='hip', dz=-0.02 * L * a, neck=18 * a, head=12 * a + 3 * a * wave(5 * u), ears=-34 * a + 10 * a * wave(4 * u), tail=30 * a, trunk=135 * a,
                        legs={'FL': ('blend', ('plant', 0.0), ('fk', fore(24, 26 + 10 * wave(2 * u), 58, 10)), min(1.0, 2 * a)), 'FR': ('blend', ('plant', 0.0), ('fk', fore(14, 24 - 10 * wave(2 * u), 48, 10)), min(1.0, 2 * a))})
        out.update(walk=(1.9, walk), run=(1.05, run), idle=(5.2, idle), attack=(1.4, gore), celebrate=(3.0, trumpet))
        for n in ('die_back', 'die_front', 'die_crumple', 'die_burn'):
            out[n] = (base[n][0] * 1.45, base[n][1])

    elif kind == 'dragon':
        crawl = gait('walk', 'prowl', lambda p: dict(dz=0.014 * math.cos(TWO * 2 * p), pitch=1.0 * wave(2 * p), dy=0.06 * wave(p), roll=2.4 * wave(p)))
        bound = gait('run', 'bound', lambda p: dict(dz=0.16 * math.cos(TWO * (p - 0.88)), pitch=8.0 * math.cos(TWO * (p - 0.06)), flex=11.0 * math.cos(TWO * (p - 0.86))))

        def walk(u):                        # the neck low and weaving before him, the tail answering it
            return dict(crawl.pose(u), neck=-34 + 4 * wave(2 * u), head=30 - 4 * wave(2 * u), look=17 * wave(u + 0.25), tail=46, wave=(5.0, TWO * u), swish=34 * wave(u - 0.1))

        def run(u):
            r = math.cos(TWO * (u - 0.06))
            return dict(bound.pose(u), neck=-40 - 8 * r, head=36 + 7 * r, tail=74 + 10 * wave(u - 0.2), wave=(12.0, TWO * u))

        def idle(u):                        # a slow look over the field, the neck rising into it
            up = bump(u, 0.62, 0.34)
            return dict(dz=-0.008 * wave(2 * u), pitch=0.8 * wave(2 * u), neck=-20 + 22 * up + 2 * wave(2 * u), head=18 - 24 * up, look=30 * wave(u - 0.37) * (0.3 + 0.7 * up), tail=44, wave=(4.0, TWO * u), swish=30 * wave(u))

        def breath(u):                      # the neck drawn back in a hook and the chest filled; then loosed, and swept across them
            draw, loose = bump(u, 0.24, 0.24), held(u, 0.34, 0.45, 0.80, 1.0)
            return dict(pitch=11 * draw - 4 * loose, pivot='hip', dx=-0.035 * L * draw + 0.03 * L * loose, dz=-0.02 * L * loose, neck=-20 * (1 - draw) * (1 - loose) + 34 * draw - 36 * loose, head=18 * (1 - draw) * (1 - loose) - 40 * draw + 30 * loose,
                        look=24 * loose * math.cos(math.pi * (u - 0.45) / 0.40), tail=46 + 22 * draw, swish=30 * wave(u), wave=(6.0, TWO * u))

        def roar(u):
            a = held(u, 0.06, 0.24, 0.78, 0.98)
            return dict(pitch=15 * a, pivot='hip', dz=-0.02 * L * a, neck=-20 + 46 * a, head=18 + 8 * a + 4 * a * wave(8 * u), look=16 * a * wave(u), tail=46 + 24 * a, swish=34 * wave(1.0 * u))

        def fly(u):
            up = wave(u)
            return dict(ground=None, pitch=3 + 2.5 * up, dz=0.030 * L * up, neck=-34 - 4 * up, head=30 + 3 * up, look=8 * wave(u + 0.3), tail=78 + 6 * up, wave=(13.0, TWO * u),
                        legs={'FL': ('fk', fore(-30, 20, 60, 20)), 'FR': ('fk', fore(-26, 20, 64, 20)), 'HL': ('fk', hind(-48, 0, 10, 8, 20)), 'HR': ('fk', hind(-44, 0, 12, 10, 20))})
        out.update(walk=(1.9, walk), run=(1.0, run), idle=(5.6, idle), attack=(1.4, breath), celebrate=(3.2, roar), fly=(beat, fly))
        for n in ('die_back', 'die_front', 'die_crumple', 'die_burn'):
            out[n] = (base[n][0] * 1.45, base[n][1])
    else:
        raise SystemExit('no such kind of beast: %s' % kind)
    return {n: c for n, c in out.items() if n in base}
