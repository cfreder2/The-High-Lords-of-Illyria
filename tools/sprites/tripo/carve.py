"""Which part of the body each bone of a 3D character carries, and the joint it is cut at: what the game needs to take a
limb off (game/render/renderer_gore.cpp; the numbers are skinned.h's enum Part).

A part's number, for a man; a beast's forelegs are its arms, its hind legs its legs; a rider's mount has numbers of its own.
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy  # noqa: E402
from mathutils import Vector  # noqa: E402

TRUNK, HEAD, UPPER_ARM_L, FOREARM_L, UPPER_ARM_R, FOREARM_R, THIGH_L, SHIN_L, THIGH_R, SHIN_R, WING_L, WING_R, TAIL = range(13)
MOUNT, MOUNT_HEAD = 13, 14
MOUNT_LEGS = 15                                # fore left, fore right, hind left, hind right: upper then lower, 15 .. 22
WEAPON, SHIELD = 23, 24

MIXAMO = {'Head': HEAD, 'LeftArm': UPPER_ARM_L, 'LeftForeArm': FOREARM_L, 'RightArm': UPPER_ARM_R, 'RightForeArm': FOREARM_R,
          'LeftUpLeg': THIGH_L, 'LeftLeg': SHIN_L, 'RightUpLeg': THIGH_R, 'RightLeg': SHIN_R}
CODED = {'head': HEAD, 'upperarm.L': UPPER_ARM_L, 'forearm.L': FOREARM_L, 'upperarm.R': UPPER_ARM_R, 'forearm.R': FOREARM_R,
         'thigh.L': THIGH_L, 'shin.L': SHIN_L, 'thigh.R': THIGH_R, 'shin.R': SHIN_R}


def cuts(rig, body, mounted):
    """bone name -> the part that begins there."""
    names = [b.name for b in rig.data.bones]
    if rig.get('carve'):                       # said by whoever built it
        return dict(rig['carve'])
    if any(n.startswith('wing') and n[-2:] in ('.L', '.R') for n in names):
        wings = {n: WING_L if n.endswith('.L') else WING_R for n in names if re.match(r'wing0?\.', n)}
    else:
        wings = {}
    man = {n: MIXAMO[n.split(':')[-1]] for n in names if n.split(':')[-1] in MIXAMO}
    if len(man) >= 7:
        return dict(man, **wings)
    if 'upperarm.L' in names:
        return dict({n: CODED[n] for n in names if n in CODED}, **wings)
    if 'grip' in names or 'bed' in names:      # a bow; an engine
        return {}
    import cavalry
    H = cavalry.Horse(rig, body).read()
    out = {}
    if H.neck:
        # Cut half way up the neck: a stump is left.
        out[H.neck[min(len(H.neck) - 1, max(1, H.head_cut()))]] = MOUNT_HEAD if mounted else HEAD
    for l in H.legs:
        k = ('FL', 'FR', 'HL', 'HR').index(l['name'])
        b = l['bones']
        upper, lower = b[1 if l['front'] else 0], b[-3]
        first = MOUNT_LEGS + 2 * k if mounted else (UPPER_ARM_L, UPPER_ARM_R, THIGH_L, THIGH_R)[k]
        out[upper], out[lower] = first, first + 1
    if H.tailbones and not mounted:
        out[H.tailbones[0]] = TAIL
    out.update(wings)
    for n, part in dict(rig.get('carve_more') or {}).items():      # (the unit's config: below nought, not cut there)
        out.pop(n, None)
        if part >= 0:
            out[n] = part
    return out


def table(model, mounted):
    """For each of an export3d.Model's bones: (part, the bone its part is cut at, that joint at rest)."""
    known, rows = {}, []
    index = {(r.name, n): i for i, (r, n) in enumerate(model.bones)}
    of_rig = {p.rig.name: p for p in model.parts if p.rig}
    for r, n in model.bones:
        if r.name not in known:
            p = of_rig[r.name]
            known[r.name] = cuts(r, p.ob, mounted and p.ob.name == 'mount')
        begins = known[r.name]
        whole = MOUNT if mounted and of_rig[r.name].ob.name == 'mount' else WEAPON if 'grip' in r.data.bones else TRUNK
        b, part = r.data.bones[n], whole
        cut = b
        while cut:
            if cut.name in begins:
                part = begins[cut.name]
                break
            cut = cut.parent
        cut = cut or b
        joint = r.matrix_world @ cut.head_local
        # (A joint whose bone holds no skin is not among the model's: its first that does stands for it.)
        root = index.get((r.name, cut.name))
        if root is None:
            root = min((index[r.name, c.name] for c in cut.children_recursive if (r.name, c.name) in index), default=index[r.name, n])
        rows.append((part, root, tuple(joint)))
    for i, p in enumerate(model.held):
        at = len(model.bones) + i
        part, root, joint = SHIELD if 'shield' in p.ob.name else WEAPON, at, p.rest.translation
        if p.worn:                             # a hat goes with the head it is on
            head = next((j for j, row in enumerate(rows) if row[0] == HEAD), None)
            if head is not None and p.worn == 'head':
                part, root, joint = HEAD, rows[head][1], Vector(rows[head][2])
        rows.append((part, root, tuple(joint)))
    return rows
