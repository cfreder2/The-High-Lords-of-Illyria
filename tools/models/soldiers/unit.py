"""A soldier's body, his things and his clips from a rigged Tripo model, by his config (tools/models/soldiers/units/<unit>.json).

    BPY=python-with-bpy  (python3.13 venv: bpy==5.1.2 pillow numpy scipy)
    $BPY -I tools/models/soldiers/prep.py DELIVERED_DIR WORK          once per delivery: decimated models/<name>.blend, previews
    $BPY -I tools/models/soldiers/unit.py build UNIT [--work WORK]    model + items + keyed clips -> WORK/units/UNIT/UNIT.blend, plan.json
    $BPY -I tools/models/soldiers/export3d.py UNIT                    the blend -> game/web/models/UNIT.bin
    python3 tools/models/soldiers/export3d_atlas.py UNIT              its picture -> game/web/models/UNIT.webp
    python3 tools/models/soldiers/contact3d.py UNIT OUT.png           every clip on one page, to judge it by

WORK defaults to $TRIPO_WORK or ~/Downloads/tripo_work (models are large and not in the repository).

The model keeps Tripo's Mixamo-named skeleton; the clips are keyed, not downloaded (styles.py, poses.py, keyer.py),
and fitted to the body (fit.py). Items are separate objects in a hand, dropped by physics when he dies. An item
may say which clips it is in ("only": [...], "except": [...]) and that it is "spent" once thrown (none taken up
after it: a rider's one bottle). A mounted unit ("mount") names how its rider fights as "rider" (cavalry.RIDERS:
the lancer by default, "sabre" the light horseman with a sword and a bottle). The team mask is the texture's key blue."""
import json
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..', '..'))
sys.path.insert(0, HERE)

import bpy  # noqa: E402
import numpy as np  # noqa: E402
from mathutils import Matrix, Vector  # noqa: E402

import keyer  # noqa: E402
from keyer import B  # noqa: E402
import fit as fitting  # noqa: E402
import gear3d  # noqa: E402
import motion  # noqa: E402
import styles  # noqa: E402

FPS = keyer.FPS



def arg(name, default=None):
    return sys.argv[sys.argv.index(name) + 1] if name in sys.argv else default


def load_config(unit):
    path = unit if unit.endswith('.json') else os.path.join(HERE, 'units', unit + '.json')
    with open(path) as fh:
        cfg = json.load(fh)
    cfg['work'] = os.path.expanduser(arg('--work') or os.environ.get('TRIPO_WORK') or '~/Downloads/tripo_work')
    cfg['dir'] = os.path.join(cfg['work'], 'units', cfg['unit'])
    cfg['blend'] = os.path.join(cfg['dir'], cfg['unit'] + '.blend')
    cfg['plan'] = os.path.join(cfg['dir'], 'plan.json')
    return cfg


def assign(ob, act):
    d = ob.animation_data or ob.animation_data_create()
    d.action = act
    if act is not None and getattr(d, 'action_slot', None) is None and getattr(act, 'slots', None):
        d.action_slot = act.slots[0]


# ======================================================================================================== build
def attach_item(it, cfg, scene, arm, rig, upright):
    """An item of the config into a hand (hang, grip) or onto the forearm (strap), a separate object."""
    with bpy.data.libraries.load(os.path.join(cfg['work'], 'models', it['model'] + '.blend'), link=False) as (src, dst):
        dst.objects = [n for n in src.objects if n.startswith('tripo_node')]
    ob = dst.objects[0]
    scene.collection.objects.link(ob)
    ob.name = it['name']
    ob.parent = None
    # Its mesh upright as delivered (y up in the file), its size as asked; "slim": a long shaft kept from growing thick.
    me = ob.data
    me.transform(Matrix.Diagonal((it.get('slim', 1), it.get('slim', 1), 1, 1)) @ Matrix.Rotation(math.pi / 2, 4, 'X') @ Matrix.Scale(0.01, 4))
    if it.get('tip') == 'down':                              # swords are delivered point down: the point is +z here
        me.transform(Matrix.Rotation(math.pi, 4, 'X'))
    co = np.empty(len(me.vertices) * 3)
    me.vertices.foreach_get('co', co)
    co = co.reshape(-1, 3)
    if 'spear' in it:                                        # its shaft and head made as a spear's are (gear3d.spear)
        gear3d.spear(me, it['size_m'], **it['spear'])
        me.vertices.foreach_get('co', co.reshape(-1))
    lo, hi = co.min(0), co.max(0)
    s = it['size_m'] / float((hi - lo).max())
    hold = it.get('hold', 'hang')
    side = it.get('hand', 'Right')
    rig.rest()
    if hold == 'strap':
        # A shield, strapped across the forearm (keyer.strap_shield): its mesh about its own middle.
        mid = Vector((lo + hi) / 2)
        me.transform(Matrix.Scale(s, 4) @ Matrix.Translation(-mid))
        if it.get('front') == 'back':
            me.transform(Matrix.Rotation(math.pi, 4, 'Z'))
        if it.get('plain_back'):
            gear3d.plain_back(me, it['outside'])
        ob.matrix_world = Matrix()
        ob.parent, ob.parent_type, ob.parent_bone = arm, 'BONE', B + 'LeftForeArm'
        bpy.context.view_layer.update()
        rig.shield = ob
        rig.shield_outside = it.get('outside')               # 1 or -1: the outer face's side of the thin axis, if the guess is wrong
        rig.strap_shield()
    else:
        g = it.get('grip', [0.5, 0.5, 0.8])                  # where the hand holds it, as fractions of its box
        grip = Vector([lo[i] + (hi[i] - lo[i]) * g[i] for i in range(3)])
        if it.get('on_shaft'):                               # a crooked thing: the middle of its shaft there, not of its box
            at = co[np.abs(co[:, 2] - grip.z) < 0.05 * (hi[2] - lo[2])]
            grip.x, grip.y = ((at.min(0) + at.max(0)) / 2)[:2]
        me.transform(Matrix.Scale(s, 4) @ Matrix.Translation(-grip))
        ob.matrix_world = Matrix()
        ob.parent, ob.parent_type, ob.parent_bone = arm, 'BONE', B + side + 'Hand'
        bpy.context.view_layer.update()
        fist = rig.fist(side)
        if hold == 'hang':
            ob.matrix_world = Matrix.Translation(fist)
            c = ob.constraints.new('COPY_ROTATION')        # it hangs from the fist whatever the hand does
            c.target = upright
        else:
            # Gripped: its length along the knuckles, the point out past the forefinger, its broad side (a
            # blade's edge) where the fingers point.
            kn = rig.knuckles(side)
            along = (kn[0] - kn[3]).normalized()
            fingers = (rig.head(side + 'HandMiddle1') - rig.head(side + 'Hand')).normalized()
            edge = (fingers - along * along.dot(fingers)).normalized()
            flat = along.cross(edge)
            wide = 0 if (hi[0] - lo[0]) >= (hi[1] - lo[1]) else 1   # the mesh's broad horizontal axis
            cols = [None, None, along]
            cols[wide] = edge
            cols[1 - wide] = flat if wide == 1 else -flat
            frame = Matrix(cols).transposed()
            if frame.determinant() < 0:
                cols[1 - wide] = -cols[1 - wide]
                frame = Matrix(cols).transposed()
            ob.matrix_world = Matrix.Translation(fist) @ frame.to_4x4()
            if side == 'Right':
                rig.sword = ob
                hand = rig.rot('RightHand').inverted()
                rig.blade_local, rig.flat_local = hand @ along, hand @ flat
    bpy.context.view_layer.update()
    ob['tripo_item'] = json.dumps(it)
    print('item %s: %.2f m, in the %s hand' % (it['name'], it['size_m'], side.lower()), flush=True)


def item_in(it, clip):
    """Whether an item (its config) is in a clip at all: "only" names the clips it is in, "except" those it is not
    (a rider's bottle is in his hand only for the throw, and his sword is in its scabbard then)."""
    return clip in it['only'] if 'only' in it else clip not in it.get('except', ())


def swing_items(scene, e):
    """In a clip marked `swing` (a throw) a thing that hangs from the fist goes with the hand instead: swung, it
    stands out from the hand like more of the arm; hanging plumb it would lie through the arm that swings it."""
    for o in scene.objects:
        if o.type == 'MESH' and 'tripo_item' in o:
            for con in o.constraints:
                con.influence = 0.0 if e.get('swing') else 1.0


def clear_weapons(cfg, scene, rig, arm, bodies, plan, ref_bone=None, stand_arm=None):
    """Every frame of every clip checked for a weapon or shield through the body (clearance.py), turned clear where
    it is not; the table written beside the blend and printed; the build fails if anything is left."""
    import clearance
    items = [o for o in scene.objects if o.type == 'MESH' and 'tripo_item' in o]
    if rig is None:
        scene['tripo_gate'] = 'passed'      # no figure of its own to check (a mount alone)
        return
    prefix = arm.get('clip_prefix', '')
    main = stand_arm or arm
    bone = ref_bone or B + 'Hips'
    rows, wrists = [], []
    for e in plan:
        act = bpy.data.actions.get(prefix + e['action'])
        if act is None:
            continue
        a, b = (int(x) for x in act.frame_range)
        until = {}
        swing_items(scene, e)
        if 'item_gone' in e:
            for it in items:
                if json.loads(it['tripo_item']).get('hold', 'hang') != 'strap':
                    until[it.name] = int(e['item_gone'] * FPS)
        for it in items:
            if not item_in(json.loads(it['tripo_item']), e['clip']):
                until[it.name] = a - 1        # not in this clip: nothing of it to check
        if e['kind'] == 'death':
            # As the render lets go of what he holds: his hips a fifth below standing, or the clip's drop_at.
            for o in [o for o in scene.objects if o.type == 'ARMATURE']:
                assign(o, bpy.data.actions.get(o.get('clip_prefix', '') + e['action']))
            scene.frame_set(a)
            stand = (main.matrix_world @ main.pose.bones[bone].head).z
            release = None
            for f in range(a, b + 1):
                scene.frame_set(f)
                if (e.get('drop_at') and f >= e['drop_at']) or (f > a + 3 and (main.matrix_world @ main.pose.bones[bone].head).z < 0.8 * stand):
                    release = f
                    break
            release = release or int(a + (b - a) // 3)
            for it in items:
                if json.loads(it['tripo_item']).get('drop', json.loads(it['tripo_item']).get('hold') != 'strap'):
                    until[it.name] = min(release - 1, until.get(it.name, release - 1))
        else:
            for o in [o for o in scene.objects if o.type == 'ARMATURE']:
                assign(o, bpy.data.actions.get(o.get('clip_prefix', '') + e['action']))
        # His own arms out of his own body first (limbs.py), then what he holds (which puts a second hand back).
        import limbs
        loop = e['kind'] in ('loop', 'cycle')
        own = next((o for o in bodies if o.name == 'body'), bodies[0])
        rows += limbs.settle(rig, own, act, scene, loop=loop, fix='--no-fix' not in sys.argv)
        for o in [o for o in scene.objects if o.type == 'ARMATURE']:
            assign(o, bpy.data.actions.get(o.get('clip_prefix', '') + e['action']))
        if items:
            rows += clearance.settle(rig, bodies, items, act, scene, loop=loop, fix='--no-fix' not in sys.argv, until=until)
            if '--no-fix' not in sys.argv:
                # And his arms once more as the weapon's turning left them; then both as they end, for the table.
                for o in [o for o in scene.objects if o.type == 'ARMATURE']:
                    assign(o, bpy.data.actions.get(o.get('clip_prefix', '') + e['action']))
                limbs.settle(rig, own, act, scene, loop=loop, fix=True)
                for o in [o for o in scene.objects if o.type == 'ARMATURE']:
                    assign(o, bpy.data.actions.get(o.get('clip_prefix', '') + e['action']))
                final = limbs.settle(rig, own, act, scene, loop=loop, fix=False)
                for o in [o for o in scene.objects if o.type == 'ARMATURE']:
                    assign(o, bpy.data.actions.get(o.get('clip_prefix', '') + e['action']))
                final += clearance.settle(rig, bodies, items, act, scene, loop=loop, fix=False, until=until)
                for r in rows:
                    for fr in final:
                        if r['clip'] == fr['clip'] and r['item'] == fr['item']:
                            r.update(after_cm=fr['before_cm'], after_frame=fr['before_frame'], frames_left=fr['frames_in'],
                                     where=fr['where'] if fr['frames_in'] else '')
        for o in [o for o in scene.objects if o.type == 'ARMATURE']:
            assign(o, bpy.data.actions.get(o.get('clip_prefix', '') + e['action']))
        w = clearance.wrist_report(rig, act, scene)
        wrists.append((e['clip'], w))
    swing_items(scene, {})
    for o in [o for o in scene.objects if o.type == 'ARMATURE']:
        assign(o, None)
        for pb in o.pose.bones:
            pb.matrix_basis = Matrix()
    lines = ['%s: an arm in his own body, a weapon through him: every frame of every clip (cm under the skin; tolerance in its column)' % cfg['unit'],
             '%-12s %-9s %5s | %7s %6s %7s | %7s %6s %7s | %s' % ('clip', 'item', 'tol', 'before', 'frame', 'frames', 'after', 'frame', 'frames', 'turned  (still in)')]
    failed = []
    for r in rows:
        lines.append('%-12s %-9s %5.1f | %7.1f %6d %3d/%-3d | %7.1f %6d %3d/%-3d | %d  %s' % (
            r['clip'].split('|')[-1], r['item'], r['tolerance_cm'], r['before_cm'], r['before_frame'], r['frames_in'], r['frames'],
            r['after_cm'], r['after_frame'], r['frames_left'], r['frames'], r['turned'], r.get('where', '')))
        if r['frames_left']:
            failed.append(r)
    lines.append('')
    lines.append('wrists, worst bend from straight on the forearm (degrees, frame): ' + '; '.join(
        '%s L %.0f@%d R %.0f@%d' % (c, w['Left'][0], w['Left'][1], w['Right'][0], w['Right'][1]) for c, w in wrists))
    text = '\n'.join(lines)
    with open(os.path.join(cfg['dir'], 'penetration.txt'), 'w') as fh:
        fh.write(text + '\n')
    print(text, flush=True)
    # The verdict goes into the blend itself: render() draws nothing from a blend that failed, whoever built it and
    # with whatever flags (an --allow-penetration build for looking, or another run's, left in the same work folder).
    if arg('--clips'):
        failed = failed or [dict(clip='(some clips only)', item='')]
    bpy.context.scene['tripo_gate'] = ('failed: %s' % ', '.join(sorted({'%s %s' % (r['clip'], r['item']) for r in failed}))) if failed else 'passed'
    if failed and '--allow-penetration' not in sys.argv and not os.environ.get('TRIPO_ALLOW_PENETRATION'):
        bpy.ops.wm.save_as_mainfile(filepath=cfg['blend'], compress=True)
        sys.exit('%s: %d clip(s) still have an arm or a weapon through the body: not built for drawing' % (cfg['unit'], len(failed)))


def thin(entry, n, seconds):
    """A clip drawn in n frames instead (the config's "frames"): a loop resampled evenly, any other clip keeping its first, its last and its release."""
    if not n or n >= len(entry['frames']):
        return
    if entry['kind'] in ('loop', 'cycle'):
        entry['frames'] = [1 + seconds * FPS * i / n for i in range(n)]
        return
    fr = entry['frames']
    keep = {0, len(fr) - 1}
    if 'release' in entry:
        keep.add(min(range(len(fr)), key=lambda i: abs((fr[i] - 1) / FPS - entry['release'])))
    for i in range(n):
        if len(keep) >= n:
            break
        keep.add(round(i * (len(fr) - 1) / (n - 1)))
    entry['frames'] = [fr[i] for i in sorted(keep)]


def build(cfg):
    os.makedirs(cfg['dir'], exist_ok=True)
    if cfg.get('mount'):
        return build_mounted(cfg)
    bpy.ops.wm.open_mainfile(filepath=os.path.join(cfg['work'], 'models', cfg['body'] + '.blend'))
    scene = bpy.context.scene
    arm = next(o for o in scene.objects if o.type == 'ARMATURE')
    body = next(o for o in scene.objects if o.type == 'MESH' and o.parent == arm)
    body.name = 'body'
    root = bpy.data.objects['rig_root']
    for pb in arm.pose.bones:
        pb.rotation_mode = 'QUATERNION'
        pb.matrix_basis = Matrix()
    root.matrix_world = Matrix()
    bpy.context.view_layer.update()
    # Facing +x by his toes, his height as the config says, his feet on the origin.
    Bn = arm.data.bones
    fwd = sum(((Bn[B + s + 'ToeBase'].head_local - Bn[B + s + 'Foot'].head_local) for s in ('Left', 'Right')), Vector())
    fwd = arm.matrix_world.to_3x3() @ fwd
    pts = fitting.body_points(body)
    k = cfg['height_m'] / float(pts[:, 2].max() - pts[:, 2].min())
    root.matrix_world = Matrix.Rotation(-math.atan2(fwd.y, fwd.x), 4, 'Z') @ Matrix.Scale(k, 4)
    bpy.context.view_layer.update()
    pts = fitting.body_points(body)
    feet = (arm.matrix_world @ Bn[B + 'LeftFoot'].head_local + arm.matrix_world @ Bn[B + 'RightFoot'].head_local) / 2
    root.matrix_world = Matrix.Translation(Vector((-feet.x, -feet.y, -float(pts[:, 2].min())))) @ root.matrix_world
    bpy.context.view_layer.update()
    if cfg.get('wings'):
        import wings3d
        print('  ' + wings3d.rig(arm, body, cfg['wings']), flush=True)
    rig = keyer.Rig(arm)
    rig.skin = body
    if cfg.get('cape'):
        fitting.free_cloth(rig, body, cfg['cape'])
    fitting.trunk_off_arms(rig, body)
    if cfg.get('wings_off_arms'):
        fitting.wings_off_arms(rig, body, cfg['wings_off_arms'])
    fit = fitting.Fit(rig, body, cfg)
    print('%s: %d tris, %.2f m tall, hips %.2f m; %s' % (cfg['unit'], sum(len(p.vertices) - 2 for p in body.data.polygons),
                                                          cfg['height_m'], rig.rest_head['Hips'].z, fit.describe()), flush=True)
    # Items: each a separate object in a hand.
    upright = bpy.data.objects.new('upright', None)   # an unturned frame for things that hang
    scene.collection.objects.link(upright)
    for it in cfg.get('items', []):
        attach_item(it, cfg, scene, arm, rig, upright)
    if cfg.get('worn'):
        import worn
        rig.rest()
        for it in cfg['worn']:
            bone = B + it['bone']
            at = arm.matrix_world @ arm.pose.bones[bone].head
            if it['bone'] == 'Head':
                at = Vector((at.x, at.y, float(fitting.body_points(body)[:, 2].max())))    # from the crown of his head
            worn.put_on(it, scene, arm, bone, at)
    # The clips.
    cfg['legs'] = fit.S
    P, clips = styles.STYLES[cfg['style']](cfg)
    if cfg.get('sprint'):               # metres a second flat out (units.cpp runSpeed), for one whose run is his everyday jog
        fast = styles.STYLES[cfg['style']](dict(cfg, pace=cfg['sprint'], walks=False))[1]['run']
        clips = {n: c for name, clip in clips.items() for n, c in ([(name, clip), ('sprint', fast)] if name == 'run' else [(name, clip)])}
    if cfg.get('wings'):
        P, clips = styles.flown(P, clips, beat=cfg['wings'].get('beat_s', 0.7))
    only = arg('--clips')               # a quick look at some of them: what is saved then is not for drawing
    if only:
        clips = {n: c for n, c in clips.items() if n in only.split(',')}
    fit.options(cfg)
    # (Poses that a clip of keys uses: the others are only looked up by motion.py's curves.)
    posed = {n: fit.pose(P[n]) for n in {k[1] for c in clips.values() if 'keys' in c for k in c['keys']}}
    plan = []
    for name, c in clips.items():
        gait = stride = None
        if 'fn' in c:
            last = c['seconds']
            stride = c['stride'] * fit.S if 'stride' in c else None
            skins = [m for m in body.modifiers if m.type == 'ARMATURE']
            for m in skins:
                m.show_viewport = False     # (the skin need not follow every bone turned: much the faster)
            act = motion.bake(rig, fit, name, c['fn'], last, FPS, c['kind'] in ('loop', 'cycle'))
            for m in skins:
                m.show_viewport = True
        else:
            last = c['keys'][-1][0]
            if 'gait' in c:
                gait, stride = fit.gait(dict(c['gait']))
            act = keyer.bake(rig, name, c['keys'], posed, gait=gait)
        act.name = name
        assign(arm, None)
        entry = {'clip': name, 'action': name, 'kind': c['kind'], 'seconds': c.get('seconds', last)}
        if c['kind'] in ('loop', 'cycle'):
            n = c['frames']
            entry['frames'] = [1 + last * FPS * i / n for i in range(n)]
            entry['loop'] = True
            if stride:
                entry['stride'] = round(stride, 3)
        elif 'times' in c:
            entry['frames'] = [1 + round(t * FPS) for t in c['times']]
        else:
            n = c['frames']
            entry['frames'] = [round(1 + last * FPS * i / (n - 1)) for i in range(n)]
        for key in ('release', 'hit', 'item_gone', 'drop_at', 'swing'):
            if key in c:
                entry[key] = c[key]
        thin(entry, cfg.get('frames', {}).get(name), last)
        plan.append(entry)
        print('%s: %d action frames, %d drawn%s' % (name, int(act.frame_range[1]), len(entry['frames']),
                                                      ', stride %.2f m' % stride if stride else ''), flush=True)
    rig.rest()
    with open(cfg['plan'], 'w') as fh:
        json.dump(plan, fh, indent=1)
    clear_weapons(cfg, scene, rig, arm, [body], plan)
    if rig.shield is not None:
        rig.rest()
        gear3d.straps(rig, rig.shield)
    rig.W = arm.matrix_world.copy()
    rig.Wi = rig.W.inverted()
    bpy.ops.wm.save_as_mainfile(filepath=cfg['blend'], compress=True)
    print('saved', cfg['blend'], flush=True)


def stand_mount(cfg):
    """The mount's model opened and stood: facing +x by where its head is, its length as the config says, its hooves
    on the ground about the origin, its skeleton read and repaired. (scene, armature, skin, cavalry.Horse)."""
    import cavalry
    m = cfg['mount']
    bpy.ops.wm.open_mainfile(filepath=os.path.join(cfg['work'], 'models', m['body'] + '.blend'))
    scene = bpy.context.scene
    harm = next(o for o in scene.objects if o.type == 'ARMATURE')
    hbody = next(o for o in scene.objects if o.type == 'MESH' and o.parent == harm)
    hbody.name = 'mount'
    root = bpy.data.objects['rig_root']
    for pb in harm.pose.bones:
        pb.matrix_basis = Matrix()
    root.matrix_world = Matrix()
    bpy.context.view_layer.update()
    pts = fitting.body_points(hbody)
    high = pts[pts[:, 2] > pts[:, 2].min() + 0.9 * (pts[:, 2].max() - pts[:, 2].min())]
    d = high.mean(0) - pts.mean(0)
    # (Or as the config says it faces, where it was modelled standing askew.)
    turn = Matrix.Rotation(-math.radians(m['heading_deg']) if 'heading_deg' in m else -math.atan2(d[1], d[0]), 4, 'Z')
    root.matrix_world = turn
    bpy.context.view_layer.update()
    pts = fitting.body_points(hbody)
    k = m['length_m'] / float(pts[:, 0].max() - pts[:, 0].min())
    root.matrix_world = Matrix.Scale(k, 4) @ turn
    bpy.context.view_layer.update()
    pts = fitting.body_points(hbody)
    low = pts[pts[:, 2] < pts[:, 2].min() + 0.05 * m['length_m']]
    root.matrix_world = Matrix.Translation(Vector((-float(low[:, 0].mean()), -float(low[:, 1].mean()), -float(pts[:, 2].min())))) @ root.matrix_world
    bpy.context.view_layer.update()
    if m.get('shape'):
        import beasts3d
        print('  ' + beasts3d.shape(harm, hbody, m['shape']), flush=True)
    if cfg.get('wings'):
        import wings3d
        if m.get('mirror'):
            print('  ' + wings3d.mirror(harm, hbody, m['mirror']), flush=True)
        print('  ' + wings3d.rig(harm, hbody, cfg['wings']), flush=True)
    H = cavalry.Horse(harm, hbody).read()
    H.look0 = m.get('look_deg', 0.0)
    if cfg.get('worn'):
        import worn
        for it in cfg['worn']:                              # on the horse: at metres from the ground under his middle
            worn.put_on(it, scene, harm, H.neck[-1], Vector())
    print('%s: horse %s, %.2f m long; %s' % (cfg['unit'], m['body'], m['length_m'], H.describe()), flush=True)
    for line in H.repair():
        print('  repaired', line, flush=True)
    return scene, harm, hbody, H


def build_mounted(cfg):
    """A rider on a horse (cavalry.py): two models, two rigs, two sets of actions, one scene."""
    import cavalry
    m = cfg['mount']
    scene, harm, hbody, H = stand_mount(cfg)
    style = cavalry.RIDERS[cfg.get('rider', 'lance')]
    clips = cavalry.horse_clips(H, more=tuple(style.get('horse', ()) if cfg.get('body') else ()) + (('fly',) if cfg.get('wings') else ()), tune=m.get('gaits'),
                                fights=m.get('fights'), beat=(cfg.get('wings') or {}).get('beat_s', 0.7), kind=m.get('kind'))
    seconds = {}
    for name, (sec, fn) in clips.items():
        H.bake(name, sec, fn)
        seconds[name] = sec
    H.rest()
    seat, half = cavalry.seat_of(H, m.get('seat', 0.60))
    mids = {n: (H.rest_head[n] + H.rest_tail[n]) / 2 for n in H.spine}
    seat_bone = min(mids, key=lambda n: (mids[n] - seat).length)
    print('  the saddle at x %.2f, %.2f m up, the barrel %.2f m wide there; rides on %s' % (seat.x, seat.z, 2 * half, seat_bone), flush=True)
    harm['main'], harm['ref_bone'], harm['clip_prefix'] = 1, seat_bone, ''
    harm['gib_mount_head'] = json.dumps(H.neck[1:])
    harm['gib_mount_leg'] = json.dumps(next(l['bones'][1:] for l in H.legs if l['front']))
    plan = []
    rig = None
    if cfg.get('body'):
        # The rider: his own file's armature and skin, stood at the origin to be measured and posed, then set on the back.
        with bpy.data.libraries.load(os.path.join(cfg['work'], 'models', cfg['body'] + '.blend'), link=False) as (src, dst):
            dst.objects = [n for n in src.objects if n == 'Armature' or n.startswith('tripo_node')]
        rarm = next(o for o in dst.objects if o.type == 'ARMATURE')
        rbody = next(o for o in dst.objects if o.type == 'MESH')
        for o in (rarm, rbody):
            scene.collection.objects.link(o)
        rarm.name, rbody.name = 'rider_rig', 'body'
        rarm.parent = None
        bpy.context.view_layer.update()
        Bn = rarm.data.bones
        fwd = rarm.matrix_world.to_3x3() @ sum(((Bn[B + sd + 'ToeBase'].head_local - Bn[B + sd + 'Foot'].head_local) for sd in ('Left', 'Right')), Vector())
        rp = fitting.body_points(rbody)
        rk = cfg['rider_height_m'] / float(rp[:, 2].max() - rp[:, 2].min())
        rarm.matrix_world = Matrix.Scale(rk, 4) @ Matrix.Rotation(-math.atan2(fwd.y, fwd.x), 4, 'Z') @ rarm.matrix_world
        bpy.context.view_layer.update()
        rp = fitting.body_points(rbody)
        feet = (rarm.matrix_world @ Bn[B + 'LeftFoot'].head_local + rarm.matrix_world @ Bn[B + 'RightFoot'].head_local) / 2
        rarm.matrix_world = Matrix.Translation(Vector((-feet.x, -feet.y, -float(rp[:, 2].min())))) @ rarm.matrix_world
        bpy.context.view_layer.update()
        for pb in rarm.pose.bones:
            pb.rotation_mode = 'QUATERNION'
        rig = keyer.Rig(rarm)
        rig.skin = rbody
        fitting.trunk_off_arms(rig, rbody)
        upright = bpy.data.objects.new('upright', None)
        scene.collection.objects.link(upright)
        for it in cfg.get('items', []):
            attach_item(it, cfg, scene, rarm, rig, upright)
        if rig.shield is not None:
            gear3d.straps(rig, rig.shield)      # (before he is on the horse: his arm is where the shield was put on it)
        P, rclips = style['clips'](dict(seconds))
        for n, pp in P.items():      # ("couch": how he levels his weapon, where the lancer's way would run it into his own mount's neck)
            if n.startswith('COUCH') or n in ('DRAW', 'THRUST'):
                pp.update({k: tuple(v) for k, v in cfg.get('couch', {}).items()})
        if 'fly' in seconds:
            rclips.setdefault('fly', cavalry.aloft(seconds['fly']))
        snaps = {n: cavalry.seated(rig, seat, half, pp) for n, pp in P.items()}
        for name in seconds:
            kind = cavalry.KINDS.get(name, 'death')
            cavalry.bake_snaps(rig, 'rider|' + name, rclips[name], snaps, smooth=kind != 'death', loop=kind in ('loop', 'cycle'))
        rig.apply(snaps['SIT'])
        world = rarm.matrix_world.copy()
        rarm.parent, rarm.parent_type, rarm.parent_bone = harm, 'BONE', seat_bone
        bpy.context.view_layer.update()
        rarm.matrix_world = world
        rarm['clip_prefix'] = 'rider|'
        rig.rest()
    for name, sec in seconds.items():
        kind = cavalry.KINDS.get(name, 'death')
        n = cavalry.FRAMES[name]
        e = {'clip': name, 'action': name, 'kind': kind, 'seconds': sec}
        said = dict(style.get('plan', {}).get(name, {})) if cfg.get('body') else {}
        times = said.pop('times', None)
        if kind in ('loop', 'cycle'):
            e['frames'] = [1 + sec * FPS * i / n for i in range(n)]
            e['loop'] = True
            if name in H.strides:
                e['stride'] = round(H.strides[name], 3)     # what the hooves on the ground cover in a loop
        elif times:
            e['frames'] = [1 + round(t * FPS) for t in times]
        else:
            e['frames'] = sorted({round(1 + sec * FPS * i / (n - 1)) for i in range(n)})
        e.update(said)
        if not times:
            thin(e, cfg.get('frames', {}).get(name), sec)
        plan.append(e)
    with open(cfg['plan'], 'w') as fh:
        json.dump(plan, fh, indent=1)
    if rig is not None:
        clear_weapons(cfg, scene, rig, rarm, [rbody, hbody], plan, ref_bone=seat_bone, stand_arm=harm)
    bpy.ops.wm.save_as_mainfile(filepath=cfg['blend'], compress=True)
    print('saved', cfg['blend'], flush=True)


def base_image(ob):
    for m in ob.data.materials:
        if m and m.use_nodes:
            for n in m.node_tree.nodes:
                if n.type == 'TEX_IMAGE' and n.image and any(l.to_socket.name == 'Base Color' for l in n.outputs[0].links):
                    return n.image
    return None


if __name__ == '__main__':
    if len(sys.argv) < 3 or sys.argv[1] != 'build':
        sys.exit(__doc__)
    build(load_config(sys.argv[2]))
