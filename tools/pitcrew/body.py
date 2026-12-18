# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""A body pose from targets: where the man stands and faces, his hips, his chest's lean and twist, where he looks, his
hands and feet (two-bone inverse kinematics with an elbow or knee pointing where asked), his fingers' grip, and the
things in his hands.

Body describes one instant; BodySolver.pose(body) turns it into a rig Pose. Every point is in the stall's frame (glTF:
Y up, metres). The man's own frame turns with his facing: forward is where he faces, left his left, up is +Y.

His hips come down by themselves when a foot target is farther than his straight leg (a step, a crouch), and sit at
the height a knee on the ground needs (Limb.mid on a leg: the knee's place). A thing held (Body.held: name -> (hand,
its pose in the hand's grip frame)) follows that hand; a thing placed (Body.props: name -> (position, rotation)) stays
where it is put. The grip frame of a hand: its origin in the middle of the closed fist, x the fingers' direction, y the
palm's normal (out of the palm), z their cross product.
"""
import copy
import math

import numpy as np

from mathx import axis_angle, between, forward, frame, rot_y, slerp, unit
from anatomy import hinge_joint
from limits import CLEAR, ELBOW_MAX, FOREARM_SHARE, KNEE_MAX, SETTLE_DEPTH, SETTLE_ROUNDS, hinge_min, trunk_within
from hands import FINGERS, RELAXED_UP_TO, finger_rotations, relaxed_rotations
from rig import Pose

UP = np.array([0.0, 1.0, 0.0])
GRIP_ALONG = 0.085   # m: from the wrist to the fist's middle along the fingers
GRIP_PALM = 0.03     # m: and out of the palm
PALM_OFF = 0.036     # m: a flat hand's grip origin off what it lies on (its fingers' roots and thumb: props.py)
# the middle of the palm on the glove's skin, from the wrist in the hand's grip frame: along the fingers (half way to
# their roots), out of the palm, across towards the index (where the four fingers' roots' middle is): the glove's mesh
# at rest (hands.py HandShape measures it again and stops the generator if it differs)
PALM_CENTRE = (0.0537, 0.0298, -0.0087)


class Limb:
    """A hand's or a foot's target: the joint's place (the wrist, the ankle), its pole (where the elbow or knee
    points), its own orientation (a hand: (fingers' direction, palm's normal); a foot: (toes' direction, its up); None:
    a hand follows the forearm, a foot stays level), an explicit middle joint (a knee on the ground). knee: where the
    solved middle joint is (BodySolver.resolve records it), so that a blend into or out of an explicit middle joint
    starts or ends there."""

    def __init__(self, pos, pole=None, orient=None, mid=None):
        self.pos = np.asarray(pos, dtype=np.float64)
        self.pole = None if pole is None else np.asarray(pole, dtype=np.float64)
        self.orient = orient
        self.mid = None if mid is None else np.asarray(mid, dtype=np.float64)
        self.knee = None


class Body:
    """One instant of a man, in the stall's frame."""

    def __init__(self):
        self.ground = np.zeros(3)  # the point between his feet, on the ground
        self.yaw = 0.0             # his facing, radians about +Y from +Z (the stall's car front)
        self.hips = np.array([0.0, 0.0, 0.0])  # his hips moved from their rest place, his own frame (side, up, front)
        self.hips_tilt = 0.0       # forward tilt of the hips, radians
        self.hips_turn = 0.0       # the hips turned about +Y, radians
        self.hips_roll = 0.0       # the hips rolled (his left side lower: +), radians
        self.lean = 0.0            # the chest leaning forward on the hips, radians
        self.side_lean = 0.0       # the chest leaning to his left (+) or right (-), radians
        self.twist = 0.0           # the chest turned to his left (+), radians
        self.look = None           # a point he looks at (None: ahead)
        self.nod = 0.0             # the head bowed (+) or raised (-), radians, on top of the look
        self.hand = {'l': None, 'r': None}  # Limb or None (the arm hangs, swung by arm_swing)
        self.foot = {'l': None, 'r': None}  # Limb or None (the foot stands under the hip)
        self.arm_swing = {'l': 0.0, 'r': 0.0}  # a hanging arm swung forward (+), radians
        self.hand_from = {'l': None, 'r': None}  # (Limb, weight): a hanging arm's target pulled towards that Limb
        self.grip = {'l': 0.3, 'r': 0.3}       # fingers: 0 open, 1 closed fist (an empty hand's: relaxed)
        self.props = {}            # things placed: name -> (position, rotation 3x3)
        self.held = {}             # things held: name -> (hand 'l' / 'r', (rotation, position) in the grip frame)

    def copy(self):
        return copy.deepcopy(self)


SQUAT_DROP_MAX = 0.45  # m: the most his hips go down on bent knees to reach a low target
SQUAT_HIPS_MIN = 0.42  # m: no lower than a deep squat's hips
SQUAT_BACK = 0.35      # m back for each metre down (his weight kept over his feet)
# the joints whose places (and those a radius from them along each axis) the reach assist keeps out of the car
KEEP_OUT = (('pelvis', 0.15), ('spine_02', 0.15), ('spine_03', 0.15), ('neck_01', 0.10), ('head', 0.15),
            ('calf_l', 0.08), ('calf_r', 0.08))
CROWN = (0.20, 0.10)   # m: the helmet's crown from the head's joint, and its radius
KEEP_OUT_DIRS = [unit(np.array(d, dtype=np.float64))
                 for d in ((1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, 0, 1), (0, 0, -1), (1, -1, 0), (-1, -1, 0))]
HIPS_SHIFT_MAX = 0.20  # m: the most his hips move over his feet (forwards, sideways) towards a hand's target
HANG_MIN_Y = 0.19      # m: a hanging hand's wrist no lower (his fingers clear of the ground, his elbow bent)
KNEE_MIN_Y = 0.10      # m: a knee off the ground no lower (its shin's skin clear of the ground)
LEG_REACH = 0.97       # of a leg's (a thigh's, to a knee on the ground) length: the most the hips' shift asks of it
REACH_ITERATIONS = 8   # the reach assist's steps at most (each time)
HIPS_TILT_MAX = 0.6    # radians: the most his hips bend forward further at their joints to reach
# the reach assist's damping: lean, side lean, twist, drop, shift (forwards, sideways), tilt
REACH_DAMPING = (0.02, 0.02, 0.02, 0.05, 0.08, 0.08, 0.05)
ACROSS_EASY = math.radians(25.0)  # a hand's target this far across his body from its shoulder at most, his chest
                                  # not turned to it
TURN_MAX = 0.6         # radians: the most his chest turns towards his hands (the spine's rotation within its range)
HEEL_UP_PASSES = 3     # the heel's lift and the leg's bend to it, repeated (the shin steeper each time)
HEEL_UP_DONE = 1e-4    # radians: a lift this small is none
BALL_ON_GROUND = 0.004  # m: the ball of a foot at most this far above its height at rest is on the ground
SHOE_TIP = 0.05        # m: the shoe's tip ahead of the ball of the foot


def hips_rotation(body, more_tilt=0.0):
    """A Body's hips' rotation in his own frame (his facing left out): turned, tilted (more_tilt the more) and
    rolled."""
    return rot_y(body.hips_turn) @ axis_angle((1, 0, 0), body.hips_tilt + more_tilt) @ \
        axis_angle((0, 0, 1), -body.hips_roll)


def trunk_rotation(lean, side, twist):
    """The chest's rotation on the hips for a lean, a side lean and a twist (BodySolver._trunk's)."""
    return rot_y(twist) @ axis_angle((1, 0, 0), lean) @ axis_angle((0, 0, 1), -side)


class BodySolver:
    """Turns Body instants into rig poses for one rig."""

    def __init__(self, rig):
        self.rig = rig
        r = rig
        p = lambda n: r.rest_pos[r.index[n]]
        self.rest_pelvis = p('pelvis') - p('Root')
        self.foot_drop = float(p('foot_l')[1])  # the ankle's height above the ground at rest
        self.ball_drop = float(p('ball_l')[1])  # and the ball of the foot's
        self.thigh = self._length('thigh_l', 'calf_l')
        self.calf = self._length('calf_l', 'foot_l')
        self.leg = self.thigh + self.calf
        self.arm = self._length('upperarm_l', 'lowerarm_l') + self._length('lowerarm_l', 'hand_l')
        # what the men keep their trunks and heads out of as they reach (points (n, 3) -> depths (n)); none: nothing
        self.keep_out = None
        # the hands' rest frames: fingers' direction and the palm's normal (out of the palm)
        self.hand_rest = {}
        for s in 'lr':
            f = unit(p('middle_01_' + s) - p('hand_' + s))
            lateral = unit(p('index_01_' + s) - p('pinky_01_' + s))
            n = unit(np.cross(f, lateral)) if s == 'l' else unit(np.cross(lateral, f))
            # the palm faces the body at rest: the normal points towards the body's middle
            if np.dot(n, -p('hand_' + s) * np.array([1, 0, 0])) < 0:
                n = -n
            n = unit(n - f * float(np.dot(n, f)))
            self.hand_rest[s] = (f, n, lateral)
        self.foot_rest = {}
        for s in 'lr':
            f = unit(p('ball_' + s) - p('foot_' + s))
            self.foot_rest[s] = unit(np.array([f[0], 0.0, f[2]]))
        # the limbs' bones' lengths (upper, lower)
        self.bones = {(s, 'arm'): (self._length('upperarm_' + s, 'lowerarm_' + s), self._length('lowerarm_' + s,
                                                                                              'hand_' + s))
                      for s in 'lr'}
        self.bones.update({(s, 'leg'): (self._length('thigh_' + s, 'calf_' + s), self._length('calf_' + s, 'foot_' + s))
                           for s in 'lr'})
        # the anatomy's choices (limits.Guard: gt_set.make_rig), none: the limbs as their targets and poles say
        self.guard = None
        # the glove's shape (hands.HandShape: gt_set.make_rig), for the fingers stopped on what they hold
        self.hands = None

    def _length(self, a, b):
        r = self.rig
        return float(np.linalg.norm(r.rest_pos[r.index[b]] - r.rest_pos[r.index[a]]))

    # ---- the whole pose
    def pose(self, body, trunk=None, trunk_only=False):
        """Body's rig Pose. trunk: the reach assist's seven values to start from (gt_set.smooth_reach: smoothed
        along the clip), else solved here from the body's own; trunk_only: the seven values only (the pose not
        made)."""
        rig = self.rig
        pose = Pose()
        if self.guard is not None:
            self.guard.begin()
        yaw = rot_y(body.yaw)
        rest = lambda n: rig.rest_rot[rig.index[n]]
        pose.rot['Root'] = yaw @ rest('Root')
        pose.pos['Root'] = body.ground.copy()
        # hips: turned, tilted and rolled in the man's frame, then placed (lower when a leg needs it)
        def hips_at(more_tilt):
            return yaw @ hips_rotation(body, more_tilt)
        hips_r = hips_at(0.0)
        pelvis_r = hips_r @ rest('pelvis')
        pelvis_p = body.ground + yaw @ (self.rest_pelvis + body.hips)
        pelvis_p = self._hips_reach(body, pelvis_p, pelvis_r)
        pose.rot['pelvis'] = pelvis_r
        pose.pos['pelvis'] = pelvis_p
        # the chest: lean, side lean and twist shared along the three spine bones, more of them when a hand's target
        # is out of the arm's reach
        trunk = self._reach_assist(pose, body, hips_at, trunk)
        if trunk_only:
            return trunk
        hips_r, chest = self._place_trunk(pose, body, hips_at, pelvis_p, trunk)
        # the head: towards the point looked at (its share on the neck), bowed by nod
        head_pos = rig.chain(pose, 'head')[1]
        chest_r = hips_r @ chest
        ahead = chest_r @ np.array([0.0, 0.0, 1.0])
        if body.look is not None:
            want = unit(np.asarray(body.look) - head_pos)
            turn = between(ahead, want)
            ang = math.acos(max(-1.0, min(1.0, float(np.dot(ahead, want)))))
            if ang > math.radians(75):
                turn = axis_angle(np.cross(ahead, want), math.radians(75))
        else:
            turn = np.eye(3)
        bow = axis_angle(chest_r @ np.array([1.0, 0.0, 0.0]), body.nod)
        if self.guard is not None:
            bow, turn = self.guard.head_turn(chest_r, bow, turn)
        pose.rot['neck_01'] = slerp(np.eye(3), bow, 0.4) @ slerp(np.eye(3), turn, 0.4) @ chest_r @ rest('neck_01')
        pose.rot['head'] = bow @ turn @ chest_r @ rest('head')
        # the legs first (clear of where the hands go), then the arms clear of them; the left limb again knowing the
        # right one (every frame: its choice along the clip one and the same: gt_set.chosen_swings)
        reach = [] if self.guard is None else self.guard.reaches(pose, body.hand)
        for k, s in enumerate('lr'):
            self._leg(pose, body, s, yaw, 'lr'[:k], reach)
        if self.guard is not None:
            self._leg(pose, body, 'l', yaw, 'r', reach)
        for k, s in enumerate('lr'):
            self._arm(pose, body, s, yaw, chest_r, 'lr'[:k])
        if self.guard is not None:
            self._arm(pose, body, 'l', yaw, chest_r, 'r')
        for s in 'lr':
            # (empty: nothing held, and no target, as a hand swinging as he walks, or one no more closed than
            # RELAXED_UP_TO, laid on a thing or on its way between (a tyre he pushes, his thigh, the gun's side): its
            # fingers together; one closed further (a signal's fist) keeps its own shape. Before (the coordinator's
            # review of 14 December 2026) a hand off the wheel it pushed went back to his knee open, its fingers spread)
            free = all(h != s for h, _ in body.held.values())
            empty = free and (body.hand[s] is None or body.grip[s] <= RELAXED_UP_TO)
            self._fingers(pose, s, body.grip[s], empty=empty)
        for name, (pos, rot) in body.props.items():
            pose.pos[name] = np.asarray(pos, dtype=np.float64)
            pose.rot[name] = np.asarray(rot, dtype=np.float64)
        if body.held:
            solved = rig.solve(pose)
            for name, (s, (r_in, p_in)) in body.held.items():
                g_o, g_r = self.grip_frame(solved, s)
                pose.rot[name] = g_r @ r_in
                pose.pos[name] = g_o + g_r @ p_in
        return pose

    def _trunk(self, pose, hips_r, trunk):
        """The three spine bones from (lean, side lean, twist); returns the chest's rotation relative to the hips."""
        lean, side, twist = trunk
        rest = lambda n: self.rig.rest_rot[self.rig.index[n]]
        for k, name in enumerate(('spine_01', 'spine_02', 'spine_03')):
            share = (0.3, 0.65, 1.0)[k]
            part = rot_y(twist * share) @ axis_angle((1, 0, 0), lean * share) @ axis_angle((0, 0, 1), -side * share)
            pose.rot[name] = hips_r @ part @ rest(name)
        return trunk_rotation(lean, side, twist)

    def _place_trunk(self, pose, body, hips_at, base, tr):
        """The hips and the spine from the reach assist's seven values (lean, side lean, twist; the hips' drop, shift
        forwards and sideways from base, and their more tilt: hips_at gives their rotation); returns the hips' rotation
        and the chest's relative to them."""
        if self.guard is not None:
            tr = np.array(tr, dtype=np.float64)
            tr[:3] = trunk_within(*tr[:3])
        hips_r = hips_at(tr[6])
        pose.rot['pelvis'] = hips_r @ self.rig.rest_rot[self.rig.index['pelvis']]
        p = base + np.array([0.0, -tr[3], 0.0]) - forward(body.yaw) * SQUAT_BACK * tr[3]
        p = p + rot_y(body.yaw) @ np.array([tr[5], 0.0, tr[4]])
        # (the hips lower again if a leg needs it to keep its foot where it stands)
        pose.pos['pelvis'] = self._hips_reach(body, p, pose.rot['pelvis']) if tr[4] or tr[5] or tr[6] else p
        return hips_r, self._trunk(pose, hips_r, tr[:3])

    def _reach_assist(self, pose, body, hips_at, start=None):
        """The reach assist's seven values (_place_trunk): the body's own trunk, then leaned, bent and turned further
        while a hand's target is farther from its shoulder than the arm reaches with its elbow a little bent (a man
        reaching down to a wheel on the ground bends to it), his hips lowered and pushed back on bent knees, and his
        weight shifted towards it (his hips moved over his planted feet, bent forward at the hip joints) when that is
        not enough. A damped least-squares step on the shoulders' places, a few times. start: seven values found
        before (smoothed along the clip), only bettered where a hand still misses."""
        rig = self.rig
        trunk = np.array([body.lean, body.side_lean, body.twist, 0.0, 0.0, 0.0, 0.0])
        own = trunk.copy()
        reach = 0.96 * self.arm
        base = pose.pos['pelvis'].copy()
        yaw = rot_y(body.yaw)
        # no lower than a deep squat's hips (a man already squatting goes no lower; a knee on the ground, not at all)
        drop_max = max(0.0, min(SQUAT_DROP_MAX, float(base[1]) - SQUAT_HIPS_MIN))
        if any(body.foot[s] is not None and body.foot[s].mid is not None for s in 'lr'):
            drop_max = 0.0
        shift = HIPS_SHIFT_MAX
        lo = np.array([-0.35, -0.7, -1.0, 0.0, -shift, -shift, 0.0])
        hi = np.array([1.35, 0.7, 1.0, drop_max, shift, shift, HIPS_TILT_MAX])
        targets = [(s, body.hand[s].pos) for s in 'lr' if body.hand[s] is not None]

        def shoulders(tr):
            self._place_trunk(pose, body, hips_at, base, tr)
            return [rig.chain(pose, 'upperarm_' + s)[1] for s, _p in targets]

        def missed(tr):
            """How far the shoulders are from where each arm reaches its target (a vector), and the shoulders."""
            sh = shoulders(tr)
            want = []
            for (s, p), q in zip(targets, sh):
                d = p - q
                dist = float(np.linalg.norm(d))
                ex = dist - reach
                want.append(d / dist * ex if ex > 0.002 else np.zeros(3))
            return np.concatenate(want), sh

        def inside():
            """How deep his trunk, head and knees (the pose as shoulders left it, his legs solved to his feet) are in
            what he keeps out of, or a knee off the ground how far under KNEE_MIN_Y (0: none; 1: a leg that no longer
            reaches its knee on the ground or its foot)."""
            for s in 'lr':
                f = body.foot[s]
                if f is None:
                    continue
                hip = rig.chain(pose, 'thigh_' + s)[1]
                if f.mid is not None and math.hypot(*(f.mid - hip)[[0, 2]]) > LEG_REACH * self.thigh:
                    return 1.0
                if f.mid is None and float(np.linalg.norm(f.pos - hip)) > LEG_REACH * self.leg:
                    return 1.0
            low = 0.0
            for s in 'lr':
                self._leg(pose, body, s, yaw, None)
                if body.foot[s] is not None and body.foot[s].mid is None:
                    low = max(low, KNEE_MIN_Y - float(rig.chain(pose, 'calf_' + s)[1][1]))
            if self.keep_out is None:
                return low
            pts = []
            for name, r in KEEP_OUT:
                c = rig.chain(pose, name)[1]
                pts += [c] + [c + d * r for d in KEEP_OUT_DIRS]
            # (and the helmet's crown: on along the spine from the head's joint, the head not turned yet)
            head = rig.chain(pose, 'head')[1]
            crown = head + unit(head - rig.chain(pose, 'spine_03')[1]) * CROWN[0]
            pts += [crown] + [crown + d * CROWN[1] for d in KEEP_OUT_DIRS]
            return max(low, float(np.max(self.keep_out(np.array(pts)))))

        def steps(trunk, dofs):
            """A few steps moving only the dofs given (each halved while it would leave the shoulders farther or
            take his trunk or head deeper into what he keeps out of, the car); the nearest trunk found and its
            miss."""
            want, sh = missed(trunk)
            miss = float(np.linalg.norm(want))
            depth = inside()
            for _it in range(REACH_ITERATIONS):
                if miss < 0.003:
                    break
                cols = {}
                for j in dofs:
                    tr = trunk.copy()
                    tr[j] += 0.05
                    cols[j] = np.concatenate([(a - b) / 0.05 for a, b in zip(shoulders(tr), sh)])
                # (a dof at its bound and pushed past it is left where it is, and the step found without it)
                free = list(dofs)
                while True:   # (free shrinks each time round)
                    jac = np.stack([cols[j] for j in free], axis=1)
                    # damped, and drawn a little back towards the body's own values so that the solution stays
                    # near them (the hips' drop a little more, their shift more still: the back bends first)
                    lam = np.diag([REACH_DAMPING[j] for j in free])
                    step = np.linalg.solve(jac.T @ jac + lam, jac.T @ want - lam @ (0.2 * (trunk[free] - own[free])))
                    past = [j for j, d in zip(free, step) if trunk[j] + d < min(lo[j], own[j]) - 1e-6 or
                            trunk[j] + d > max(hi[j], own[j]) + 1e-6]
                    if not past or len(past) == len(free):
                        break
                    free = [j for j in free if j not in past]
                for k in (1.0, 0.5, 0.25):
                    tr = trunk.copy()
                    tr[free] = np.clip(tr[free] + k * step, np.minimum(lo, own)[free], np.maximum(hi, own)[free])
                    w2, sh2 = missed(tr)
                    m2 = float(np.linalg.norm(w2))
                    d2 = inside()
                    if m2 < miss and d2 <= depth + 1e-4:
                        break
                if m2 >= miss or d2 > depth + 1e-4:
                    break
                trunk, want, sh, miss, depth = tr, w2, sh2, m2, d2
            return miss, trunk

        def solve():
            if not targets:
                return trunk
            # his chest turned towards hands that reach across him, then the back and the knees; his weight shifted
            # only for what they leave
            turned = trunk.copy()
            for _k in range(2):
                turned[2] = self._turn_to_hands(pose, targets, shoulders(turned), turned[2])
            best = steps(turned, [0, 1, 2, 3])
            if best[0] > 0.005:
                more = steps(best[1], [0, 1, 2, 3, 4, 5, 6])
                best = more if more[0] < best[0] else best
            return best[1]

        def depth_at(tr):
            shoulders(tr)
            return inside()
        if start is None:
            return solve()
        # (the smoothed values taken as far back towards this frame's own as needed to keep him out of the car and
        # his knee off the ground, then bettered where a hand still misses)
        tr = np.array(start, dtype=np.float64)
        if depth_at(tr) > 0.002:
            fresh = solve()
            limit = depth_at(fresh) + 0.002
            for k in (0.25, 0.5, 0.75, 1.0):
                if depth_at(tr + k * (fresh - tr)) <= limit:
                    break
            tr = tr + k * (fresh - tr)
        return steps(tr, list(range(7)))[1] if targets else tr

    def _turn_to_hands(self, pose, targets, shoulders, twist):
        """The chest's twist (to his left +, radians) turned further towards the hands' targets that are more than
        ACROSS_EASY across his body from their shoulders (a man faces his work; an arm reaching across his chest
        presses into it), at most TURN_MAX this way (a twist of his own beyond it kept)."""
        rig = self.rig
        chest = pose.rot['spine_03'] @ rig.rest_rot[rig.index['spine_03']].T
        ahead_dir, left = chest @ np.array([0.0, 0.0, 1.0]), chest @ np.array([1.0, 0.0, 0.0])
        turn = 0.0
        for (s, p), q in zip(targets, shoulders):
            d = p - q
            ahead = float(np.dot(d, ahead_dir))
            if ahead < 0.05:
                continue
            across = math.atan2(float(np.dot(d, left if s == 'r' else -left)), ahead) - ACROSS_EASY
            if across > 0.0:
                turn += across if s == 'r' else -across
        if turn > 0.0:
            return max(twist, min(twist + turn, TURN_MAX))
        return min(twist, max(twist + turn, -TURN_MAX))

    def _hips_reach(self, body, pelvis_p, pelvis_r):
        """The pelvis lowered so that each leg reaches its foot (a little bent), or set at the height a knee on the
        ground needs."""
        rig = self.rig
        drop = 0.0
        exact = None
        for s in 'lr':
            target = body.foot[s]
            if target is None:
                continue
            hip_off = pelvis_r @ rig.rest_t[rig.index['thigh_' + s]]
            hip = pelvis_p + hip_off
            if target.mid is not None:
                d = target.mid - hip
                dh = math.hypot(d[0], d[2])
                if dh < self.thigh:
                    want = target.mid[1] + math.sqrt(self.thigh ** 2 - dh * dh) - hip_off[1]
                    exact = want if exact is None else min(exact, want)
                continue
            d = target.pos - hip
            dh = math.hypot(d[0], d[2])
            reach = 0.993 * self.leg
            if dh >= reach:
                continue
            top = target.pos[1] + math.sqrt(reach * reach - dh * dh)
            drop = max(drop, hip[1] - top)
        out = pelvis_p.copy()
        out[1] -= drop
        if exact is not None:
            # (the knee's height, unless the other foot needs the hips lower still)
            out[1] = exact if drop <= 0.0 else min(exact, out[1])
        return out

    # ---- arms
    def _hang(self, pose, body, s, yaw):
        """A hanging arm's wrist target, swung forward by arm_swing."""
        rig = self.rig
        side = 1.0 if s == 'l' else -1.0
        shoulder = rig.chain(pose, 'upperarm_' + s)[1]
        down = yaw @ (axis_angle((1, 0, 0), -body.arm_swing[s]) @ unit(np.array([side * 0.16, -1.0, 0.04])))
        return Limb(shoulder + down * self.arm * 0.96, pole=shoulder + yaw @ np.array([side * 0.3, -0.2, -1.0]))

    def _arm(self, pose, body, s, yaw, chest_r, arms_done):
        rig = self.rig
        idx = rig.index
        clav = 'clavicle_' + s
        upper, lower, hand = 'upperarm_' + s, 'lowerarm_' + s, 'hand_' + s
        side = 1.0 if s == 'l' else -1.0
        target = body.hand[s]
        pose.rot[clav] = chest_r @ rig.rest_rot[idx[clav]]
        if target is None:
            target = self._hang(pose, body, s, yaw)
            if body.hand_from[s] is not None:
                src, w = body.hand_from[s]
                if w > 0:
                    from motion import blend_limb
                    target = blend_limb(target, src, w)
            if target.pos[1] < HANG_MIN_Y:
                # (a hanging arm of a man bent far down: his elbow bent, the hand kept off the ground)
                target = copy.copy(target)
                target.pos = np.array([target.pos[0], HANG_MIN_Y, target.pos[2]])
        shoulder = rig.chain(pose, upper)[1]
        # the clavicle lifts a little towards a hand raised high, and comes forward towards a hand reaching far
        lift = max(0.0, min(0.35, (target.pos[1] - shoulder[1]) * 0.6))
        reach = float(np.linalg.norm(target.pos - shoulder)) - 0.92 * self.arm
        fwd = max(0.0, min(0.25, reach * 1.5))

        def clavicle(more_lift, more_fwd):
            # (the shoulder's place with the clavicle turned so, and more: limits.Guard.clavicle)
            pose.rot[clav] = axis_angle(chest_r @ np.array([0.0, 0.0, 1.0]), side * (lift + more_lift)) @ \
                axis_angle(chest_r @ np.array([0.0, 1.0, 0.0]), -side * (fwd + more_fwd)) @ chest_r @ \
                rig.rest_rot[idx[clav]]
            return rig.chain(pose, upper)[1]

        def pole_from(sh):
            return target.pole if target.pole is not None else sh + yaw @ np.array([side * 0.6, -0.3, -1.0])
        shoulder = clavicle(0.0, 0.0)
        pole = pole_from(shoulder)
        hand_m = None
        if target.orient is not None:
            f_want, n_want = target.orient
            f0, n0, _lat = self.hand_rest[s]
            hand_m = frame(f_want, n_want) @ frame(f0, n0).T
        g = self.guard
        d_min = 0.0
        if g is not None:
            a, b = self.bones[(s, 'arm')]
            known = g.caps(pose, [(t, 'leg') for t in 'lr'] + [(t, 'arm') for t in arms_done])
            target = copy.copy(target)
            along = hand_m @ self.hand_rest[s][0] if hand_m is not None else unit(target.pos - shoulder)
            target.pos = g.hand_out(pose, s, target.pos, along, known)
            shoulder = clavicle(*g.clavicle(pose, s, clavicle, pole_from, (lift, fwd), target.pos, (a, b), hand_m,
                                            known))
            pole = g.arm_pole(pose, s, shoulder, target.pos, a, b, pole_from(shoulder), hand_m, known)
            d_min = hinge_min(a, b, ELBOW_MAX)
        # (an arm still into the body: its hand moved out of the way and the arm again, a few times)
        for _round in range(SETTLE_ROUNDS if g is not None else 1):
            self._arm_to(pose, s, target, pole, d_min, hand_m)
            if g is None:
                return
            depth, away = g.arm_overlap(pose, s, known)
            if depth <= SETTLE_DEPTH:
                return
            target.pos = target.pos + away * (depth + CLEAR)

    def _arm_to(self, pose, s, target, pole, d_min, hand_m):
        """The arm's two bones to its target and its hand turned as hand_m asks (within the wrist's ranges with the
        anatomy's choices; None: following the forearm)."""
        rig = self.rig
        idx = rig.index
        upper, lower, hand = 'upperarm_' + s, 'lowerarm_' + s, 'hand_' + s
        g = self.guard
        self._two_bone(pose, upper, lower, hand, target, pole, d_min)
        if hand_m is None:
            pose.rot[hand] = pose.rot[lower] @ rig.rest_r[idx[hand]]
            return
        if g is not None:
            el, wr = rig.chain(pose, lower)[1], rig.chain(pose, hand)[1]
            f = unit(wr - el)
            hinge = g.frame_of(pose, upper)[1] @ g.an.rest[s]['h0']
            hand_m, pron = g.hand(s, f, hinge, hand_m)
            # the forearm's turn shared by its two ends (the rig has no twist bone: all of it at the wrist would wring
            # the skin there)
            side = 1.0 if s == 'l' else -1.0
            pose.rot[lower] = axis_angle(f, side * math.radians(pron) * FOREARM_SHARE) @ pose.rot[lower]
        pose.rot[hand] = hand_m @ rig.rest_rot[idx[hand]]

    def _two_bone(self, pose, upper, lower, end, target, pole, d_min=0.0):
        """Rotates upper and lower so that end lands on target.pos (or as near as the bones reach, and no nearer to
        upper's joint than d_min), the bend towards pole, or towards target.mid when it is given (a knee going onto the
        ground: the end still on its target)."""
        rig = self.rig
        idx = rig.index
        s_pos = rig.chain(pose, upper)[1]
        parent_r = rig.chain(pose, rig.names[rig.parent[idx[upper]]])[0]
        u_neutral = parent_r @ rig.rest_r[idx[upper]]
        l_neutral = u_neutral @ rig.rest_r[idx[lower]]
        e_neutral = s_pos + u_neutral @ rig.rest_t[idx[lower]]
        w_neutral = e_neutral + l_neutral @ rig.rest_t[idx[end]]
        a = float(np.linalg.norm(e_neutral - s_pos))
        b = float(np.linalg.norm(w_neutral - e_neutral))
        t_pos = target.pos
        if target.mid is not None:
            pole = target.mid
        to = t_pos - s_pos
        d = float(np.linalg.norm(to))
        d = min(max(d, abs(a - b) + 1e-3, d_min), a + b - 1e-4)
        axis = unit(to)
        x = (a * a - b * b + d * d) / (2 * d)
        h = math.sqrt(max(0.0, a * a - x * x))
        bend = pole - s_pos
        bend = unit(bend - axis * float(np.dot(bend, axis)))
        e_pos = s_pos + axis * x + bend * h
        n_neutral = np.cross(e_neutral - s_pos, w_neutral - e_neutral)
        if np.linalg.norm(n_neutral) < 1e-6:
            n_neutral = np.cross(e_neutral - s_pos, pole - s_pos)
        n_new = np.cross(e_pos - s_pos, t_pos - e_pos)
        if np.linalg.norm(n_new) < 1e-6:
            n_new = np.cross(e_pos - s_pos, pole - s_pos)
        d_upper = frame(e_pos - s_pos, n_new) @ frame(e_neutral - s_pos, n_neutral).T
        pose.rot[upper] = d_upper @ u_neutral
        lower_r = d_upper @ l_neutral
        w_now = e_pos + lower_r @ rig.rest_t[idx[end]]
        d_lower = between(w_now - e_pos, t_pos - e_pos)
        pose.rot[lower] = d_lower @ lower_r

    # ---- legs
    def _leg(self, pose, body, s, yaw, legs_done, reach=()):
        """A leg to its foot's target; legs_done: the legs already solved (None: without the anatomy's choices, the
        reach assist's quick look); reach: where the arms will go (limits.Guard.reaches)."""
        rig = self.rig
        idx = rig.index
        thigh, calf, foot, ball = 'thigh_' + s, 'calf_' + s, 'foot_' + s, 'ball_' + s
        target = body.foot[s]
        hip = rig.chain(pose, thigh)[1]
        if target is None:
            under = rig.rest_pos[idx['foot_' + s]] - rig.rest_pos[idx['Root']]
            target = Limb(body.ground + yaw @ under)
        pole = target.pole if target.pole is not None else hip + yaw @ np.array([0.0, -0.4, 1.0])
        f0_flat = self.foot_rest[s]
        if target.orient is not None:
            f_want, up_want = target.orient
        else:
            f_want, up_want = yaw @ f0_flat, UP
        foot_m = frame(f_want, up_want) @ frame(f0_flat, UP).T
        g = self.guard if legs_done is not None else None
        d_min = 0.0
        if g is not None:
            a, b = self.bones[(s, 'leg')]
            foot_m = g.foot_facing(pose, s, hip, target.pos, foot_m)
            if target.mid is None:
                known = g.caps(pose, [(t, 'leg') for t in legs_done])
                pole = g.leg_pole(pose, s, hip, target.pos, a, b, pole, foot_m, known, reach)
            d_min = hinge_min(a, b, KNEE_MAX)
        self._two_bone(pose, thigh, calf, foot, target, pole, d_min)
        pose.rot[foot] = foot_m @ rig.rest_rot[idx[foot]]
        pose.rot[ball] = pose.rot[foot] @ rig.rest_r[idx[ball]]
        # the toes raised if the ball of the foot would go into the ground (a foot turning while it steps)
        ankle, toe = rig.chain(pose, foot)[1], rig.chain(pose, ball)[1]
        floor = 0.02
        if toe[1] < floor and ankle[1] > floor:
            v = toe - ankle
            want = v.copy()
            want[1] = floor - ankle[1]
            flat = math.sqrt(max(0.0, float(np.dot(v, v)) - want[1] ** 2))
            h = np.array([v[0], 0.0, v[2]])
            want[[0, 2]] = (h / max(np.linalg.norm(h), 1e-9) * flat)[[0, 2]]
            pose.rot[foot] = between(v, want) @ pose.rot[foot]
            pose.rot[ball] = pose.rot[foot] @ rig.rest_r[idx[ball]]
        if g is not None:
            # (a knee going down or coming up too: its toes never pushed into the ground as the ankle's range turns
            # the foot)
            self._heel_up(pose, s, hip, target, pole if target.mid is None else target.mid, d_min)
            ankle = rig.chain(pose, foot)[1]
        if g is not None:
            # the foot within the ankle's ranges
            knee_p = rig.chain(pose, calf)[1]
            t, sn = unit(knee_p - hip), unit(ankle - knee_p)
            calf_m = g.frame_of(pose, calf)[1]
            knee = float(hinge_joint(t, sn, g.frame_of(pose, thigh)[1] @ g.an.rest[s]['hk0'])[0])
            foot_m = g.foot(s, sn, calf_m, pose.rot[foot] @ rig.rest_rot[idx[foot]].T, knee)
            pose.rot[foot] = foot_m @ rig.rest_rot[idx[foot]]
            pose.rot[ball] = pose.rot[foot] @ rig.rest_r[idx[ball]]
        # the toes stay flat on the ground while the heel comes up (they bend at the ball of the foot)
        toes = pose.rot[ball] @ np.array([0.0, 1.0, 0.0])
        if toes[1] < 0.0:
            flat = np.array([toes[0], 0.0, toes[2]])
            pose.rot[ball] = between(toes, flat) @ pose.rot[ball]
        if g is not None:
            foot_m = pose.rot[foot] @ rig.rest_rot[idx[foot]].T
            ball_m = g.toes(s, foot_m, pose.rot[ball] @ rig.rest_rot[idx[ball]].T)
            pose.rot[ball] = ball_m @ rig.rest_rot[idx[ball]]

    def _heel_up(self, pose, s, hip, target, pole, d_min):
        """A foot on the ground whose ankle would bend up past its range (a crouch deeper than his ankles allow): its
        heel comes up, the foot turning about the ball of the foot, the leg bent to the ankle's new place, as a man
        comes up on his toes; the toes stay on the ground (they bend at the ball). A foot in the air turns about the
        tip of its shoe instead: its toes no lower than the clip lifts them."""
        rig, g, idx = self.rig, self.guard, self.rig.index
        calf, foot, ball = 'calf_' + s, 'foot_' + s, 'ball_' + s
        for _ in range(HEEL_UP_PASSES):
            ankle, toe = rig.chain(pose, foot)[1], rig.chain(pose, ball)[1]
            foot_m = pose.rot[foot] @ rig.rest_rot[idx[foot]].T
            lift = g.heel_lift(s, unit(ankle - rig.chain(pose, calf)[1]), g.frame_of(pose, calf)[1], foot_m)
            if lift <= HEEL_UP_DONE:
                return
            ahead = foot_m @ g.an.rest[s]['ff0']
            if toe[1] > self.ball_drop + BALL_ON_GROUND:
                toe = toe + unit(np.array([ahead[0], 0.0, ahead[2]])) * SHOE_TIP
            side = unit(np.cross(ahead, UP))
            turn = axis_angle(side, lift)
            if (turn @ (ankle - toe))[1] < ankle[1] - toe[1]:
                turn = axis_angle(side, -lift)
            foot_r = turn @ pose.rot[foot]
            self._two_bone(pose, 'thigh_' + s, calf, foot, Limb(toe + turn @ (ankle - toe)), pole, d_min)
            pose.rot[foot] = foot_r
            pose.rot[ball] = foot_r @ rig.rest_r[idx[ball]]

    # ---- fingers
    def _fingers(self, pose, s, grip, empty=False):
        """Hand s's fingers closed by grip (each stopped on what the hand holds after the solve: hands.py
        wrap_fingers); an empty hand relaxed (hands.relaxed_rotations), no more closed than hands.RELAXED_UP_TO
        (before (the coordinator's review of 14 December 2026) one closed further curled into a claw as he walked)."""
        rig = self.rig
        hand_r = pose.rot['hand_' + s]
        n_now = hand_r @ rig.rest_rot[rig.index['hand_' + s]].T @ self.hand_rest[s][1]
        pose_of = relaxed_rotations if empty else finger_rotations
        if empty:
            grip = min(grip, RELAXED_UP_TO)
        for g in FINGERS:
            for k, r in enumerate(pose_of(rig, hand_r, n_now, s, g, grip)):
                pose.rot['%s_%02d_%s' % (g, k + 1, s)] = r

    # ---- grips and the explicit form of a Body
    def grip_frame(self, solved, s):
        """A hand's grip frame in the world: (origin, rotation) (body.py's docstring)."""
        rig = self.rig
        i = rig.index['hand_' + s]
        delta = solved[0][i] @ rig.rest_rot[i].T
        f0, n0, _lat = self.hand_rest[s]
        f, n = delta @ f0, delta @ n0
        r = np.column_stack([f, n, np.cross(f, n)])
        return solved[1][i] + f * GRIP_ALONG + n * GRIP_PALM, r

    def resolve(self, body):
        """The same instant with every hand and foot as an explicit target (where the solved pose has them), the look
        as a point: a Body other Bodies can blend with."""
        b = body.copy()
        if self.guard is not None:
            self.guard.quick = True
        try:
            pose = self.pose(body)
        finally:
            if self.guard is not None:
                self.guard.quick = False
        solved = self.rig.solve(pose)
        rig = self.rig
        for s in 'lr':
            if b.hand[s] is None:
                i = rig.index['hand_' + s]
                e = solved[1][rig.index['lowerarm_' + s]]
                sh = solved[1][rig.index['upperarm_' + s]]
                w = solved[1][i]
                delta = solved[0][i] @ rig.rest_rot[i].T
                f0, n0, _lat = self.hand_rest[s]
                b.hand[s] = Limb(w, pole=e + (e - (sh + w) * 0.5) * 2.0, orient=(delta @ f0, delta @ n0))
            b.hand_from[s] = None
            if b.foot[s] is None or b.foot[s].orient is None:
                i = rig.index['foot_' + s]
                k = solved[1][rig.index['calf_' + s]]
                h = solved[1][rig.index['thigh_' + s]]
                a = solved[1][i]
                delta = solved[0][i] @ rig.rest_rot[i].T
                mid = None if b.foot[s] is None else b.foot[s].mid
                pole = None if b.foot[s] is None else b.foot[s].pole
                b.foot[s] = Limb(a, pole=pole if pole is not None else k + (k - (h + a) * 0.5) * 2.0,
                                 orient=(delta @ self.foot_rest[s], delta @ UP), mid=mid)
            b.foot[s].knee = solved[1][rig.index['calf_' + s]].copy()
        if b.look is None:
            from motion import look_ahead
            b.look = look_ahead(b)
        return b


def hand_on(point, f, n):
    """A hand target whose fist's middle is at point, fingers along f, palm's normal n."""
    f = unit(f)
    n = unit(np.asarray(n, dtype=np.float64) - f * float(np.dot(n, f)))
    return Limb(np.asarray(point) - f * GRIP_ALONG - n * GRIP_PALM, orient=(f, n))


def hand_flat(point, f, n):
    """A hand lying flat on a surface at point (its palm's normal n into the surface), fingers along f: its palm and
    fingers' roots on the surface, never in it."""
    n = unit(np.asarray(n, dtype=np.float64))
    return hand_on(np.asarray(point) - n * PALM_OFF, f, n)


def hand_holding(prop_pos, prop_rot, grip_in_prop):
    """The hand target that holds a thing placed at (prop_pos, prop_rot), its grip frame in the thing's frame being
    grip_in_prop = (rotation, position)."""
    r_g, p_g = grip_in_prop
    r = prop_rot @ r_g
    o = prop_pos + prop_rot @ p_g
    return hand_on(o, r[:, 0], r[:, 1])


def held_from_grip(grip_in_prop):
    """Body.held's pose of a thing in the grip frame, from the grip frame's pose in the thing's frame."""
    r_g, p_g = grip_in_prop
    return r_g.T, -r_g.T @ p_g
