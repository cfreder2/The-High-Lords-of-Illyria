"""The hyena-folk's standing, prowling, running and slashing, made as the other units' are (motion.py, styles.py) and put into
her blend in place of the ones keyed by hand; her other clips (her own Tripo ones, the throw, the deaths) are left alone.

    python -I tools/models/soldiers/hyena_motion.py [hyena_all.blend] [hyena_moving.blend]"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy  # noqa: E402
from mathutils import Vector  # noqa: E402

import fit as fitting  # noqa: E402
import keyer  # noqa: E402
import motion  # noqa: E402
import styles  # noqa: E402
from keyer import lean  # noqa: E402
from motion import replace  # noqa: E402

HERS = os.path.expanduser('~/Downloads/hyena_parts/work/')
args = [a for a in sys.argv[1:] if not a.startswith('-')]
SRC, DST = (args + [HERS + 'hyena_all.blend', HERS + 'hyena_moving.blend'][len(args):])[:2]
bpy.ops.wm.open_mainfile(filepath=SRC)
scene, D = bpy.context.scene, bpy.data
sword = D.objects['scimitar']
arm = next(o for o in scene.objects if o.type == 'ARMATURE')
body = next(o for o in scene.objects if o.type == 'MESH' and o.parent == arm and o.parent_type != 'BONE')
if arm.animation_data:
    arm.animation_data.action = None
rig = keyer.Rig(arm)
rig.rest()
turn = sword.matrix_world.to_quaternion()
hand = rig.rot('RightHand').inverted()
rig.sword, rig.blade_local, rig.flat_local = sword, hand @ (turn @ Vector((1, 0, 0))), hand @ (turn @ Vector((0, 0, 1)))
fit = fitting.Fit(rig, body)
fit.options({})
print('hyena: ' + fit.describe())

# In a man's measures, as styles.py's: her hips low, her chest hung forward (her rest pose has the hunch in it), her head up.
FIST = {'Right': 65, 'Left': 25}
wrist, el, blade, edge = styles._by_the_side(4, 34, 14, droop=8)
HOME = dict(feet={'Left': (0.14, 0.14, 12), 'Right': (-0.14, -0.15, -26)}, hips=(0.0, 0.0, 0.93), hips_rot=lean(pitch=4, turn=-10), chest=lean(pitch=8, turn=-8),
            head=lean(pitch=-6), fist=FIST, sword_off=wrist, sword_el_off=el, blade=blade, edge=edge,
            shield_hand=(0.26, 0.28, 0.98), shield_elbow=(-0.02, 0.42, 1.12))
P = {'HOME': HOME,
     'LOOK_L': dict(HOME, hips=(0.0, 0.03, 0.92), hips_rot=lean(pitch=4, turn=-6, roll=3), chest=lean(pitch=9, turn=0, roll=-2), head=lean(turn=36, pitch=-8)),
     'LOOK_R': dict(HOME, hips=(0.0, -0.03, 0.91), hips_rot=lean(pitch=5, turn=-14, roll=-3), chest=lean(pitch=11, turn=-14, roll=2), head=lean(turn=-36, pitch=-4))}
SET = {'Left': (0.18, 0.14, 10), 'Right': (-0.24, -0.15, -42)}
STEP = {'Left': (0.42, 0.14, 6), 'Right': (-0.24, -0.15, -36, 0.0, 28)}
CUT = dict(HOME)
CUT.pop('sword_off'), CUT.pop('sword_el_off')
P['COCK'] = dict(CUT, feet=SET, hips=(-0.07, 0.0, 0.92), hips_rot=lean(pitch=0, turn=-36), chest=lean(pitch=-8, turn=-54), head=lean(pitch=-4, turn=-4), Right_lift=8,
                 sword_hand=(-0.16, -0.42, 1.60), sword_elbow=(-0.20, -0.66, 1.32), blade=(-0.60, 0.10, 0.70), edge=(0.6, 0, 0.7),
                 shield_hand=(0.44, 0.06, 1.24), shield_elbow=(0.18, 0.42, 1.14))
P['OVER'] = dict(CUT, feet=STEP, hips=(0.07, 0.0, 0.88), hips_rot=lean(pitch=6, turn=4), chest=lean(pitch=2, turn=-14), head=lean(pitch=-8), Right_lift=10,
                 sword_hand=(0.30, -0.42, 1.62), sword_elbow=(0.16, -0.64, 1.38), blade=(-0.30, -0.12, 0.94), edge=(0.95, 0, 0.3),
                 shield_hand=(0.26, 0.30, 1.02), shield_elbow=(0.0, 0.50, 1.12))
P['SLASH'] = dict(CUT, feet=STEP, hips=(0.16, 0.0, 0.83), hips_rot=lean(pitch=9, turn=18), chest=lean(pitch=16, turn=22), head=lean(pitch=-14), Right_shrug=14,
                  sword_hand=(0.72, -0.12, 1.10), sword_elbow=(0.40, -0.42, 1.08), blade=(0.90, 0.20, 0.16), edge=(0.2, 0.2, -1),
                  shield_hand=(0.0, 0.40, 1.00), shield_elbow=(-0.18, 0.52, 1.16))
P['PAST'] = dict(CUT, feet=STEP, hips=(0.18, 0.02, 0.80), hips_rot=lean(pitch=12, turn=26), chest=lean(pitch=24, turn=40), head=lean(pitch=-18), Right_shrug=16,
                 sword_hand=(0.62, 0.22, 0.86), sword_elbow=(0.48, -0.20, 1.00), blade=(0.50, 0.80, -0.36), edge=(-0.7, 0.5, -0.4),
                 shield_hand=(-0.16, 0.42, 1.04), shield_elbow=(-0.32, 0.52, 1.22))


def low(p, ph, way):
    w, e, b, d = styles._by_the_side(4 + 15 * way, 32 + 6 * way, 13, droop=16 + 12 * way)
    p.update(sword_off=w, sword_el_off=e, blade=b, edge=d)


def loping(p, ph, way):
    w, e, b, d = styles._by_the_side(-14 + 24 * way, 56 + 10 * way, 20, droop=26 + 16 * way)
    p.update(sword_off=w, sword_el_off=e, blade=b, edge=d)


walk = replace(styles.MARCH, period=0.90, stride=1.34, high=0.90, chest=9, head=-9, pitch=6, turn=9, drop=6, sway=0.032, counter=10, roll=4, nod=3, arm=24, elbow=26,
               bob=0.018, wide=0.075)
run = replace(styles.RUNNING, period=0.48, stride=2.9, duty=0.32, high=0.88, chest=17, head=-20, pitch=12, bob=0.045, nod=6, counter=12, lift=0.20)
base = dict(fist=FIST)
clips = {'idle': styles._smooth([(0.0, 'HOME'), (1.0, 'LOOK_L'), (1.5, 'LOOK_L'), (2.4, 'LOOK_R'), (2.8, 'LOOK_R'), (86 / 24, 'HOME')], P, 'loop', breath=1.8),
         'walk': styles._stepping(walk, base, ('Left',), low), 'run': styles._stepping(run, base, ('Left',), loping),
         'attack': styles._smooth([(0.0, 'HOME'), (0.24, 'COCK'), (0.32, 'OVER'), (0.40, 'SLASH'), (0.50, 'PAST'), (0.62, 'PAST'), (1.0, 'HOME')], P)}
import clearance  # noqa: E402
import limbs  # noqa: E402

sword['tripo_item'] = '{"hold": "grip", "hand": "Right"}'
for name, c in clips.items():
    loop = c['kind'] in ('loop', 'cycle')
    old = D.actions.get(name)
    act = motion.bake(rig, fit, name, c['fn'], c['seconds'], keyer.FPS, loop)
    arm.animation_data.action = None
    if old:
        D.actions.remove(old)
    act.name = name
    limbs.settle(rig, body, act, scene, loop=loop)
    for r in clearance.settle(rig, [body], [sword], act, scene, loop=loop) + limbs.settle(rig, body, act, scene, fix=False):
        print('  %-8s %-10s in him %.1f cm at most, %d frames past what is allowed' % (name, r['item'], r['after_cm'], r['frames_left']))
    print('  %s: %d frames%s' % (name, int(act.frame_range[1]), ', stride %.2f m' % (c['stride'] * fit.S) if 'stride' in c else ''), flush=True)
rig.rest()
bpy.ops.wm.save_as_mainfile(filepath=DST, compress=True)
print('saved', DST)
