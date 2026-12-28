"""How a unit fights, as key poses and timed clips: each style returns the poses (written for the knight: a man with
his hips at 1.04 m, poses.py's space) and the clips made of them. unit.py fits them to the model (fit.py) and bakes
them with the keyer. A new way of fighting is a new function here, named in the unit's config as "style".

A clip: keys [(seconds, pose, ease)], how it is drawn (kind: loop, cycle, still, death), the times its frames are
taken at, and what the game needs (stride from the gait, release, loop)."""
import math

from mathutils import Vector

import poses as KP
from keyer import lean
from motion import Gait, arm, carried, foot, keyed, replace, stride

FIST = {'Right': 65, 'Left': 30}


def _deaths(P, home='HOME', frames=8, flinch=None):
    """The flinch and the four deaths every man-shaped unit shares: the knight's, begun from the unit's own idle."""
    for name in ('HIT', 'DB_STRUCK', 'DB_STAGGER1', 'DB_STAGGER2', 'DB_FALLING', 'DB_IMPACT', 'DB_SETTLE',
                 'DF_STRUCK', 'DF_STUMBLE', 'DF_FALLING', 'DF_IMPACT', 'DF_SETTLE',
                 'DC_STRUCK', 'DC_KNEEL', 'DC_SLUMP', 'BURN_A', 'BURN_B', 'BURN_KNEES', 'BURN_DOWN'):
        p = dict(getattr(KP, name), fist={'Right': 30, 'Left': 30})
        if name in ('HIT', 'DB_STRUCK', 'DF_STRUCK', 'DC_STRUCK'):
            p['feet'] = dict(P[home]['feet'])     # struck where he stands
        if name == 'DC_STRUCK':
            p.update(sword_hand=(0.22, -0.50, 0.92), sword_elbow=(-0.10, -0.55, 1.15), blade=(0.55, -0.55, -0.62))
            p.update(shield_hand=(0.38, 0.28, 1.12), shield_elbow=(0.10, 0.62, 0.95))
        if name == 'DC_SLUMP':     # on his side: both arms flung out before him, not folded under a thick chest; the
            # lower (right) arm reaching out past his head as a man lies on his side, its armpit open, not under his ribs
            p.update(sword_hand=(0.50, -0.92, 0.10), sword_elbow=(0.30, -0.80, 0.30), shield_hand=(0.66, 0.05, 0.22), shield_elbow=(0.35, 0.30, 0.60))
        if name == 'DC_KNEEL':
            # Toppling from his knees onto his right side, a man puts that arm out to the ground: it goes out and
            # down before he lands on it, not through his own side as the chest rolls over it.
            P['DC_TOPPLE'] = dict(p, hips=(-0.02, -0.08, 0.42), hips_rot=lean(pitch=5, roll=-35), chest=lean(pitch=28, roll=-45),
                                  head=lean(pitch=30, roll=-35), sword_hand=(0.42, -0.80, 0.22), sword_elbow=(0.18, -0.75, 0.55),
                                  blade=(0.6, -0.6, -0.2), shield_hand=(0.30, 0.20, 0.55), shield_elbow=(0.0, 0.42, 0.60))
        if name in ('DC_KNEEL', 'BURN_KNEES'):
            p.update(sword_hand=(0.28, -0.52, 0.50), sword_elbow=(-0.05, -0.60, 0.80), blade=(0.70, -0.62, -0.35))
            p.update(shield_hand=(0.30, 0.42, 0.62), shield_elbow=(-0.05, 0.62, 0.70))
        P[name] = p
    return {
        'flinch': dict(keys=[(0.0, home, 'linear'), (0.10, 'HIT', 'out'), (0.18, 'HIT', 'linear'), (0.60, home, 'ease')],
                       kind='still', times=flinch or [0.0, 0.0833, 0.2083, 0.375], seconds=0.60),
        'die_back': dict(keys=[(0.0, home, 'linear'), (0.10, 'DB_STRUCK', 'out'), (0.35, 'DB_STAGGER1', 'ease'),
                               (0.55, 'DB_STAGGER2', 'ease'), (0.80, 'DB_FALLING', 'in'), (0.95, 'DB_IMPACT', 'in'),
                               (1.15, 'DB_SETTLE', 'out'), (1.5, 'DB_SETTLE', 'linear')], kind='death', frames=frames),
        'die_front': dict(keys=[(0.0, home, 'linear'), (0.10, 'DF_STRUCK', 'out'), (0.38, 'DF_STUMBLE', 'ease'),
                                (0.65, 'DF_FALLING', 'in'), (0.82, 'DF_IMPACT', 'in'), (1.0, 'DF_SETTLE', 'out'),
                                (1.4, 'DF_SETTLE', 'linear')], kind='death', frames=frames),
        'die_crumple': dict(keys=[(0.0, home, 'linear'), (0.12, 'DC_STRUCK', 'out'), (0.55, 'DC_KNEEL', 'in'),
                                  (0.75, 'DC_KNEEL', 'linear'), (0.97, 'DC_TOPPLE', 'in'), (1.15, 'DC_SLUMP', 'out'), (1.5, 'DC_SLUMP', 'linear')],
                            kind='death', frames=frames),
        'die_burn': dict(keys=[(0.0, home, 'linear'), (0.2, 'BURN_A', 'out'), (0.45, 'BURN_B', 'ease'), (0.7, 'BURN_A', 'ease'),
                               (0.95, 'BURN_B', 'ease'), (1.3, 'BURN_KNEES', 'in'), (1.45, 'BURN_KNEES', 'linear'),
                               (1.8, 'BURN_DOWN', 'in'), (2.2, 'BURN_DOWN', 'linear')], kind='death', frames=12, drop_at=4),
    }


def thrower(cfg):
    """A man who carries something in his right hand and throws it overhand (the dwarven grenadier's satchel)."""
    HOME = dict(KP.RELAXED, sword_hand=(0.05, -0.30, 0.86), sword_elbow=(-0.25, -0.32, 1.10),
                shield_hand=(0.05, 0.30, 0.86), shield_elbow=(-0.25, 0.32, 1.10), fist=FIST)
    P = {'HOME': HOME,
         'BREATHE': dict(HOME, hips=(0.0, 0.0, 1.012), chest=lean(pitch=6)),
         'LOOK_L': dict(HOME, hips=(0.0, 0.0, 1.02), chest=lean(pitch=2, turn=8), head=lean(turn=38, pitch=-4)),
         'LOOK_R': dict(HOME, hips=(0.0, 0.0, 1.015), chest=lean(pitch=3, turn=-8), head=lean(turn=-38, pitch=-4))}
    # Walking: the arms swing against the legs, the satchel hand less than the free one.
    W = dict(HOME, hips_rot=lean(pitch=2), chest=lean(pitch=4))
    P['WALK_PASS'] = dict(W, hips=(0.0, 0.0, 0.985))
    P['WALK_R'] = dict(W, hips=(0.0, 0.0, 0.95), hips_rot=lean(pitch=2, turn=6), chest=lean(pitch=4, turn=-5),
                       sword_hand=(-0.10, -0.31, 0.88), shield_hand=(0.26, 0.28, 0.92))
    P['WALK_L'] = dict(W, hips=(0.0, 0.0, 0.95), hips_rot=lean(pitch=2, turn=-6), chest=lean(pitch=4, turn=5),
                       sword_hand=(0.20, -0.29, 0.90), shield_hand=(-0.14, 0.31, 0.90))
    # Running: leaning in, elbows bent, fists pumping.
    R = dict(HOME, hips=(0.08, 0.0, 0.93), hips_rot=lean(pitch=10), chest=lean(pitch=18), head=lean(pitch=-8),
             sword_hand=(0.12, -0.27, 1.08), sword_elbow=(-0.25, -0.40, 1.15),
             shield_hand=(0.12, 0.27, 1.08), shield_elbow=(-0.25, 0.40, 1.15), fist={'Right': 65, 'Left': 60})
    P['RUN_UP'] = R
    P['RUN_R'] = dict(R, hips=(0.08, 0.0, 0.87), chest=lean(pitch=18, turn=-10),
                      sword_hand=(-0.12, -0.30, 1.02), sword_elbow=(-0.40, -0.40, 1.30),
                      shield_hand=(0.38, 0.20, 1.22), shield_elbow=(0.0, 0.42, 1.00))
    P['RUN_L'] = dict(R, hips=(0.08, 0.0, 0.87), chest=lean(pitch=18, turn=10),
                      sword_hand=(0.38, -0.20, 1.22), sword_elbow=(0.0, -0.42, 1.00),
                      shield_hand=(-0.12, 0.30, 1.02), shield_elbow=(-0.40, 0.40, 1.30))
    # The throw, right-handed and overhand: left foot forward, the satchel swung back and high, over, and through.
    STEP = {'Left': (0.24, 0.15, 10), 'Right': (-0.20, -0.16, -35)}
    T = dict(HOME, feet=STEP)
    P['THROW_BACK'] = dict(T, hips=(-0.06, 0.0, 0.99), hips_rot=lean(turn=-25), chest=lean(pitch=-10, turn=-45),
                           head=lean(pitch=-8),
                           sword_hand=(-0.38, -0.40, 1.62), sword_elbow=(-0.30, -0.60, 1.25),
                           shield_hand=(0.45, 0.16, 1.38), shield_elbow=(0.15, 0.45, 1.15))
    P['THROW_OVER'] = dict(T, hips=(0.05, 0.0, 0.98), hips_rot=lean(pitch=6, turn=5), chest=lean(pitch=10, turn=20),
                           head=lean(pitch=-8),
                           sword_hand=(0.38, -0.18, 1.92), sword_elbow=(0.10, -0.45, 1.60),
                           shield_hand=(0.15, 0.30, 1.05), shield_elbow=(-0.15, 0.45, 1.10))
    P['THROW_THROUGH'] = dict(T, hips=(0.10, 0.0, 0.93), hips_rot=lean(pitch=12, turn=20), chest=lean(pitch=28, turn=38),
                              head=lean(pitch=-12),
                              sword_hand=(0.48, 0.08, 0.95), sword_elbow=(0.30, -0.30, 1.15),
                              shield_hand=(-0.15, 0.32, 0.98), shield_elbow=(-0.35, 0.42, 1.15),
                              fist={'Right': 15, 'Left': 30})
    # A cheer: both fists up, pumped twice.
    C = dict(HOME, chest=lean(pitch=-6), head=lean(pitch=-18), fist={'Right': 65, 'Left': 65})
    P['CEL_UP'] = dict(C, hips=(0.0, 0.0, 1.03),
                       sword_hand=(0.08, -0.30, 1.98), sword_elbow=(0.0, -0.55, 1.70),
                       shield_hand=(0.08, 0.30, 1.98), shield_elbow=(0.0, 0.55, 1.70))
    P['CEL_PUMP'] = dict(C, hips=(0.0, 0.0, 0.97), head=lean(pitch=-8),
                         sword_hand=(0.14, -0.34, 1.60), sword_elbow=(0.0, -0.60, 1.30),
                         shield_hand=(0.14, 0.34, 1.60), shield_elbow=(0.0, 0.60, 1.30))
    step = cfg.get('step', 1.0)
    clips = {
        'idle': dict(keys=[(0.0, 'HOME', 'linear'), (0.7, 'BREATHE', 'ease'), (1.3, 'LOOK_L', 'ease'), (1.8, 'LOOK_L', 'linear'),
                           (2.5, 'LOOK_R', 'ease'), (2.9, 'LOOK_R', 'linear'), (3.4, 'HOME', 'ease')], kind='loop', frames=8),
        'walk': dict(keys=[(0.0, 'WALK_PASS', 'linear'), (0.2, 'WALK_R', 'linear'), (0.4, 'WALK_PASS', 'linear'),
                           (0.6, 'WALK_L', 'linear'), (0.8, 'WALK_PASS', 'linear')], kind='cycle', frames=8,
                     gait=dict(period=0.8, swing=0.40, lift=0.09,
                               feet={'Left': (0.36 * step, -0.29 * step, 0.15, 6, 0.6), 'Right': (0.36 * step, -0.29 * step, -0.15, -6, 0.1)})),
        'run': dict(keys=[(0.0, 'RUN_UP', 'linear'), (0.175, 'RUN_R', 'linear'), (0.3, 'RUN_UP', 'linear'),
                          (0.425, 'RUN_L', 'linear'), (0.5, 'RUN_UP', 'linear')], kind='cycle', frames=8,
                    gait=dict(period=0.5, swing=0.68, lift=0.20,
                              feet={'Left': (0.47 * step, -0.39 * step, 0.12, 6, 0.0), 'Right': (0.47 * step, -0.39 * step, -0.12, -6, 0.5)})),
        'attack': dict(keys=[(0.0, 'HOME', 'linear'), (0.30, 'THROW_BACK', 'ease'), (0.38, 'THROW_BACK', 'linear'),
                             (0.48, 'THROW_OVER', 'in'), (0.58, 'THROW_THROUGH', 'out'), (0.70, 'THROW_THROUGH', 'linear'),
                             (1.05, 'HOME', 'ease')], kind='still',
                       times=[0.0, 0.125, 0.25, 0.3333, 0.4167, 0.5, 0.5833, 0.7083, 0.875], release=0.5, item_gone=0.5, swing=True),
        'celebrate': dict(keys=[(0.0, 'HOME', 'linear'), (0.35, 'CEL_UP', 'out'), (0.65, 'CEL_PUMP', 'ease'), (0.95, 'CEL_UP', 'out'),
                                (1.25, 'CEL_PUMP', 'ease'), (1.55, 'CEL_UP', 'out'), (1.9, 'CEL_UP', 'linear'), (2.4, 'HOME', 'ease')],
                          kind='loop', frames=12),
    }
    clips.update(_deaths(P))
    order = ['idle', 'walk', 'run', 'attack', 'flinch', 'die_back', 'die_front', 'die_crumple', 'die_burn', 'celebrate']
    return P, {k: clips[k] for k in order}


def dwarf_thrower(cfg):
    """The dwarven grenadier, keyed for a dwarf: a sturdy wide stance, a short heavy stride that rocks him over each
    planted foot with his shoulders rolling against his hips, and an overarm throw with his whole trunk in it."""
    WIDE = {'Left': (0.0, 0.19, 14), 'Right': (0.0, -0.19, -14)}
    HOME = dict(KP.RELAXED, feet=WIDE, hips=(0.0, 0.0, 1.0), chest=lean(pitch=4), head=lean(pitch=-2),
                sword_hand=(0.13, -0.54, 0.98), sword_elbow=(-0.24, -0.62, 1.12),
                shield_hand=(0.12, 0.34, 0.95), shield_elbow=(-0.25, 0.50, 1.10), fist={'Right': 65, 'Left': 45})
    P = {'HOME': HOME,
         # Breathing: the chest fills (up and back, the shoulders lifting), then empties and settles.
         'IN': dict(HOME, hips=(0.0, 0.0, 1.005), chest=lean(pitch=1), head=lean(pitch=-4), Left_lift=5, Right_lift=5,
                    sword_hand=(0.12, -0.53, 0.99), shield_hand=(0.12, 0.36, 0.97)),
         'OUT': dict(HOME, hips=(0.0, 0.0, 0.985), chest=lean(pitch=7), head=lean(pitch=0)),
         # His weight onto his left leg, a look to the left; then to the right, a hitch of the satchel.
         'SHIFT_L': dict(HOME, hips=(0.0, 0.05, 0.99), hips_rot=lean(roll=4), chest=lean(pitch=4, roll=-3, turn=10),
                         head=lean(turn=38, pitch=-3)),
         'SHIFT_R': dict(HOME, hips=(0.0, -0.05, 0.99), hips_rot=lean(roll=-4), chest=lean(pitch=5, roll=3, turn=-10),
                         head=lean(turn=-35, pitch=-3), Right_lift=6,
                         sword_hand=(0.14, -0.57, 1.03), sword_elbow=(-0.22, -0.66, 1.15))}
    # The throw, overarm. He sinks and swings the satchel back and low (the free hand out at the mark), rears up with
    # it behind his head, steps onto his left foot as his hips and chest come round and the elbow leads the hand over,
    # lets go with the arm long and high, and follows through across his body, his right heel coming off the ground.
    # Reared and leading, the elbow is out at his side and the hand above it, clear of his helmet and beard.
    STEP0 = {'Left': (0.10, 0.19, 12), 'Right': (-0.12, -0.19, -30)}
    STEP1 = {'Left': (0.30, 0.17, 6), 'Right': (-0.16, -0.19, -35)}
    STEP2 = {'Left': (0.30, 0.17, 6), 'Right': (-0.05, -0.19, -20, 0.06)}
    T = dict(HOME, fist={'Right': 65, 'Left': 20})
    P['T_SINK'] = dict(T, feet=STEP0, hips=(-0.06, -0.03, 0.90), hips_rot=lean(pitch=4, turn=-25), chest=lean(pitch=12, turn=-45),
                       head=lean(pitch=-6, turn=5), Right_shrug=-12,
                       sword_hand=(-0.40, -0.42, 0.95), sword_elbow=(-0.45, -0.60, 1.25),
                       shield_hand=(0.42, 0.22, 1.25), shield_elbow=(0.10, 0.50, 1.10))
    P['T_REAR'] = dict(T, feet=STEP0, hips=(-0.10, -0.04, 0.99), hips_rot=lean(pitch=-4, turn=-35), chest=lean(pitch=-14, turn=-60),
                       head=lean(pitch=-8, turn=5), Right_shrug=-15, Right_lift=10,
                       sword_hand=(-0.42, -0.40, 1.74), sword_elbow=(-0.30, -0.70, 1.48),
                       shield_hand=(0.48, 0.18, 1.45), shield_elbow=(0.15, 0.48, 1.20))
    P['T_LEAD'] = dict(T, feet=STEP1, hips=(0.08, 0.02, 0.94), hips_rot=lean(pitch=4, turn=5), chest=lean(pitch=2, turn=-15),
                       head=lean(pitch=-6), Right_lift=14,
                       sword_hand=(-0.10, -0.42, 1.90), sword_elbow=(0.15, -0.66, 1.58),
                       shield_hand=(0.30, 0.34, 1.12), shield_elbow=(-0.10, 0.52, 1.15))
    P['T_LOOSE'] = dict(T, feet=STEP1, hips=(0.16, 0.04, 0.93), hips_rot=lean(pitch=10, turn=22), chest=lean(pitch=18, turn=30),
                        head=lean(pitch=-14), Right_shrug=14, Right_lift=10, fist={'Right': 5, 'Left': 30},
                        sword_hand=(0.62, -0.10, 1.88), sword_elbow=(0.30, -0.40, 1.55),
                        shield_hand=(0.0, 0.36, 0.98), shield_elbow=(-0.30, 0.50, 1.15))
    P['T_THROUGH'] = dict(T, feet=STEP2, hips=(0.20, 0.05, 0.88), hips_rot=lean(pitch=16, turn=32), chest=lean(pitch=34, turn=48),
                          head=lean(pitch=-18), Right_shrug=16, fist={'Right': 10, 'Left': 30},
                          sword_hand=(0.50, 0.16, 0.86), sword_elbow=(0.36, -0.30, 1.12),
                          shield_hand=(-0.22, 0.36, 1.02), shield_elbow=(-0.45, 0.48, 1.25))
    P['T_BACK'] = dict(T, feet=STEP0, hips=(0.04, 0.0, 0.95), hips_rot=lean(pitch=6, turn=8), chest=lean(pitch=12, turn=10),
                       sword_hand=(0.22, -0.44, 0.97), sword_elbow=(-0.10, -0.60, 1.10), fist={'Right': 25, 'Left': 30})
    # The cheer: the free fist punched up, a stamp either side; the satchel held out clear at his side (a sack on a
    # cord swung overhead would hang down through his own shoulder).
    C = dict(HOME, chest=lean(pitch=-6), head=lean(pitch=-18), fist={'Right': 65, 'Left': 65})
    P['C_UP'] = dict(C, hips=(0.0, 0.0, 1.03), Left_lift=12,
                     sword_hand=(0.14, -0.46, 1.00), sword_elbow=(-0.25, -0.60, 1.15),
                     shield_hand=(0.10, 0.32, 2.0), shield_elbow=(0.0, 0.60, 1.70))
    P['C_DOWN_L'] = dict(C, feet={'Left': (0.0, 0.19, 14), 'Right': (0.0, -0.19, -14, 0.10)}, hips=(0.0, 0.05, 0.93),
                         hips_rot=lean(roll=5), chest=lean(pitch=2, roll=6), head=lean(pitch=-8),
                         sword_hand=(0.12, -0.46, 0.96), sword_elbow=(-0.25, -0.60, 1.12),
                         shield_hand=(0.16, 0.36, 1.50), shield_elbow=(0.0, 0.65, 1.25))
    P['C_DOWN_R'] = dict(C, feet={'Left': (0.0, 0.19, 14, 0.10), 'Right': (0.0, -0.19, -14)}, hips=(0.0, -0.05, 0.93),
                         hips_rot=lean(roll=-5), chest=lean(pitch=2, roll=-6), head=lean(pitch=-8),
                         sword_hand=(0.12, -0.46, 0.96), sword_elbow=(-0.25, -0.60, 1.12),
                         shield_hand=(0.16, 0.38, 1.55), shield_elbow=(0.0, 0.65, 1.25))
    # The walk rocks him over each foot, his shoulders rolling against his hips; the run is a barrelling trot, head down.
    step = cfg.get('step', 1.0)

    def clear(p, ph, way):
        p['sword_off'] = p['sword_off'] + Vector((0.06, -0.13, 0.03))       # the satchel hangs clear of his thigh
        p['sword_el_off'] = p['sword_el_off'] + Vector((0.0, -0.10, 0.03))
    walk = replace(MARCH, period=0.84, stride=1.22 * step, wide=0.15, toe=14, strike=14, push=32, bob=0.022, stamp=0.014, sway=0.05, turn=10, drop=5, counter=10, roll=6,
                   chest=7, head=-3, arm=26, elbow=24, out=28)
    run = replace(RUNNING, period=0.54, stride=2.1 * step, wide=0.12, toe=9, lift=0.13, sway=0.025, chest=22, head=-13, counter=12, roll=4, out=26)
    clips = {
        'idle': dict(keys=[(0.0, 'HOME', 'linear'), (0.5, 'IN', 'ease'), (1.0, 'OUT', 'ease'), (1.5, 'SHIFT_L', 'ease'), (2.0, 'SHIFT_L', 'linear'),
                           (2.4, 'IN', 'ease'), (2.9, 'SHIFT_R', 'ease'), (3.4, 'SHIFT_R', 'linear'), (4.0, 'HOME', 'ease')],
                     kind='loop', frames=12),
        'walk': _stepping(_tuned(cfg, 'walk', walk), HOME, hold=clear),
        'run': _stepping(_tuned(cfg, 'run', run), dict(HOME, fist={'Right': 65, 'Left': 65}), hold=clear, frames=10),
        'attack': dict(keys=[(0.0, 'HOME', 'linear'), (0.25, 'T_SINK', 'ease'), (0.50, 'T_REAR', 'ease'), (0.56, 'T_REAR', 'linear'),
                             (0.66, 'T_LEAD', 'in'), (0.75, 'T_LOOSE', 'linear'), (0.87, 'T_THROUGH', 'out'), (1.0, 'T_THROUGH', 'linear'),
                             (1.25, 'T_BACK', 'ease'), (1.45, 'HOME', 'ease')], kind='still',
                       times=[0.0, 0.0833, 0.1667, 0.25, 0.375, 0.5, 0.5833, 0.6667, 0.7083, 0.75, 0.7917, 0.875, 1.0, 1.125, 1.25, 1.375],
                       release=0.75, item_gone=0.75, swing=True),
        'celebrate': dict(keys=[(0.0, 'HOME', 'linear'), (0.3, 'C_UP', 'out'), (0.6, 'C_DOWN_L', 'ease'), (0.9, 'C_UP', 'out'),
                                (1.2, 'C_DOWN_R', 'ease'), (1.5, 'C_UP', 'out'), (1.8, 'C_DOWN_L', 'ease'), (2.1, 'C_UP', 'out'),
                                (2.4, 'C_UP', 'linear'), (2.9, 'HOME', 'ease')], kind='loop', frames=16),
    }
    for name in ('idle', 'attack', 'celebrate'):
        c = clips[name]
        more = {k: v for k, v in c.items() if k not in ('keys', 'kind')}
        clips[name] = _smooth([k[:2] for k in c['keys']], P, c['kind'], breath=2.0 if name == 'idle' else 0, **more)
    clips.update(_deaths(P, frames=10, flinch=[0.0, 0.0417, 0.0833, 0.1667, 0.2917, 0.4167]))
    order = ['idle', 'walk', 'run', 'attack', 'flinch', 'die_back', 'die_front', 'die_crumple', 'die_burn', 'celebrate']
    return P, {k: clips[k] for k in order}


ORDER = ['idle', 'walk', 'run', 'attack', 'flinch', 'die_back', 'die_front', 'die_crumple', 'die_burn', 'celebrate']
GRIP = {'Right': 70, 'Left': 66}        # both shut: on a hilt or shaft, on the bar behind a shield


# ---------------------------------------------------------------------------------------------- walks, runs and strokes
# Made by motion.py, a pose for every frame: what a function below gives is how a body walks (a Gait) and how it carries
# what it holds. A unit's config may change a Gait's amounts ("gait": {"walk": {...}, "run": {...}}).
MARCH = Gait(period=0.92, stride=1.44, wide=0.085, turn=7, counter=6, chest=5, roll=2.5)
RUNNING = Gait(period=0.64, stride=2.55, duty=0.37, wide=0.06, toe=4, lift=0.17, strike=4, push=52, high=0.955, bob=0.030, ahead=0.02, sway=0.012,
               turn=9, drop=4, pitch=9, chest=17, head=-7, nod=2.5, counter=11, roll=2, arm=36, hang=-4, elbow=78, bend=16, out=10, late=0.03)


def paced(which, g, v):
    """The gait g made for v metres a second (of a man whose hips stand at 1.04). A stride played faster or slower than it was
    made is what looks wrong in a walk: a marcher's long step hurried is a scuttle, a sprint slowed down floats."""
    if which == 'walk':
        # Quicker is longer and quicker both, by about the root of the speed each; and the arms and hips swing more.
        k = v / (g.stride / g.period)
        return replace(g, stride=g.stride * k ** 0.55, period=g.period / k ** 0.45, turn=g.turn * k ** 0.5, arm=g.arm * k ** 0.5, push=min(46, g.push * k ** 0.3))
    # A jog is not a slow sprint: a shorter step at nearly the same beat, hardly off the ground, the trunk upright.
    k = min(1.0, max(0.0, (v - 1.9) / 2.1))
    mix = lambda a, b: a + (b - a) * k
    period = g.period * mix(1.10, 1.0)
    return replace(g, period=period, stride=v * period, duty=mix(0.46, g.duty), lift=g.lift * mix(0.85, 1.0), push=mix(45, g.push), strike=mix(8, g.strike), high=mix(0.975, g.high),
                   pitch=g.pitch * mix(0.5, 1), chest=g.chest * mix(0.62, 1), head=g.head * mix(0.6, 1), arm=g.arm * mix(0.62, 1), bob=g.bob * mix(0.85, 1), turn=g.turn * mix(0.8, 1))


def _tuned(cfg, which, g):
    """The unit's own amounts ("gait"), and its strides made for the pace it goes at in the battle ("pace": metres a second, units.cpp's
    moveSpeed): a walk if a man of his size would walk so fast, else a jog, with a walk for when he is held up."""
    g = replace(g, **cfg.get('gait', {}).get(which, {}))
    if not cfg.get('pace'):
        return g
    v = cfg['pace'] / cfg.get('legs', 1.0)
    if v <= 1.98 or cfg.get('walks'):          # ("walks": one who does not run for anybody: an old man with a staff)
        return paced(which, g, v if which == 'walk' else 1.7 * v)
    return paced(which, g, min(1.55, 0.66 * v) if which == 'walk' else v)


def _stepping(g, base, hang=('Left', 'Right'), hold=None, frames=12):
    """A walk or a run: hold(p, ph, way) puts what he carries in his hands; way is +1 as the right arm is furthest forward."""
    def fn(t):
        ph = t / g.period
        p = stride(g, ph, base, hang)
        if hold:
            hold(p, ph, math.cos(2 * math.pi * (ph - g.late)))
        return p
    return dict(fn=fn, seconds=g.period, stride=g.stride, kind='cycle', frames=frames)


def _smooth(keys, P, kind='still', lead=None, breath=0.0, **more):
    """A stroke or a breath through key poses. breath: seconds of a breath, drawn all through it (nobody stands still)."""
    T = keys[-1][0]
    fn = keyed(keys, P, loop=kind == 'loop', lead=lead)
    if breath:
        n = max(1, round(T / breath))

        def alive(t, inner=fn):
            p = inner(t)
            b = math.sin(2 * math.pi * n * t / T)
            p['chest'] = p['chest'] @ lean(pitch=-1.3 * b)
            p['hips'] = (p['hips'][0], p['hips'][1] + 0.008 * math.sin(2 * math.pi * t / T), p['hips'][2] + 0.004 * b)
            for s in ('Left', 'Right'):
                p[s + '_lift'] += 2.2 * b
            return p
        return dict(fn=alive, seconds=T, kind=kind, **more)
    return dict(fn=fn, seconds=T, kind=kind, **more)


def _by_the_side(theta, elbow, out, droop=20.0, wide=-0.10):
    """A weapon in a hanging right hand, as a fist holds it: across the forearm, out before the thumb, its point let sink."""
    wrist, el, fore = arm(theta, elbow, out, -1.0)
    ahead = Vector((-fore.z, 0.0, fore.x)).normalized()
    d = math.radians(droop)
    return wrist, el, ahead * math.cos(d) + fore * math.sin(d) + Vector((0, wide, 0)), fore


SHIELD_MARCH = dict(off=(0.27, -0.03, -0.26), elbow=(0.02, 0.24, -0.27), face=(0.80, 0.60, 0.05))


def _shield(p, off=(0.27, -0.03, -0.26), elbow=(0.02, 0.24, -0.27), face=(0.80, 0.60, 0.05)):
    carried(p, 'Left', off, elbow)
    p['shield_face'] = p['chest'] @ Vector(face)


def _borne(p, ph, off=(0.27, -0.03, -0.26), elbow=(0.02, 0.24, -0.27), face=(0.80, 0.60, 0.05), give=1.0):
    """The shield as an arm carries it over a stride: it sinks a little late as each foot lands, and swings a little against the left leg."""
    sink = 0.011 * give * math.cos(4 * math.pi * (ph - 0.11))
    swing = -0.022 * give * math.cos(2 * math.pi * (ph - 0.06))
    _shield(p, (off[0] + swing, off[1], off[2] - sink), (elbow[0] + 0.8 * swing, elbow[1], elbow[2] - 0.6 * sink), (face[0], face[1] - 2.5 * swing, face[2]))


def _behind(p, **more):
    """A pose with the shield kept before him, upright, as his chest turns under it."""
    for k in ('shield_hand', 'shield_elbow'):
        p.pop(k, None)
    _shield(p, **more)
    return p


def hero(cfg):
    """Sword and shield. He stands in guard, left foot and shield leading, the sword back at his right hip; marches with the
    shield before his left side and the sword swinging low in his hand, jogs behind the shield with it so; and cuts with the step: hips, then chest, then arm, then blade, down through the mark and past his left knee."""
    LOWSWORD = dict(sword_hand=(0.04, -0.34, 1.00), sword_elbow=(-0.32, -0.42, 1.14), blade=(0.86, 0.04, 0.50), edge=(0.3, 0, -1))
    HOME = dict(KP.GUARD, fist=GRIP, **LOWSWORD)
    P = {k: dict(getattr(KP, k), fist=GRIP) for k in ('CEL_UP', 'CEL_PUMP', 'SALUTE')}
    P['HOME'] = HOME
    P['EASE'] = dict(HOME, hips=(0.0, 0.03, 0.965), hips_rot=lean(pitch=4, turn=-16, roll=2), chest=lean(pitch=8, turn=-4, roll=-2), head=lean(turn=30),
                     shield_hand=(0.26, 0.10, 1.16), shield_elbow=(0.22, 0.50, 1.02), shield_face=(1, 0.35, 0))
    P['WATCH'] = dict(HOME, hips=(0.0, -0.03, 0.95), hips_rot=lean(pitch=5, turn=-22, roll=-2), chest=lean(pitch=11, turn=-16, roll=2), head=lean(turn=-28),
                      sword_hand=(0.08, -0.36, 1.03), blade=(0.80, 0.0, 0.60))
    # The cut.
    SET = {'Left': (0.16, 0.15, 12), 'Right': (-0.24, -0.16, -42)}
    STEP = {'Left': (0.40, 0.14, 6), 'Right': (-0.24, -0.16, -38, 0.0, 26)}
    P['COCK'] = dict(HOME, feet=SET, hips=(-0.07, -0.02, 0.95), hips_rot=lean(pitch=0, turn=-38), chest=lean(pitch=-6, turn=-56), head=lean(pitch=2, turn=-4),
                     Right_shrug=-14, Right_lift=8, sword_hand=(-0.20, -0.42, 1.68), sword_elbow=(-0.24, -0.66, 1.36), blade=(-0.66, 0.16, 0.62),
                     edge=(0.5, 0, 0.8), shield_hand=(0.40, 0.02, 1.26), shield_elbow=(0.24, 0.42, 1.10), shield_face=(1, 0.1, 0))
    P['LEADING'] = dict(HOME, feet=STEP, hips=(0.08, 0.0, 0.92), hips_rot=lean(pitch=6, turn=6), chest=lean(pitch=5, turn=-14), head=lean(pitch=-2),
                        Right_lift=10, sword_hand=(0.26, -0.40, 1.74), sword_elbow=(0.16, -0.62, 1.44), blade=(-0.45, -0.10, 0.90), edge=(0.9, 0, 0.3),
                        shield_hand=(0.34, 0.12, 1.20), shield_elbow=(0.20, 0.50, 1.04), shield_face=(1, 0.35, 0))
    _behind(P['LEADING'], off=(0.30, -0.06, -0.20))
    P['CUT'] = dict(HOME, feet=STEP, hips=(0.15, 0.01, 0.89), hips_rot=lean(pitch=9, turn=18), chest=lean(pitch=20, turn=20), head=lean(pitch=-8),
                    Right_shrug=14, sword_hand=(0.66, -0.10, 1.26), sword_elbow=(0.36, -0.42, 1.12), blade=(0.90, 0.16, 0.30), edge=(0.3, 0.1, -1),
                    shield_hand=(0.26, 0.24, 1.12), shield_elbow=(0.06, 0.54, 1.04), shield_face=(0.8, 0.7, 0))
    _behind(P['CUT'], off=(0.27, 0.02, -0.24), face=(0.75, 0.66, 0.05))
    P['PAST'] = dict(HOME, feet=STEP, hips=(0.18, 0.03, 0.86), hips_rot=lean(pitch=13, turn=26), chest=lean(pitch=32, turn=40), head=lean(pitch=-14),
                     Right_shrug=16, sword_hand=(0.56, 0.18, 0.88), sword_elbow=(0.44, -0.24, 1.08), blade=(0.42, 0.62, -0.66), edge=(-0.6, 0.4, -0.5),
                     shield_hand=(0.12, 0.34, 1.12), shield_elbow=(-0.12, 0.56, 1.06), shield_face=(0.6, 0.9, 0))
    _behind(P['PAST'], off=(0.25, 0.04, -0.25), face=(0.70, 0.70, 0.05))
    P['GATHERED'] = dict(HOME, feet={'Left': (0.30, 0.15, 10), 'Right': (-0.22, -0.16, -40)}, hips=(0.08, 0.0, 0.92), chest=lean(pitch=15, turn=4),
                         sword_hand=(0.34, -0.20, 0.98), sword_elbow=(-0.02, -0.46, 1.10), blade=(0.90, 0.20, 0.30))
    _behind(P['GATHERED'])

    def march(p, ph, way):
        wrist, el, blade, edge = _by_the_side(2 + 15 * way, 26 + 5 * way, 12, droop=14 + 10 * way)
        p.update(sword_off=wrist, sword_el_off=el, blade=blade, edge=edge)
        _borne(p, ph)

    def charge(p, ph, way):
        # Low in a bent arm that swings with the stride, the point ahead and a little up: ready to go up over the shoulder.
        wrist, el, blade, edge = _by_the_side(-6 + 20 * way, 56 + 10 * way, 14, droop=30 + 6 * way)
        p.update(sword_off=wrist, sword_el_off=el, blade=blade, edge=edge)
        _borne(p, ph, off=(0.36, -0.12, -0.12), elbow=(0.16, 0.24, -0.22), face=(1, 0.15, 0.05), give=1.5)
    base = dict(fist=GRIP)
    clips = {
        'idle': _smooth([(0.0, 'HOME'), (1.5, 'EASE'), (2.3, 'EASE'), (3.3, 'WATCH'), (3.9, 'WATCH'), (4.8, 'HOME')], P, 'loop', breath=2.4, frames=12),
        'walk': _stepping(_tuned(cfg, 'walk', MARCH), base, (), march),
        'run': _stepping(_tuned(cfg, 'run', RUNNING), base, (), charge, frames=10),
        'attack': _smooth([(0.0, 'HOME'), (0.26, 'COCK'), (0.33, 'LEADING'), (0.40, 'CUT'), (0.50, 'PAST'), (0.62, 'PAST'), (0.82, 'GATHERED'), (1.08, 'HOME')], P,
                          hit=0.40, times=[0.0, 0.0833, 0.1667, 0.25, 0.2917, 0.3333, 0.375, 0.4167, 0.4583, 0.5, 0.625, 0.75, 0.9167]),
        'celebrate': _smooth([(0.0, 'HOME'), (0.4, 'SALUTE'), (0.8, 'SALUTE'), (1.1, 'CEL_UP'), (1.4, 'CEL_PUMP'), (1.7, 'CEL_UP'), (2.0, 'CEL_PUMP'),
                              (2.3, 'CEL_UP'), (2.6, 'CEL_UP'), (3.1, 'HOME')], P, 'loop', frames=16),
    }
    clips.update(_deaths(P, frames=10, flinch=[0.0, 0.0417, 0.0833, 0.1667, 0.2917, 0.4167]))
    return P, {k: clips[k] for k in ORDER}


def spearman(cfg):
    """Spear and round shield. A fist holds a shaft across the forearm, so the forearm slopes down to it and the point stands up
    before him, at a man's face; marching, the shaft lies back on his shoulder; at a jog he has it at the ready; and he thrusts from the
    back foot, hips and shoulder behind the point."""
    COUCH = dict(sword_hand=(0.12, -0.33, 1.08), sword_elbow=(-0.16, -0.44, 1.22), blade=(0.90, 0.07, 0.42), edge=(0.4, 0, -0.9))
    HOME = dict(KP.GUARD, fist=GRIP, shield_hand=(0.27, 0.02, 1.21), shield_elbow=(0.24, 0.45, 1.05), **COUCH)
    P = {'HOME': HOME,
         'PEER': dict(HOME, hips=(0.0, 0.03, 0.965), hips_rot=lean(pitch=4, turn=-16, roll=2), chest=lean(pitch=8, turn=-4, roll=-2), head=lean(turn=32),
                      shield_hand=(0.26, 0.06, 1.15), blade=(0.86, 0.12, 0.50)),
         'SETTLE': dict(HOME, hips=(0.0, -0.03, 0.94), hips_rot=lean(pitch=5, turn=-22, roll=-2), chest=lean(pitch=11, turn=-14, roll=2), head=lean(turn=-25),
                        sword_hand=(0.08, -0.34, 1.07), blade=(0.92, 0.02, 0.38))}
    SET = {'Left': (0.20, 0.15, 10), 'Right': (-0.26, -0.16, -45)}
    LONG = {'Left': (0.50, 0.15, 6), 'Right': (-0.30, -0.16, -38, 0.0, 30)}
    P['DRAW'] = dict(HOME, feet=SET, hips=(-0.10, -0.01, 0.92), hips_rot=lean(pitch=2, turn=-38), chest=lean(pitch=4, turn=-50), head=lean(pitch=-2),
                     Right_shrug=-14, sword_hand=(-0.20, -0.38, 1.14), sword_elbow=(-0.46, -0.50, 1.38), blade=(1, 0.05, 0.12))
    P['THRUST'] = dict(HOME, feet=LONG, hips=(0.20, 0.0, 0.84), hips_rot=lean(pitch=10, turn=16), chest=lean(pitch=20, turn=30), head=lean(pitch=-10),
                       Right_shrug=22, sword_hand=(0.66, -0.17, 1.13), sword_elbow=(0.36, -0.44, 1.34), blade=(1, 0.03, 0.10),
                       shield_hand=(0.24, 0.32, 1.22), shield_elbow=(0.04, 0.58, 1.10), shield_face=(0.7, 0.8, 0))
    _behind(P['THRUST'], off=(0.26, 0.03, -0.18), face=(0.72, 0.68, 0.05))
    P['PULL'] = dict(HOME, feet={'Left': (0.36, 0.15, 8), 'Right': (-0.28, -0.16, -42)}, hips=(0.06, 0.0, 0.90), chest=lean(pitch=12, turn=-6),
                     sword_hand=(0.16, -0.33, 1.10), blade=(0.95, 0.05, 0.28))
    P['C_UP'] = dict(HOME, hips=(0.0, 0.0, 1.0), hips_rot=lean(turn=-10), chest=lean(pitch=-6), head=lean(pitch=-18),
                     sword_hand=(0.24, -0.40, 1.80), sword_elbow=(0.0, -0.64, 1.55), blade=(-0.05, -0.08, 1), edge=(1, 0, 0),
                     shield_hand=(0.22, 0.42, 1.50), shield_elbow=(0.0, 0.62, 1.30), shield_face=(0.6, 0.8, 0.2))
    P['C_DOWN'] = dict(P['C_UP'], hips=(0.0, 0.0, 0.95), head=lean(pitch=-8), sword_hand=(0.26, -0.40, 1.52), sword_elbow=(0.0, -0.62, 1.30),
                       shield_hand=(0.24, 0.40, 1.32))

    def march(p, ph, way):
        # Sloped: the hand low before his breast, the shaft back over the shoulder, both giving with the step.
        carried(p, 'Right', (0.19 + 0.012 * way, -0.03, -0.25 + 0.010 * way), (-0.02 + 0.02 * way, -0.14, -0.29), (-0.50 + 0.03 * way, 0.02, 0.86), (0.86, 0, 0.5))
        _borne(p, ph)

    def charge(p, ph, way):
        # At the ready, point up and forward, the arm driving with the stride.
        carried(p, 'Right', (0.12 + 0.07 * way, -0.13, -0.33 + 0.02 * way), (-0.14 + 0.08 * way, -0.21, -0.20), None)
        p.update(blade=Vector((0.84, 0.07, 0.52 - 0.05 * way)), edge=Vector((0.52, 0, -0.84)))
        _borne(p, ph, off=(0.33, -0.08, -0.17), elbow=(0.12, 0.24, -0.25), face=(1, 0.30, 0.05), give=1.6)
    base = dict(fist=GRIP)
    clips = {
        'idle': _smooth([(0.0, 'HOME'), (1.4, 'PEER'), (2.0, 'PEER'), (2.9, 'SETTLE'), (3.6, 'SETTLE'), (4.4, 'HOME')], P, 'loop', breath=2.2, frames=12),
        'walk': _stepping(_tuned(cfg, 'walk', MARCH), base, (), march),
        'run': _stepping(_tuned(cfg, 'run', RUNNING), base, (), charge, frames=10),
        'attack': _smooth([(0.0, 'HOME'), (0.25, 'DRAW'), (0.37, 'THRUST'), (0.47, 'THRUST'), (0.68, 'PULL'), (0.98, 'HOME')], P, hit=0.37,
                          times=[0.0, 0.0833, 0.1667, 0.25, 0.2917, 0.3333, 0.375, 0.4167, 0.5, 0.5833, 0.7083, 0.8333]),
        'celebrate': _smooth([(0.0, 'HOME'), (0.35, 'C_UP'), (0.65, 'C_DOWN'), (0.95, 'C_UP'), (1.25, 'C_DOWN'), (1.55, 'C_UP'), (1.9, 'C_UP'), (2.5, 'HOME')],
                             P, 'loop', frames=14),
    }
    clips.update(_deaths(P, frames=10, flinch=[0.0, 0.0417, 0.0833, 0.1667, 0.2917, 0.4167]))
    return P, {k: clips[k] for k in ORDER}


def pikeman(cfg):
    """A long shaft in both hands: the pike, the devil's spear. At rest it slants up before him; he marches with it upright at
    his shoulder; runs with it lowered; and strikes by dropping the point level, drawing back and driving through it with the
    back leg, both hands on the shaft all the while."""
    STANCE = {'Left': (0.20, 0.15, 8), 'Right': (-0.22, -0.16, -42)}
    TWO = dict(two_hands=-0.42, fist={'Right': 70, 'Left': 70}, shield_hand=(0.45, 0.0, 1.2), shield_elbow=(0.16, 0.55, 0.92))
    HOME = dict(KP.RELAXED, feet=STANCE, hips=(0.0, 0.0, 0.96), hips_rot=lean(pitch=3, turn=-24), chest=lean(pitch=7, turn=-24), head=lean(),
                sword_hand=(0.10, -0.33, 1.04), sword_elbow=(-0.24, -0.42, 1.20), blade=(0.74, 0.20, 0.64), edge=(0.6, 0, -0.8), **TWO)
    P = {'HOME': HOME,
         'PEER': dict(HOME, hips=(0.0, 0.03, 0.965), hips_rot=lean(pitch=3, turn=-20, roll=2), chest=lean(pitch=6, turn=-16, roll=-2), head=lean(turn=30),
                      blade=(0.70, 0.24, 0.67)),
         'SETTLE': dict(HOME, hips=(0.0, -0.03, 0.95), hips_rot=lean(pitch=3, turn=-26, roll=-2), chest=lean(pitch=9, turn=-28, roll=2), head=lean(turn=-22),
                        blade=(0.78, 0.17, 0.60))}
    LONG = {'Left': (0.48, 0.15, 6), 'Right': (-0.30, -0.16, -40, 0.0, 28)}
    P['LEVEL'] = dict(HOME, feet={'Left': (0.24, 0.15, 8), 'Right': (-0.26, -0.16, -45)}, hips=(-0.11, -0.01, 0.91), hips_rot=lean(pitch=3, turn=-38),
                      chest=lean(pitch=5, turn=-44), head=lean(pitch=-2), Right_shrug=-14, sword_hand=(-0.22, -0.38, 1.10), sword_elbow=(-0.46, -0.52, 1.36),
                      blade=(0.99, 0.14, 0.03))
    P['DRIVE'] = dict(HOME, feet=LONG, hips=(0.22, 0.0, 0.83), hips_rot=lean(pitch=11, turn=-4), chest=lean(pitch=20, turn=2), head=lean(pitch=-10),
                      Right_shrug=16, sword_hand=(0.42, -0.24, 1.05), sword_elbow=(0.10, -0.48, 1.24), blade=(0.99, 0.10, 0.0))
    P['PULL'] = dict(HOME, feet={'Left': (0.34, 0.15, 8), 'Right': (-0.26, -0.16, -42)}, hips=(0.04, 0.0, 0.91), chest=lean(pitch=11, turn=-24),
                     sword_hand=(0.02, -0.34, 1.05), blade=(0.96, 0.16, 0.24))
    P['C_UP'] = dict(HOME, hips=(0.0, 0.0, 1.0), hips_rot=lean(turn=-6), chest=lean(pitch=-6), head=lean(pitch=-18), sword_hand=(0.26, -0.38, 1.62),
                     sword_elbow=(0.0, -0.62, 1.40), blade=(-0.04, -0.08, 1), edge=(1, 0, 0), shield_hand=(0.20, 0.36, 1.62), shield_elbow=(0.0, 0.62, 1.32))
    P['C_UP'].pop('two_hands')
    P['C_DOWN'] = dict(P['C_UP'], hips=(0.0, 0.0, 0.95), head=lean(pitch=-8), sword_hand=(0.28, -0.38, 1.40), shield_hand=(0.24, 0.38, 1.36))
    base = dict(fist={'Right': 70, 'Left': 70}, two_hands=-0.30)

    def march(p, ph, way):
        carried(p, 'Right', (0.21, -0.05, -0.27 + 0.012 * way), (-0.07, -0.10, -0.30), (0.17 + 0.03 * way, 0.08, 0.98), (1, 0, -0.1))
        p['shield_off'], p['shield_el_off'] = p['chest'] @ Vector((0.3, -0.2, 0.0)), p['chest'] @ Vector((0.16, 0.14, -0.28))

    def charge(p, ph, way):
        carried(p, 'Right', (0.08 + 0.05 * way, -0.12, -0.34), (-0.24, -0.20, -0.18), None)
        p.update(blade=Vector((0.95, 0.14, 0.26 - 0.02 * way)), edge=Vector((0, 0, -1)), two_hands=-0.42)
        p['shield_off'], p['shield_el_off'] = p['chest'] @ Vector((0.4, -0.2, -0.1)), p['chest'] @ Vector((0.16, 0.30, -0.45))
    walk = replace(MARCH, facing=-10, turn=6)
    clips = {
        'idle': _smooth([(0.0, 'HOME'), (1.5, 'PEER'), (2.1, 'PEER'), (3.0, 'SETTLE'), (3.6, 'SETTLE'), (4.4, 'HOME')], P, 'loop', breath=2.2, frames=12),
        'walk': _stepping(_tuned(cfg, 'walk', walk), base, (), march),
        'run': _stepping(_tuned(cfg, 'run', replace(RUNNING, facing=-14, counter=5)), base, (), charge, frames=10),
        'attack': _smooth([(0.0, 'HOME'), (0.27, 'LEVEL'), (0.39, 'DRIVE'), (0.50, 'DRIVE'), (0.72, 'PULL'), (1.05, 'HOME')], P, hit=0.39,
                          times=[0.0, 0.0833, 0.1667, 0.25, 0.2917, 0.3333, 0.375, 0.4167, 0.5, 0.5833, 0.7083, 0.8333]),
        'celebrate': _smooth([(0.0, 'HOME'), (0.5, 'C_UP'), (0.8, 'C_DOWN'), (1.1, 'C_UP'), (1.4, 'C_DOWN'), (1.7, 'C_UP'), (2.0, 'C_UP'), (2.7, 'HOME')],
                             P, 'loop', frames=14),
    }
    clips.update(_deaths(P, frames=10, flinch=[0.0, 0.0417, 0.0833, 0.1667, 0.2917, 0.4167]))
    return P, {k: clips[k] for k in ORDER}


LUMBER = Gait(period=1.45, stride=1.36, duty=0.64, wide=0.150, toe=14, lift=0.060, strike=14, push=36, high=0.975, bob=0.020, stamp=0.026, sway=0.050, turn=10,
              drop=6, pitch=5, chest=13, head=-3, nod=3.0, counter=11, roll=6, arm=25, hang=4, elbow=20, bend=16, out=17, late=0.07)


def giant(cfg):
    """A hill giant with a club. He stands and lumbers with it hanging in his fist, its head let down before him, his trunk
    rolling over each foot, sinking as it lands, the arms late behind the shoulders. The blow: the club swung back and up, the
    other hand taking hold as it goes over, and brought down with his back and knees; it bounces, and he hauls it up again."""
    WIDE = {'Left': (0.04, 0.19, 16), 'Right': (-0.04, -0.19, -18)}
    wrist, el, blade, edge = _by_the_side(6, 20, 17, droop=46, wide=-0.16)
    BOTH = {'Right': 70, 'Left': 60}
    HOME = dict(KP.RELAXED, feet=WIDE, hips=(0.0, 0.0, 0.975), hips_rot=lean(pitch=4), chest=lean(pitch=11), head=lean(pitch=-3), fist={'Right': 70, 'Left': 40},
                shield_hand=(0.14, 0.38, 0.90), shield_elbow=(-0.10, 0.44, 1.16), sword_off=wrist, sword_el_off=el, blade=blade, edge=edge)
    P = {'HOME': HOME,
         'IN': dict(HOME, hips=(0.0, 0.03, 0.985), hips_rot=lean(pitch=3, roll=2), chest=lean(pitch=6), Left_lift=7, Right_lift=7, head=lean(pitch=-6)),
         'SCRATCH': dict(HOME, hips=(0.0, 0.06, 0.965), hips_rot=lean(pitch=4, roll=5), chest=lean(pitch=12, roll=-4, turn=8), head=lean(turn=30, pitch=4),
                         shield_hand=(0.40, 0.20, 1.26), shield_elbow=(0.10, 0.62, 1.04)),
         'SWAY_R': dict(HOME, hips=(0.0, -0.06, 0.965), hips_rot=lean(pitch=4, roll=-5), chest=lean(pitch=12, roll=4, turn=-10), head=lean(turn=-32, pitch=2))}
    SET = {'Left': (0.18, 0.19, 12), 'Right': (-0.22, -0.20, -32)}
    STEP = {'Left': (0.40, 0.19, 8), 'Right': (-0.24, -0.20, -30, 0.0, 24)}
    TWO = dict(two_hands=0.115, fist=BOTH)
    P['BACK'] = dict(HOME, feet=SET, hips=(-0.06, -0.03, 0.90), hips_rot=lean(pitch=6, turn=-26), chest=lean(pitch=15, turn=-46), head=lean(pitch=-4), Right_shrug=-12,
                     sword_off=(-0.26, -0.26, -0.40), sword_el_off=(-0.10, -0.30, -0.12), blade=(0.05, -0.45, -0.85), edge=(-0.98, 0, -0.10),
                     shield_hand=(0.42, 0.16, 1.22), shield_elbow=(0.14, 0.48, 1.12))
    P['LIFT'] = dict(HOME, feet=SET, hips=(-0.09, -0.03, 0.93), hips_rot=lean(pitch=2, turn=-28), chest=lean(pitch=3, turn=-46), head=lean(pitch=-4),
                     sword_hand=(-0.34, -0.66, 1.42), sword_elbow=(-0.20, -0.50, 1.24), blade=(-0.62, -0.10, -0.10), edge=(-0.2, 0, 0.95),
                     shield_hand=(0.36, 0.04, 1.42), shield_elbow=(0.24, 0.44, 1.26))
    P['UP'] = dict(HOME, feet=SET, hips=(-0.10, -0.02, 0.98), hips_rot=lean(pitch=-3, turn=-26), chest=lean(pitch=-10, turn=-38), head=lean(pitch=-4), Right_lift=14,
                   Left_lift=10, sword_hand=(0.02, -0.26, 1.86), sword_elbow=(0.06, -0.60, 1.62), blade=(-0.72, -0.20, 0.55), edge=(0.5, 0, 0.8),
                   shield_hand=(0.10, -0.10, 1.80), shield_elbow=(0.34, 0.30, 1.62), **TWO)
    P['OVER'] = dict(HOME, feet=STEP, hips=(0.06, 0.0, 0.94), hips_rot=lean(pitch=8, turn=-2), chest=lean(pitch=8, turn=-6), head=lean(pitch=-8), Right_lift=12,
                     Left_lift=12, sword_hand=(0.42, -0.14, 1.82), sword_elbow=(0.28, -0.50, 1.62), blade=(-0.12, -0.06, 0.99), edge=(1, 0, 0),
                     shield_hand=(0.42, 0.0, 1.74), shield_elbow=(0.36, 0.42, 1.52), **TWO)
    P['SMASH'] = dict(HOME, feet=STEP, hips=(0.15, 0.0, 0.80), hips_rot=lean(pitch=20, turn=8), chest=lean(pitch=44, turn=10), head=lean(pitch=-18),
                      Right_shrug=14, Left_shrug=10, sword_hand=(0.74, -0.06, 0.92), sword_elbow=(0.52, -0.42, 1.08), blade=(0.84, 0.04, -0.52), edge=(-0.5, 0, -0.84),
                      shield_hand=(0.66, 0.04, 0.96), shield_elbow=(0.44, 0.46, 1.02), **TWO)
    P['BOUNCE'] = dict(P['SMASH'], hips=(0.14, 0.0, 0.82), chest=lean(pitch=41, turn=10), sword_hand=(0.73, -0.06, 0.97), blade=(0.88, 0.04, -0.44))
    P['HAUL'] = dict(HOME, feet=SET, hips=(0.03, 0.0, 0.91), hips_rot=lean(pitch=9, turn=-4), chest=lean(pitch=21, turn=-8), sword_hand=(0.36, -0.30, 0.94),
                     sword_elbow=(0.06, -0.50, 1.10), blade=(0.80, -0.10, -0.55), edge=(-0.5, 0, -0.8))
    P['BEAT_UP'] = dict(HOME, hips=(0.0, 0.0, 1.0), chest=lean(pitch=-10), head=lean(pitch=-22), Right_lift=12,
                        sword_hand=(0.20, -0.40, 1.80), sword_elbow=(0.0, -0.66, 1.55), blade=(-0.10, -0.15, 1), edge=(1, 0, 0),
                        shield_hand=(0.26, 0.10, 1.34), shield_elbow=(0.10, 0.58, 1.10), fist={'Right': 70, 'Left': 70})
    P['BEAT_UP'].pop('sword_off'), P['BEAT_UP'].pop('sword_el_off')
    P['BEAT_OUT'] = dict(P['BEAT_UP'], hips=(0.0, 0.0, 0.96), sword_hand=(0.24, -0.42, 1.62), shield_hand=(0.34, 0.30, 1.30), shield_elbow=(0.10, 0.62, 1.15))
    for n in ('LIFT', 'UP', 'OVER', 'SMASH', 'BOUNCE', 'HAUL'):
        P[n].pop('sword_off'), P[n].pop('sword_el_off')

    def hang(p, ph, way, more=0.0):
        # The club's own weight: it swings after the arm does, and less than the arm.
        late = math.cos(2 * math.pi * (ph - 0.20))
        w, e, _, d = _by_the_side(5 + 15 * way, 16 + 5 * late, 18)
        down = math.radians(52 - 9 * late)
        p.update(sword_off=w, sword_el_off=e, blade=Vector((math.cos(down), -0.18, -math.sin(down))), edge=d)

    def over_the_shoulder(p, ph, way):
        carried(p, 'Right', (0.17 + 0.03 * way, -0.10, -0.03), (0.02 + 0.03 * way, -0.16, -0.30), (-0.78, -0.18, 0.60), (0.6, 0, 0.8))
    base = dict(fist={'Right': 70, 'Left': 40})
    k = cfg.get('tempo', 1.0)
    clips = {
        'idle': _smooth([(0.0, 'HOME'), (1.0, 'IN'), (2.6, 'SCRATCH'), (3.4, 'SCRATCH'), (4.4, 'IN'), (5.2, 'SWAY_R'), (5.8, 'SWAY_R'), (6.8, 'HOME')], P, 'loop',
                        breath=3.4, frames=12),
        'walk': _stepping(_tuned(cfg, 'walk', LUMBER), base, ('Left',), hang),
        'run': _stepping(_tuned(cfg, 'run', replace(RUNNING, period=0.92, stride=2.15, duty=0.45, wide=0.13, toe=10, lift=0.13, stamp=0.03, sway=0.03, drop=6, chest=22,
                                                    head=-10, roll=5, elbow=62, out=18)), dict(base, fist=BOTH), ('Left',), over_the_shoulder, frames=10),
        'attack': _smooth([(0.0, 'HOME'), (0.32, 'BACK'), (0.55, 'LIFT'), (0.78, 'UP'), (0.88, 'UP'), (1.00, 'OVER'), (1.12, 'SMASH'), (1.20, 'BOUNCE'), (1.32, 'SMASH'),
                           (1.58, 'SMASH'), (1.98, 'HAUL'), (2.40, 'HOME')], P, hit=1.12,
                          lead={'hips': 0.09, 'chest': 0.05, 'blade': -0.03},
                          times=[0.0, 0.1667, 0.3333, 0.5, 0.6667, 0.8333, 0.9167, 0.9583, 1.0, 1.0417, 1.0833, 1.125, 1.2083, 1.3333, 1.5833, 1.7917, 2.0, 2.25]),
        'celebrate': _smooth([(0.0, 'HOME'), (0.6, 'BEAT_UP'), (0.9, 'BEAT_OUT'), (1.2, 'BEAT_UP'), (1.5, 'BEAT_OUT'), (1.8, 'BEAT_UP'), (2.1, 'BEAT_OUT'),
                              (2.5, 'BEAT_UP'), (3.4, 'HOME')], P, 'loop', frames=14),
    }
    deaths = _deaths(P, frames=10, flinch=[0.0, 0.0833, 0.1667, 0.3333, 0.5833, 0.8333])
    _slower(deaths, 2.0)          # a giant falls slowly
    clips.update(deaths)
    return P, {n: clips[n] for n in ORDER}


def _slower(clips, k):
    for c in clips.values():
        c['keys'] = [(t * k, n, e) for t, n, e in c['keys']]
        if 'times' in c:
            c['times'] = sorted({round(t * 24) / 24 for t in c['times']})
        if 'seconds' in c:
            c['seconds'] *= k


def minotaur(cfg):
    """The minotaur, a great axe in both hands: carried across him, head up by his right shoulder; the walk a bull's, chest
    down and shoulders rolling; the blow from behind his right shoulder, over and down through the mark with a step."""
    WIDE = {'Left': (0.16, 0.18, 14), 'Right': (-0.16, -0.19, -34)}
    TWO = dict(two_hands=0.19, fist={'Right': 70, 'Left': 70})
    HOME = dict(KP.RELAXED, feet=WIDE, hips=(0.0, 0.0, 0.94), hips_rot=lean(pitch=6, turn=-14), chest=lean(pitch=16, turn=-14), head=lean(pitch=-2),
                sword_hand=(0.38, -0.24, 1.14), sword_elbow=(0.02, -0.52, 1.10), blade=(0.24, -0.46, 0.85), edge=(0.9, 0.1, -0.3),
                shield_hand=(0.36, 0.10, 0.96), shield_elbow=(0.04, 0.52, 1.06), **TWO)
    P = {'HOME': HOME,
         'SNORT': dict(HOME, hips=(0.0, 0.03, 0.95), hips_rot=lean(pitch=5, turn=-10, roll=3), chest=lean(pitch=11, turn=-8, roll=-2), head=lean(pitch=8, turn=24),
                       Left_lift=6, Right_lift=6),
         'PAW': dict(HOME, hips=(0.02, -0.03, 0.925), hips_rot=lean(pitch=8, turn=-18, roll=-3), chest=lean(pitch=20, turn=-20, roll=3), head=lean(pitch=6, turn=-24))}
    SET = {'Left': (0.16, 0.17, 12), 'Right': (-0.26, -0.18, -42)}
    STEP = {'Left': (0.46, 0.17, 6), 'Right': (-0.26, -0.18, -36, 0.0, 28)}
    P['COCK'] = dict(HOME, feet=SET, hips=(-0.09, -0.03, 0.95), hips_rot=lean(pitch=0, turn=-40), chest=lean(pitch=-4, turn=-58), head=lean(pitch=-2, turn=-6),
                     Right_shrug=-10, Right_lift=10, sword_hand=(-0.02, -0.46, 1.62), sword_elbow=(-0.20, -0.66, 1.36), blade=(-0.58, -0.34, 0.72), edge=(0.4, 0.2, 0.9),
                     shield_hand=(0.10, -0.24, 1.44), shield_elbow=(0.36, 0.14, 1.30))
    P['OVER'] = dict(HOME, feet=STEP, hips=(0.08, 0.0, 0.92), hips_rot=lean(pitch=8, turn=0), chest=lean(pitch=8, turn=-12), head=lean(pitch=-6), Right_lift=12,
                     Left_lift=8, sword_hand=(0.40, -0.30, 1.72), sword_elbow=(0.24, -0.58, 1.50), blade=(0.05, -0.20, 0.97), edge=(1, 0, 0),
                     shield_hand=(0.40, -0.10, 1.46), shield_elbow=(0.36, 0.36, 1.32))
    P['CHOP'] = dict(HOME, feet=STEP, hips=(0.18, 0.0, 0.84), hips_rot=lean(pitch=15, turn=14), chest=lean(pitch=33, turn=16), head=lean(pitch=-14), Right_shrug=16,
                     Left_shrug=6, sword_hand=(0.92, -0.12, 1.14), sword_elbow=(0.60, -0.46, 1.16), blade=(0.92, 0.10, -0.12), edge=(-0.1, 0, -1),
                     shield_hand=(0.42, 0.06, 1.12), shield_elbow=(0.22, 0.50, 1.04))
    P['THROUGH'] = dict(HOME, feet=STEP, hips=(0.20, 0.03, 0.80), hips_rot=lean(pitch=18, turn=24), chest=lean(pitch=42, turn=34), head=lean(pitch=-20), Right_shrug=16,
                        sword_hand=(0.92, -0.04, 0.80), sword_elbow=(0.66, -0.38, 1.00), blade=(0.78, 0.30, -0.54), edge=(-0.5, 0, -0.85),
                        shield_hand=(0.36, 0.20, 0.98), shield_elbow=(0.12, 0.60, 1.02))
    P['WRENCH'] = dict(HOME, feet={'Left': (0.32, 0.18, 10), 'Right': (-0.22, -0.18, -38)}, hips=(0.07, 0.0, 0.89), hips_rot=lean(pitch=10, turn=0),
                       chest=lean(pitch=24, turn=2), sword_hand=(0.72, -0.18, 1.02), sword_elbow=(0.36, -0.50, 1.08), blade=(0.72, -0.10, 0.45))
    P['ROAR'] = dict(HOME, hips=(0.0, 0.0, 0.98), hips_rot=lean(pitch=-2), chest=lean(pitch=-10), head=lean(pitch=-24), Right_lift=12,
                     sword_hand=(0.22, -0.42, 1.74), sword_elbow=(0.02, -0.66, 1.50), blade=(-0.05, -0.18, 1), edge=(1, 0, 0),
                     shield_hand=(0.26, 0.42, 1.44), shield_elbow=(0.02, 0.64, 1.24))
    P['ROAR'].pop('two_hands')
    P['ROAR_DOWN'] = dict(P['ROAR'], hips=(0.0, 0.0, 0.94), chest=lean(pitch=-4), head=lean(pitch=-12), sword_hand=(0.26, -0.44, 1.54), shield_hand=(0.28, 0.40, 1.26))

    def across(p, ph, way):
        carried(p, 'Right', (0.33, 0.00, -0.22 + 0.015 * way), (0.02, -0.20, -0.30), (0.16, -0.40, 0.90), (0.95, 0.2, -0.1))
        p['shield_off'], p['shield_el_off'] = p['chest'] @ Vector((0.34, -0.05, -0.38)), p['chest'] @ Vector((0.05, 0.24, -0.28))
    g = replace(LUMBER, period=1.02, stride=1.50, duty=0.61, wide=0.115, toe=10, lift=0.06, strike=16, push=40, high=0.965, stamp=0.018, sway=0.036, turn=10, chest=18, head=-6,
                counter=11, roll=5, pitch=7)
    base = dict(TWO)
    clips = {
        'idle': _smooth([(0.0, 'HOME'), (1.1, 'SNORT'), (1.7, 'SNORT'), (2.7, 'PAW'), (3.2, 'PAW'), (4.2, 'HOME')], P, 'loop', breath=2.1, frames=12),
        'walk': _stepping(_tuned(cfg, 'walk', g), base, (), across),
        'run': _stepping(_tuned(cfg, 'run', replace(RUNNING, period=0.66, wide=0.09, stride=2.4, chest=30, head=-12, stamp=0.02, roll=4, counter=9)), base, (), across, frames=10),
        'attack': _smooth([(0.0, 'HOME'), (0.36, 'COCK'), (0.44, 'COCK'), (0.52, 'OVER'), (0.61, 'CHOP'), (0.72, 'THROUGH'), (0.90, 'THROUGH'), (1.18, 'WRENCH'),
                           (1.50, 'HOME')], P, hit=0.61, lead={'hips': 0.06, 'chest': 0.03},
                          times=[0.0, 0.125, 0.25, 0.375, 0.4583, 0.5, 0.5417, 0.5833, 0.625, 0.6667, 0.75, 0.9167, 1.0833, 1.25]),
        'celebrate': _smooth([(0.0, 'HOME'), (0.5, 'ROAR'), (0.8, 'ROAR_DOWN'), (1.1, 'ROAR'), (1.4, 'ROAR_DOWN'), (1.7, 'ROAR'), (2.1, 'ROAR'), (2.8, 'HOME')],
                             P, 'loop', frames=14),
    }
    deaths = _deaths(P, frames=10, flinch=[0.0, 0.0417, 0.0833, 0.1667, 0.2917, 0.4167])
    _slower(deaths, 1.25)
    clips.update(deaths)
    return P, {n: clips[n] for n in ORDER}


def healer(cfg):
    """A staff for a walking stick: set down ahead as the left foot lands, walked past, lifted on. His 'attack' is the laying
    on of hands: the staff lifted, his free hand raised open and brought down and out over the one he tends."""
    STAFF = dict(sword_hand=(0.24, -0.30, 1.18), sword_elbow=(-0.06, -0.40, 1.08), blade=(0.0, 0.0, 1), edge=(1, 0, 0))
    HOME = dict(KP.RELAXED, fist={'Right': 70, 'Left': 20}, chest=lean(pitch=6), head=lean(pitch=4),
                shield_hand=(0.08, 0.27, 0.92), shield_elbow=(-0.14, 0.32, 1.14), **STAFF)
    P = {'HOME': HOME,
         'LEAN_ON': dict(HOME, hips=(0.03, -0.05, 1.005), hips_rot=lean(roll=-4), chest=lean(pitch=10, turn=-6, roll=2), head=lean(pitch=6, turn=-25),
                         sword_hand=(0.27, -0.28, 1.20), blade=(-0.06, 0.03, 1)),
         'LOOK_L': dict(HOME, hips=(0.0, 0.03, 1.015), hips_rot=lean(roll=3), chest=lean(pitch=5, turn=8, roll=-2), head=lean(turn=38, pitch=2))}
    P['INVOKE'] = dict(HOME, hips=(-0.02, 0.0, 1.03), chest=lean(pitch=-8), head=lean(pitch=-20), Left_lift=10, fist={'Right': 70, 'Left': 0},
                       sword_hand=(0.30, -0.34, 1.46), sword_elbow=(0.0, -0.54, 1.28), blade=(0.0, -0.05, 1),
                       shield_hand=(0.20, 0.30, 1.90), shield_elbow=(0.10, 0.58, 1.62))
    P['BESTOW'] = dict(HOME, feet={'Left': (0.20, 0.15, 8), 'Right': (-0.08, -0.15, -14)}, hips=(0.08, 0.0, 0.97), hips_rot=lean(pitch=6, turn=-6),
                       chest=lean(pitch=20, turn=-10), head=lean(pitch=12), Left_shrug=14, fist={'Right': 70, 'Left': 0},
                       sword_hand=(0.24, -0.34, 1.22), blade=(0.12, -0.03, 0.99), shield_hand=(0.62, 0.12, 1.22), shield_elbow=(0.32, 0.46, 1.12))
    P['HOLD'] = dict(P['BESTOW'], hips=(0.09, 0.0, 0.96), shield_hand=(0.64, 0.10, 1.14), chest=lean(pitch=22, turn=-10))
    P['PRAISE'] = dict(P['INVOKE'], sword_hand=(0.26, -0.36, 1.74), sword_elbow=(0.0, -0.60, 1.52), hips=(0.0, 0.0, 1.03))
    P['PRAISE_DOWN'] = dict(P['PRAISE'], hips=(0.0, 0.0, 0.98), sword_hand=(0.28, -0.36, 1.54), shield_hand=(0.22, 0.32, 1.70), head=lean(pitch=-10))
    LONG = 1.10         # from the hand to the staff's foot

    def stick(g):
        def hold(p, ph, way):
            # The staff's foot keeps step with the left foot, half as far, and is lifted on as that foot is.
            x, up, _ = foot(g, ph + 0.02)
            tip = Vector((0.16 + 0.62 * x, -0.33, 1.5 * up))
            hand = Vector((0.25 + 0.05 * way + 0.22 * x, -0.31, 0.0))
            hand.z = tip.z + math.sqrt(LONG * LONG - (hand.x - tip.x) ** 2)
            p['sword_hand'], p['sword_elbow'] = tuple(hand), (-0.05 + 0.15 * x, -0.40, 1.08)
            p['blade'], p['edge'] = (hand - tip).normalized(), Vector((1, 0, 0))
        return hold

    def hurry(p, ph, way):
        # Snatched up off the ground, its head before him, the arm driving.
        carried(p, 'Right', (0.15 + 0.06 * way, -0.15, -0.32 + 0.02 * way), (-0.12 + 0.07 * way, -0.21, -0.22), None)
        p.update(blade=Vector((0.66, 0.0, 0.75 - 0.05 * way)), edge=Vector((0.75, 0, -0.66)))
    s = cfg.get('step', 0.8)
    walk = _tuned(cfg, 'walk', replace(MARCH, period=1.08, stride=1.22 * s / 0.8, wide=0.08, strike=13, push=30, chest=9, head=3, turn=5, counter=5, arm=18, elbow=20))
    run = _tuned(cfg, 'run', replace(RUNNING, stride=2.1 * s / 0.8, lift=0.12, push=42, chest=18, arm=26, elbow=66))
    base = dict(fist={'Right': 70, 'Left': 25})
    clips = {
        'idle': _smooth([(0.0, 'HOME'), (1.8, 'LEAN_ON'), (2.8, 'LEAN_ON'), (3.8, 'LOOK_L'), (4.4, 'LOOK_L'), (5.4, 'HOME')], P, 'loop', breath=2.7, frames=12),
        'walk': _stepping(walk, base, ('Left',), stick(walk)),
        'run': _stepping(run, base, ('Left',), hurry, frames=10),
        'attack': _smooth([(0.0, 'HOME'), (0.40, 'INVOKE'), (0.52, 'INVOKE'), (0.85, 'BESTOW'), (1.15, 'HOLD'), (1.6, 'HOME')], P,
                          times=[0.0, 0.125, 0.25, 0.375, 0.5, 0.625, 0.75, 0.8333, 0.9583, 1.0833, 1.25, 1.4167]),
        'celebrate': _smooth([(0.0, 'HOME'), (0.5, 'PRAISE'), (0.9, 'PRAISE_DOWN'), (1.3, 'PRAISE'), (1.7, 'PRAISE_DOWN'), (2.1, 'PRAISE'), (2.5, 'PRAISE'),
                              (3.2, 'HOME')], P, 'loop', frames=14),
    }
    clips.update(_deaths(P, frames=10, flinch=[0.0, 0.0417, 0.0833, 0.1667, 0.2917, 0.4167]))
    return P, {k: clips[k] for k in ORDER}


def longsword(cfg):
    """The claymore as a two-handed sword is used. He waits with it at his right shoulder in both hands (the guard called the
    roof); walks and runs with the blade lying back over that shoulder, one hand on the grip, the other arm free; and cuts from
    there: a passing step, hips, chest, hands and last the blade, down through the mark and out by his left knee."""
    STANCE = {'Left': (0.20, 0.16, 12), 'Right': (-0.20, -0.17, -40)}
    SET = {'Left': (0.12, 0.16, 12), 'Right': (-0.26, -0.17, -45)}
    PASS = {'Left': (0.46, 0.15, 6), 'Right': (-0.26, -0.17, -38, 0.0, 28)}
    TWO = dict(two_hands=0.16, fist={'Right': 70, 'Left': 70}, shield_hand=(0.3, 0.0, 1.2))
    HOME = dict(KP.RELAXED, feet=STANCE, hips=(0.0, 0.0, 0.95), hips_rot=lean(pitch=4, turn=-24), chest=lean(pitch=7, turn=-30), head=lean(pitch=-2),
                sword_hand=(0.24, -0.34, 1.32), sword_elbow=(0.02, -0.58, 1.12), blade=(-0.34, -0.18, 0.92), edge=(0.9, 0, 0.35),
                shield_elbow=(0.22, 0.26, 1.02), **TWO)
    P = {'HOME': HOME,
         'EYE_L': dict(HOME, hips=(0.0, 0.03, 0.955), hips_rot=lean(pitch=4, turn=-20, roll=2), chest=lean(pitch=6, turn=-22, roll=-2), head=lean(turn=34, pitch=2)),
         'EYE_R': dict(HOME, hips=(0.0, -0.03, 0.94), hips_rot=lean(pitch=4, turn=-28, roll=-2), chest=lean(pitch=9, turn=-36, roll=2), head=lean(turn=-34, pitch=2),
                       blade=(-0.26, -0.18, 0.95))}
    P['COCK'] = dict(HOME, feet=SET, hips=(-0.09, -0.02, 0.95), hips_rot=lean(pitch=0, turn=-42), chest=lean(pitch=-5, turn=-60), head=lean(turn=-4), Right_shrug=-10,
                     Right_lift=10, sword_hand=(0.02, -0.42, 1.64), sword_elbow=(-0.16, -0.68, 1.42), blade=(-0.62, -0.10, 0.70), edge=(0.6, 0, 0.7),
                     shield_elbow=(0.40, 0.02, 1.36))
    P['OVER'] = dict(HOME, feet=PASS, hips=(0.08, 0.0, 0.92), hips_rot=lean(pitch=6, turn=2), chest=lean(pitch=6, turn=-12), head=lean(pitch=-4), Right_lift=12,
                     Left_lift=8, sword_hand=(0.42, -0.24, 1.66), sword_elbow=(0.24, -0.56, 1.44), blade=(-0.05, -0.12, 0.99), edge=(1, 0, 0),
                     shield_elbow=(0.42, 0.34, 1.32))
    P['CUT'] = dict(HOME, feet=PASS, hips=(0.17, 0.0, 0.87), hips_rot=lean(pitch=10, turn=16), chest=lean(pitch=21, turn=18), head=lean(pitch=-10), Right_shrug=12,
                    sword_hand=(0.66, -0.04, 1.22), sword_elbow=(0.42, -0.40, 1.14), blade=(0.94, 0.10, 0.16), edge=(0.2, 0, -1), shield_elbow=(0.34, 0.50, 1.02))
    P['THROUGH'] = dict(HOME, feet=PASS, hips=(0.19, 0.03, 0.84), hips_rot=lean(pitch=14, turn=27), chest=lean(pitch=33, turn=42), head=lean(pitch=-15), Right_shrug=14,
                        sword_hand=(0.54, 0.22, 0.92), sword_elbow=(0.46, -0.20, 1.06), blade=(0.44, 0.56, -0.70), edge=(-0.6, 0.3, -0.6), shield_elbow=(0.16, 0.62, 1.04))
    P['RECOVER'] = dict(HOME, feet={'Left': (0.34, 0.16, 10), 'Right': (-0.22, -0.17, -40)}, hips=(0.08, 0.0, 0.92), hips_rot=lean(pitch=6, turn=-4),
                        chest=lean(pitch=13, turn=-4), sword_hand=(0.50, -0.12, 1.08), sword_elbow=(0.16, -0.46, 1.06), blade=(0.70, 0.06, 0.66), edge=(0.7, 0, -0.6),
                        shield_elbow=(0.20, 0.44, 1.0))
    P['SKY'] = dict(KP.RELAXED, feet=STANCE, hips=(0.0, 0.0, 1.0), chest=lean(pitch=-8), head=lean(pitch=-20), fist={'Right': 70, 'Left': 70},
                    sword_hand=(0.22, -0.44, 1.76), sword_elbow=(0.0, -0.66, 1.50), blade=(-0.05, -0.18, 0.98), edge=(1, 0, 0),
                    shield_hand=(0.20, 0.36, 1.50), shield_elbow=(0.0, 0.62, 1.25))
    P['SKY_DOWN'] = dict(P['SKY'], hips=(0.0, 0.0, 0.95), head=lean(pitch=-10), sword_hand=(0.26, -0.46, 1.56), shield_hand=(0.24, 0.38, 1.28))

    def shouldered(p, ph, way):
        carried(p, 'Right', (0.17 + 0.02 * way, -0.12, -0.07), (0.05 + 0.03 * way, -0.19, -0.31), (-0.66, -0.20, 0.72), (0.7, 0, 0.7))
    base = dict(fist={'Right': 70, 'Left': 45})
    walk = replace(MARCH, period=1.0, stride=1.50, wide=0.10, toe=10, sway=0.032, turn=9, drop=5, counter=9, roll=4, chest=8, head=-2, arm=26, elbow=22, out=13, bob=0.018,
                   stamp=0.008)
    clips = {
        'idle': _smooth([(0.0, 'HOME'), (1.5, 'EYE_L'), (2.1, 'EYE_L'), (3.2, 'EYE_R'), (3.8, 'EYE_R'), (4.8, 'HOME')], P, 'loop', breath=2.4, frames=12),
        'walk': _stepping(_tuned(cfg, 'walk', walk), base, ('Left',), shouldered),
        'run': _stepping(_tuned(cfg, 'run', RUNNING), dict(fist={'Right': 70, 'Left': 65}), ('Left',), shouldered, frames=10),
        'attack': _smooth([(0.0, 'HOME'), (0.27, 'COCK'), (0.36, 'OVER'), (0.44, 'CUT'), (0.55, 'THROUGH'), (0.68, 'THROUGH'), (0.92, 'RECOVER'), (1.22, 'HOME')], P,
                          hit=0.44, times=[0.0, 0.0833, 0.1667, 0.25, 0.2917, 0.3333, 0.375, 0.4167, 0.4583, 0.5, 0.5833, 0.7083, 0.8333, 0.9583, 1.0833]),
        'celebrate': _smooth([(0.0, 'HOME'), (0.45, 'SKY'), (0.75, 'SKY_DOWN'), (1.05, 'SKY'), (1.35, 'SKY_DOWN'), (1.65, 'SKY'), (2.1, 'SKY'), (2.8, 'HOME')],
                             P, 'loop', frames=14),
    }
    clips.update(_deaths(P, frames=10, flinch=[0.0, 0.0417, 0.0833, 0.1667, 0.2917, 0.4167]))
    return P, {k: clips[k] for k in ORDER}


def flown(P, clips, home='HOME', beat=0.8):
    """Any man-shaped style given wings: aloft he leans into it, his legs trailing, his gear as he holds it in guard."""
    A = dict(P[home], hips=(0.0, 0.0, 1.06), hips_rot=lean(pitch=24), chest=lean(pitch=16), head=lean(pitch=-6), free=1.0,
             feet={'Left': (-0.42, 0.10, 0, 0.42), 'Right': (-0.62, -0.10, 0, 0.36)},
             knee={'Left': (0.6, 0.1, -0.2), 'Right': (0.6, -0.1, -0.3)})
    P['ALOFT'] = A
    P['BORNE'] = dict(A, hips=(0.0, 0.0, 1.12), hips_rot=lean(pitch=28), chest=lean(pitch=20), feet={'Left': (-0.50, 0.10, 0, 0.36), 'Right': (-0.68, -0.10, 0, 0.44)})
    clips['fly'] = dict(keys=[(0.0, 'ALOFT', 'linear'), (beat / 2, 'BORNE', 'ease'), (beat, 'ALOFT', 'ease')], kind='loop', frames=8)
    return P, clips


STYLES = {'longsword': longsword, 'minotaur': minotaur, 'thrower': thrower, 'dwarf_thrower': dwarf_thrower, 'hero': hero, 'spearman': spearman,
          'giant': giant, 'healer': healer, 'pikeman': pikeman}
