# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""The solver's anatomy (body.py): every elbow and knee placed on its circle about its limb's line where the shoulder or
hip, the forearm's turn, the wrist or ankle and the body agree best (within the human ranges, clear of the other limbs
and the trunk), the hands and feet then turned back within the wrist's and ankle's ranges, the forearm's turn shared by
its two ends, a hand kept out of the legs and the trunk, the head and the trunk within their ranges. The measures and
the ranges are anatomy.py's: what check.py reports is what the solver keeps."""
import math

import numpy as np

import anatomy as an
from mathx import axis_angle, slerp

SWINGS = 36              # an elbow's or a knee's candidate places round its circle (10 degrees apart)
MARGIN = 2.0             # degrees: a choice keeps this far inside each range
CLAMP_MARGIN = 0.5       # degrees: a hand, a foot or the toes turned back this far inside their range
CLEAR = 0.005            # m: the limbs kept this far apart
DEGREE_SCALE = 10.0      # a range's excess of this many degrees costs as much as
DEPTH_SCALE = 0.01       # this many metres of penetration
END_WEIGHT = 0.25        # of a wrist's, a forearm's or an ankle's excess: the hand or foot is turned back afterwards
SWING_TURN = 10.0        # degrees: an elbow or a knee turning this much about its limb between two frames costs as much
                         # as a range's DEGREE_SCALE excess
KEEP_POLE = 2.0          # the cost of an elbow or a knee turned half round from the clip's own choice
TRACK_KEEP = 60.0        # degrees: a forearm's turn kept the way it went while it misses its range by no more than that
FOREARM_SHARE = 0.5      # of the forearm's turn taken at its elbow's end (the forearm's bone; no twist bone)
ELBOW_MAX = 148.0        # degrees: the elbow's flexion at most (its range's 150, less a margin)
KNEE_MAX = 158.0         # degrees: the knee's (160)
REACH_WEIGHT = 0.15      # a knee or a shin in a hand's way costs this much of a penetration of the limbs
REACH_SPAN = 1.0         # of a hand's way to its shoulder: what the legs keep clear of
SETTLE_ROUNDS = 3        # an arm solved this many times at most, its hand moved out of what it still runs into
SETTLE_DEPTH = 0.008     # m: a penetration this deep left as it is
CLAV_NEED = 0.3          # an arm's best swing costing more than this: its clavicle tries CLAV_GRID
CLAV_STEP = 0.12         # radians: the clavicle's tries' step, up or forward
CLAV_WEIGHT = 0.3        # the cost of a try one CLAV_STEP away from the clavicle's own rule
CLAV_LIFT = (-0.15, 0.50)  # radians: the clavicle's turn up, at least and at most (its depression and elevation)
CLAV_FORWARD = 0.50      # radians: and forward or back
CLAV_SMOOTH = 5          # frames: a clip's clavicles' tries averaged over this many frames each side
CLAV_GRID = np.array([(0.0, 0.0)] + [(u * CLAV_STEP, f * CLAV_STEP) for u in (-1, 0, 1, 2) for f in (-1, 0, 1, 2)
                                     if (u, f) != (0, 0)])
PUSH_ROUNDS = 2          # a hand's target pushed out of the legs and the trunk this many times
FACING_UPRIGHT = 0.8      # a leg this near upright (the cosine of its hip-ankle line from the vertical) turns its foot
NECK_STEPS = 12          # halvings in finding how far the head may turn towards what it looks at


def radians(x):
    return math.radians(float(x))


def clamp_to(key, value, limit=None):
    """value (degrees) brought back within its range less CLAMP_MARGIN."""
    neg_name, neg, _pos_name, pos = an.LIMITS[key]
    if limit is not None:
        neg, pos = (float(x) for x in limit)
    lo = -(neg - CLAMP_MARGIN) if neg_name else -1e9
    return min(max(float(value), lo), pos - CLAMP_MARGIN)


def circle(s_pos, w_pos, a, b, pole, d_min):
    """The circle an elbow or a knee may stand on between s_pos and w_pos (bones a and b long): its axis, its middle,
    its radius, its two directions (the first towards pole) and where the end lands (w_pos or as near as the bones
    reach)."""
    to = w_pos - s_pos
    d = float(np.linalg.norm(to))
    axis = to / max(d, 1e-9)
    d = min(max(d, abs(a - b) + 1e-3, d_min), a + b - 1e-4)
    x = (a * a - b * b + d * d) / (2 * d)
    h = math.sqrt(max(0.0, a * a - x * x))
    e1 = pole - s_pos
    e1 = e1 - axis * float(np.dot(e1, axis))
    if np.linalg.norm(e1) < 1e-9:
        e1 = np.cross(axis, (0.0, 1.0, 0.0) if abs(axis[1]) < 0.9 else (1.0, 0.0, 0.0))
    e1 = e1 / np.linalg.norm(e1)
    return axis, s_pos + axis * x, h, e1, np.cross(axis, e1), s_pos + axis * d


def hinge_min(a, b, flex_max):
    """The least distance between a two-bone limb's ends: its joint bent flex_max degrees."""
    return math.sqrt(max(0.0, a * a + b * b + 2 * a * b * math.cos(math.radians(flex_max))))


GRID = np.linspace(-math.pi, math.pi, SWINGS, endpoint=False)


def refined(c, k):
    """The swing (radians) of candidate k refined between its two neighbours by the parabola through their costs c."""
    c0, cm, cp = c[k], c[k - 1], c[(k + 1) % SWINGS]
    den = cm - 2 * c0 + cp
    off = 0.5 * (cm - cp) / den if den > 1e-12 else 0.0
    return float(GRID[k] + max(-0.5, min(0.5, off)) * (2 * math.pi / SWINGS))


def best_swings(records):
    """The elbow's or knee's swings along a clip's frames (records: each frame's candidates' costs and the two
    directions of its circle, Guard.swing) of least cost with the least sudden turn (SWING_TURN, measured between the
    candidates' directions in the stall): the joint never jumping from one side of its limb to the other between two
    frames (a Viterbi path), each refined (refined), its direction smoothed once (1-2-1), as each frame's swing from
    its own circle's first direction."""
    n = len(records)
    dirs = [np.cos(GRID)[:, None] * e1 + np.sin(GRID)[:, None] * e2 for _c, e1, e2 in records]
    # (its first and last frames each frame's own best: the clips meet as they did)
    c0 = records[0][0]
    total = np.full(SWINGS, np.inf)
    total[int(np.argmin(c0))] = c0.min()
    back = np.zeros((n, SWINGS), dtype=np.int64)
    for k in range(1, n):
        ang = np.arccos(np.clip(dirs[k - 1] @ dirs[k].T, -1.0, 1.0))
        step = total[:, None] + (ang / math.radians(SWING_TURN)) ** 2
        back[k] = np.argmin(step, axis=0)
        total = step[back[k], np.arange(SWINGS)] + records[k][0]
    idx = [int(np.argmin(records[-1][0]))] if n > 1 else [int(np.argmin(total))]
    for k in range(n - 1, 0, -1):
        idx.append(int(back[k][idx[-1]]))
    idx.reverse()
    way = []
    for (c, e1, e2), i in zip(records, idx):
        phi = refined(c, i)
        way.append(math.cos(phi) * e1 + math.sin(phi) * e2)
    way = np.array(way)
    if n > 2:
        way[1:-1] = (way[:-2] + 2 * way[1:-1] + way[2:]) / 4
    return [math.atan2(float(w @ e2), float(w @ e1)) for w, (_c, e1, e2) in zip(way, records)]


def best_clavicles(records):
    """A clip's clavicles' turns (records: each frame's tries' costs, Guard.clavicle): each frame's best, averaged over
    CLAV_SMOOTH frames each side (a shoulder that moves, never one that jumps)."""
    best = np.array([CLAV_GRID[int(np.argmin(c))] for c in records])
    w = np.concatenate([np.arange(1, CLAV_SMOOTH + 2), np.arange(CLAV_SMOOTH, 0, -1)]).astype(np.float64)
    pad = np.concatenate([np.repeat(best[:1], CLAV_SMOOTH, 0), best, np.repeat(best[-1:], CLAV_SMOOTH, 0)])
    out = np.stack([np.convolve(pad[:, k], w / w.sum(), mode='valid') for k in range(2)], axis=1)
    return [(float(u), float(f)) for u, f in out]


def excess_cost(key, values, limit=None):
    return (an.excess(key, values, limit, MARGIN)[0] / DEGREE_SCALE) ** 2


def depth_cost(groups):
    return sum((np.maximum(d + CLEAR, 0.0) / DEPTH_SCALE) ** 2 for d, _names in groups.values())


class Guard:
    """The anatomy's choices for one rig (gt_set.make_rig: solver.guard)."""

    def __init__(self, rig, anatomy):
        self.rig = rig
        self.an = anatomy
        self.ix = rig.index
        # a clip's two passes (gt_set.clip_poses): the costs of each limb's candidates recorded frame by frame
        # (record: a dict filled), then the swings chosen along the clip used (use: limb's key -> swing)
        self.record = None
        self.use = None
        # (a quick look: BodySolver.resolve's, between the pieces of a clip; the clavicles left to their own rule)
        self.quick = False
        self.calls = {}
        # a clip solved frame after frame (gt_set.clip_poses): each forearm's turn on the last frame (degrees), the
        # next one's counted from it the shorter way (a turn past half a turn is never read as one the other way round)
        self.track = None

    def begin(self):
        """A new frame's pose (body.py pose): the limbs' keys counted again."""
        self.calls = {}

    def swing(self, kind, s, cost, e1, e2):
        """The swing of a limb's elbow or knee from e1 towards e2 (its circle's directions): the clip's chosen one
        (use), else this frame's best; its candidates' costs recorded (record)."""
        n = self.calls.get((kind, s), 0)
        self.calls[(kind, s)] = n + 1
        key = (kind, s, n)
        if self.use is not None and key in self.use:
            return self.use[key]
        c = cost(GRID)
        if self.record is not None:
            self.record[key] = (c, e1, e2)
        return refined(c, int(np.argmin(c)))

    # ---- what the body holds now
    def frame_of(self, pose, name):
        """A node's world rotation, its rest-world to world rotation and its place."""
        r, p = self.rig.chain(pose, name)
        return r, r @ self.rig.rest_rot[self.ix[name]].T, p

    def caps(self, pose, limbs):
        """The capsules (anatomy.Anatomy.capsules) of the limbs already solved, from the pose."""
        out = {}
        for s, kind in limbs:
            names = ('upperarm_', 'lowerarm_', 'hand_') if kind == 'arm' else ('thigh_', 'calf_', 'foot_')
            a, b, c = (self.rig.chain(pose, n + s)[1] for n in names)
            if kind == 'arm':
                fh = self.frame_of(pose, 'hand_' + s)[1] @ self.an.rest[s]['f0h']
                out.update(self.arm_caps(s, a, b, c, fh))
            else:
                out.update(self.leg_caps(s, a, b, c))
        return out

    def arm_caps(self, s, sh, el, wr, fh):
        r = self.an.radius
        ua, ub = r['upper arm ' + s]
        return {'upper arm ' + s: (sh + (el - sh) * an.ARM_FREE, el, ua + (ub - ua) * an.ARM_FREE, ub),
                'forearm ' + s: (el, wr) + r['forearm ' + s],
                'hand ' + s: (wr, wr + fh * an.HAND_LENGTH) + r['hand ' + s]}

    def leg_caps(self, s, hp, kn, ak):
        r = self.an.radius
        ta, tb = r['thigh ' + s]
        return {'thigh ' + s: (hp + (kn - hp) * an.THIGH_FREE, kn, ta + (tb - ta) * an.THIGH_FREE, tb),
                'shin ' + s: (kn, ak) + r['shin ' + s]}

    def reaches(self, pose, hands):
        """Where each hand with a target will reach, for the legs to keep clear of before the arms are solved: a
        capsule from the hand's target half way to its shoulder."""
        out = []
        for s in 'lr':
            if hands[s] is None:
                continue
            w = np.asarray(hands[s].pos, dtype=np.float64)
            sh = self.rig.chain(pose, 'upperarm_' + s)[1]
            r = sum(self.an.radius['forearm ' + s]) / 2
            out.append((w, w + (sh - w) * REACH_SPAN, r, r))
        return out

    def trunk(self, pose):
        out = {}
        for n in self.an.trunk:
            r, p = self.rig.chain(pose, n)
            out[n] = (r, p)
        return out

    def head(self, pose):
        _r, m, p = self.frame_of(pose, 'head')
        return p + m @ self.an.head[0], self.an.head[1]

    # ---- an arm
    def clavicle(self, pose, s, place, pole_from, turned, target, bones, hand_m, known):
        """The clavicle's turn more than its own rule's (turned, body.py _arm): (up, forward) in radians; none while the
        arm keeps within its ranges and clear of the body from there (its best swing costs at most CLAV_NEED), else
        the most helpful of CLAV_GRID within the clavicle's ranges; the clip's choice (use) once made. place(up,
        forward): the shoulder's place with the clavicle turned so; pole_from(shoulder): the clip's pole."""
        n = self.calls.get(('clav', s), 0)
        self.calls[('clav', s)] = n + 1
        key = ('clav', s, n)
        if self.use is not None and key in self.use:
            return self.use[key]
        if self.quick:
            return 0.0, 0.0
        a, b = bones

        def best_at(sh):
            return float(self.arm_costs(pose, s, sh, target, a, b, pole_from(sh), hand_m, known)[0](GRID).min())
        costs = np.full(len(CLAV_GRID), np.inf)
        costs[0] = best_at(place(0.0, 0.0))
        if costs[0] > CLAV_NEED:
            for k, (up, fwd) in enumerate(CLAV_GRID[1:], 1):
                if CLAV_LIFT[0] <= turned[0] + up <= CLAV_LIFT[1] and abs(turned[1] + fwd) <= CLAV_FORWARD:
                    costs[k] = best_at(place(up, fwd)) + CLAV_WEIGHT * float(up * up + fwd * fwd) / CLAV_STEP ** 2
            place(0.0, 0.0)
        if self.record is not None:
            self.record[key] = costs
        return tuple(float(x) for x in CLAV_GRID[int(np.argmin(costs))])

    def arm_pole(self, pose, s, s_pos, target, a, b, pole, hand_m, known):
        """The pole of the arm's elbow (body.py _two_bone): the clip's own turned about the shoulder-wrist line where
        the cost is least. hand_m: the hand's wanted rest-world to world rotation (None: it follows the forearm); known:
        the capsules of the limbs already solved."""
        cost, e1, e2 = self.arm_costs(pose, s, s_pos, target, a, b, pole, hand_m, known)
        phi = self.swing('arm', s, cost, e1, e2)
        return s_pos + math.cos(phi) * e1 + math.sin(phi) * e2

    def arm_costs(self, pose, s, s_pos, target, a, b, pole, hand_m, known):
        """The cost of the elbow's swings (a function of their angles), and its circle's two directions."""
        rs, side = self.an.rest[s], (1.0 if s == 'l' else -1.0)
        axis, mid, h, e1, e2, w_pos = circle(s_pos, target, a, b, pole, hinge_min(a, b, ELBOW_MAX))
        _r, chest, _p = self.frame_of(pose, 'spine_03')
        lat = an.LEFT * side
        trunk, head = self.trunk(pose), self.head(pose)
        z = self.an.zero

        def cost(phi):
            dirs = np.cos(phi)[:, None] * e1 + np.sin(phi)[:, None] * e2
            el = mid + dirs * h
            hinge = an.unit(np.cross(dirs, axis))
            u, f = an.unit(el - s_pos), an.unit(w_pos - el)
            ext, acr, rot, elev = an.shoulder(u, hinge, chest @ an.F, chest @ an.U, chest @ lat)
            c = excess_cost(('shoulder', 'extension'), ext) + excess_cost(('shoulder', 'across'), acr) + \
                excess_cost(('shoulder', 'rotation'), rot - z[('shoulder', s, 'rotation')],
                            an.shoulder_rotation_limits(elev))
            if hand_m is not None:
                lw, fh, nh = hand_m @ rs['l0'], hand_m @ rs['f0h'], hand_m @ rs['n0']
                pron = an.forearm(f, hinge, lw, side) - z[('forearm', s, 'pronation')]
                flex, dev = an.wrist(f, fh, nh, lw)
                c = c + END_WEIGHT * (excess_cost(('forearm', 'pronation'), pron) +
                                      excess_cost(('wrist', 'flexion'), flex - z[('wrist', s, 'flexion')]) +
                                      excess_cost(('wrist', 'deviation'), dev - z[('wrist', s, 'deviation')]))
            mine = self.arm_caps(s, s_pos, el, w_pos, f)
            del mine['hand ' + s]
            groups = an.group_depths(self.an, {**known, **mine}, trunk, head, only=set(mine))
            return c + depth_cost(groups) + KEEP_POLE * (1.0 - np.cos(phi)) / 2.0

        return cost, e1, e2

    def hand_out(self, pose, s, target, along, known):
        """A hand's target pushed out of the legs and the trunk: its capsule from the wrist along its fingers (along)
        kept CLEAR of them."""
        r_hand = self.an.radius['hand ' + s][0] + CLEAR
        legs = [c for n, c in known.items() if n.startswith(('thigh', 'shin'))]
        trunk = self.trunk(pose)
        w = np.asarray(target, dtype=np.float64)
        tip = along * an.HAND_LENGTH
        for _ in range(PUSH_ROUNDS):
            for p, q, ra, rb in legs:
                u, t, d = an.seg_seg(w, w + tip, p, q)
                near, mine = p + (q - p) * t, w + tip * u
                room = ra + (rb - ra) * t + r_hand
                if 1e-6 < d < room:
                    w = w + (mine - near) * ((room - d) / d)
            for n, (r, p) in trunk.items():
                for u in (0.0, 0.5, 1.0):
                    w = self.out_of_trunk(n, r, p, w + tip * u, r_hand) - tip * u
        return w

    def arm_overlap(self, pose, s, known):
        """How deep arm s (as posed) runs into the legs, the other arm (known's capsules) and the trunk at its
        deepest, and the way out of it there (a unit vector; None if it runs into nothing)."""
        mine = self.caps(pose, [(s, 'arm')])
        best, away = 0.0, None
        for cap in mine.values():
            for other in known.values():
                u, t, d = an.seg_seg(cap[0], cap[1], other[0], other[1])
                depth = float(cap[2] + (cap[3] - cap[2]) * u + other[2] + (other[3] - other[2]) * t - d)
                if depth > best and d > 1e-6:
                    a, b = cap[0] + (cap[1] - cap[0]) * u, other[0] + (other[1] - other[0]) * t
                    best, away = depth, (a - b) / d
            for n, (r, p) in self.trunk(pose).items():
                for k in range(an.SAMPLES):
                    u = k / (an.SAMPLES - 1.0)
                    x = cap[0] + (cap[1] - cap[0]) * u
                    depth, out = self.trunk_depth(n, r, p, x, cap[2] + (cap[3] - cap[2]) * u)
                    if depth > best:
                        best, away = depth, out
        return best, away

    def trunk_depth(self, bone, r, p, x, radius):
        """How deep a ball (x, radius) goes into a trunk bone's elliptic cylinder, and the way out (world)."""
        i = self.ix[bone]
        cx, cz, ax, az, y0, y1 = self.an.trunk[bone]
        to_rest = self.rig.rest_rot[i] @ r.T
        loc = to_rest @ (x - p) + self.rig.rest_pos[i]
        dx, dz = loc[0] - cx, loc[2] - cz
        dist = math.hypot(dx, dz)
        if not (y0 < loc[1] < y1) or dist < 1e-6:
            return -1.0, None
        edge = dist / max(math.hypot(dx / ax, dz / az), 1e-9)
        return edge + radius - dist, to_rest.T @ np.array([dx / dist, 0.0, dz / dist])

    def out_of_trunk(self, bone, r, p, w, room):
        """w pushed out of a trunk bone's elliptic cylinder by room."""
        i = self.ix[bone]
        cx, cz, ax, az, y0, y1 = self.an.trunk[bone]
        to_rest = self.rig.rest_rot[i] @ r.T
        loc = to_rest @ (w - p) + self.rig.rest_pos[i]
        dx, dz = loc[0] - cx, loc[2] - cz
        dist = math.hypot(dx, dz)
        if not (y0 < loc[1] < y1) or dist < 1e-6:
            return w
        edge = dist / max(math.hypot(dx / ax, dz / az), 1e-9)
        if dist >= edge + room:
            return w
        k = (edge + room) / dist
        loc = np.array([cx + dx * k, loc[1], cz + dz * k])
        return p + to_rest.T @ (loc - self.rig.rest_pos[i])

    def hand(self, s, f, hinge, hand_m):
        """The hand's rest-world to world rotation hand_m turned back within the forearm's and the wrist's ranges (f the
        forearm's line, hinge the elbow's axis), and the forearm's turn it holds (degrees, pronation +)."""
        rs, side, z = self.an.rest[s], (1.0 if s == 'l' else -1.0), self.an.zero
        lw, fh, nh = hand_m @ rs['l0'], hand_m @ rs['f0h'], hand_m @ rs['n0']
        pron = float(an.forearm(f, hinge, lw, side)) - z[('forearm', s, 'pronation')]
        if self.track is not None:
            # (the other way round kept while its value is not much worse than this one's: TRACK_KEEP)
            last = self.track.get(('pron', s))
            if last is not None:
                near = pron + 360.0 * round((last - pron) / 360.0)
                miss = lambda v: abs(v - clamp_to(('forearm', 'pronation'), v))
                if miss(near) <= miss(pron) + TRACK_KEEP:
                    pron = near
            self.track[('pron', s)] = pron
        flex, dev = (float(x) for x in an.wrist(f, fh, nh, lw))
        flex, dev = flex - z[('wrist', s, 'flexion')], dev - z[('wrist', s, 'deviation')]
        pc = clamp_to(('forearm', 'pronation'), pron)
        fc, dc = clamp_to(('wrist', 'flexion'), flex), clamp_to(('wrist', 'deviation'), dev)
        if (pc, fc, dc) == (pron, flex, dev):
            return hand_m, pron
        pr = radians(pc + z[('forearm', s, 'pronation')])
        dv = radians(dc + z[('wrist', s, 'deviation')])
        fl = radians(fc + z[('wrist', s, 'flexion')])
        ln = an.unit(-np.cross(f, hinge))
        lp = an.rotate(ln, f, np.array(side * pr))
        lw = -math.sin(dv) * f + math.cos(dv) * lp
        g = an.unit(f - lw * float(np.dot(f, lw)))
        h = rs['chir'] * np.cross(lw, g)
        fh = math.cos(fl) * g + math.sin(fl) * h
        nh = -math.sin(fl) * g + math.cos(fl) * h
        return np.column_stack([fh, nh, lw]) @ rs['hand'].T, pc

    # ---- a leg
    def foot_facing(self, pose, s, h_pos, a_pos, foot_m):
        """A foot standing under its hip turned back within what the hip's rotation and the knee's add (TURN_LIMIT):
        on the spot about its ankle, as a man turning pivots on his feet."""
        down = h_pos - a_pos
        if down[1] < FACING_UPRIGHT * float(np.linalg.norm(down)):
            return foot_m
        rs, side = self.an.rest[s], (1.0 if s == 'l' else -1.0)
        fp = self.frame_of(pose, 'pelvis')[1] @ an.F
        ff, f0 = foot_m @ rs['ff0'], rs['ff0']
        yaw = lambda v: math.atan2(float(v[0]), float(v[2]))
        rel = math.degrees(yaw(ff) - yaw(fp) - yaw(f0))
        rel = (rel + 180.0) % 360.0 - 180.0
        most = an.LIMITS[('hip', 'rotation')][1] + an.TURN_LIMIT[0] - 2 * MARGIN
        want = min(max(rel, -most), most)
        if want == rel:
            return foot_m
        return axis_angle(an.U, math.radians(want - rel)) @ foot_m

    def leg_pole(self, pose, s, h_pos, target, a, b, pole, foot_m, known, reach=()):
        """The pole of the leg's knee: the clip's own turned about the hip-ankle line where the hip, the ankle and the
        other leg agree best, clear of where the hands go (reach). foot_m: the foot's wanted rest-world to world
        rotation."""
        rs, side = self.an.rest[s], (1.0 if s == 'l' else -1.0)
        axis, mid, h, e1, e2, a_pos = circle(h_pos, target, a, b, pole, hinge_min(a, b, KNEE_MAX))
        # (the knee best over the toes: the way the foot points across the leg's line, else the clip's pole)
        toes = foot_m @ rs['ff0']
        toes = toes - axis * float(np.dot(toes, axis))
        prefer = toes / np.linalg.norm(toes) if np.linalg.norm(toes) > 0.2 else e1
        _r, pelvis, _p = self.frame_of(pose, 'pelvis')
        lat = an.LEFT * side
        rest_frame = an.frames(rs['s0'], rs['hk0'])
        z = self.an.zero
        knee = float(an.hinge_joint(an.unit(mid + e1 * h - h_pos), an.unit(a_pos - mid - e1 * h),
                                    an.unit(np.cross(e1, axis)))[0])
        turn_limit = an.turn_limits(knee)

        def cost(phi):
            dirs = np.cos(phi)[:, None] * e1 + np.sin(phi)[:, None] * e2
            kn = mid + dirs * h
            hinge = an.unit(np.cross(dirs, axis))
            t, sn = an.unit(kn - h_pos), an.unit(a_pos - kn)
            fl, ab, rot = an.hip(t, hinge, pelvis @ an.F, pelvis @ an.U, pelvis @ lat)
            c = excess_cost(('hip', 'flexion'), fl) + excess_cost(('hip', 'abduction'), ab) + \
                excess_cost(('hip', 'rotation'), rot - z[('hip', s, 'rotation')])
            calf = an.frames(sn, hinge) @ rest_frame.T
            ks, ls = an.shin_frame(sn, calf @ an.F, calf @ lat)
            dors, inv, turn = an.ankle(sn, ks, ls, foot_m @ rs['ff0'], foot_m @ rs['nf0'])
            c = c + END_WEIGHT * (excess_cost(('ankle', 'dorsiflexion'), dors - z[('ankle', s, 'dorsiflexion')]) +
                                  excess_cost(('ankle', 'inversion'), inv - z[('ankle', s, 'inversion')]) +
                                  excess_cost(('ankle', 'turn'), turn - z[('ankle', s, 'turn')], turn_limit))
            mine = self.leg_caps(s, h_pos, kn, a_pos)
            groups = an.group_depths(self.an, {**known, **mine}, {}, None, only=set(mine))
            c = c + depth_cost(groups)
            for arm in reach:
                for cap in mine.values():
                    c = c + REACH_WEIGHT * (np.maximum(an.capsule_depth(cap, arm) + CLEAR, 0.0) / DEPTH_SCALE) ** 2
            return c + KEEP_POLE * (1.0 - dirs @ prefer) / 2.0

        phi = self.swing('leg', s, cost, e1, e2)
        return h_pos + math.cos(phi) * e1 + math.sin(phi) * e2

    def foot(self, s, sn, calf_m, foot_m, knee):
        """The foot's rest-world to world rotation foot_m turned back within the ankle's ranges (sn the shin's line
        down, calf_m the shin bone's rest-world to world rotation, knee its flexion in degrees)."""
        rs, z = self.an.rest[s], self.an.zero
        lat = an.LEFT * (1.0 if s == 'l' else -1.0)
        ks, ls = an.shin_frame(sn, calf_m @ an.F, calf_m @ lat)
        vals = [float(x) for x in an.ankle(sn, ks, ls, foot_m @ rs['ff0'], foot_m @ rs['nf0'])]
        zs = [z[('ankle', s, k)] for k in ('dorsiflexion', 'inversion', 'turn')]
        vals = [v - w for v, w in zip(vals, zs)]
        limit = an.turn_limits(knee)
        got = [clamp_to(('ankle', 'dorsiflexion'), vals[0]), clamp_to(('ankle', 'inversion'), vals[1]),
               clamp_to(('ankle', 'turn'), vals[2], limit)]
        if got == vals:
            return foot_m
        dors, inv, turn = (radians(v + w) for v, w in zip(got, zs))
        up = -sn
        ff = math.cos(turn) * (math.cos(dors) * ks + math.sin(dors) * up) + math.sin(turn) * ls
        r_lat = an.across(ls, ff)
        r_up = np.cross(r_lat, ff)
        r_up = r_up if np.dot(r_up, up) >= 0 else -r_up
        nf = math.cos(inv) * r_up + math.sin(inv) * r_lat
        return np.column_stack([ff, nf, np.cross(ff, nf)]) @ rs['foot'].T

    def heel_lift(self, s, sn, calf_m, foot_m):
        """How far (radians) the foot foot_m must turn heel up for the ankle's dorsiflexion to stay within its range
        less CLAMP_MARGIN (sn the shin's line down, calf_m the shin bone's rest-world to world rotation); 0 within
        it."""
        rs, z = self.an.rest[s], self.an.zero
        lat = an.LEFT * (1.0 if s == 'l' else -1.0)
        ks, ls = an.shin_frame(sn, calf_m @ an.F, calf_m @ lat)
        dors = float(an.ankle(sn, ks, ls, foot_m @ rs['ff0'], foot_m @ rs['nf0'])[0]) - z[('ankle', s, 'dorsiflexion')]
        most = an.LIMITS[('ankle', 'dorsiflexion')][3] - CLAMP_MARGIN
        return math.radians(max(0.0, dors - most))

    def toes(self, s, foot_m, ball_m):
        """The toes' rest-world to world rotation brought back within their range on the foot."""
        rs = self.an.rest[s]
        tb = foot_m.T @ (ball_m @ rs['ff0'])
        e = math.degrees(math.atan2(float(tb @ rs['nf0']), float(tb @ rs['ff0'])))
        c = clamp_to(('toes', 'extension'), e)
        if c == e:
            return ball_m
        ff, nf = foot_m @ rs['ff0'], foot_m @ rs['nf0']
        return axis_angle(np.cross(ff, nf), math.radians(c)) @ foot_m

    # ---- the head and the trunk
    def head_turn(self, chest_m, bow, turn):
        """The head's bow and turn on the chest (world rotations: body.py pose) brought back within the neck's ranges:
        the same bow and turn, as much of them as the ranges allow."""
        def part(m):
            return slerp(np.eye(3), bow, m), slerp(np.eye(3), turn, m)

        def within(b, t):
            vals = an.trunk_turns((chest_m.T @ b @ t @ chest_m)[None])
            return all(an.excess(('neck', k), v)[0][0] <= 0.0 for k, v in zip(('flexion', 'lateral', 'rotation'),
                                                                                 vals))
        if within(bow, turn):
            return bow, turn
        lo, hi = 0.0, 1.0
        for _ in range(NECK_STEPS):
            m = (lo + hi) / 2
            lo, hi = (m, hi) if within(*part(m)) else (lo, m)
        return part(lo)


def trunk_within(lean, side, twist):
    """The spine's lean, side lean and twist (radians: body.py _trunk) within the spine's ranges less MARGIN."""
    def keep(key, v):
        neg_name, neg, _p, pos = an.LIMITS[('spine', key)]
        return math.radians(min(max(math.degrees(v), -(neg - MARGIN)), pos - MARGIN))
    return keep('flexion', lean), keep('lateral', side), keep('rotation', twist)
