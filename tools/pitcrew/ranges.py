# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""The solved clips' last pass: every joint brought back within its human range (anatomy.LIMITS) and every limb out
of the others (anatomy.GROUPS) where the solver left them otherwise (a hand held to what it holds, a foot on the
ground: limits.py keeps them right as far as their targets allow). Each joint past its range, or each limb too deep
in another part, has its bone turned by the least turn that brings it right (the turn searched along the three axes,
its size halved each time it stops helping), its subtree turned with it, a move of the hands and feet costing too (a
foot's most): an arm or a leg first by its swing (the elbow or the knee turned round the line from the shoulder to
the wrist, the hip to the ankle: the hand or foot kept where it is and as it is), a hip by that alone; then the hand
may miss what it holds by a little, the joint never goes past its range and the limbs never into one another. Joints
are taken from the trunk out to the hands and feet, each frame on its own."""
import numpy as np

import anatomy as an
from mathx import axis_angle

RANGE_MARGIN = 0.25      # degrees: a joint brought back this far inside its range (check.py counts past OUT_BY)
DEPTH_LIMIT = 0.008      # m: a limb this deep in another part is pushed out (check.py reports past 1 cm)
DEPTH_AIM = 0.004        # m: down to this depth
DEPTH_COST = 4.0e6       # a square metre of depth past DEPTH_AIM is worth this many squared degrees of excess
START_STEP = 0.08        # radians: the first trial turn along each axis
LAST_STEP = 0.002        # radians: the search stops below this
SEARCH_ROUNDS = 60       # at most this many trials of the six turns
TURN_COST = 0.02         # squared degrees of excess one squared degree of turn is worth (the least turn wins)
HAND_COST = 2.0e5        # a square metre of a hand's move is worth this many squared degrees of excess
FOOT_COST = 2.0e6        # and of a heel's or a toe's (a foot on the ground never slides)
PASSES = 3               # the clip's wrong frames taken again (a joint's turn can put another one out)

# the bone each joint's turn is on (its side's suffix added), from the trunk out
BONES = (('spine', 'spine_01'), ('neck', 'head'), ('clavicle', 'clavicle_'), ('shoulder', 'upperarm_'),
         ('elbow', 'lowerarm_'), ('forearm', 'hand_'), ('wrist', 'hand_'), ('hip', 'thigh_'), ('knee', 'calf_'),
         ('ankle', 'foot_'), ('toes', 'ball_'))
# the limb parts (anatomy.capsules' names, the side's suffix added) a joint's turn moves out of the others (the whole
# hand, fingers and all, out of his own trunk, neck and helmet too: before (14 December 2026) only the hand's palm was,
# and a free hand's fingers stayed in his helmet or his belly, 16 to 66 mm, over 51 frames of the set)
MOVES = {'shoulder': ('upper arm ', 'forearm ', 'hand ', 'whole hand '),
         'elbow': ('upper arm ', 'forearm ', 'hand ', 'whole hand '),
         'hip': ('thigh ', 'shin '), 'knee': ('thigh ', 'shin ')}
# the joints first put right by their limb's swing (the hand or foot kept): an arm's, a leg's (a hip's by that alone)
SWINGS = {'shoulder': 'arm', 'elbow': 'arm', 'hip': 'leg', 'knee': 'leg'}


def subtree(rig, j):
    """Node j and every node under it."""
    kids = {}
    for c, p in enumerate(rig.parent):
        kids.setdefault(p, []).append(c)
    out, todo = [j], list(kids.get(j, []))
    while todo:
        c = todo.pop()
        out.append(c)
        todo.extend(kids.get(c, []))
    return out


def turned(R, P, nodes, pivot, Q):
    """R, P (one frame) with nodes turned by Q about pivot (copies)."""
    R, P = R.copy(), P.copy()
    R[nodes] = Q @ R[nodes]
    P[nodes] = pivot + (P[nodes] - pivot) @ Q.T
    return R, P


def excess_of(ang, keys):
    """The squared excess (degrees) past each key's range less RANGE_MARGIN, frame by frame."""
    total = 0.0
    for j, s, ax in keys:
        ex, _ = an.excess((j, ax), ang[(j, s, ax)], ang.get((j, s, ax + '_limit')), margin=RANGE_MARGIN)
        total = total + ex ** 2
    return total


def depths(anat, R, P, parts=None):
    """The deepest penetration of any group (anatomy.GROUPS) frame by frame; parts: only the pairs holding one of
    these limb parts."""
    groups = an.group_depths(anat, anat.capsules(R, P), anat.trunk_poses(R, P), anat.head_sphere(R, P), only=parts)
    if not groups:
        return np.zeros(len(R))
    return np.max([d for d, _ in groups.values()], axis=0)


# the groups of a hand into its own man's head or body (smooth_steps.py never takes a smoothing deeper in one)
HAND_GROUPS = ('hand into the head', 'hand into his own body or head')


def hand_depths(anat, R, P):
    """Each of HAND_GROUPS' deepest penetration frame by frame: an array (groups, frames)."""
    groups = an.group_depths(anat, anat.capsules(R, P), anat.trunk_poses(R, P), anat.head_sphere(R, P))
    rows = [groups[g][0] for g in HAND_GROUPS if g in groups]
    return np.array(rows) if rows else np.zeros((1, len(R)))


class Ranges:
    """The pass over one rig (its subtrees and keys worked out once)."""

    def __init__(self, rig, anat):
        self.rig, self.an = rig, anat
        self.jobs = []
        for joint, bone in BONES:
            for s in ('',) if joint in ('spine', 'neck') else ('l', 'r'):
                j = rig.index[bone + s]
                keys = [(k[0], s, k[1]) for k in an.LIMITS if k[0] == joint]
                parts = [p + s for p in MOVES[joint]] if joint in MOVES else None
                self.jobs.append((joint, s, j, subtree(rig, j), keys, parts))
        ix = rig.index
        self.ends = [ix[n] for n in ('hand_l', 'hand_r', 'foot_l', 'foot_r', 'ball_l', 'ball_r')]
        self.end_cost = np.array([HAND_COST] * 2 + [FOOT_COST] * 4)
        # each limb's top joint, its end, and the nodes between them (its swing turns those alone)
        self.limb = {}
        for s in 'lr':
            for kind, top, tip in (('arm', 'upperarm_', 'hand_'), ('leg', 'thigh_', 'foot_')):
                t, e = ix[top + s], ix[tip + s]
                self.limb[kind, s] = (t, e, [n for n in subtree(rig, t) if n not in subtree(rig, e)])

    def frame(self, R, P):
        """One frame's (R, P) with every joint within its range and the limbs out of one another (copies when
        changed)."""
        ang = self.an.angles(R[None], P[None])
        ends0 = P[self.ends].copy()
        for joint, s, j, nodes, keys, parts in self.jobs:
            if not self._wrong(R, P, ang, keys, parts):
                continue
            kind = SWINGS.get(joint)
            if kind:
                R, P = self._swing(R, P, self.limb[kind, s], keys, parts, ends0)
                ang = self.an.angles(R[None], P[None])
                if joint == 'hip' or not self._wrong(R, P, ang, keys, parts):
                    continue
            R, P = self._turn(R, P, j, nodes, keys, parts, ends0)
            ang = self.an.angles(R[None], P[None])
        return R, P

    def _wrong(self, R, P, ang, keys, parts):
        """A joint past its range, or its limb's parts too deep in another."""
        if float(excess_of(ang, keys)[0]) > 0.0:
            return True
        return parts is not None and float(depths(self.an, R[None], P[None], parts)[0]) > DEPTH_LIMIT

    def _cost(self, cands, keys, parts, turns, ends0):
        Rs = np.array([c[0] for c in cands])
        Ps = np.array([c[1] for c in cands])
        cost = excess_of(self.an.angles(Rs, Ps), keys) + TURN_COST * np.degrees(np.array(turns)) ** 2
        cost = cost + np.sum((Ps[:, self.ends] - ends0) ** 2, axis=2) @ self.end_cost
        if parts is not None:
            cost = cost + DEPTH_COST * np.maximum(depths(self.an, Rs, Ps, parts) - DEPTH_AIM, 0.0) ** 2
        return cost

    def _search(self, R, P, keys, parts, ends0, make, axes=3):
        """The least turn (a rotation vector w, make(w) -> (R, P)) that brings keys within and the parts out, the
        hands and feet kept where they were: a pattern search (axes: how many of w's components are searched)."""
        w, step = np.zeros(3), START_STEP
        best = float(self._cost([(R, P)], keys, parts, [0.0], ends0)[0])
        for _ in range(SEARCH_ROUNDS):
            trials = [w + d * step * sgn for d in np.eye(3)[:axes] for sgn in (1.0, -1.0)]
            costs = self._cost([make(t) for t in trials], keys, parts, [np.linalg.norm(t) for t in trials], ends0)
            k = int(np.argmin(costs))
            if costs[k] < best:
                w, best = trials[k], float(costs[k])
            else:
                step *= 0.5
                if step < LAST_STEP:
                    break
        return make(w)

    def _turn(self, R, P, j, nodes, keys, parts, ends0):
        pivot = P[j].copy()

        def make(w):
            a = float(np.linalg.norm(w))
            return (R, P) if a < 1e-9 else turned(R, P, nodes, pivot, axis_angle(w / a, a))
        return self._search(R, P, keys, parts, ends0, make)

    def _swing(self, R, P, limb, keys, parts, ends0):
        """A limb's swing about the line from its top joint to its end (an elbow or a knee turned round it): its end
        kept where it is and as it is."""
        top, end, between = limb
        axis = P[end] - P[top]
        axis = axis / max(1e-9, float(np.linalg.norm(axis)))
        pivot = P[top].copy()

        def make(w):
            a = float(w[0])
            if abs(a) < 1e-9:
                return R, P
            return turned(R, P, between, pivot, axis_angle(axis, a))
        return self._search(R, P, keys, parts, ends0, make, axes=1)


def wrong_frames(anat, R, P):
    """The frames of a clip with a joint past its range (no margin) or a limb deeper than DEPTH_LIMIT in another
    part."""
    ang = anat.angles(R, P)
    bad = depths(anat, R, P) > DEPTH_LIMIT
    for (j, s, ax), v in ang.items():
        if not ax.endswith('_limit'):
            bad |= an.excess((j, ax), v, ang.get((j, s, ax + '_limit')))[0] > 0.0
    return np.nonzero(bad)[0]


def within_ranges(rig, anat, R, P, pas=None):
    """A solved clip's world rotations R and places P (frames, nodes) with every joint within its range and the limbs
    out of one another (the frames that were not only: wrong_frames)."""
    pas = pas or Ranges(rig, anat)
    R, P = R.copy(), P.copy()
    for _ in range(PASSES):
        for f in wrong_frames(anat, R, P):
            R[f], P[f] = pas.frame(R[f], P[f])
    return R, P
