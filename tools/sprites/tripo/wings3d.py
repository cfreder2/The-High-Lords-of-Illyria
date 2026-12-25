"""Wings for a Tripo model: three bones a side along the span, and how they move (folded, beating, limp on the ground).

rig(): at build time (unit.py), once the model stands at its size: which of its skin is wing is found (by the bones Tripo gave
the wings, or by where it lies: a man's wings are what is behind his back), and that skin is handed to bones of our own.
finish(): at export (export3d.py): a clip's baked poses, in which the wings ride stiff on the back, given their wings' motion.
A dead one's wings are bent, joint by joint, until they lie on the ground and not in it.

The unit's config, "wings": {"behind": how far behind the spine a man's wings begin, "above": how high (both in heights),
"fold": [[flap, sweep, twist] a joint, degrees], "fly": the same, held in flight, "beat": [degrees a joint],
"beat_s": seconds a beat}. Flap lifts the tip, sweep takes it back, twist lays a hanging wing's feathers out behind it.
"""
import math

import bpy
import numpy as np
from mathutils import Matrix, Vector

SIDES = (('L', 1), ('R', -1))
DEFAULTS = {'fold': [[-8, 52, 0], [0, 26, 0], [0, 12, 0]], 'fly': [[-6, 18, 62], [0, 4, 8], [0, 4, 4]], 'beat': [34, 20, 16], 'beat_s': 0.7,
            'joints': [0.0, 0.40, 0.72]}


def smooth(x):
    x = np.clip(x, 0, 1)
    return x * x * (3 - 2 * x)


def skin(body):
    """(points in the world, weights a vertex x group)."""
    me = body.data
    co = np.empty(len(me.vertices) * 3)
    me.vertices.foreach_get('co', co)
    W = np.array(body.matrix_world)
    w = np.zeros((len(me.vertices), len(body.vertex_groups)), np.float32)
    for v in me.vertices:
        for g in v.groups:
            w[v.index, g.group] = g.weight
    return co.reshape(-1, 3) @ W[:3, :3].T + W[:3, 3], w


def rig(arm, body, says):
    """Finds the wings and rigs them. Returns a line that says what was done."""
    says = dict(DEFAULTS, **says)
    P, w = skin(body)
    names = [g.name for g in body.vertex_groups]
    bones = arm.data.bones
    M = arm.matrix_world
    tall, long = np.ptp(P[:, 2]), np.ptp(P[:, 0])
    old, wing = [], np.zeros(len(P))
    if 'outside' in says:
        # What stands out past the trunk, clear of the feet.
        at = P[:, 1] * np.sign(P[:, 1])
        wing = smooth((at - says['outside'] * long) / (0.03 * long)) * (P[:, 2] > P[:, 2].min() + says['above'] * tall)
    elif 'behind' in says:
        spine = next(b for b in bones if b.name.endswith('Spine2'))
        x0 = (M @ spine.head_local).x - says['behind'] * tall
        inside = (P[:, 0] < x0) & (P[:, 2] > P[:, 2].min() + says['above'] * tall)
        wing = smooth((x0 - P[:, 0]) / (0.03 * tall)) * inside
    else:
        # The chains that hang from the back and go out sideways further than any leg does.
        for b in bones:
            if b.parent and abs((M @ b.head_local).y) < 0.12 * long and abs((M @ b.tail_local).y) > abs((M @ b.head_local).y):
                kids = [b, *b.children_recursive]
                if max(abs((M @ c.tail_local).y) for c in kids) > 0.24 * long and min((M @ c.tail_local).z for c in kids) > 0.08 * tall:
                    if not any(b.name in {q.name for q in bones[o].children_recursive} for o in old):
                        old.append(b.name)
        if len(old) != 2:
            raise SystemExit('wings: %s' % old)
        old = [c.name for o in old for c in [bones[o], *bones[o].children_recursive]]
        wing = w[:, [names.index(n) for n in old if n in names]].sum(1)
    parent = None
    if 'on' in says:
        parent = says['on']
    elif old:
        parent = next(bones[n].parent.name for n in old if bones[n].parent.name not in old)
    else:
        parent = spine.name
    made, share = {}, {}
    for s, sign in SIDES:
        mine = (wing > 0.5) & (P[:, 1] * sign > 0)
        q = P[mine]
        y = q[:, 1] * sign
        lo, hi = np.percentile(y, 1), y.max()
        if says.get('root'):
            lo = says['root'] * long
        at = [lo + f * (hi - lo) for f in says['joints']]
        joints = []
        for k, a in enumerate(at):
            near = q[np.abs(y - a) < 0.05 * (hi - lo)]
            # The bone runs along the leading edge: high on a wing whose feathers hang.
            joints.append(Vector((float(np.median(near[:, 0])), a * sign, float(np.percentile(near[:, 2], 72 if k else 50)))))
        end = q[y > hi - 0.04 * (hi - lo)].mean(0)
        joints.append(Vector((float(end[0]), hi * sign, float(end[2]))))
        made[s] = joints
        t = (P[:, 1] * sign - lo) / (hi - lo)
        soft = 0.09
        a1, a2 = (smooth((t - f + soft) / (2 * soft)) for f in says['joints'][1:])
        share[s] = np.stack([1 - a1, a1 * (1 - a2), a1 * a2], 1) * (wing * (P[:, 1] * sign > 0))[:, None]
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='EDIT')
    E, Mi = arm.data.edit_bones, M.inverted()
    for s, _ in SIDES:
        above = E[parent]
        for k in range(3):
            b = E.new('wing%d.%s' % (k, s))
            b.head, b.tail = Mi @ made[s][k], Mi @ made[s][k + 1]
            b.parent = above
            above = b
    for n in old:
        E.remove(E[n])
    bpy.ops.object.mode_set(mode='OBJECT')
    for pb in arm.pose.bones:
        pb.rotation_mode = 'QUATERNION'
    # The skin: what was wing goes to the wing's bones, the rest keeps what it had of the others.
    kept = np.where((wing > 0.02) & (P[:, 1] != 0))[0]
    gone = [names.index(n) for n in old if n in names]
    groups = {(s, k): body.vertex_groups.new(name='wing%d.%s' % (k, s)) for s, _ in SIDES for k in range(3)}
    for v in kept:
        rest = {i: w[v, i] for i in np.nonzero(w[v])[0] if i not in gone}
        total = sum(rest.values())
        for i, x in rest.items():
            body.vertex_groups[int(i)].add([int(v)], float(x * (1 - wing[v]) / total) if total > 0 else 0.0, 'REPLACE')
        for (s, k), g in groups.items():
            x = float(share[s][v, k])
            if x > 0.004:
                g.add([int(v)], x, 'REPLACE')
    for i in sorted(gone, reverse=True):
        body.vertex_groups.remove(body.vertex_groups[i])
    flags = body.data.attributes.new('wing', 'FLOAT', 'POINT')
    flags.data.foreach_set('value', wing.astype(np.float32))
    bpy.context.view_layer.update()
    return 'wings on %s: %d of %d vertices, %.2f m to the tip%s' % (parent, int((wing > 0.5).sum()), len(P), P[:, 1].max(), ', %d bones of its own replaced' % len(old) if old else '')


def mirror(arm, body, says):
    """A beast Tripo rigged well on its right side only (a griffin with no bones in its left foreleg): the left is given the
    right's. says: "pairs": {a right bone: its left one, made if there is none}, "drop": bones that are neither's (their
    skin goes to the parent's)."""
    from mathutils import kdtree
    P, w = skin(body)
    M = arm.matrix_world
    Mi = M.inverted()
    bones = arm.data.bones
    mid = float(np.median([(M @ b.head_local).y for b in bones if 'Spine' in b.name or 'Tail' in b.name]))
    flip = lambda v: Vector((v.x, 2 * mid - v.y, v.z))
    ends = {b.name: (M @ b.head_local, M @ b.tail_local) for b in bones}
    above = {b.name: b.parent.name if b.parent else None for b in bones}
    pairs, drop = says['pairs'], set(says.get('drop', ()))
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='EDIT')
    E = arm.data.edit_bones
    for right, left in pairs.items():
        b = E.get(left) or E.new(left)
        b.head, b.tail = (Mi @ flip(v) for v in ends[right])
    for right, left in pairs.items():
        E[left].use_connect = False
        E[left].parent = E[pairs.get(above[right], above[right])]
    for n in drop:
        E.remove(E[n])
    bpy.ops.object.mode_set(mode='OBJECT')
    names = [g.name for g in body.vertex_groups]
    def home(n):
        while n in drop:
            n = above[n]
        return n
    lefts = set(pairs.values())
    tree = kdtree.KDTree(len(P))
    for i, p in enumerate(P):
        if p[1] < mid + 0.01:
            tree.insert(Vector(p), i)
    tree.balance()
    new = []
    for i, p in enumerate(P):
        j = i if p[1] <= mid else tree.find(flip(Vector(p)))[1]
        mine = {}
        for g in np.nonzero(w[j])[0]:
            n = home(names[g])
            if n in lefts:                       # the right's skin on a left bone: Tripo's muddle
                n = next(r for r, l in pairs.items() if l == n)
            if p[1] > mid:
                n = pairs.get(n, n)
            mine[n] = mine.get(n, 0.0) + float(w[j, g])
        new.append(mine)
    for g in list(body.vertex_groups):
        body.vertex_groups.remove(g)
    groups = {}
    for i, mine in enumerate(new):
        for n, x in mine.items():
            if n not in groups:
                groups[n] = body.vertex_groups.new(name=n)
            groups[n].add([i], x, 'REPLACE')
    bpy.context.view_layer.update()
    return 'its left side given the right\'s bones and skin'


def turned(at, flap, sweep, twist, sign):
    R = (Matrix.Rotation(math.radians(flap * sign), 4, 'X') @ Matrix.Rotation(math.radians(sweep * sign), 4, 'Z') @ Matrix.Rotation(math.radians(twist), 4, 'Y'))
    return Matrix.Translation(at) @ R @ Matrix.Translation(-at)


def bump(u, at, wide):
    return float(smooth(1.0 - abs(u - at) / wide))


class Flight:
    def __init__(self, model, arm, body, says):
        self.says = dict(DEFAULTS, **says)
        index = {n: i for i, (r, n) in enumerate(model.bones) if r == arm}
        self.at, self.joint, self.points = {}, {}, {}
        P, w = skin(body)
        self.span = float(P[:, 1].max())
        for s, sign in SIDES:
            self.at[s] = [index['wing%d.%s' % (k, s)] for k in range(3)]
            self.joint[s] = [arm.matrix_world @ arm.data.bones['wing%d.%s' % (k, s)].head_local for k in range(3)]
            self.points[s] = []
            for k in range(3):
                g = body.vertex_groups['wing%d.%s' % (k, s)].index
                q = P[w[:, g] > 0.6]
                q = q[:: max(1, len(q) // 60)]
                self.points[s].append(np.concatenate([q, np.ones((len(q), 1))], 1).T)

    def angles(self, clip, u):
        """[flap, sweep, twist] of each joint; the third number a joint's extra flap when it is dead weight."""
        S = self.says
        fold, fly = np.array(S['fold'], float), np.array(S['fly'], float)
        two = 2 * math.pi
        wave = lambda k, lag=0.8: math.sin(two * u * k)
        if clip == 'fly':
            a = fly.copy()
            for k, b in enumerate(S['beat']):
                a[k, 0] += b * math.cos(two * u - 0.85 * k)
                a[k, 1] += 7 * max(0.0, math.sin(two * u - 0.5 * k + math.pi))      # drawn in a little as it comes up
            a[0, 2] += 12 * math.sin(two * u)
            return a
        open_ = {'idle': 0.05 + 0.03 * wave(1) + 0.20 * bump(u, 0.72, 0.10), 'walk': 0.06 + 0.03 * wave(2), 'run': 0.42 + 0.10 * wave(1),
                 'attack': 0.10 + 0.95 * bump(u, 0.36, 0.36), 'flinch': 0.08 + 0.55 * math.sin(math.pi * u),
                 'celebrate': 0.10 + 0.95 * float(smooth(math.sin(math.pi * u) * 1.6))}.get(clip)
        if open_ is None:                                # a death: thrown wide as he is struck, then let go
            open_ = 0.08 + 0.75 * float(smooth(u / 0.25)) - 0.25 * float(smooth((u - 0.5) / 0.4))
        a = fold * (1 - open_)
        if clip == 'attack':
            a[0, 0] += 26 * bump(u, 0.30, 0.22) - 30 * bump(u, 0.55, 0.22)
        if clip == 'celebrate':
            a[:, 0] += np.array([24, 14, 10]) * math.sin(two * 4 * u) * math.sin(math.pi * u)
        if clip == 'die_burn':
            a[:, 0] += np.array([30, 18, 12]) * math.sin(two * 5 * u) * (1 - float(smooth((u - 0.45) / 0.2)))
        return a

    def finish(self, clip, loop, rows):
        """rows: poses x bones x 3 x 4. The wings' bones as the back carries them go in; as they move, out."""
        rows = np.array(rows, float)
        n = len(rows)
        dead = clip.startswith('die')
        for s, sign in SIDES:
            D = np.zeros((n, 4, 4))
            D[:, 3, 3] = 1
            D[:, :3] = rows[:, self.at[s][0]]
            A = np.array([self.angles(clip, i / n if loop else i / (n - 1)) for i in range(n)])
            if dead:
                extra = np.zeros((n, 3, 2))              # (flap, sweep) more than the clip's
                for i in range(n):
                    T, was = D[i], extra[i - 1] if i else np.zeros((3, 2))
                    late = float(smooth((i / n - 0.35) / 0.3))
                    for k in range(3):
                        best = None
                        # The bend nearest what it was that keeps it out of the ground and, once he is down, lies lowest.
                        for e in range(-160, 161, 20):
                            for g in range(-120, 121, 30) if late > 0 else (0,):
                                M = T @ np.array(turned(self.joint[s][k], A[i, k, 0] + e, A[i, k, 1] + g, A[i, k, 2], sign))
                                z = (M @ self.points[s][k])[2]
                                low = float(z.min())
                                cost = 400 * max(0.0, 0.02 - low) + 0.02 * (abs(e - was[k, 0]) + abs(g - was[k, 1])) + 0.004 * (abs(e) + abs(g)) + 9.0 * float(z.mean()) / self.span * late
                                if best is None or cost < best[0]:
                                    best = (cost, (e, g), M)
                        extra[i, k] = best[1]
                        T = best[2]
                wide = np.exp(-0.5 * (np.arange(-4, 5) / 2.0) ** 2)
                wide /= wide.sum()
                flat = extra.reshape(n, 6)
                pad = np.concatenate([np.repeat(flat[:1], 4, 0), flat, np.repeat(flat[-1:], 4, 0)])
                extra = np.stack([np.convolve(pad[:, k], wide, 'valid') for k in range(6)], 1).reshape(n, 3, 2)
                A[:, :, :2] += extra
            for i in range(n):
                T = D[i]
                for k in range(3):
                    T = T @ np.array(turned(self.joint[s][k], *A[i, k], sign))
                    rows[i, self.at[s][k]] = T[:3]
        return rows
