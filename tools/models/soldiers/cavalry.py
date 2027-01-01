"""A rider on a horse, from two Tripo models kept apart: the horse on its own (Tripo's quadruped) rig with its own
actions, the rider on his (Mixamo-named) rig with his, the rider's armature a child of the horse's back. One scene
renders them together (the game has one unit); rendered apart (hide either) they give the separate sheets a rule
for unhorsing would need.

Tripo's quadruped rigs are not alike and not reliable: bones are misnamed (a tail called a hind limb), a leg may
have a bone too few or a spare chain, and nothing tells front from hind. So the horse's skeleton is read by its
shape, not its names: chains off the middle line that reach the ground are legs (front or hind by where they
hang), the middle line's bones ahead of the forelegs and rising are the neck and head, those behind the hind legs
the tail. A leg is posed as three stiff lengths (by how far down the chain a bone lies), so a leg of four bones
and one of six move alike; a bone that runs on through the ground is cut at the ground first.

The horse is posed by its joints, in the side view (Horse.measure, solve): a hoof on the ground is put there and
the leg solved up to it, so a planted foot stays planted while the body moves over it, and in a gait it goes back
under him exactly as fast as the ground does (Gait: the stride comes out of the footfalls, and is what the game is
told). The trunk is let down as far as the legs on the ground need, which is the rise and fall of the gait.

Clips: idle (he shifts his weight, rests a hind foot, looks round, swishes his tail), walk (four beats), run (a
transverse gallop: gathered in the air, stretched on the ground, the neck out, the tail streaming), attack (he
surges under the rider's blow), flinch (a half rear), celebrate (a rear), the deaths (down on his side, three ways),
and what a rider's way of fighting adds (RIDERS: the light horseman's throw)."""
import math

import bpy
import numpy as np
from mathutils import Matrix, Quaternion, Vector

import keyer
from keyer import B, lean
import fit as fitting

FPS = keyer.FPS
X, Y, Z = Vector((1, 0, 0)), Vector((0, 1, 0)), Vector((0, 0, 1))


def ease(u):
    return u * u * (3 - 2 * u)


class Horse:
    def __init__(self, arm, body):
        self.arm, self.body, self.P = arm, body, arm.pose.bones
        for pb in self.P:
            pb.rotation_mode = 'QUATERNION'
        self.refresh()

    def refresh(self):
        self.W = self.arm.matrix_world.copy()
        self.Wi = self.W.inverted()
        self.k = self.W.to_scale()[0]
        self.rest()
        self.rest_rot = {pb.name: (self.W @ pb.matrix).to_quaternion() for pb in self.P}
        self.rest_head = {pb.name: self.W @ pb.head for pb in self.P}
        self.rest_tail = {pb.name: self.W @ pb.tail for pb in self.P}

    def rest(self):
        for pb in self.P:
            pb.matrix_basis = Matrix()
        bpy.context.view_layer.update()

    def head(self, n):
        return self.W @ self.P[n].head

    def tail(self, n):
        return self.W @ self.P[n].tail

    def rot(self, n):
        return (self.W @ self.P[n].matrix).to_quaternion()

    def set_rot(self, n, q, pos=None):
        pb = self.P[n]
        h = pos if pos is not None else self.head(n)
        pb.matrix = self.Wi @ (Matrix.Translation(h) @ q.to_matrix().to_4x4() @ Matrix.Scale(self.k, 4))
        bpy.context.view_layer.update()

    # ----------------------------------------------------------------------------------------------- the skeleton, read
    def read(self):
        """Finds the root, the legs (each a chain, top to hoof), the neck and head, and the tail."""
        bones = self.arm.data.bones
        # A neck Tripo hung from a foreleg goes to what that leg hangs from.
        for b in list(bones):
            if '_Limb_' in b.name and b.parent and any('::Head_' in q.name for c in b.children for q in [c, *c.children]):
                necks = [c.name for c in b.children if '::Head_' in c.name or any('::Head_' in q.name for q in c.children)]
                leg, onto = b.name, b.parent.name
                bpy.context.view_layer.objects.active = self.arm
                bpy.ops.object.mode_set(mode='EDIT')
                for n in necks:
                    self.arm.data.edit_bones[n].use_connect = False
                    self.arm.data.edit_bones[n].parent = self.arm.data.edit_bones[onto]
                bpy.ops.object.mode_set(mode='OBJECT')
                self.P = self.arm.pose.bones
                self.refresh()
                print('  %s: %s hung from %s, not the leg' % (leg, ', '.join(necks), onto))
                break
        bones = self.arm.data.bones
        self.root = next(b.name for b in bones if b.parent is None)
        zs = [self.rest_head[b.name].z for b in bones] + [self.rest_tail[b.name].z for b in bones]
        xs = [self.rest_head[b.name].x for b in bones]
        self.length = max(xs) - min(xs)
        L = self.length
        # (A head modelled turned to one side is off the middle line, but Tripo names it.)
        mid = lambda n: '::Head_' in n or (abs(self.rest_head[n].y) < 0.035 * L and abs(self.rest_tail[n].y) < 0.035 * L)

        def chain_from(b):
            out = [b.name]
            while len(b.children) >= 1:
                # follow the child that goes on downward (a leg) or simply the only one
                b = min(b.children, key=lambda c: self.rest_tail[c.name].z) if len(b.children) > 1 else b.children[0]
                out.append(b.name)
            return out

        self.legs = []
        seen = set()
        for b in bones:
            if b.name == self.root or mid(b.name) or b.name in seen:
                continue
            if b.parent is not None and not mid(b.parent.name) and b.parent.name != self.root:
                continue
            ch = chain_from(b)
            end = self.rest_tail[ch[-1]]
            if end.z < 0.08 * L:
                top = self.rest_head[ch[0]]
                self.legs.append({'bones': ch, 'x': (top.x + end.x) / 2, 'side': 'L' if top.y + end.y > 0 else 'R'})
                seen.update(ch)
        cut = (max(l['x'] for l in self.legs) + min(l['x'] for l in self.legs)) / 2
        for l in self.legs:
            l['front'] = l['x'] > cut
            l['name'] = ('F' if l['front'] else 'H') + l['side']
        front_x = min(self.rest_head[l['bones'][0]].x for l in self.legs if l['front'])
        hind_x = max(self.rest_head[l['bones'][0]].x for l in self.legs if not l['front'])
        # The neck: middle bones ahead of the forelegs' tops, in order; the head is the one with most skin.
        legbones = {n for l in self.legs for n in l['bones']}
        middle = [b.name for b in bones if mid(b.name) and b.name != self.root and b.name not in legbones]
        ahead = [n for n in middle if self.rest_head[n].x > front_x - 0.02 * L and self.rest_tail[n].z > self.rest_head[n].z - 0.03 * L
                 and self.rest_tail[n].x > front_x]
        # (Not a bone the forelegs hang from: an elephant's shoulders are on what Tripo calls its head.)
        bears = {q.name for l in self.legs if l['front'] for q in bones[l['bones'][0]].parent_recursive}
        ahead = [n for n in ahead if n not in bears]
        # A trunk: the longest chain hanging down the middle line from the head.
        self.trunk = []
        for n in middle:
            if bones[n].parent and bones[n].parent.name in ahead and n not in ahead and self.rest_tail[n].z < self.rest_head[n].z:
                ch = chain_from(bones[n])
                if len(ch) > max(3, len(self.trunk)):
                    self.trunk = ch
        depth = lambda n: len(bones[n].parent_recursive)
        self.neck = sorted(ahead, key=depth)
        self.tailbones = sorted([n for n in middle if self.rest_head[n].x < hind_x - 0.02 * L and self.rest_tail[n].x < hind_x], key=depth)
        self.spine = sorted([n for n in middle if n not in self.neck and n not in self.tailbones], key=depth)
        self.seat_bone = None
        return self

    def describe(self):
        return 'legs %s; neck %d bones, tail %d, spine %d' % (
            ', '.join('%s %d bones' % (l['name'], len(l['bones'])) for l in self.legs), len(self.neck), len(self.tailbones), len(self.spine))

    def repair(self):
        """A leg's last bone that runs on through the ground is cut where the hoof begins (a twentieth of the
        horse's length above the ground): the lower part a new hoof bone with the skin below the cut."""
        fixed = []
        L = self.length
        for l in self.legs:
            if len(l['bones']) == 4:            # a bone too few: the foot parted into pastern and hoof
                self.split(l, 0.5)
                fixed.append('%s: its foot parted in two' % l['name'])
                continue
            last = l['bones'][-1]
            h, t = self.rest_head[last], self.rest_tail[last]
            if t.z < -0.02 * L and h.z > 0.07 * L:
                cut_z = 0.045 * L
                u = (h.z - cut_z) / (h.z - t.z)
                bpy.context.view_layer.objects.active = self.arm
                bpy.ops.object.mode_set(mode='EDIT')
                eb = self.arm.data.edit_bones
                b = eb[last]
                head, tail = b.head.copy(), b.tail.copy()
                cut = head + (tail - head) * u
                ground = head + (tail - head) * ((h.z - 0.0) / (h.z - t.z))
                nb = eb.new(last + '_hoof')
                nb.head, nb.tail, nb.roll, nb.parent, nb.use_connect = cut, ground, b.roll, b, True
                b.tail = cut
                bpy.ops.object.mode_set(mode='OBJECT')
                grp = self.body.vertex_groups.get(last)
                new = self.body.vertex_groups.new(name=last + '_hoof')
                mw = self.body.matrix_world
                gi = grp.index
                for v in self.body.data.vertices:
                    for g in v.groups:
                        if g.group == gi and g.weight > 0 and (mw @ v.co).z < cut_z:
                            w = g.weight
                            grp.remove([v.index])
                            new.add([v.index], w, 'ADD')
                            break
                l['bones'].append(last + '_hoof')
                fixed.append('%s: %s cut at the hoof' % (l['name'], last))
        # Skin low on a leg that the root holds (Tripo gives the root the soles) stays behind when the leg moves and
        # is drawn out into a blade: it goes to the nearest leg bone.
        if fixed:
            self.P = self.arm.pose.bones
            for pb in self.P:
                pb.rotation_mode = 'QUATERNION'
            self.refresh()
        # Skin on a leg that another leg's bone (or the root) holds stays behind when its own leg moves and is drawn
        # out into a blade. Tripo's weights do this at the hooves: each such vertex goes to the nearest bone of the
        # leg it is on.
        mw = self.body.matrix_world
        vg = self.body.vertex_groups
        owner = {vg[n].index: i for i, l in enumerate(self.legs) for n in l['bones'] if vg.get(n)}
        if vg.get(self.root):
            owner[vg[self.root].index] = -1
        segs = [[(n, np.array(self.rest_head[n]), np.array(self.rest_tail[n])) for n in l['bones']] for l in self.legs]

        def nearest(pw, chain):
            best, bd = None, 1e9
            for n, a, b in chain:
                ab = b - a
                t = min(1.0, max(0.0, float((pw - a) @ ab / (ab @ ab))))
                dd = float(np.linalg.norm(pw - (a + t * ab)))
                if dd < bd:
                    best, bd = n, dd
            return best, bd

        moved = 0
        for v in self.body.data.vertices:
            held = [(g.group, g.weight) for g in v.groups if g.group in owner and g.weight > 1e-4]
            if not held:
                continue
            pw = np.array(mw @ v.co)
            if pw[2] > 0.30 * L:
                continue
            near = [nearest(pw, ch) for ch in segs]
            leg = min(range(len(segs)), key=lambda i: near[i][1])
            for gi, w in held:
                if owner[gi] != leg and (owner[gi] < 0 or near[owner[gi]][1] > 2.0 * near[leg][1]):
                    vg[gi].remove([v.index])
                    (vg.get(near[leg][0]) or vg.new(name=near[leg][0])).add([v.index], w, 'ADD')
                    moved += 1
        if moved:
            fixed.append('%d weights low on the legs taken from the wrong bone to the leg they are on' % moved)
        if fixed:
            self.P = self.arm.pose.bones
            for pb in self.P:
                pb.rotation_mode = 'QUATERNION'
            self.refresh()
        self.measure()
        return fixed


    def head_cut(self):
        """The neck's bone a cut takes the head off at: about half way along it."""
        run = [(self.rest_tail[n] - self.rest_head[n]).length for n in self.neck]
        half, at = sum(run) * 0.4, 0.0
        for i, r in enumerate(run):
            at += r
            if at >= half:
                return i
        return len(run) - 1

    def split(self, leg, u):
        """A leg's last bone made two, `u` of the way along what of it is above the ground."""
        last = leg['bones'][-1]
        h, t = self.rest_head[last], self.rest_tail[last]
        if t.z < 0:
            t = h + (t - h) * (h.z / (h.z - t.z))
        cut = h + (t - h) * u
        inv = self.Wi
        bpy.context.view_layer.objects.active = self.arm
        bpy.ops.object.mode_set(mode='EDIT')
        eb = self.arm.data.edit_bones
        b = eb[last]
        nb = eb.new(last + '_hoof')
        nb.head, nb.tail, nb.roll, nb.parent = inv @ cut, inv @ t, b.roll, b
        b.tail = inv @ cut
        bpy.ops.object.mode_set(mode='OBJECT')
        old = self.body.vertex_groups.get(last)
        new = self.body.vertex_groups.new(name=last + '_hoof')
        mw, d = self.body.matrix_world, t - h
        for v in self.body.data.vertices:
            for g in v.groups:
                if g.group == old.index and g.weight > 0 and ((mw @ v.co) - h).dot(d) / d.length_squared > u:
                    w = g.weight
                    old.remove([v.index])
                    new.add([v.index], w, 'ADD')
                    break
        leg['bones'].append(last + '_hoof')

    # ----------------------------------------------------------------------------------------------- the legs, by joint
    def parts(self, leg):
        """A leg's bones by what they are, read from the hoof up: hoof, pastern, cannon, the bone above the knee or
        hock (forearm, gaskin), the one above that (upper arm, thigh), and whatever is above (a shoulder blade)."""
        if 'parts' not in leg:
            ch = leg['bones']
            if len(ch) < 5:
                raise SystemExit('leg %s has %d bones: five are needed (thigh, gaskin, cannon, pastern, hoof)' % (leg['name'], len(ch)))
            leg['parts'] = {'hoof': ch[-1], 'pastern': ch[-2], 'cannon': ch[-3], 'mid': ch[-4], 'upper': ch[-5], 'girdle': ch[:-5]}
        return leg['parts']

    def measure(self):
        """The skeleton as the side view has it (x forward, z up), for posing by the joints: every gait and stand is
        worked out there, in plain numbers, and only then given to the bones."""
        bones = self.arm.data.bones
        self.order, queue = [], [bones[self.root]]
        while queue:
            b = queue.pop(0)
            self.order.append(b.name)
            queue.extend(b.children)
        self.par = {b.name: b.parent.name for b in bones if b.parent is not None}
        xz = lambda v: (v.x, v.z)
        self.off = {n: sub(xz(self.rest_head[n]), xz(self.rest_head[p])) for n, p in self.par.items()}
        self.vec = {b.name: sub(xz(self.rest_tail[b.name]), xz(self.rest_head[b.name])) for b in bones}
        for l in self.legs:
            l.pop('parts', None)
            self.parts(l)
        top = lambda l: (l['parts']['girdle'] or [l['parts']['upper']])[0]
        # The back: from the root to the withers, the bones the forelegs hang from.
        self.back = []
        n = self.par.get(top(next(l for l in self.legs if l['front'])))
        while n is not None and n != self.root:
            self.back.insert(0, n)
            n = self.par.get(n)
        hind = [l for l in self.legs if not l['front']]
        self.hip = (sum(self.rest_head[top(l)].x for l in hind) / len(hind), sum(self.rest_head[top(l)].z for l in hind) / len(hind))
        self.leg_len = sum(self.rest_head[top(l)].z for l in self.legs) / len(self.legs)
        # Where each hoof stands: a pair side by side, wherever the model was delivered in mid stride.
        for front in (True, False):
            pair = [l for l in self.legs if l['front'] == front]
            x = sum(self.rest_tail[l['parts']['hoof']].x for l in pair) / len(pair)
            z = sum(self.rest_tail[l['parts']['hoof']].z for l in pair) / len(pair)
            for l in pair:
                l['stand'] = (x, z)
        # The head: the neck's bone nearest its end that still has three tenths of the neck beyond its joint.
        self.head_at = len(self.neck) - 1
        if self.neck:
            end = xz(self.rest_tail[self.neck[-1]])
            total = sum(length(self.vec[n]) for n in self.neck)
            self.head_at = next(i for i, n in enumerate(self.neck) if length(sub(end, xz(self.rest_head[n]))) < 0.30 * total) if any(length(sub(end, xz(self.rest_head[n]))) < 0.30 * total for n in self.neck) else self.head_at
        known = {n for l in self.legs for n in l['bones']} | set(self.neck) | set(self.tailbones) | set(self.spine) | {self.root}
        self.ears = [b.name for b in bones if b.name not in known and b.parent is not None and b.parent.name in self.neck]
        return self

    def fk(self, root, turns):
        """Every bone's joint (x, z) and turn in the side view: the root's joint at `root`, a bone turned turns[name]
        degrees from how it lies at rest (+: a leg forward, a nose up), or as its parent is where it has none."""
        heads, turn = {self.root: root}, {self.root: turns.get(self.root, 0.0)}
        for n in self.order[1:]:
            p = self.par[n]
            heads[n] = add(heads[p], rot2(self.off[n], turn[p]))
            turn[n] = turns.get(n, turn[p])
        return heads, turn

    def leg_reach(self, leg, G, sink, heads, turn, tip=0.0):
        """A leg set down: its hoof flat with its toe at G (x, z), the fetlock sunk `sink` degrees, the joints above
        folded as that leg folds under weight (a foreleg stays a straight strut from elbow to fetlock and gives at
        the shoulder; a hind leg gives at stifle and hock). `tip`: the heel raised that many degrees, the hoof on
        its toe (as it leaves the ground, or rests). ({bone: turn}, metres it falls short if it cannot reach)."""
        P = leg['parts']
        out = {P['hoof']: -tip, P['pastern']: sink - 0.6 * tip}
        F = sub(sub(G, rot2(self.vec[P['hoof']], -tip)), rot2(self.off[P['hoof']], sink - 0.6 * tip))        # the fetlock joint
        xz = lambda v: (v.x, v.z)
        top = (P['girdle'] or [P['upper']])[0]
        frame = turn[self.par[top]]
        theta = ang2(sub(F, heads[top])) - ang2(sub(xz(self.rest_head[P['pastern']]), xz(self.rest_head[top])))
        at = heads[top]
        chain = P['girdle'] + [P['upper']]
        for i, n in enumerate(P['girdle']):
            out[n] = frame + 0.5 * (theta - frame)        # a shoulder blade takes half the leg's swing
            at = add(at, rot2(self.off[chain[i + 1]], out[n]))
        if leg['front']:
            a_rest = self.off[P['mid']]                                                # shoulder joint to elbow
            b_rest = sub(xz(self.rest_head[P['pastern']]), xz(self.rest_head[P['mid']]))   # elbow to fetlock: one strut
            J, Fc, short = two_link(at, F, length(a_rest), length(b_rest))
            out[P['upper']] = ang2(sub(J, at)) - ang2(a_rest)
            out[P['mid']] = out[P['cannon']] = ang2(sub(Fc, J)) - ang2(b_rest)
        else:
            a_rest, b_rest = self.off[P['cannon']], self.off[P['pastern']]             # gaskin, cannon
            swung = frame + 0.85 * (theta - frame)                # the thigh swings with the leg,
            aimed = ang2(sub(F, at)) - ang2(self.off[P['mid']])   # and straightens toward the hoof where the leg is at full stretch
            for w in (0.0, 0.2, 0.4, 0.6, 0.8, 1.0):
                out[P['upper']] = swung + (aimed - swung) * w
                K = add(at, rot2(self.off[P['mid']], out[P['upper']]))                 # the stifle
                J, Fc, short = two_link(K, F, length(a_rest), length(b_rest))
                if short <= 0.0:
                    break
            out[P['mid']] = ang2(sub(J, K)) - ang2(a_rest)
            out[P['cannon']] = ang2(sub(Fc, J)) - ang2(b_rest)
        return out, short

    def leg_turns(self, leg, spec, heads, turn):
        """One leg's bones turned as its spec says: ('plant', dx, sink) the hoof on the ground at its stand place and
        dx; ('at', x, z, sink, tip) the toe there; ('toe', dx, tip) resting on its toe; ('fk', {part: degrees}, plumb) each part turned so from the body's
        own turn (from plumb, if so), a part not named as the part above it; ('turns', {bone: degrees}) as given;
        ('blend', spec, spec, weight); ('skip',) left alone."""
        kind = spec[0]
        P = leg['parts']
        if kind == 'plant':
            return self.leg_reach(leg, (leg['stand'][0] + spec[1], leg['stand'][1]), spec[2] if len(spec) > 2 else 0.0, heads, turn)
        if kind == 'at':
            return self.leg_reach(leg, (spec[1], spec[2]), spec[3] if len(spec) > 3 else 0.0, heads, turn, spec[4] if len(spec) > 4 else 0.0)
        if kind == 'toe':
            return self.leg_reach(leg, (leg['stand'][0] + spec[1], leg['stand'][1]), 0.0, heads, turn, spec[2])
        if kind == 'fk':
            top = (P['girdle'] or [P['upper']])[0]
            frame = 0.0 if len(spec) > 2 and spec[2] else turn[self.par[top]]
            out, last = {}, 0.0
            for part in ('girdle', 'upper', 'mid', 'cannon', 'pastern', 'hoof'):
                last = spec[1].get(part, last)
                for n in (P[part] if part == 'girdle' else [P[part]]):
                    out[n] = frame + last
            return out, 0.0
        if kind == 'turns':
            return {n: spec[1][n] for n in leg['bones'] if n in spec[1]}, 0.0
        if kind == 'blend':
            a, sa = self.leg_turns(leg, spec[1], heads, turn)
            b, sb = self.leg_turns(leg, spec[2], heads, turn)
            w = spec[3]
            return {n: a[n] + (b[n] - a[n]) * w for n in a if n in b}, sa * (1 - w)
        return {}, 0.0

    def solve(self, p):
        """A pose worked out in the side view. p: pitch (degrees, + nose up, about `pivot`: (x, z), or 'hip'), flex
        (the back rounded, the quarters tucked under), dx, dz (metres), root ((x, z): the root's joint, given
        outright); neck, head (degrees, + up), tail (degrees it streams out behind; it hangs plumb whatever the body does), wave ((degrees, phase): a ripple
        down it); legs: name -> spec (leg_turns; a leg not named is planted where it stands); ground: 'reach' (the
        body let down until every planted hoof reaches the ground: the default), 'body', or None.
        Returns the root's joint and every bone's turn."""
        rr = self.rest_head[self.root]
        r0 = (rr.x, rr.z)
        pitch, flex = p.get('pitch', 0.0), p.get('flex', 0.0)
        turns = {self.root: pitch + flex / 2}
        for i, n in enumerate(self.back):
            turns[n] = pitch + flex / 2 - flex * (i + 1) / len(self.back)
        if 'root' in p:
            root = list(p['root'])
        else:
            piv = self.hip if p.get('pivot') == 'hip' else p.get('pivot') or r0
            root = list(add(add(piv, rot2(sub(r0, piv), turns[self.root])), (p.get('dx', 0.0), p.get('dz', 0.0))))
        heads, turn = self.fk(tuple(root), turns)
        if self.neck:
            base = turn[self.par[self.neck[0]]]
            k = max(1, self.head_at)
            # A horse carries his neck from its root, between the shoulders: most of the turn is at the first joint
            # (the neck swings up and down there whole), the rest spread up it to the poll.
            for i, n in enumerate(self.neck[:self.head_at]):
                turns[n] = base + p.get('neck', 0.0) * (0.6 + 0.4 * (i + 1) / k)
            turns[self.neck[self.head_at]] = base + p.get('neck', 0.0) + p.get('head', 0.0)
        if self.tailbones and ('tail' in p or 'wave' in p):
            base = turn[self.par[self.tailbones[0]]]
            amp, ph = p.get('wave', (0.0, 0.0))
            cum = 0.0
            for i, n in enumerate(self.tailbones):
                cum += (0.42, 0.28, 0.16, 0.09, 0.05)[i] if i < 5 else 0.0
                turns[n] = 0.25 * base - p.get('tail', 0.0) * cum + amp * math.sin(ph - 0.8 * i) * min(1.0, 0.3 + 0.25 * i)
        if p.get('ears'):
            turn = self.fk(tuple(root), turns)[1]
            for n in self.ears:
                turns[n] = turn[self.par[n]] + p['ears']
        legs = p.get('legs', {})
        reach = p.get('ground', 'reach') == 'reach'
        for _ in range(8):
            heads, turn = self.fk(tuple(root), turns)
            lt, short = {}, 0.0
            for leg in self.legs:
                t, s = self.leg_turns(leg, legs.get(leg['name'], ('plant', 0.0, 0.0)), heads, turn)
                lt.update(t)
                short = max(short, s)
            if not reach or short < 3e-4:
                break
            root[1] -= short * 1.2
        turns.update(lt)
        return tuple(root), turns

    def pose(self, p):
        """solve(p), given to the bones. Besides solve's: dy (m), roll (degrees, + onto its right side, about the
        root's joint), look (degrees the neck bends to its left), swish (degrees the tail swings to its left)."""
        root, turns = self.solve(p)
        self.rest()
        roll = Quaternion(X, math.radians(p.get('roll', 0.0)))
        side = {}
        look = p.get('look', 0.0) + getattr(self, 'look0', 0.0)       # (look0: straightens a head modelled turned)
        if look and self.neck:
            for i, n in enumerate(self.neck[:self.head_at + 1]):
                side[n] = Quaternion(Z, math.radians(look * (i + 1) / (self.head_at + 1)))
        if p.get('swish'):
            for i, n in enumerate(self.tailbones[:4]):
                side[n] = Quaternion(X, math.radians(-p['swish'] * (0.4 + 0.2 * i)))
        if self.trunk:
            # It hangs and sways; `trunk` degrees of curl lift it, from its root on (a blow, a trumpet).
            k = len(self.trunk)
            for i, n in enumerate(self.trunk):
                up = Quaternion(Y, math.radians(-p.get('trunk', 0.0) * min(1.0, (i + 1) / (0.6 * k))))
                side[n] = Quaternion(X, math.radians(0.5 * p.get('swish', 0.0) * (i + 1) / k)) @ up
        turn = self.fk(root, turns)[1]
        own = {}
        for n in self.order:
            own[n] = side.get(n, own.get(self.par.get(n), Quaternion()))
            if n not in turns and n not in side:
                continue          # as its parent carries it
            q = roll @ own[n] @ Quaternion(Y, math.radians(-turn[n])) @ self.rest_rot[n]
            self.set_rot(n, q, Vector((root[0], self.rest_head[n].y + p.get('dy', 0.0), root[1])) if n == self.root else None)
        if p.get('ground') == 'body':
            low = float(np.percentile(fitting.body_points(self.body)[:, 2], 0.5))
            self.set_rot(self.root, self.rot(self.root), self.head(self.root) + Vector((0, 0, -low)))

    def key(self, frame):
        for pb in self.P:
            pb.keyframe_insert('location', frame=frame)
            pb.keyframe_insert('rotation_quaternion', frame=frame)

    def bake(self, name, seconds, fn):
        """fn(u) -> pose dict, u 0..1 through the clip. Every frame keyed."""
        ad = self.arm.animation_data or self.arm.animation_data_create()
        act = bpy.data.actions.new(name)
        act.use_fake_user = True
        ad.action = act
        n = int(round(seconds * FPS))
        prev = {}
        for f in range(n + 1):
            self.pose(fn(f / n))
            for pb in self.P:
                q = pb.rotation_quaternion
                if pb.name in prev and prev[pb.name].dot(q) < 0:
                    pb.rotation_quaternion = -q
                prev[pb.name] = pb.rotation_quaternion.copy()
            self.key(f + 1)
        act.name = name
        ad.action = None
        self.rest()
        return act


# ---------------------------------------------------------------------------------------------------- the side view's sums
def add(a, b):
    return (a[0] + b[0], a[1] + b[1])


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1])


def length(v):
    return math.hypot(v[0], v[1])


def rot2(v, deg):
    """(x, z) turned `deg`: a thing hanging down goes forward, a thing pointing forward goes up."""
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
    return (v[0] * c - v[1] * s, v[0] * s + v[1] * c)


def ang2(v):
    """Degrees (x, z) lies forward of straight down."""
    return math.degrees(math.atan2(v[0], -v[1]))


def two_link(A, F, la, lb):
    """Two lengths from A to F, the joint between them behind the line (an elbow, a hock): the joint, where the
    end comes (F, or as near as the lengths reach), and how far short of F that is."""
    d = sub(F, A)
    dist = length(d)
    u = (d[0] / dist, d[1] / dist)
    reach = min(max(dist, abs(la - lb) + 1e-4), la + lb - 1e-5)
    a = (la * la - lb * lb + reach * reach) / (2 * reach)
    h = math.sqrt(max(0.0, la * la - a * a))
    back = (u[1], -u[0])
    J = (A[0] + u[0] * a + back[0] * h, A[1] + u[1] * a + back[1] * h)
    return J, (A[0] + u[0] * reach, A[1] + u[1] * reach), max(0.0, dist - (la + lb))


# ---------------------------------------------------------------------------------------------------- the gaits
# A gait is its footfalls: when in the stride each hoof comes down (starts), what share of the stride it stays down
# (duty), how far the leg swings either side of where it stands (half, degrees at the leg's length: with the duty,
# that is the stride, so a hoof on the ground goes back exactly as fast as the ground does and cannot skate), where
# the sweep's middle lies (centre, metres ahead of the stand), how the fetlock sinks under weight (sink) and the heel
# comes up as the hoof leaves (tip), and how the leg
# folds as it comes forward through the air (fore: the forearm lifted F, the knee folded K, the hoof tucked P;
# hind: the thigh drawn up H, the gaskin back T, the hock closed K, the hoof tucked P).
GAITS = {
    # Four beats, a hind foot then the fore of its side; two or three feet always down. A free, marching walk: the
    # game shows it wherever he goes slower than a canter, so its stride is as long as a walk's can be.
    'walk': dict(starts={'HL': 0.0, 'FL': 0.25, 'HR': 0.5, 'FR': 0.75}, duty=0.56, half=20.0, centre={'F': 0.0, 'H': 0.02}, sink=5.0, tip=20.0,
                 fore=dict(F=16.0, K=46.0, P=30.0), hind=dict(H=6.0, T=18.0, K=28.0, P=26.0)),
    # The transverse gallop on the right lead: left hind, right hind, left fore, right fore (the leading leg, last
    # down and furthest forward), then all four gathered under him in the air.
    'gallop': dict(starts={'HL': 0.0, 'HR': 0.10, 'FL': 0.32, 'FR': 0.44}, duty=0.30, half=30.0, centre={'F': 0.03, 'H': 0.05}, sink=14.0, tip=30.0,
                   fore=dict(F=44.0, K=108.0, P=42.0), hind=dict(H=18.0, T=44.0, K=60.0, P=36.0)),
}


class Gait:
    def __init__(self, horse, name, body, tune=None):
        """body(ph) -> the trunk's pose through the stride (solve's pitch, flex, dz: how high it would ride; it is
        let down from there as far as the legs on the ground need). tune: this mount's own numbers over the
        gait's (a unit's config, "mount": {"gaits": {name: {...}}}), and "fold": how much of the gait's folding of
        a leg in the air it does (a barded horse's caparison is skinned to its legs: folded as far as a bare
        horse's they draw the cloth up under him)."""
        tune = dict(tune or {})
        self.fold = tune.pop('fold', 1.0)
        self.H, self.g, self.body = horse, dict(GAITS[name], **tune), body
        g = self.g
        self.sweep = 2.0 * horse.leg_len * math.sin(math.radians(g['half']))     # metres a hoof is on the ground
        self.stride = self.sweep / g['duty']
        # A horse in a gait carries himself lower than he stands: by as much as lets every leg reach the ground from
        # where it comes down to where it leaves, all through the stride. Found once; the trunk then keeps its own
        # smooth rise and fall, with no dip as each hoof lands.
        self.cache, self.drop = {}, 0.0
        want = [self.body(i / 48.0).get('dz', 0.0) for i in range(48)]
        got = [self.stance(i / 48.0)[0][1] for i in range(48)]
        rest = horse.solve(dict(self.body(0.0), dz=0.0, legs={l['name']: ('skip',) for l in horse.legs}))[0][1]
        self.drop = max(0.0, max((rest + want[i]) - got[i] for i in range(48))) + 0.004
        self.cache = {}

    def down(self, leg, ph):
        """How far through its time on the ground a leg is (0..1), or None in the air."""
        q = (ph - self.g['starts'][leg['name']]) % 1.0
        return q / self.g['duty'] if q < self.g['duty'] else None

    def stance(self, ph):
        """The trunk and the legs on the ground at this point of the stride: (root, turns)."""
        key = round((ph % 1.0) * 960) % 960
        if key not in self.cache:
            g, legs = self.g, {}
            for leg in self.H.legs:
                u = self.down(leg, key / 960.0)
                if u is None:
                    legs[leg['name']] = ('skip',)
                else:
                    x = leg['stand'][0] + g['centre']['F' if leg['front'] else 'H'] + self.sweep * (0.5 - u)
                    # The fetlock sinks under the weight; the heel comes up as the hoof breaks over to leave.
                    legs[leg['name']] = ('at', x, leg['stand'][1], g['sink'] * math.sin(math.pi * u), g['tip'] * max(0.0, (u - 0.8) / 0.2) ** 2)
            b = self.body(key / 960.0)
            self.cache[key] = self.H.solve(dict(b, dz=b.get('dz', 0.0) - self.drop, legs=legs))
        return self.cache[key]

    def pose(self, ph):
        """The whole horse at this point of the stride, as a pose for Horse.pose. A leg in the air goes from how it
        left the ground to how it will come down, folded on the way; its first and last moments are solved to the
        ground like a planted leg's (it peels off where it stood, and comes down onto its mark from just above and
        ahead of it), so no hoof dips under the ground as the body rises and falls over it."""
        g, H = self.g, self.H
        root, turns = self.stance(ph)
        heads, turn = H.fk(root, turns)
        smooth = lambda x: max(0.0, min(1.0, x)) ** 2 * (3 - 2 * max(0.0, min(1.0, x)))
        out = {}
        for leg in H.legs:
            start = g['starts'][leg['name']]
            q = (ph - start) % 1.0
            if q < g['duty']:
                out.update({n: turns[n] for n in leg['bones']})
                continue
            u = (q - g['duty']) / (1.0 - g['duty'])
            off = self.stance(start + g['duty'] - 1e-3)[1]        # as it left the ground
            on = self.stance(start + 1.5e-3)[1]                   # as it will come down
            s = ease(min(1.0, u / 0.9))                           # forward and reaching before it lands
            b = math.sin(math.pi * u ** 0.85) ** 1.25             # folded most a little before half way
            P = leg['parts']
            f = g['fore' if leg['front'] else 'hind']
            if leg['front']:
                fold = {'girdle': 0.0, 'upper': 0.6 * f['F'], 'mid': f['F'], 'cannon': f['F'] - f['K'], 'pastern': f['F'] - f['K'] - f['P']}
            else:
                fold = {'girdle': 0.0, 'upper': f['H'], 'mid': f['H'] - f['T'], 'cannon': f['H'] - f['T'] + f['K'],
                        'pastern': f['H'] - f['T'] + f['K'] - f['P']}
            fold['hoof'] = fold['pastern']
            mid = leg['stand'][0] + g['centre']['F' if leg['front'] else 'H']
            near, w = None, 0.0
            if u < 0.16:
                e = u / 0.16
                near, w, tipped = (mid - self.sweep * (0.5 + 0.02 * e), leg['stand'][1] + 0.05 * e * e), 1.0 - smooth(e), g['tip'] * (1 + e)
            elif u > 0.70:
                e = (u - 0.70) / 0.30
                near, w, tipped = (mid + self.sweep * 0.5 + 0.07 * (1 - e), leg['stand'][1] + 0.10 * (1 - e) ** 1.5), smooth(e), 0.0
            if near is not None:
                near = H.leg_reach(leg, near, 0.0, heads, turn, tipped)[0]
            for more in (1.0, 1.15, 1.3, 1.45, 1.6, 1.8, 2.0):
                mine = {}
                for part, add_ in fold.items():
                    for n in (P[part] if part == 'girdle' else [P[part]]):
                        mine[n] = off[n] + (on[n] - off[n]) * s + add_ * b * more * self.fold
                        if near is not None:
                            mine[n] += (near[n] - mine[n]) * w
                # Clear of the ground, or folded further until it is.
                hh, tt = H.fk(root, dict(turns, **mine))
                toe = add(hh[P['hoof']], rot2(H.vec[P['hoof']], tt[P['hoof']]))
                if min(toe[1], hh[P['hoof']][1]) >= leg['stand'][1] + min(0.02, 0.2 * b) - 1e-4:
                    break
            out.update(mine)
        return dict(self.body(ph), root=root, ground=None, legs={leg['name']: ('turns', out) for leg in H.legs})


def fore(swing=0.0, lift=0.0, knee=0.0, tuck=0.0):
    """A foreleg off the ground, for leg_turns' 'fk': the whole leg swung, the forearm lifted, the knee folded, the
    hoof tucked back."""
    return {'girdle': 0.5 * swing, 'upper': swing + 0.6 * lift, 'mid': swing + lift, 'cannon': swing + lift - knee,
            'pastern': swing + lift - knee - tuck}


def hindleg(swing=0.0, thigh=0.0, gaskin=0.0, hock=0.0, tuck=0.0):
    """A hind leg off the ground: swung, the thigh drawn up, the gaskin back, the hock closed, the hoof tucked."""
    return {'upper': swing + thigh, 'mid': swing + thigh - gaskin, 'cannon': swing + thigh - gaskin + hock,
            'pastern': swing + thigh - gaskin + hock - tuck}


# ---------------------------------------------------------------------------------------------------- the horse's clips
def aloft(sec):
    """A rider's part while his winged horse flies: as he sits."""
    return [(0.0, 'SIT', 'linear'), (sec, 'SIT', 'linear')]


def horse_clips(H, more=(), tune=None, fights=None, beat=0.7, kind=None):
    """The mount's clips: name -> (seconds, fn(u) -> pose), and H.strides (metres a loop of each gait covers).
    `more`: clips a rider's style adds (the light horseman's throw), or its wings ('fly'). `fights`: a beast's own way:
    'breath' (a dragon's), 'claw' (a griffin's), 'horn' (a unicorn's). `tune`: the mount's own gait numbers (Gait)."""
    tune = tune or {}
    two, L = 2 * math.pi, H.length
    wave = lambda x: math.sin(two * x)
    bump = lambda u, at, wide: max(0.0, 1.0 - abs(u - at) / wide) ** 2 * (3 - 2 * max(0.0, 1.0 - abs(u - at) / wide))

    front_x = next(l for l in H.legs if l['front'])['stand'][0]
    walk_gait = Gait(H, 'walk', lambda ph: dict(dz=0.012 * math.cos(two * 2 * (ph - 0.08)), pitch=0.7 * wave(2 * ph + 0.1)), tune.get('walk'))
    # The gallop's trunk: the forehand up as the hind feet come down, down onto the leading foreleg; the back
    # rounded and the quarters under him in the air, hollow and stretched as the hind legs drive; a bound in the air.
    gallop_gait = Gait(H, 'gallop', lambda ph: dict(dz=0.065 * math.cos(two * (ph - 0.90)), pitch=5.5 * math.cos(two * (ph - 0.06)),
                                                    flex=4.0 * math.cos(two * (ph - 0.88))), tune.get('gallop'))
    H.strides = {'walk': walk_gait.stride, 'run': gallop_gait.stride}

    def idle(u):
        # He stands square, shifts his weight back and rests a hind foot on its toe; drops and lifts his head, looks
        # round to his left, flicks an ear at it, swishes his tail at a fly.
        rest = bump(u, 0.62, 0.30)
        return dict(dz=-0.006 - 0.004 * wave(u), dx=-0.025 * rest, pitch=0.4 * wave(u + 0.2),
                    neck=-5 + 7 * wave(u - 0.05) - 5 * bump(u, 0.62, 0.2), head=4 * wave(2 * u + 0.15) + 6 * bump(u, 0.62, 0.2),
                    look=22 * bump(u, 0.60, 0.22), ears=-28 * bump(u, 0.22, 0.10) + 14 * bump(u, 0.60, 0.15),
                    swish=26 * wave(3 * u) * (0.35 + 0.65 * bump(u, 0.35, 0.3)), tail=2.0,
                    legs={'HR': ('toe', 0.12 * rest, 48 * rest)})

    def walk(u):
        p = walk_gait.pose(u)
        # The head nods twice a stride, down as each forefoot takes his weight.
        nod = math.cos(two * 2 * (u - 0.30))
        p.update(neck=-12 + 6.0 * nod, head=9 - 4.0 * nod, tail=3.0, swish=9 * wave(u + 0.1), ears=4 * wave(2 * u))
        return p

    def run(u):
        p = gallop_gait.pose(u)
        rock = math.cos(two * (u - 0.06))        # with the trunk's pitch
        # The neck out and low, giving against the trunk so the head runs level; the nose poked out; the tail streaming.
        p.update(neck=-32 - 9.0 * rock, head=30 + 6.0 * rock, tail=58 + 6 * wave(u - 0.2), wave=(7.0, two * u), ears=-18)
        return p

    # A tail long enough to reach the ground is held off it as he rears.
    trail = 95 if H.tailbones and H.rest_head[H.tailbones[0]].x - H.rest_tail[H.tailbones[-1]].x > 0.25 * L else -12

    def rear(u):
        a = math.sin(math.pi * ease(u))                    # up and down again
        paw = 0.5 + 0.5 * wave(3 * u)
        return dict(pitch=44 * a, pivot='hip', dz=-0.05 * a, neck=-14 * a, head=10 * a, tail=trail * a, ears=-20 * a,
                    legs={'FL': ('blend', ('plant', 0.0), ('fk', fore(22, 30 + 14 * paw, 78 - 20 * paw, 30)), min(1.0, 3.5 * a)),
                          'FR': ('blend', ('plant', 0.0), ('fk', fore(30, 40 - 14 * paw, 62 + 22 * paw, 30)), min(1.0, 3.5 * a))})

    def gather(u):
        # Under the rider's blow: he gathers and lifts his forehand off the ground as the sword goes up (both forefeet
        # folded, the leading one higher), then bounds down and forward into the cut, his head thrown out and down,
        # and settles. Timed to the cut (sabreur: up 0.2-0.3 s, down 0.375-0.5 s).
        lift = bump(u, 0.27, 0.22)
        land = bump(u, 0.50, 0.22)
        return dict(pitch=10 * lift - 3 * land, pivot='hip', dx=0.04 * lift + 0.15 * land, dz=-0.025 * land,
                    neck=9 * lift - 14 * land, head=-7 * lift + 12 * land, tail=6 + 10 * lift + 14 * land, swish=10 * wave(2 * u),
                    ears=-10 - 10 * land,
                    legs={'FL': ('blend', ('plant', 0.0), ('fk', fore(10, 30, 76, 26)), min(1.0, 1.6 * lift)),
                          'FR': ('blend', ('plant', 0.0), ('fk', fore(18, 26, 60, 24)), min(1.0, 1.6 * lift))})

    def breath(u):
        # He draws his breath in, neck back and chest up, and throws his head down and forward to loose it, held there.
        draw, loose = bump(u, 0.25, 0.25), ease(min(1.0, max(0.0, (u - 0.32) / 0.14))) * (1 - ease(max(0.0, (u - 0.74) / 0.26)))
        return dict(pitch=9 * draw - 5 * loose, pivot='hip', dx=-0.012 * L * draw + 0.02 * L * loose, dz=-0.006 * L * loose, neck=26 * draw - 30 * loose,
                    head=-22 * draw + 20 * loose, look=14 * loose * math.sin(two * 1.3 * (u - 0.4)), tail=10 * draw + 20 * loose, swish=14 * wave(u))

    def claw(u):
        # Up on his hind legs, the talons spread; down with both, and the beak after them.
        lift, land = bump(u, 0.30, 0.28), bump(u, 0.56, 0.22)
        return dict(pitch=27 * lift - 6 * land, pivot='hip', dx=0.02 * L * lift + 0.09 * L * land, dz=-0.012 * L * land, neck=10 * lift - 26 * land,
                    head=-8 * lift + 10 * land, tail=10 + 20 * lift, swish=16 * wave(2 * u),
                    legs={'FL': ('blend', ('plant', 0.0), ('fk', fore(44, 34, 34, 10)), min(1.0, 1.7 * lift)),
                          'FR': ('blend', ('plant', 0.0), ('fk', fore(30, 40, 62, 16)), min(1.0, 1.7 * lift))})

    def horn(u):
        # The head tucked and the horn levelled, then the whole of him driven up behind it.
        tuck, drive = bump(u, 0.24, 0.24), bump(u, 0.52, 0.22)
        return dict(pitch=-7 * tuck + 9 * drive, pivot='hip', dx=-0.03 * L * tuck + 0.10 * L * drive, dz=-0.02 * L * tuck, neck=-30 * tuck - 4 * drive,
                    head=-26 * tuck - 12 * drive, tail=10 + 18 * drive, ears=-30, swish=10 * wave(2 * u),
                    legs={'FL': ('blend', ('plant', 0.0), ('fk', fore(18, 30, 70, 24)), min(1.0, 1.6 * drive)),
                          'FR': ('blend', ('plant', 0.0), ('fk', fore(8, 22, 54, 22)), min(1.0, 1.6 * drive))})

    def fly(u):
        # Borne up by each beat and sinking after it; the forelegs folded under him, the hind ones trailing.
        up = math.sin(two * u)
        return dict(ground=None, pitch=5 + 2.0 * up, dz=0.028 * L * up, neck=-12 - 3 * up, head=10 + 2 * up, tail=52 + 8 * up, wave=(8.0, two * u), ears=-15,
                    legs={'FL': ('fk', fore(16 + 3 * up, 30, 92, 28)), 'FR': ('fk', fore(8 - 3 * up, 26, 84, 28)),
                          'HL': ('fk', hindleg(-34 - 4 * up, 0, 14, 10, 26)), 'HR': ('fk', hindleg(-26 + 4 * up, 0, 18, 14, 26))})

    def check(u):                                           # held in while his rider throws: a step back on his hocks, his head up
        a = math.sin(math.pi * u) ** 2
        return dict(dx=-0.07 * a, dz=-0.025 * a, pitch=2.5 * a, neck=7 * a, head=-6 * a, tail=6 * a, swish=12 * wave(2 * u), ears=10 * a,
                    legs={'FL': ('blend', ('plant', 0.0), ('fk', fore(-4, 12, 30, 18)), bump(u, 0.55, 0.3))})

    def flinch(u):                                          # struck: he throws his head up and half rears off his forehand
        a = math.sin(math.pi * u) ** 1.2
        return dict(pitch=11 * a, pivot='hip', dx=-0.06 * a, dz=-0.03 * a, neck=13 * a, head=-10 * a, tail=-10 * a, ears=-30 * a,
                    legs={'FL': ('blend', ('plant', 0.0), ('fk', fore(8, 22, 44, 22)), min(1.0, 2.5 * a)),
                          'FR': ('blend', ('plant', 0.0), ('fk', fore(-2, 12, 26, 16)), min(1.0, 2.5 * a))})

    # Lying on his right side: the legs out from him, a little bent, the upper ones sagging toward the ground.
    LYING = {'FL': ('fk', fore(16, 14, 34, 10)), 'FR': ('fk', fore(2, 8, 20, 6)),
             'HL': ('fk', hindleg(-6, 4, 14, 20, 8)), 'HR': ('fk', hindleg(-16, 0, 8, 12, 4))}

    def fall(u, how):
        """Down on his right side. how: 'rear' (he rears and topples), 'fore' (his knees give and he pitches onto
        them), 'side' (struck: his quarters give under him and he goes over)."""
        legs = {}
        if how == 'rear':
            up = math.sin(math.pi * min(1.0, u / 0.55)) if u < 0.55 else 0.0
            over = ease(min(1.0, max(0.0, (u - 0.32) / 0.45)))
            p = dict(pitch=38 * up, pivot='hip', neck=-10 * up, head=8 * up, tail=max(0, trail) * up)
            for n, f in (('FL', fore(24, 36, 70, 30)), ('FR', fore(32, 30, 84, 30))):
                legs[n] = ('blend', ('plant', 0.0), ('fk', f), min(1.0, 3.0 * up))
        elif how == 'fore':
            down = ease(min(1.0, u / 0.38))
            over = ease(min(1.0, max(0.0, (u - 0.34) / 0.42)))
            # On his knees: the forearms forward and down, the cannons folded back under them.
            p = dict(pitch=-15 * down, pivot='hip', neck=-26 * down, head=-8 * down)
            for n, f in (('FL', fore(-10, 44, 128, 20)), ('FR', fore(-4, 38, 118, 20))):
                legs[n] = ('blend', ('plant', 0.0), ('fk', f), down)
        else:
            sink = ease(min(1.0, u / 0.45))
            over = ease(min(1.0, max(0.0, (u - 0.36) / 0.42)))
            # His quarters sink on folded hocks, his forefeet braced out before him.
            p = dict(pitch=12 * sink, pivot=(front_x, H.hip[1]), dz=-0.12 * sink, dy=-0.10 * math.sin(math.pi * min(1.0, u / 0.3)),
                     neck=10 * sink, head=-8 * sink, tail=45 * sink)
            for n in ('HL', 'HR'):
                legs[n] = ('plant', 0.06 * sink)
            for n in ('FL', 'FR'):
                legs[n] = ('plant', 0.08 * sink)
        settle = ease(max(0.0, (u - 0.72) / 0.28))
        if over > 0:
            # Going over: each leg from where the fall had it to how it lies; a last kick as he lands.
            kick = math.sin(math.pi * min(1.0, max(0.0, (u - 0.62) / 0.3))) * (1 - settle)
            for n in ('FL', 'FR', 'HL', 'HR'):
                lie = dict(LYING[n][1])
                if n in ('FL', 'HL'):
                    lie = {k: v + (14 if n == 'FL' else -12) * kick for k, v in lie.items()}
                legs[n] = ('blend', legs.get(n, ('plant', 0.0)), ('fk', lie), ease(min(1.0, over * 1.6)))
            p.update(roll=88 * over, ground='body', pitch=p.get('pitch', 0.0) * (1 - over), dz=p.get('dz', 0.0) * (1 - over),
                     neck=p.get('neck', 0.0) * (1 - over) - 20 * over + 8 * kick, head=p.get('head', 0.0) * (1 - over) + 12 * over,
                     tail=p.get('tail', 0.0) * (1 - over) - 8 * over, ears=-20 * over)
        p['legs'] = legs
        return p

    clips = {
        # The gaits' seconds are a loop at their own pace (stride over seconds); the game turns the loop by the ground
        # covered, and shows the gallop above the geometric mean of the two paces: about 2.7 m/s for a horse 2.4 m long
        # (a march at the foot's pace is walked; his own pace, even through a wood, is galloped).
        'idle': (4.0, idle), 'walk': (1.25, walk), 'run': (0.5, run), 'attack': (1.0, {'breath': breath, 'claw': claw, 'horn': horn}.get(fights, gather)), 'throw': (0.9, check), 'flinch': (0.6, flinch),
        'die_back': (1.6, lambda u: fall(u, 'rear')), 'die_front': (1.5, lambda u: fall(u, 'fore')),
        'die_crumple': (1.5, lambda u: fall(u, 'side')), 'die_burn': (2.25, lambda u: fall(min(1.0, u * 1.1), 'rear')),
        'celebrate': (2.4, rear), 'fly': (beat, fly),
    }
    if kind:                                        # a beast that does not go as a horse goes
        import beasts3d
        clips = beasts3d.clips(H, kind, clips, tune, beat)
    if H.trunk and not kind:
        # What the trunk does in each: thrown up before the head comes down in a blow, up to trumpet, up as it is struck.
        lifts = {'attack': lambda u: 105 * bump(u, 0.30, 0.30) - 15 * bump(u, 0.55, 0.2), 'celebrate': lambda u: 120 * math.sin(math.pi * u),
                 'flinch': lambda u: 60 * math.sin(math.pi * u), 'idle': lambda u: 18 * bump(u, 0.45, 0.25), 'run': lambda u: 35.0,
                 'die_back': lambda u: 90 * bump(u, 0.25, 0.3), 'die_front': lambda u: 50 * bump(u, 0.2, 0.25), 'die_crumple': lambda u: 80 * bump(u, 0.2, 0.25),
                 'die_burn': lambda u: 100 * bump(u, 0.3, 0.35)}
        for n, lift in lifts.items():
            if n in clips:
                clips[n] = (clips[n][0], lambda u, fn=clips[n][1], up=lift: dict(fn(u), trunk=up(u)))
    return {n: c for n, c in clips.items() if n not in ('throw', 'fly') or n in more}


# ---------------------------------------------------------------------------------------------------- the rider
def seat_of(horse, at=0.60):
    """Where the rider sits: the low of the saddle's top line between the legs, and the horse's half width there."""
    pts = fitting.body_points(horse.body)
    fx = min(horse.rest_head[l['bones'][0]].x for l in horse.legs if l['front'])
    hx = max(horse.rest_head[l['bones'][0]].x for l in horse.legs if not l['front'])
    # Just behind the withers: six tenths of the way from the hind legs' tops to the forelegs' (the low of the top
    # line is no guide: behind a saddle's cantle the croup is lower than its seat).
    x = hx + at * (fx - hx)
    band = pts[(np.abs(pts[:, 0] - x) < 0.03 * horse.length) & (np.abs(pts[:, 1]) < 0.05 * horse.length)]
    z = float(band[:, 2].max())
    girth = pts[(np.abs(pts[:, 0] - x) < 0.08 * horse.length) & (pts[:, 2] > z * 0.55) & (pts[:, 2] < z * 0.9)]
    half = float(np.abs(girth[:, 1]).max()) if len(girth) else 0.3
    return Vector((x, 0.0, z)), half


def seated(rig, seat, half, p):
    """The rider's pose in the saddle, in the world as the horse stands at rest. p: chest, head (keyer.lean), rise (m
    out of the saddle), sword_hand / sword_elbow / shield_hand / shield_elbow relative to his hips' joint, blade, edge,
    shield_face, fist."""
    rig.rest()
    k = rig.rest_head['Hips'].z / 1.04
    hips = seat + Vector((0.0, 0.0, 0.09 * k + p.get('rise', 0.0)))
    hr = p.get('hips_rot', lean(pitch=-4))
    rig.set_rot('Hips', hr @ rig.rest_rot['Hips'], hips)
    chest = p.get('chest', lean(pitch=2))
    for n, w in (('Spine', 0.34), ('Spine1', 0.67), ('Spine2', 1.0)):
        rig.set_rot(n, hr.slerp(chest, w) @ rig.rest_rot[n])
    look = p.get('head', chest)
    rig.set_rot('Neck', chest.slerp(look, 0.5) @ rig.rest_rot['Neck'])
    rig.set_rot('Head', look @ rig.rest_rot['Head'])
    for side, hand, elbow in (('Right', 'sword_hand', 'sword_elbow'), ('Left', 'shield_hand', 'shield_elbow')):
        la, lb = rig.lengths[side][:2]
        rig.two_bone(side + 'Arm', side + 'ForeArm', side + 'Hand', hips + Vector(p[hand]) * k, hips + Vector(p[elbow]) * k, la, lb)
        rig.hand_follows_forearm(side)
        rig.curl(side, p.get('fist', {}).get(side, 60))
    if rig.sword is not None and 'blade' in p:
        rig.grip(Vector(p['blade']), Vector(p.get('edge', (0, 0, -1))))
    if rig.shield is not None and 'shield_face' in p:
        rig.face_shield(Vector(p['shield_face']))
    # Astride: the thighs out round the barrel and forward, the shins down, the heels low.
    for side, sgn in (('Left', 1.0), ('Right', -1.0)):
        la, lb = rig.lengths[side][2:]
        ankle = hips + Vector((0.12 * k + p.get('heel', 0.0), sgn * (half + 0.10 * k), -(la + lb) * 0.80 + p.get('rise', 0.0) * -0.6))
        rig.two_bone(side + 'UpLeg', side + 'Leg', side + 'Foot', ankle, ankle + Vector((1.0, sgn * 0.9, 0.6)), la, lb)
        rig.set_rot(side + 'Foot', Quaternion(Z, math.radians(sgn * 12)) @ rig.rest_rot[side + 'Foot'])
    return rig.snapshot()


def bake_snaps(rig, name, keys, snaps, smooth=False, loop=False):
    """keys: [(seconds, pose, ease)] over snapshots; every frame keyed. smooth: each bone on a curve through its keys that does
    not stop at every one of them (a rider goes with his horse; he does not strike attitudes on it)."""
    arm = rig.arm
    ad = arm.animation_data or arm.animation_data_create()
    act = bpy.data.actions.new(name)
    act.use_fake_user = True
    ad.action = act
    last = int(round(keys[-1][0] * FPS))
    prev, curve = {}, {}
    if smooth:
        import numpy as np
        from scipy.interpolate import CubicSpline, PchipInterpolator
        T = keys[-1][0]
        ks = [(t, n) for t, n, _ in keys]
        if loop:
            ks = [(t - T, n) for t, n in ks[:-1]] + ks[:-1] + [(t + T, n) for t, n in ks]
        at = [t for t, _ in ks]
        for pb in rig.P:
            q = np.array([snaps[n][pb.name][1] for _, n in ks])
            for i in range(1, len(q)):
                if q[i] @ q[i - 1] < 0:
                    q[i] = -q[i]
            make = CubicSpline if loop and len(keys) <= 5 else PchipInterpolator
            curve[pb.name] = (make(at, np.array([snaps[n][pb.name][0] for _, n in ks])), make(at, q))
    for f in range(last + 1):
        t = f / FPS
        i = max(j for j in range(len(keys)) if keys[j][0] <= t + 1e-9)
        if i == len(keys) - 1:
            a = b = keys[i]
            u = 0.0
        else:
            a, b = keys[i], keys[i + 1]
            u = keyer.EASE[b[2]]((t - a[0]) / (b[0] - a[0]))
        sa, sb = snaps[a[1]], snaps[b[1]]
        for pb in rig.P:
            if smooth:
                at_t = min(t, keys[-1][0])
                pb.location = Vector(curve[pb.name][0](at_t))
                q = Quaternion(curve[pb.name][1](at_t)).normalized()
            else:
                la, qa = sa[pb.name]
                lb, qb = sb[pb.name]
                if qa.dot(qb) < 0:
                    qb = -qb
                pb.location = la.lerp(lb, u)
                q = qa.slerp(qb, u)
            if pb.name in prev and prev[pb.name].dot(q) < 0:
                q = -q
            pb.rotation_quaternion = q
            prev[pb.name] = q.copy()
            pb.keyframe_insert('location', frame=f + 1)
            pb.keyframe_insert('rotation_quaternion', frame=f + 1)
    act.name = name
    ad.action = None
    return act


def lancer(horse_seconds):
    """The lancer's poses (hands from his hips' joint, a man's metres) and clips, timed to the horse's."""
    REINS = dict(shield_hand=(0.34, 0.08, 0.20), shield_elbow=(0.0, 0.45, 0.20), shield_face=(0.3, 1, 0))
    UP = dict(REINS, sword_hand=(0.24, -0.40, 0.30), sword_elbow=(-0.15, -0.58, 0.15), blade=(0.06, -0.10, 1), edge=(1, 0, 0),
              fist={'Right': 70, 'Left': 60})
    # The lance couched as a lancer couches it: gripped before the right hip, the shaft back under the upper arm and
    # clamped between it and the ribs, the elbow out at his side over it, pointed straight ahead past the horse's neck
    # on its right. The hand and elbow were found by trying a grid of them on the knight on his warhorse
    # (tools/models/soldiers/couch_search.py): a fist holds a shaft across the forearm, so only a hand this close in and
    # an elbow this far out let the wrist aim it level and straight ahead (1 degree off) with the shaft clear of his
    # trunk and the horse; asked of a hand further forward, the wrist cannot turn that far and the lance comes round
    # across his chest. The chest's lean and the rise in the stirrups carry the hand with them.
    def couch(pitch, rise, down=0.03, **kw):
        return dict(REINS, chest=lean(pitch=pitch), head=lean(pitch=-pitch * 0.5), rise=rise, fist={'Right': 75, 'Left': 60},
                    sword_hand=(0.10, -0.30, 0.20), sword_elbow=(0.05, -0.42, 0.25),
                    blade=(1, -0.06, -down), edge=(0, 0, -1), **kw)
    COUCH = couch(14, 0.05)
    P = {'SIT': UP,
         'BREATHE': dict(UP, chest=lean(pitch=0), sword_hand=(0.24, -0.40, 0.32)),
         'LOOK': dict(UP, chest=lean(pitch=2, turn=10), head=lean(turn=38)),
         'SWAY_L': dict(UP, chest=lean(pitch=6, roll=4, turn=4), hips_rot=lean(pitch=-9, roll=-4, turn=-3), head=lean(pitch=1)),
         'SIT_L': dict(UP, chest=lean(pitch=1, roll=2, turn=2), hips_rot=lean(pitch=1), head=lean(pitch=-1)),
         'SWAY_R': dict(UP, chest=lean(pitch=6, roll=-4, turn=-4), hips_rot=lean(pitch=-9, roll=4, turn=3), head=lean(pitch=1)),
         'SIT_R': dict(UP, chest=lean(pitch=1, roll=-2, turn=-2), hips_rot=lean(pitch=1), head=lean(pitch=-1)),
         'COUCH': COUCH,
         'COUCH_UP': couch(18, 0.10),
         # The charge's strike: the point brought down on the man ahead, then up in the stirrups and into it, the
         # body behind the lance (the horse's weight does the work: the arm does not thrust).
         'DRAW': couch(20, 0.10),
         'THRUST': couch(27, 0.14),
         'HIT': dict(UP, chest=lean(pitch=-16, turn=-8), head=lean(pitch=-20), sword_hand=(0.05, -0.45, 0.35), blade=(0.3, -0.3, 0.9)),
         'CLING': dict(UP, chest=lean(pitch=22), head=lean(pitch=-10), sword_hand=(0.30, -0.28, 0.25), blade=(0.92, -0.12, 0.36)),
         'SLUMP': dict(UP, chest=lean(pitch=35, roll=-20), head=lean(pitch=40, roll=-15), sword_hand=(0.14, -0.50, -0.22),
                       sword_elbow=(0.02, -0.56, 0.08), blade=(0.6, -0.3, -0.7), shield_hand=(0.30, 0.25, -0.05), fist={'Right': 20, 'Left': 20}),
         'CHEER': dict(UP, chest=lean(pitch=-8), head=lean(pitch=-15), sword_hand=(0.15, -0.34, 0.95), sword_elbow=(0.0, -0.60, 0.60),
                       blade=(0.0, -0.05, 1), rise=0.06)}
    T = horse_seconds
    clips = {
        'idle': [(0.0, 'SIT', 'linear'), (1.0, 'BREATHE', 'ease'), (2.0, 'LOOK', 'ease'), (2.8, 'LOOK', 'linear'), (T['idle'], 'SIT', 'ease')],
        'walk': [(0.0, 'SWAY_L', 'linear'), (T['walk'] / 4, 'SIT_L', 'ease'), (T['walk'] / 2, 'SWAY_R', 'ease'), (T['walk'] * 0.75, 'SIT_R', 'ease'),
                 (T['walk'], 'SWAY_L', 'ease')],
        'run': [(0.0, 'COUCH', 'linear'), (T['run'] / 2, 'COUCH_UP', 'ease'), (T['run'], 'COUCH', 'ease')],
        'attack': [(0.0, 'SIT', 'linear'), (0.22, 'COUCH', 'ease'), (0.40, 'DRAW', 'ease'), (0.52, 'THRUST', 'in'), (0.66, 'THRUST', 'linear'),
                   (T['attack'], 'SIT', 'ease')],
        'flinch': [(0.0, 'SIT', 'linear'), (0.12, 'HIT', 'out'), (0.25, 'HIT', 'linear'), (T['flinch'], 'SIT', 'ease')],
        'die_back': [(0.0, 'SIT', 'linear'), (0.25, 'CLING', 'ease'), (0.7, 'HIT', 'ease'), (1.1, 'SLUMP', 'ease'), (T['die_back'], 'SLUMP', 'linear')],
        'die_front': [(0.0, 'SIT', 'linear'), (0.3, 'HIT', 'out'), (0.9, 'SLUMP', 'ease'), (T['die_front'], 'SLUMP', 'linear')],
        'die_crumple': [(0.0, 'SIT', 'linear'), (0.2, 'HIT', 'out'), (0.8, 'SLUMP', 'ease'), (T['die_crumple'], 'SLUMP', 'linear')],
        'die_burn': [(0.0, 'SIT', 'linear'), (0.3, 'CLING', 'ease'), (0.8, 'HIT', 'ease'), (1.4, 'SLUMP', 'ease'), (T['die_burn'], 'SLUMP', 'linear')],
        'celebrate': [(0.0, 'SIT', 'linear'), (0.5, 'CLING', 'ease'), (1.1, 'CHEER', 'ease'), (1.6, 'CHEER', 'linear'), (T['celebrate'], 'SIT', 'ease')],
    }
    return P, clips


def sabreur(horse_seconds):
    """The light horseman's: a sword in his right hand, the reins in his left, and one bottle of oil to throw. A
    rider cuts on his sword side, never across his horse's neck: the blade goes up behind his right shoulder as he
    turns to it and rises in the stirrups, comes over and down outside his knee onto the man on foot ahead of his
    stirrup, and follows through down and back past his heel, his body going over with it."""
    REINS = dict(shield_hand=(0.34, 0.08, 0.20), shield_elbow=(0.0, 0.45, 0.20), shield_face=(0.3, 1, 0))
    FIST = {'Right': 70, 'Left': 60}
    # At the carry: the hand low before his right hip, the blade upright and a little back toward the hollow of
    # his shoulder, its edge to the front. (A fist holds a blade across the forearm: forearm level and forward,
    # blade up, is the wrist at rest.)
    CARRY = dict(REINS, sword_hand=(0.22, -0.38, 0.22), sword_elbow=(-0.12, -0.58, 0.12), blade=(-0.20, 0.03, 1), edge=(1, 0, 0), fist=FIST)

    def gallop(pitch, rise, up):
        # Forward and out of the saddle, the sword up and forward on his right, clear of the horse's head: from
        # there it goes straight back for the cut.
        return dict(REINS, chest=lean(pitch=pitch), head=lean(pitch=-6), rise=rise, fist=FIST, shield_hand=(0.42, 0.08, 0.18),
                    sword_hand=(0.36, -0.46, 0.50 + up), sword_elbow=(0.02, -0.62, 0.22), blade=(0.50, -0.12, 0.85), edge=(0.85, 0, -0.5))

    # The bottle, in the sword hand (the sword is in its scabbard for the throw).
    HOLD = dict(REINS, sword_hand=(0.26, -0.34, 0.34), sword_elbow=(-0.10, -0.56, 0.14), blade=(0, 0, 1), edge=(1, 0, 0),
                fist={'Right': 50, 'Left': 60})
    P = {'SIT': CARRY,
         'BREATHE': dict(CARRY, chest=lean(pitch=0), sword_hand=(0.22, -0.38, 0.24)),
         'LOOK': dict(CARRY, chest=lean(pitch=2, turn=10), head=lean(turn=38)),
         'SWAY_L': dict(CARRY, chest=lean(pitch=6, roll=4, turn=4), hips_rot=lean(pitch=-9, roll=-4, turn=-3), head=lean(pitch=1)),
         'SIT_L': dict(CARRY, chest=lean(pitch=1, roll=2, turn=2), hips_rot=lean(pitch=1), head=lean(pitch=-1)),
         'SWAY_R': dict(CARRY, chest=lean(pitch=6, roll=-4, turn=-4), hips_rot=lean(pitch=-9, roll=4, turn=3), head=lean(pitch=1)),
         'SIT_R': dict(CARRY, chest=lean(pitch=1, roll=-2, turn=-2), hips_rot=lean(pitch=1), head=lean(pitch=-1)),
         'GALLOP': gallop(19, 0.04, 0.0),
         'GALLOP_UP': gallop(25, 0.11, 0.05),
         # The cut.
         'WIND': dict(REINS, chest=lean(pitch=-6, turn=-34, roll=-4), head=lean(pitch=4, turn=-12), rise=0.07, fist=FIST,
                      shield_hand=(0.36, 0.10, 0.22), sword_hand=(-0.08, -0.40, 0.90), sword_elbow=(0.05, -0.72, 0.55),
                      blade=(-0.62, 0.05, 0.78), edge=(0.5, 0, 0.85)),
         'OVER': dict(REINS, chest=lean(pitch=4, turn=-12, roll=-6), head=lean(pitch=8, turn=-14), rise=0.10, fist=FIST,
                      sword_hand=(0.22, -0.46, 0.84), sword_elbow=(0.10, -0.74, 0.50), blade=(-0.15, -0.10, 0.98), edge=(0.95, 0, 0.2)),
         'CUT': dict(REINS, chest=lean(pitch=20, turn=10, roll=-14), head=lean(pitch=14, turn=-18, roll=-6), rise=0.10, fist=FIST,
                     sword_hand=(0.46, -0.62, 0.15), sword_elbow=(0.12, -0.76, 0.32), blade=(0.70, -0.40, -0.59), edge=(0.5, -0.2, -0.84)),
         'THROUGH': dict(REINS, chest=lean(pitch=24, turn=16, roll=-16), head=lean(pitch=16, turn=-10), rise=0.06, fist=FIST,
                         sword_hand=(0.26, -0.66, 0.07), sword_elbow=(0.00, -0.78, 0.30), blade=(-0.16, -0.36, -0.92), edge=(-0.9, 0, -0.3)),
         # Back to the carry round the outside: the point comes up forward of his knee, not in across his thigh.
         'RECOVER': dict(REINS, chest=lean(pitch=12, turn=4, roll=-6), head=lean(pitch=6, turn=-8), rise=0.03, fist=FIST,
                         sword_hand=(0.32, -0.56, 0.14), sword_elbow=(0.02, -0.72, 0.22), blade=(0.72, -0.55, 0.12), edge=(0.3, 0, -0.95)),
         'HIT': dict(CARRY, chest=lean(pitch=-16, turn=-8), head=lean(pitch=-20), sword_hand=(0.05, -0.48, 0.38), blade=(0.25, -0.35, 0.9)),
         'CLING': dict(CARRY, chest=lean(pitch=22), head=lean(pitch=-10), sword_hand=(0.30, -0.44, 0.22), sword_elbow=(-0.05, -0.62, 0.18),
                       blade=(0.55, -0.45, 0.70)),
         'SLUMP': dict(CARRY, chest=lean(pitch=35, roll=-20), head=lean(pitch=40, roll=-15), sword_hand=(0.14, -0.50, -0.22),
                       sword_elbow=(0.02, -0.56, 0.08), blade=(0.6, -0.3, -0.7), shield_hand=(0.30, 0.25, -0.05), fist={'Right': 20, 'Left': 20}),
         'CHEER': dict(CARRY, chest=lean(pitch=-8), head=lean(pitch=-15), sword_hand=(0.12, -0.36, 0.96), sword_elbow=(-0.02, -0.62, 0.60),
                       blade=(0.05, -0.12, 1), rise=0.06),
         # The throw, overarm from the saddle: he turns his throwing shoulder back, the bottle behind his ear, his rein
         # hand forward; whips it over as his chest comes round and he rises; lets it go high before him; follows
         # through down outside the horse's neck.
         'T_HOLD': HOLD,
         'T_BACK': dict(HOLD, chest=lean(pitch=-8, turn=-38, roll=-4), head=lean(pitch=-6), rise=0.04, shield_hand=(0.40, 0.10, 0.24),
                        shield_elbow=(0.05, 0.45, 0.22), sword_hand=(-0.20, -0.40, 0.74), sword_elbow=(-0.02, -0.74, 0.44), blade=(-0.35, 0.0, 0.94)),
         'T_LOOSE': dict(HOLD, chest=lean(pitch=14, turn=22, roll=-4), head=lean(pitch=-8), rise=0.09, sword_hand=(0.46, -0.26, 0.88),
                         sword_elbow=(0.20, -0.50, 0.56), blade=(0.75, 0.0, 0.66), fist={'Right': 20, 'Left': 60}),
         'T_FOLLOW': dict(HOLD, chest=lean(pitch=22, turn=30, roll=-6), head=lean(pitch=-4), rise=0.06, sword_hand=(0.50, -0.34, 0.30),
                          sword_elbow=(0.22, -0.62, 0.34), blade=(0.9, -0.1, -0.4), fist={'Right': 15, 'Left': 60}),
         'T_HOME': dict(HOLD, fist={'Right': 25, 'Left': 60})}
    T = horse_seconds
    f = 1.0 / FPS
    clips = {
        'idle': [(0.0, 'SIT', 'linear'), (1.0, 'BREATHE', 'ease'), (2.0, 'LOOK', 'ease'), (2.8, 'LOOK', 'linear'), (T['idle'], 'SIT', 'ease')],
        'walk': [(0.0, 'SWAY_L', 'linear'), (T['walk'] / 4, 'SIT_L', 'ease'), (T['walk'] / 2, 'SWAY_R', 'ease'), (T['walk'] * 0.75, 'SIT_R', 'ease'),
                 (T['walk'], 'SWAY_L', 'ease')],
        'run': [(0.0, 'GALLOP', 'linear'), (T['run'] / 2, 'GALLOP_UP', 'ease'), (T['run'], 'GALLOP', 'ease')],
        'attack': [(0.0, 'SIT', 'linear'), (5 * f, 'WIND', 'ease'), (7 * f, 'OVER', 'linear'), (9 * f, 'CUT', 'in'), (12 * f, 'THROUGH', 'out'),
                   (13 * f, 'THROUGH', 'linear'), (18 * f, 'RECOVER', 'ease'), (T['attack'], 'SIT', 'ease')],
        'throw': [(0.0, 'T_HOLD', 'linear'), (6 * f, 'T_BACK', 'ease'), (10 * f, 'T_LOOSE', 'in'), (13 * f, 'T_FOLLOW', 'out'),
                  (T.get('throw', 0.9), 'T_HOME', 'ease')],
        'flinch': [(0.0, 'SIT', 'linear'), (0.12, 'HIT', 'out'), (0.25, 'HIT', 'linear'), (T['flinch'], 'SIT', 'ease')],
        'die_back': [(0.0, 'SIT', 'linear'), (0.25, 'CLING', 'ease'), (0.7, 'HIT', 'ease'), (1.1, 'SLUMP', 'ease'), (T['die_back'], 'SLUMP', 'linear')],
        'die_front': [(0.0, 'SIT', 'linear'), (0.3, 'HIT', 'out'), (0.9, 'SLUMP', 'ease'), (T['die_front'], 'SLUMP', 'linear')],
        'die_crumple': [(0.0, 'SIT', 'linear'), (0.2, 'HIT', 'out'), (0.8, 'SLUMP', 'ease'), (T['die_crumple'], 'SLUMP', 'linear')],
        'die_burn': [(0.0, 'SIT', 'linear'), (0.3, 'CLING', 'ease'), (0.8, 'HIT', 'ease'), (1.4, 'SLUMP', 'ease'), (T['die_burn'], 'SLUMP', 'linear')],
        'celebrate': [(0.0, 'SIT', 'linear'), (0.5, 'CLING', 'ease'), (1.1, 'CHEER', 'ease'), (1.6, 'CHEER', 'linear'), (T['celebrate'], 'SIT', 'ease')],
    }
    return P, clips


FRAMES = {'idle': 10, 'walk': 12, 'run': 10, 'attack': 12, 'throw': 10, 'flinch': 5, 'die_back': 10, 'die_front': 10, 'die_crumple': 10,
          'die_burn': 12, 'celebrate': 14, 'fly': 10}
KINDS = {'fly': 'loop', 'idle': 'loop', 'walk': 'cycle', 'run': 'cycle', 'celebrate': 'loop', 'attack': 'still', 'throw': 'still', 'flinch': 'still'}

# How a rider fights, named in the unit's config as "rider" (the lancer where it names none): his poses and clips;
# the clips his mount must have besides the usual (`horse`); what the plan says of a clip (`plan`: the times its
# frames are taken at, when a thrown thing leaves his hand, when a dying man lets go of his weapon).
RIDERS = {
    # Thrown back, he lets the lance go before it swings up across his own shoulder; pitched onto his horse's neck as
    # its knees give, before its butt comes in across his thigh.
    'lance': dict(clips=lancer, plan={'die_burn': dict(drop_at=4), 'die_back': dict(drop_at=12), 'die_front': dict(drop_at=17)}),
    'sabre': dict(clips=sabreur, horse=('throw',),
                  plan={'attack': dict(hit=9 / FPS, times=[0.0, 3 / FPS, 5 / FPS, 7 / FPS, 9 / FPS, 12 / FPS, 17 / FPS, 21 / FPS]),
                        'throw': dict(times=[0.0, 3 / FPS, 6 / FPS, 8 / FPS, 10 / FPS, 13 / FPS, 17 / FPS], release=10 / FPS, item_gone=10 / FPS),
                        'die_burn': dict(drop_at=4)}),
}
