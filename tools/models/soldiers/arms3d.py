"""The arms of a finished model turned as arms turn. keyer.py puts a hand where a pose wants it by the smallest turns that do, so an
elbow may bend any way about the upper arm, and all the roll of a wrist may be in the forearm with the hand rolled back again: the
arm looks wrung. Here the upper arm is rolled about itself till the elbow bends the way it hinges, and what roll is left between
it and the hand is shared by the forearm and the wrist: no joint moves by that, only the skin between them. A second hand that
changed its grip in the middle of a stride keeps the one (Man.one_grip), and a hand flung about in a cheer is calmed (Man.calm).
And his skin, where an arm draws it out into a spike, is let go by the bones that hold it wrongly.

    python3 tools/models/soldiers/arms3d.py [UNIT...] [--models game/web/models] [--check]

After clear3d.py and before lods3d.py. An arm a shield is strapped to is let be. --check: only says how
far each unit's worst clips are wrung, and how far from his hands what he holds ever is.
--forward, last of all (heavy_cavalry): the lance carried upright brought forward to where his hand was posed, and the hand with it.
--reach, before grip3d.py: only brings the right hand of those asked for to a haft it misses (heavy_cavalry, pegasi)."""
import glob
import os
import sys

import numpy as np
from scipy.spatial import cKDTree

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lods3d import SHIELD, VT, WEAPON, File  # noqa: E402

TABLE = np.dtype([('part', 'u1'), ('root', 'u1'), ('z', '<u2'), ('j', '<f4', 3)])
ARMS = {'left': (2, 3), 'right': (4, 5)}    # skinned.h Part: upper arm, forearm and hand
BEASTS = ('dragons', 'elephants', 'griffins', 'unicorns', 'spiders')     # (their forelegs are no arms)
DEEP = {'minotaurs': 0.045}                 # (Man.part_arm)
FREE = {'devils': ('run', 'sprint')}        # clips in which the left hand lets go and the arm swings (Man.swing)
MOST = 75.0                                 # degrees an upper arm rolls to face its elbow's bend
SMOOTH = 4.0                                # how dear it is for a roll to change from one pose to the next (Man.choose)
EASE = 12.0                                 # and for a forearm's


def solid(M):
    """The turn in a bone's matrix (some are drawn small: a part's scale is none of it)."""
    u, _, v = np.linalg.svd(M[..., :3].astype(float))
    return u @ v


def twist(R, axis):
    """How far R turns about axis, in degrees."""
    # (The nearest turn about the axis alone: from the two directions square to it.)
    a = np.cross(axis, [0, 0, 1.0]) if abs(axis[2]) < 0.8 else np.cross(axis, [1.0, 0, 0])
    a /= np.linalg.norm(a)
    b = np.cross(axis, a)
    ra, rb = R @ a, R @ b
    return np.degrees(np.arctan2(ra @ b - rb @ a, ra @ a + rb @ b))


def about(at, axis, degrees):
    """Turns about lines through points: 3 x 4 each."""
    a = np.radians(degrees)
    K = np.zeros((len(a), 3, 3))
    K[:, 0, 1], K[:, 0, 2], K[:, 1, 0], K[:, 1, 2], K[:, 2, 0], K[:, 2, 1] = -axis[:, 2], axis[:, 1], axis[:, 2], -axis[:, 0], -axis[:, 1], axis[:, 0]
    R = np.eye(3) + np.sin(a)[:, None, None] * K + (1 - np.cos(a))[:, None, None] * (K @ K)
    return R, at - np.einsum('nij,nj->ni', R, at)


def put(P, bone, R, t):
    P[:, bone, :, 3] = np.einsum('nij,nj->ni', R, P[:, bone, :, 3]) + t
    P[:, bone, :, :3] = R @ P[:, bone, :, :3]


class Man:
    def __init__(self, path):
        self.f = f = File(path)
        self.table = np.frombuffer(f.rest[-16 * f.bones:], TABLE)
        size = f.poses * f.bones * 24
        self.P = np.frombuffer(f.rest[:size], '<f2').reshape(f.poses, f.bones, 3, 4).astype(float)
        self.clips = []
        for i in range(0, len(f.clips), 40):
            first, n = np.frombuffer(f.clips, '<u4', 2, i + 16)
            loop = np.frombuffer(f.clips, '<u4', 1, i + 28)[0]
            self.clips.append((f.clips[i:i + 16].rstrip(b'\0').decode(), int(first), int(n), bool(loop)))

    def joint(self, a, b):
        """The place at rest that both bones carry to the same, in every pose."""
        A = (self.P[::3, a, :, :3] - self.P[::3, b, :, :3]).reshape(-1, 3)
        return np.linalg.lstsq(A, (self.P[::3, b, :, 3] - self.P[::3, a, :, 3]).reshape(-1), rcond=1e-6)[0]

    def arm(self, side):
        part = self.table['part']
        up, low = (np.flatnonzero(part == p) for p in ARMS[side])
        if len(up) != 1 or len(low) < 2:
            return None
        u, f = int(up[0]), int(low[0])
        h = int(low[1])
        shoulder, elbow = self.table['j'][u].astype(float), self.table['j'][f].astype(float)
        wrist = self.joint(f, h)
        a, b = elbow - shoulder, wrist - elbow
        if not 0.4 < np.linalg.norm(b) / max(np.linalg.norm(a), 1e-6) < 2.2:
            return None
        return u, f, h, shoulder, elbow, a / np.linalg.norm(a), b / np.linalg.norm(b)

    def wrung(self, arm, first, n):
        """Of each pose: the forearm's roll upon the upper arm, and the hand's upon the forearm."""
        u, f, h, _, _, _, b = arm
        U, F, H = (solid(self.P[first:first + n, x]) for x in (u, f, h))
        # (Upon where the smallest turn from the one's line to the other's would leave it.)
        low = np.array([twist(self.bend(b, x.T @ y @ b).T @ x.T @ y, b) for x, y in zip(U, F)])
        end = np.array([twist(x.T @ y, b) for x, y in zip(F, H)])
        return low, end

    @staticmethod
    def bend(a, b):
        """The smallest turn that carries direction a to b."""
        v, c = np.cross(a, b), float(a @ b)
        K = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
        return np.eye(3) + K + K @ K / max(1 + c, 1e-6)

    def unwring(self, arm):
        u, f, h, shoulder, elbow, a, b = arm
        front = np.array([1.0, 0, 0]) - a * a[0]                 # the crook of an elbow, as he was modelled, looks forward
        front /= np.linalg.norm(front)
        side = np.cross(a, front)
        for name, first, n, loop in self.clips:
            P = self.P[first:first + n]
            U, F = solid(P[:, u]), solid(P[:, f])
            to = np.einsum('nji,njk,k->ni', U, F, b)             # the forearm's line, as the upper arm has it
            over = to - np.outer(to @ a, a)
            much = np.clip((np.linalg.norm(over, axis=1) - 0.17) / 0.4, 0, 1)
            much = much * much * (3 - 2 * much)                  # (of a straight arm's elbow nobody sees which way it bends)
            roll = np.degrees(np.arctan2(over @ side, over @ front))
            low, end = self.wrung(arm, first, n)
            total = np.degrees(np.unwrap(np.radians(low + end)))
            help_, wrist = self.choose(roll, much, total, np.degrees(np.unwrap(np.radians(end))), loop)
            R, t = about(P[:, u, :, :3] @ shoulder + P[:, u, :, 3], np.einsum('nij,j->ni', U, a), help_)
            put(P, u, R, t)
            R, t = about(P[:, f, :, :3] @ elbow + P[:, f, :, 3], np.einsum('nij,j->ni', solid(P[:, f]), b), end - wrist)
            put(P, f, R, t)

    @staticmethod
    def choose(roll, much, total, end, loop):
        """Of a whole clip at once: how far the upper arm rolls in each pose, and how much roll the wrist keeps. The elbow should bend its
        own way (roll, as much as it matters), the forearm and the wrist be wrung little, and nothing leap from a pose to the next:
        a pose at a time, the best of one is often the other way round from the best of its neighbour."""
        n = len(roll)
        if loop:                                                 # (thrice round, and the middle one kept: its end meets its start)
            thrice = lambda x: np.concatenate([x + i * 360 * np.round((x[-1] - x[0]) / 360) for i in range(3)])
            roll, much, total, end = np.tile(roll, 3), np.tile(much, 3), thrice(total), thrice(end)
        X, K = (g.ravel() for g in np.meshgrid(np.arange(-MOST, MOST + 1, 5), 360 * np.arange(-2, 3) - 360 * np.round(np.median(total) / 360)))
        off = (roll[:, None] - X + 180) % 360 - 180
        left = total[:, None] - X + K                            # what the forearm and the wrist have to share
        cost = much[:, None] * np.minimum(off ** 2, 90 ** 2) + left ** 2 / 2 + 0.15 * X ** 2
        step = SMOOTH * ((X[:, None] - X) ** 2 + (X[:, None] - X - K[:, None] + K) ** 2 / 2)
        best, back = cost[0], []
        for c in cost[1:]:
            way = best[:, None] + step
            back.append(way.argmin(0))
            best = way.min(0) + c
        at = [int(best.argmin())]
        for b in reversed(back):
            at.append(int(b[at[-1]]))
        at = np.array(at[::-1])
        x, k = X[at].astype(float), K[at]
        for _ in range(3):                                       # (the steps of five degrees smoothed off)
            q = np.pad(x, 1, mode='edge')
            x = (q[:-2] + 2 * q[1:-1] + q[2:]) / 4
        # The wrist keeps half of what is left, but where the hand whips round the forearm follows in its own time.
        m, left = len(x), total - x + k
        D = np.diff(np.eye(m), axis=0)
        kept = np.linalg.solve(2 * np.eye(m) + EASE * D.T @ D, left + EASE * D.T @ (D @ end))
        return (x[n:2 * n], kept[n:2 * n]) if loop else (x, kept)

    def carry(self, M, arm, wrist, to):
        """In one pose, his arm bent so that its wrist comes to a place, or as near as it goes: where it came."""
        u, f, _, shoulder, elbow, _, _ = arm
        S, E, H = (M[b][:, :3] @ x + M[b][:, 3] for b, x in ((u, shoulder), (f, elbow), (f, wrist)))
        la, lb = np.linalg.norm(E - S), np.linalg.norm(H - E)
        d = to - S
        long = np.linalg.norm(d)
        d /= long
        long = np.clip(long, abs(la - lb) * 1.01, (la + lb) * 0.995)
        c = np.clip((la * la + long * long - lb * lb) / (2 * la * long), -1, 1)
        pole = E - S - d * ((E - S) @ d)
        pole /= max(np.linalg.norm(pole), 1e-9)
        E2, H2 = S + d * la * c + pole * la * np.sqrt(1 - c * c), S + d * long
        for b, at, was, now, a in ((u, S, E - S, E2 - S, S), (f, E, H - E, H2 - E2, E2)):
            B = self.bend(was / np.linalg.norm(was), now / np.linalg.norm(now))
            M[b][:, 3] = B @ (M[b][:, 3] - at) + a
            M[b][:, :3] = B @ M[b][:, :3]
        return H2

    def one_grip(self, arm):
        """His left hand upon a haft closes on it thumb up or thumb down, whichever was nearer in each pose: here the one or the other for
        as long as he holds it, and not the one and then the other in the middle of a stride."""
        part = self.table['part']
        hand, held = np.flatnonzero(part == 3)[1:], np.flatnonzero(part == WEAPON)
        if not len(held):
            return
        h, wrist = arm[2], self.joint(arm[1], arm[2])
        V, _ = self.f.lods[0]
        main, rest = V['b'][np.arange(len(V)), V['w'].argmax(1)], V['p'].astype(float)
        fist = rest[np.isin(main, hand)].mean(0)
        thing, of = rest[part[main] == WEAPON][::5], main[part[main] == WEAPON][::5]
        for name, first, n, loop in self.clips:
            if name.startswith('die'):
                continue
            H = solid(self.P[first:first + n, h])
            if self.leap(H, loop) < 60:
                continue
            turns, on = np.tile(np.eye(3), (n, 1, 1)), np.zeros(n, bool)
            middle = np.zeros((n, 3))
            for i in range(n):
                M = self.P[first + i]
                q = np.einsum('nij,nj->ni', M[of][:, :, :3], thing) + M[of][:, :, 3]
                c = M[h][:, :3] @ fist + M[h][:, 3]
                w = M[h][:, :3] @ wrist + M[h][:, 3]
                line = np.linalg.svd(q - q.mean(0), full_matrices=False)[2][0]
                d, along = np.median(q, 0) - c, (q - c) @ line
                on[i] = along.min() < 0 < along.max() and np.linalg.norm(d - line * (d @ line)) < 0.07 * self.f.height
                v = w - c - line * ((w - c) @ line)              # from the haft to his wrist, square to the haft
                v /= max(np.linalg.norm(v), 1e-9)
                middle[i], turns[i] = c, 2 * np.outer(v, v) - np.eye(3)
            # Which way round in each pose: as few changes as may be, and the way his arm is wrung less.
            low, end = self.wrung(arm, first, n)
            strain = np.abs((low + end + 180) % 360 - 180)
            G = np.stack([H, turns @ H], 1)
            cost = np.stack([strain, 180 - strain], 1) * 0.02
            cost[~on, 1] = 1e6
            m = 3 * n if loop else n
            best, back = cost[0].copy(), []
            for t in range(1, m):
                a, b = (t - 1) % n, t % n
                way = best[:, None] + np.array([[self.angle(G[a, x], G[b, y]) ** 2 / 400 for y in (0, 1)] for x in (0, 1)])
                back.append(way.argmin(0))
                best = way.min(0) + cost[b]
            at = [int(best.argmin())]
            for b in reversed(back):
                at.append(int(b[at[-1]]))
            at = at[::-1][n:2 * n] if loop else at[::-1]
            for i in np.flatnonzero(at):
                M, R, c = self.P[first + i], turns[i], middle[i]
                M[hand, :, 3] = (M[hand, :, 3] - c) @ R.T + c
                M[hand, :, :3] = R @ M[hand, :, :3]
                to = M[h][:, :3] @ wrist + M[h][:, 3]
                M[hand, :, 3] += self.carry(M, arm, wrist, to) - to

    def swing(self, arm, clips):
        """His left arm let go of a haft it is too short to reach across him, and swung as a runner's: against his left leg, the elbow
        bent and clear of his side, the hand open as he was modelled."""
        u, f, h, shoulder, elbow, a, b = arm
        part = self.table['part']
        hand, feet = np.flatnonzero(part == 3)[1:], [np.flatnonzero(part == p) for p in (7, 9)]
        wrist = self.joint(f, h)
        front = np.array([1.0, 0, 0]) - a * a[0]
        front /= np.linalg.norm(front)
        rest = np.stack([a, front, np.cross(a, front)], 1)
        for name, first, n, _ in self.clips:
            if name not in clips:
                continue
            P = self.P[first:first + n]
            low = [P[:, x[-1], :, :3] @ (self.table['j'][x[0]] * (1, 1, 0.1)) + P[:, x[-1], :, 3] for x in feet]
            step = low[0][:, 0] - low[1][:, 0]
            step = (step - (step.max() + step.min()) / 2) / max(np.ptp(step) / 2, 1e-6)
            for M, s in zip(P, step):
                pitch, crook, out = np.radians(-16 - 32 * s), np.radians(102 - 10 * s), np.radians(27)
                line = lambda t, o: np.array([np.sin(t) * np.cos(o), np.sin(o), -np.cos(t) * np.cos(o)])   # t: how far forward of hanging
                A, B = line(pitch, out), line(pitch + crook, np.radians(5))
                over = B - A * (A @ B)
                over /= np.linalg.norm(over)
                U = np.stack([A, over, np.cross(A, over)], 1) @ rest.T
                F = self.bend(U @ b, B) @ U
                S = M[u][:, :3] @ shoulder + M[u][:, 3]
                E = S + U @ (elbow - shoulder)
                W = E + F @ (wrist - elbow)
                for x, R, at, to in [(u, U, shoulder, S), (f, F, elbow, E)] + [(x, F, wrist, W) for x in hand]:
                    M[x][:, :3], M[x][:, 3] = R, to - R @ at

    def calm(self, arm, side):
        """Where a hand is flung about from one pose to the next while he cheers or stands at ease (or his left, that only
        steadies a haft, while he goes), it goes round in its own time, and what
        it holds with it."""
        part = self.table['part']
        hand, held = np.flatnonzero(part == ARMS[side][1])[1:], np.flatnonzero(part == WEAPON)
        h, wrist = arm[2], self.joint(arm[1], arm[2])
        for name, first, n, loop in self.clips:
            if not name.startswith(('celebrate', 'fidget') + (('idle', 'stand', 'walk', 'run', 'sprint') if side == 'left' else ())):
                continue
            # (What goes with the hand is held by it: a bow is in his left.)
            with_ = solid(self.P[first:first + n, h]).transpose(0, 2, 1)
            moved = np.concatenate([hand, [b for b in held if self.leap(with_ @ solid(self.P[first:first + n, b]), False) < 8]]).astype(int)
            for _ in range(12):
                P = self.P[first:first + n]
                H = solid(P[:, h])
                if self.leap(H, loop) < 45:
                    break
                near = [np.roll(H, k, 0) if loop else H[np.clip(np.arange(n) - k, 0, n - 1)] for k in (-2, -1, 0, 1, 2)]
                R = solid(sum(w * x for w, x in zip((1, 2, 3, 2, 1), near))) @ H.transpose(0, 2, 1)
                at = P[:, h, :, :3] @ wrist + P[:, h, :, 3]
                for b in moved:
                    put(P, b, R, at - np.einsum('nij,nj->ni', R, at))

    @staticmethod
    def angle(a, b):
        return float(np.degrees(np.arccos(np.clip((np.sum(a * b) - 1) / 2, -1, 1))))

    def leap(self, H, loop):
        """The most a bone turns from one pose to the next."""
        N = np.roll(H, -1, 0) if loop else H[1:]
        return max(self.angle(a, b) for a, b in zip(H, N))

    def reach(self):
        """A right hand that closes on nothing a little way off from the haft it should hold (a knight's, from his lance) is brought to
        it, his elbow bending as it must. Before grip3d.py, which closes his fingers on it."""
        part, arm = self.table['part'], self.arm('right')
        V, _ = self.f.lods[0]
        main = V['b'][np.arange(len(V)), V['w'].argmax(1)]
        u, f, h, shoulder, elbow, _, _ = arm
        wrist = self.joint(f, h)
        rest = V['p'].astype(float)
        fist = rest[np.isin(main, np.flatnonzero(part == 5)[1:])]
        thing, of = rest[part[main] == WEAPON], main[part[main] == WEAPON]
        put_ = lambda M, b, x: np.einsum('nij,nj->ni', M[b][:, :, :3], x) + M[b][:, :, 3]
        went = []
        for name, first, n, _ in self.clips:
            if name.startswith('die'):
                continue
            # Where the haft goes by, in the hand's own place, by what is level with it along the haft.
            off = []
            for i in range(first, first + n, max(1, n // 8)):
                M = self.P[i]
                q = put_(M, of, thing)
                palm = solid(M[h]) @ fist.mean(0) + M[h][:, 3]
                line = np.linalg.svd(q[::7] - q[::7].mean(0), full_matrices=False)[2][0]
                level = np.abs((q - palm) @ line) < 0.02 * self.f.height
                if level.any():
                    d = (q[level].max(0) + q[level].min(0)) / 2 - palm
                    off.append(solid(M[h]).T @ (d - line * (d @ line)))
            off = np.median(off, 0)
            if not 0.03 < np.linalg.norm(off) / self.f.height < 0.14:
                continue
            went.append((name, np.linalg.norm(off)))
            hand = np.flatnonzero(part == 5)[1:]
            for i in range(first, first + n):
                M = self.P[i]
                was = M[h][:, :3] @ wrist + M[h][:, 3]
                M[hand, :, 3] += self.carry(M, arm, wrist, was + solid(M[h]) @ off) - was
        return went

    def forward(self):
        """--reach brought a knight's hand back to his lance, which stood a foot behind it: his elbow came out in front of the
        shaft and his forearm folded back behind it. Here both go forward by as much, the hand to where it was posed (the first pose of
        a death has it: no death was reached) and the lance with it. What he holds couched is let be."""
        part, arm = self.table['part'], self.arm('right')
        _, f, h, _, _, _, _ = arm
        wrist = self.joint(f, h)
        held = np.r_[np.flatnonzero(part == 5)[1:], np.flatnonzero(part == WEAPON)]
        clips = {name: (first, n) for name, first, n, _ in self.clips}
        at = lambda M: M[h][:, :3] @ wrist + M[h][:, 3]
        posed, idle = self.P[clips['die_crumple'][0]].copy(), self.P[clips['idle'][0]].copy()
        off = solid(idle[h]).T @ (at(posed) - at(idle))
        if np.linalg.norm(off) < 0.05 * self.f.height:
            return 0.0
        still = solid(posed[h])
        for name, (first, n) in clips.items():
            if name == 'run':
                continue
            for k in range(n):
                M = self.P[first + k]
                if name.startswith('die'):                       # (his hand is there already: the lance, till it has left it)
                    much = max(0.0, 1 - k / 10)
                    M[part == WEAPON, :, 3] += much * (solid(M[h]) @ off)
                    continue
                much = 1.0
                if name == 'attack':                             # (levelled, he has it under his arm)
                    much = np.clip((60 - self.angle(still, solid(M[h]))) / 45, 0, 1)
                    much = much * much * (3 - 2 * much)
                was = at(M)
                M[held, :, 3] += self.carry(M, arm, wrist, was + much * (solid(M[h]) @ off)) - was
        self.unwring(arm)
        return float(np.linalg.norm(off))

    # --- his skin -----------------------------------------------------------------------------------------------------------
    def drawn(self, p, E, rest, W, poses):
        """How much too long each edge of his skin is drawn, on the mean of those poses, in shares of his height."""
        order = np.argsort(-W, 1)[:, :4]
        w = np.take_along_axis(W, order, 1)
        w /= w.sum(1, keepdims=True)
        out = np.zeros(len(E))
        for i in poses:
            M = self.P[i]
            q = sum(w[:, k, None] * (np.einsum('nij,nj->ni', M[order[:, k], :, :3], p) + M[order[:, k], :, 3]) for k in range(4))
            out += np.maximum(np.linalg.norm(q[E[:, 0]] - q[E[:, 1]], axis=1) - 1.5 * rest - 0.004 * self.f.height, 0)
        return out / self.f.height / len(poses)

    def part_arm(self, arm, p, W, deep):
        """W, with all his skin that is of the arm held by the arm, and none of his ribs: a big arm modelled close along his side has its
        back half held by his spine else, and leaves it behind when it swings. `deep`: how far in toward him from its bone the arm
        goes, in shares of his height."""
        u, f, _, shoulder, elbow, a, _ = arm
        part = self.table['part']
        long = np.linalg.norm(elbow - shoulder)
        inward = np.array([0, -np.sign(shoulder[1]), 0])
        inward = inward - a * (inward @ a)
        inward /= np.linalg.norm(inward)
        off, t = p - shoulder, (p - shoulder) @ a / long
        s = off @ inward / self.f.height / (deep * (1 + 0.8 * np.clip((t - 0.5) / 0.4, 0, 1)))     # (an elbow stands clear of his ribs)
        round_ = np.linalg.norm(off - np.outer(off @ a, a), axis=1) / self.f.height
        arms, body = np.isin(part, [2, 3] if part[u] == 2 else [4, 5]), (part <= 1) | ((part >= 6) & (part <= 9))      # (his thighs had some of his elbow)
        mine, his = W[:, arms].sum(1), W[:, body].sum(1)
        want = np.clip((1.2 - s) / 0.4, 0, 1)                      # 1 of the arm, 0 of the ribs
        want = want * want * (3 - 2 * want)
        sure = np.clip((t - 0.15) / 0.3, 0, 1) * np.clip((1.45 - t) / 0.2, 0, 1) * (mine + his > 0.97) * (round_ < 0.12)
        # What has little of the one or the other has it of the nearest that is all theirs.
        limb, ribs = np.flatnonzero(mine > 0.9), np.flatnonzero((W[:, part <= 1].sum(1) > 0.99))
        close = limb[cKDTree(p[limb]).query(p)[1]]
        of_arm = np.where((mine > 0.4)[:, None], W * arms / np.maximum(mine, 1e-6)[:, None], W[close])
        near = ribs[cKDTree(p[ribs]).query(p)[1]]
        of_ribs = np.where((his > 0.2)[:, None], W * body / np.maximum(his, 1e-6)[:, None], W[near])
        return W + (of_arm * want[:, None] + of_ribs * (1 - want[:, None]) - W) * sure[:, None]

    def ease(self, V, T, deep=0):
        """His skin where an arm draws it out into a spike or a sheet (it was given to the wrong bones, as he was modelled with his arms
        along his sides): each such place takes a mean of what its neighbours are held by, over and over, for as long as that helps."""
        _, one, spot = np.unique(V['p'], axis=0, return_index=True, return_inverse=True)
        spot = spot.reshape(-1)
        p, S = V['p'][one].astype(float), spot[T]
        E = np.unique(np.sort(np.concatenate([S[:, [0, 1]], S[:, [1, 2]], S[:, [2, 0]]]), 1), axis=0)
        E = E[E[:, 0] != E[:, 1]]
        W = np.zeros((len(V), self.f.bones))
        for k in range(4):
            np.add.at(W, (np.arange(len(V)), V['b'][:, k]), V['w'][:, k] / 255.0)
        W = given = W[one]
        if deep:
            # Nothing above his waist is of his legs (his elbow was, that hung beside one).
            legs = (self.table['part'] >= 6) & (self.table['part'] <= 9)
            high = p[:, 2] > self.table['j'][legs][:, 2].max() + 0.06 * self.f.height
            W = np.where(high[:, None] & (W[:, legs].sum(1) > 0)[:, None], W * ~legs, W)
            none = W.sum(1) < 0.05
            some = np.flatnonzero(high & ~none)
            W[none] = W[some[cKDTree(p[some]).query(p[none])[1]]] if none.any() else 0
            W = W / W.sum(1, keepdims=True)
        for _, arm in self.arms() if deep else ():
            W = self.part_arm(arm, p, W, deep)
        part = self.table['part']
        body = W[:, part <= 9].sum(1) > 0.99                       # (himself: no wing, no weapon, no shield)
        arm = W[:, np.isin(part, [2, 3, 4, 5])].sum(1) > 0.02
        hand = np.zeros(self.f.bones, bool)
        for low in (3, 5):
            hand[np.flatnonzero(part == low)[1:]] = True
        body &= W[:, hand].sum(1) < 0.02
        E = E[body[E].all(1) & arm[E].any(1)]
        poses = [i for name, first, n, _ in self.clips if name in ('idle', 'walk', 'run', 'attack', 'celebrate', 'stand1', 'stand2', 'stand3') for i in range(first, first + n, max(1, n // 4))]
        rest = np.linalg.norm(p[E[:, 0]] - p[E[:, 1]], axis=1)
        now = self.drawn(p, E, rest, W, poses)
        was = best = now.sum()
        if deep:
            was = self.drawn(p, E, rest, given, poses).sum()
        ends = np.concatenate([E, E[:, ::-1]])
        many = np.maximum(np.bincount(ends[:, 0], minlength=len(p)), 1)[:, None]
        keep, ill = W, np.zeros(len(p), bool)
        for turn in range(40):
            bad = np.unique(E[now > 0.004])
            if not len(bad):
                break
            ill[bad] = True
            if turn < 2:
                ill[ends[ill[ends[:, 0]], 1]] = True                 # (and those next to them)
            mean = np.zeros_like(W)
            np.add.at(mean, ends[:, 0], W[ends[:, 1]])
            W = np.where(ill[:, None], 0.4 * W + 0.6 * mean / many, W)
            now = self.drawn(p, E, rest, W, poses)
            if now.sum() < best:
                keep, best = W, now.sum()
        if not deep and (best > 0.7 * was or was < 0.02):
            return V, was, was
        moved = np.flatnonzero(np.abs(keep[spot] - self.first(V)).sum(1) > 0.01)
        order = np.argsort(-keep[spot[moved]], 1)[:, :4]
        w = np.take_along_axis(keep[spot[moved]], order, 1)
        w = np.floor(w / w.sum(1, keepdims=True) * 255 + 1e-6)
        w[:, 0] += 255 - w.sum(1)
        V = V.copy()
        V['b'][moved], V['w'][moved] = np.where(w > 0, order, 0), w
        return V, was, best

    def first(self, V):
        W = np.zeros((len(V), self.f.bones))
        for k in range(4):
            np.add.at(W, (np.arange(len(V)), V['b'][:, k]), V['w'][:, k] / 255.0)
        return W

    def reskin(self, deep=0):
        said = []
        for level, (V, T) in enumerate(self.f.lods[:2]):           # (lods3d.py makes the others of the second)
            V, was, now = self.ease(V, T, deep)
            self.f.lods[level] = V, T
            said.append('%.2f to %.2f' % (was, now))
        return 'skin drawn out ' + ', '.join(said)

    def arms(self):
        for side in ARMS:
            if side == 'left' and (self.table['part'] == SHIELD).any():
                continue
            arm = self.arm(side)
            if arm:
                yield side, arm

    def gaps(self):
        """Of each clip he is alive in: how far, at the worst, his hands are from what he holds, in shares of his height."""
        V, T = self.f.lods[1]
        part = self.table['part']
        main = V['b'][np.arange(len(V)), V['w'].argmax(1)]
        hands = [np.flatnonzero(np.isin(main, np.flatnonzero(part == p)[1:])) for _, p in ARMS.values()]
        arms = T[(part[main[T]] == WEAPON).all(1)]
        if not len(arms) or not sum(map(len, hands)):
            return {}
        w = np.random.default_rng(1).dirichlet((1, 1, 1), 12)
        Q = np.einsum('kc,tcx->tkx', w, V['p'][arms].astype(float)).reshape(-1, 3)
        of = np.repeat(main[arms[:, 0]], 12)
        out = {}
        for name, first, n, _ in self.clips:
            if name.startswith('die'):
                continue
            worst = 0
            for i in range(first, first + n, max(1, n // 8)):
                M = self.P[i]
                at = lambda p, b: np.einsum('nij,nj->ni', M[b][:, :, :3], p) + M[b][:, :, 3]
                q = at(Q, of)
                worst = max(worst, min(float(np.sqrt(((at(V['p'][x].astype(float), main[x])[:, None] - q[None, ::3]) ** 2).sum(2).min())) for x in hands if len(x)))
            out[name] = worst / self.f.height
        return out

    def said(self, name):
        lines = []
        for side, arm in self.arms():
            worst = sorted(((max(np.abs(low).max(), np.abs(end).max()), c) for c, first, n, _ in self.clips if not c.startswith('die') for low, end in [self.wrung(arm, first, n)]), reverse=True)
            lines.append('%s arm wrung %s' % (side, ', '.join('%d %s' % w for w in worst[:3])))
        far = sorted(((v, k) for k, v in self.gaps().items()), reverse=True)
        if far:
            lines.append('hand from weapon ' + ', '.join('%.1f%% %s' % (100 * v, k) for v, k in far[:3]))
        return '%-16s %s' % (name, ' | '.join(lines))

    def write(self, path):
        P = self.P.astype('<f2').tobytes()
        self.f.rest = P + self.f.rest[len(P):]
        self.f.write(path)


def work(path, check):
    name = os.path.basename(path)[:-4]
    man = Man(path)
    if check == 'forward':
        went = man.forward()
        man.write(path)
        return '%-16s lance and hand brought forward %.0f cm' % (name, 100 * went)
    if check == 'reach':
        went = man.reach()
        man.write(path)
        return '%-16s hand brought to what it holds: %s' % (name, ', '.join('%s %.0f cm' % (c, 100 * d) for c, d in went) or 'nowhere')
    if check:
        return man.said(name)
    was = man.said(name)
    if name in BEASTS:
        return '%-16s a beast' % name
    for side, arm in list(man.arms()):
        if side == 'left':
            man.one_grip(arm)
            man.swing(arm, FREE.get(name, ()))
        man.calm(arm, side)
        man.unwring(arm)
    skin = man.reskin(DEEP.get(name, 0))
    man.write(path)
    return was + '\n%16s now %s | %s' % ('', man.said('').strip(), skin)


if __name__ == '__main__':
    args = sys.argv[1:]
    here = os.path.dirname(os.path.abspath(__file__))
    models = args[args.index('--models') + 1] if '--models' in args else os.path.join(here, '../../../game/web/models')
    asked = [a for i, a in enumerate(args) if not a.startswith('--') and (i == 0 or args[i - 1] != '--models')]
    paths = [os.path.join(models, a + '.bin') for a in asked] or [p for p in sorted(glob.glob(os.path.join(models, '*.bin'))) if open(p, 'rb').read(4) == b'ISKN']
    from concurrent.futures import ProcessPoolExecutor
    with ProcessPoolExecutor(8) as pool:
        for said in pool.map(work, paths, ['forward' if '--forward' in args else 'reach' if '--reach' in args else '--check' in args] * len(paths)):
            print(said, flush=True)
