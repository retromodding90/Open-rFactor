# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""The damage crew (crew.ini Kind=Body): for each end of the car (Piece=Front, its nose; Piece=Rear, its rear wing)
three men come out when the game's repair has a piece of that end to put back (crew_jobs.c chooses them from the car's
pieces knocked off or hanging, and draws the car's own pieces at their 'piece' node: nothing of a car is exported).
  - the old piece's man (Job=Old): with his drill he undoes its fasteners, takes it off and carries it to the garage's
    side, comes back and drives the new one's fasteners home while the two others hold it, then walks home beside
    the old one, left where he laid it;
  - the new piece's two men (Job=New, the lead A on the car's left, B on its right): they carry it out of the garage
    between them, in step, lay it down beside the stall, lift it once the old one is off, carry it in and fit it
    (FitAt: from then the piece is on the car), hold it while it is screwed, step back.
The corner man (Kind=Corner, one each side) works on a damaged corner's suspension with his wrench.
"""
import copy
import math

import numpy as np

import acts
from body import Limb, hand_holding, hand_on, held_from_grip
from car import GT
from gait import _speed_profile
from mocap_walk import walk_frames
from gt_common import GLOVE_OFF, KNEE_HAND_UP, Story, forward_of, idle, loop_len, shift_body, standing
from gt_screen import POST as SCREEN_POST
from gt_drill import (DRAW_LEAST, clear_of_holster, drill_at, drill_on_belt, drill_to, draw_drill, steady_hand,
                      stow_drill)
from gt_mend import KNEEL_GESTURES, MEND_STEP_IN, NEW_GESTURES, MendSite, kneel_ground, mend_in, mend_up
from mathx import axis_angle, ease, forward, left_of, lerp, rot_x, rot_y, slerp, unit, window
from motion import FPS, Builder, blend_body
from postures import at as point_at, crouch, facing, kneel, stand
from props import WRENCH_IN_GRIP, WRENCH_TIP

UP = np.array([0.0, 1.0, 0.0])
MEN_APART = 0.75     # m: each of the two men this far from the piece's middle, across
PIECE_LOW_Y = 0.25   # m: a piece whose bottom is lower than this rests low (no hand under it)
NOSE_GRAB_NEARER = -0.07  # m: the old nose's man's step in (along Z) to take it off
FASTENER_SHUFFLE = 0.15  # of a nose's fastener's way to the side: his own shuffle towards it (his knees clear of the
# new nose's men holding it at its sides)
OLD_KNEES_OUT = 0.2  # his knees' aim out to his sides as he crouches at a nose (a crouch's own: 0.6)
OLD_CROUCH_W = 0.11  # m: and his feet's width there (a crouch's own: 0.2)
LIP_GRIP_Y = 0.07    # m: his hand's middle above a nose's lower edge as his fingers curl under it
NOSE_TOP_IN = 0.12   # m: a nose resting low: the inner hand on its top this far behind its front edge
# m: and the outer one on its top this far in from its end, its palm down (before (the coordinator's review of 14
# December 2026) on the set's box's end, in the air off the drawn nose's narrower end, its fingers hanging down)
NOSE_END_TOP_IN = 0.22
# m: a man standing by a resting nose's end within its depth (each man by his end of it on its trestle): his hands on
# its top this far ahead of his feet, the outer one NOSE_END_AHEAD_LESS less, within NOSE_DEPTH_KEEP of its edges
# (before (the coordinator's review of 14 December 2026) they lay on its near half, 0.2 to 0.35 m behind his hips, the
# outer one off its drawn top, its wrist dropped, in the air)
NOSE_HANDS_AHEAD = 0.28
NOSE_END_AHEAD_LESS = 0.08
NOSE_DEPTH_KEEP = 0.08
# m: a nose up in its men's hands: each man's outer hand under its bottom this far in from its end, half way along it
# (the drawn car's nose narrower there than the set's box: before (the coordinator's review of 14 December 2026) that
# hand lay on the box's end, in the air 10 to 15 cm off the real nose's side); on its way round its end's corner to
# its end (resting low) out by NOSE_END_ROUND
NOSE_END_IN = 0.12
NOSE_END_ROUND = 0.08
# of the piece's half depth from its middle towards its near edge: the inner hand under it there, and a nose's outer
# one (within the men's reach as they carry it ahead of them: before (the coordinator's review of 14 December 2026)
# 0.55 and 0, its arm short of them by 10 to 17 cm, its elbow turning over as the hand came onto it and off it)
UNDER_NEAR = 0.8
NOSE_END_NEAR = 0.5
NOSE_FIT_DEPTH, NOSE_FIT_LEAN = 0.3, 0.55   # the nose's men as they fit it: their knees a little bent, bent over it
# the car's tail under the wing where the rear's old piece's man mends its dents (set frame: its face the car's end,
# clear of the wing above, the sill below and the body's rounded corners), and its fasteners' height there
DENTS_TAIL = ((-0.80, 0.30, GT.tail_z), (0.80, 0.95, GT.tail_z + 0.25))
DENTS_FASTENER_Y = 0.70
CARRY_HANDS_Y = 0.72  # m: his hands under the old piece he carries home (his arms down: never a squat as he walks)
NOSE_ARRIVE_Y = 0.80  # m: a nose's middle as its men come to the car with it (lowered from its carrying height)
CARRY_DOWN_SHARE = 0.35  # of their way: lowered over its last part


# s: the nose's crew lets the far side's gun man and carrier cross the stall ahead of the car first (their ways from
# the garage cut across the new one's men's line)
LET_PASS_S = 2.5
OLD_PASS_S = 3.5    # s: and the old nose's man, who runs to his place beyond the carrier's line, that much longer
BACK_AFTER_S = 2.2       # s: the rear wing's old piece man lets its new piece's men go home first
# s: the old piece's man's Back (from where he waits at the car's end to beside his old one in the garage, a look at it
# there), as long as it was when he took it up again and carried it home (the port's times the same: crew_jobs.c
# body_at, the front's men home)
OLD_BACK_S = {'Front': 7.533, 'Rear': 11.4}
PAIR_BACK_AFTER_S = 1.2  # s: and they the air-jack man
# the rear wing's far man's way home across behind the car (set frame): 0.95 m behind the air-jack man at the lance,
# 0.8 m behind his way to it, on his own line into the garage
REAR_WAY_BEHIND = [np.array([0.75, 0.0, -6.3]), np.array([-1.2, 0.0, -7.0]), np.array([-3.3, 0.0, -7.0])]
# m: a rear wing's men's step back from it (out, back), by side (1 the far one, -1 the near one): the far one's behind
# the car's far side, clear of the far rear wheel's gun man on a car whose wing stands far ahead of its back; the near
# one's behind the car's corner, clear of the air-jack man at his post and of the near rear wheel's carrier on such a
# car (0.7 m and more)
REAR_STEP_BACK = {1.0: (0.25, 0.5), -1.0: (0.3, 0.65)}
PAST_M = 0.9   # m: a new piece's man on his way home this far from the old piece's man's way to the car: past it
# the nose's men's ways home, each on his own line across the stall, within 3.1 m of the car's front (a car standing
# by ahead of the stall: the safety car parked ahead of the author's, 3.5 m from its front), then up the garage's side
# to their places: the lane-side one's beyond the other's (0.65 m and more as they go)
FRONT_WAY_AHEAD = {0: [np.array([0.9, 0.0, 1.6]), np.array([-0.4, 0.0, 3.0]), np.array([-3.8, 0.0, 3.1]),
                       np.array([-5.0, 0.0, 5.75])],
                   1: [np.array([-1.3, 0.0, 1.5]), np.array([-3.9, 0.0, 2.45]), np.array([-5.2, 0.0, 4.25])]}
# m: the old piece's man this far from where he worked: clear of the car's end (ClearAt); the nose's on his way into the
# garage past where its new one's men come down the garage's side to cross the stall (they set off then and cross his
# way behind him)
OLD_CLEAR_M = {'Front': 3.5, 'Rear': 1.2}
# s: his wait at the car once it is screwed (WaitAt to LeaveAt): the nose's lets the new one's men go first; the rear
# wing's goes first (the far one's way home crosses his: they wait for him, AfterOld), his wait held while the air-jack
# man walks behind the car (crew_jobs.c old_unplug)
OLD_AFTER_SCREW_S = {'Front': 2.0, 'Rear': 1.2}


def let_pass(B, style, end, more=0.0):
    """The nose's crew waits at the garage's mouth while the far side's men cross the lane ahead of the car (their
    ways cross; more: that much longer); the rear's goes at once."""
    if end.name == 'Front':
        idle(B, LET_PASS_S + more, style, [np.array([-2.6, 1.2, 2.8]), np.array([2.6, 1.2, 2.8])])


class End:
    """An end of the car's geometry for its team: the piece's box (set frame), which way its men face at it."""

    def __init__(self, name):
        self.name = name
        front = name == 'Front'
        lo, hi = GT.front_piece if front else GT.rear_wing
        self.lo, self.hi = lo, hi
        self.centre = 0.5 * (lo + hi)
        self.half = 0.5 * (hi - lo)
        self.face = -1.0 if front else 1.0         # the men at the fit face -Z (front) or +Z (rear)
        out = hi[2] + 0.42 if front else lo[2] - 0.42
        self.fit_z = out                           # their feet's line at the fit
        # the pair waits there, the piece laid ahead (the nose's on the garage's side of the stall's front, nothing of
        # theirs nearer the lane than 3.4 m from the car's middle: clear of a car standing by ahead, the safety car
        # parked 3.5 m ahead of the author's stall; the old nose's man's way into the garage passes behind them),
        # facing wait_yaw (the nose's down the garage's side, the way they go first with it: side by side and ahead,
        # never sideways; before (12 December 2026) facing the car, they went down there sideways, one man caught up
        # with the other, 0.35 m apart and their shins in each other)
        self.wait = np.array([-4.8, 0.0, 4.4]) if front else np.array([-3.1, 0.0, -6.3])
        self.wait_yaw = math.pi if front else math.pi / 2
        self.garage = np.array([GT.garage_x - 0.2, 0.0, 5.0 if front else -6.3])
        # their way to the car with it (its middle) before the fit: the nose's down the garage's side, turned there to
        # the car and across the stall 2.7 m ahead of it past the board man (its near man 2 m), then 2.4 m ahead by
        # the car's corner (its far man 3.1 m, the piece's end 3.4 m: before (12 December 2026) 2.4 m all along, the
        # near man's hand into the board man, by an open-wheeler 133 mm, and the far one swung out to 3.3 m, the piece
        # into the safety car parked ahead of the author's stall); the rear wing's round the car's corner (the far man
        # clear of it)
        if front:
            self.go_way = [np.array([-4.8, 0.0, 2.75]), np.array([-2.6, 0.0, 2.7]), np.array([-1.3, 0.0, 2.4]),
                           np.array([-0.9, 0.0, 2.3])]
        else:
            self.go_way = [np.array([self.centre[0] - 0.9, 0.0, self.wait[2] - self.face * 0.4])]
        # where the old one is laid: inside the garage (nothing of it on the car's way out), the nose's at the garage's
        # back on the near side of the new one's men's places, the rear wing's at the back of the box (0.85 m from the
        # far new one's place at home as he picks it up again)
        self.old_spot = np.array([-7.4, 0.0, 1.8]) if front else np.array([-7.4, 0.0, -7.8])
        # where its man waits for the car, and again once his old one is laid: on the garage's side of the car's end,
        # out of its way in and out (the nose's on the near side of the new one's men's way across the stall, the rear
        # wing's behind them and the air jack's man)
        # (the rear wing's beyond the far one's way to the car with the next piece: 0.9 m)
        # (the nose's at the garage's door 1.15 m ahead of the car, between it and the new one's men's way across the
        # stall, 0.85 m from its near man: before (12 December 2026) 2.1 m ahead, on that way, they walked through him
        # when the old one had come off on the track and he waited for them there, by an open-wheeler; then 0.6 m
        # farther in, the near corner man came home through him there: his places are by its front wheel, 0.66 m
        # farther ahead on the open-wheeler)
        self.old_wait = np.array([-3.0, 0.0, 1.15]) if front else np.array([-2.2, 0.0, -8.2])
        # (his way there from the garage: the nose's 0.8 m ahead of the screen man's post (before (the coordinator's
        # review of 15 December 2026: main's GTPC stop, its nose come off on the track) straight through him waiting
        # there for the car, 21 cm into him))
        self.old_go = [SCREEN_POST + np.array([0.0, 0.0, 0.8])] if front else []
        self.old_rest = self.old_wait
        # (his ways from there to his place at the car's end and back: the rear wing's round the air jack's lance behind
        # it, 0.65 m from the new one's far man holding it as he comes and from where that one steps back to as he goes;
        # the nose's along 2 m ahead of the car till he is past the board man's arm held out by the nose, then in to it
        # (before, the author's review of 12 December 2026: straight there, his arm into the board man's), and back
        # past the new one's men stepping away from it)
        if front:
            self.old_in = [np.array([-3.0, 0.0, 1.95]), np.array([-1.1, 0.0, 2.0])]
        else:
            self.old_in = [np.array([-0.5, 0.0, -6.7]), np.array([0.3, 0.0, -6.3])]
        if front:
            self.old_out = [np.array([-0.4, 0.0, 1.9]), np.array([-2.9, 0.0, 2.0])]
        else:
            self.old_out = [np.array([0.35, 0.0, -5.95]), np.array([-0.5, 0.0, -6.7])]
        # (his way to the garage with it: the nose's across the stall 2 m ahead of the car, behind the new one's men
        # waiting on the garage's side (the piece in his arms 0.5 m from theirs on the ground); the rear
        # wing's behind the air jack's lance, straight back first (never across the new one's far man's way to the
        # car: 0.37 m on the Axian, his way moved onto its wing 1.3 m further ahead), then behind where the new one's
        # men wait with the next piece: 1.25 m from the nearer)
        if front:
            self.old_way = [np.array([-1.2, 0.0, 1.75]), np.array([-5.6, 0.0, 2.05])]
        else:
            self.old_way = [np.array([0.6, 0.0, -6.6]), np.array([0.2, 0.0, -7.9]), np.array([-1.6, 0.0, -8.3]),
                            np.array([-3.1, 0.0, -8.3])]
        # his place in the garage: on the near side of the new piece's two men (the nose's), behind them (the rear
        # wing's)
        self.old_home = np.array([-6.9, 0.0, 1.85]) if front else np.array([-6.1, 0.0, -8.1])
        # (and where he stands once home, his hands free (his Back, his walk home from the dents: Home), facing his
        # old one laid there from 0.32 m (the coordinator's review of 15 December 2026: before, at his place in the
        # garage, the nose's man's toes would be in it where it lies))
        self.old_back = self.old_spot - unit(self.old_spot - self.old_rest) * (self.half[2] + 0.32)
        self.old_back_yaw = facing(self.old_back, self.old_spot)
        # the fasteners the drill turns (set frame): the nose's along its front face, the wing's on its pillars
        if front:
            # (either side of its middle: its man drills both from where he crouches in front of it, his hands and
            # his drill clear of the new one's men holding it at its sides)
            self.fasteners = [np.array([x, 0.32, hi[2] + 0.005]) for x in (-0.26, 0.26)]
            self.drill_dir = np.array([0.0, 0.0, -1.0])
        else:
            self.fasteners = [np.array([x, lo[1] - 0.04, lo[2] + 0.17]) for x in (-0.34, 0.34)]
            self.drill_dir = np.array([0.0, -1.0, 0.0])
        # how high the men carry it (its middle) and set it down: a nose's bottom about where their hands hang, their
        # arms straight under its weight (before (the coordinator's review of 14 December 2026) at 0.80 m, its men
        # walking squatted, their hips 0.5 m up and their heads 1.2 m, their hands under it at 0.55 m)
        self.carry_y = 1.08 if front else 0.95
        self.yaw_fit = math.pi if front else 0.0

    def old_at(self):
        """Where the old piece's man works at it: a nose's back from it, a rear wing's on the far side of the air jack's
        lance, under the car's back (0.65 m from the new one's far man holding it and from the air jack's man at the
        lance)."""
        return np.array([0.0, 0.0, self.fit_z + 0.20]) if self.face < 0 else np.array([0.10, 0.0, self.fit_z + 0.05])

    def fit_pose(self):
        return self.centre.copy(), np.eye(3)

    def dents(self):
        """The end as its old piece's man mends its dents, no piece to replace (MendSite, crew.ini DentsRear: the
        port anchors him at the real car's dents there): the rear's the car's tail under the wing, its face at a
        crouching man's hands, with a fastener of its own each side of the air jack's coupling (on the wing's face, at
        a standing man's chest above the car's end, he pressed on the air over a real car with nothing there); the
        front's its nose."""
        if self.face < 0:
            return self
        out = copy.copy(self)
        out.lo, out.hi = np.array(DENTS_TAIL[0]), np.array(DENTS_TAIL[1])
        out.centre, out.half = 0.5 * (out.lo + out.hi), 0.5 * (out.hi - out.lo)
        out.fasteners = [np.array([x, DENTS_FASTENER_Y, out.lo[2] - 0.005]) for x in (-0.30, 0.30)]
        out.drill_dir = np.array([0.0, 0.0, 1.0])
        return out

    def ground_pose(self, centre_xz, heading):
        """The piece laid on the ground, its long axis across heading (A's side +X when the pair faces the car)."""
        x = self.across(heading)
        rot = np.column_stack([x, UP, np.cross(x, UP)])
        c = np.array([centre_xz[0], self.half[1] + 0.02, centre_xz[2]])
        return c, rot

    def across(self, heading):
        """The piece's +X (towards A) when the pair walks along heading: A on the right at the front, on the left at
        the rear (the turn at the end keeps him on the car's left)."""
        left = left_of(heading)
        return -left if self.face < 0 else left


# ---- the two men in step

def _walk_time(S, v):
    return _speed_profile(S, v, 0.35 + 0.22 * v, 0.35 + 0.25 * v)[0]


def _speed_for(S, T):
    """The speed that walks S metres in T seconds (the gait's start and stop included)."""
    lo, hi = 0.2, 4.0
    for _ in range(40):
        mid = 0.5 * (lo + hi)
        if _walk_time(S, mid) > T:
            lo = mid
        else:
            hi = mid
    return 0.5 * (lo + hi)


def _path_len(start, pts):
    p = [np.asarray(start)[[0, 2]]] + [np.asarray(q)[[0, 2]] for q in pts]
    return sum(float(np.linalg.norm(b - a)) for a, b in zip(p, p[1:]))


def _resample(frames, n):
    """frames stretched to n (the nearest frame: the counts differ by a frame or two)."""
    if len(frames) == n:
        return frames
    return [frames[int(round(k * (len(frames) - 1) / (n - 1)))].copy() for k in range(n)]


def pair_walk(BA, BB, end, centre_pts, speed, gait, end_heading, place, turn_first=False):
    """A and B walk side by side along the centre's way (each MEN_APART from it), at one pace and in step (the same
    gait), turning to end_heading at the end; place(a, b, k) puts the piece and their hands each frame. turn_first:
    its first point a corner too (their places there across the way between where they stand and the next point:
    the inner man's way never cut in towards the other's)."""
    start = 0.5 * (BA.cur.ground + BB.cur.ground)

    def offsets(sign):
        out = []
        pts = [np.asarray(p, dtype=np.float64) for p in centre_pts]
        for i, p in enumerate(pts):
            before = pts[i - 1] if i else (start if turn_first else pts[0])
            d = pts[min(i + 1, len(pts) - 1)] - before
            h = math.atan2(d[0], d[2]) if i < len(pts) - 1 else end_heading
            out.append(p + end.across(h) * MEN_APART * sign)
        return out
    pa, pb = offsets(1.0), offsets(-1.0)
    sa, sb = _path_len(BA.cur.ground, pa), _path_len(BB.cur.ground, pb)
    T = _walk_time(max(sa, sb), speed)
    fa = walk_frames(BA.solver, BA.cur, pa, _speed_for(sa, T), gait, end_yaw=end_heading)
    fb = walk_frames(BB.solver, BB.cur, pb, _speed_for(sb, T), gait, end_yaw=end_heading)
    n = max(len(fa), len(fb))
    fa, fb = _resample(fa, n), _resample(fb, n)
    for k in range(n):
        place(fa[k], fb[k], k / max(1, n - 1))
    BA.frames.extend(fa)
    BA._end(fa[-1])
    BB.frames.extend(fb)
    BB._end(fb[-1])


def piece_between(end, a, b, height, ahead=None):
    """The piece's pose from the two men: its middle ahead of the line between them, its +X from B to A."""
    x = unit(a.ground - b.ground)
    z = np.cross(x, UP)
    fwd = -z if end.face < 0 else z
    ahead = end.half[2] + 0.18 if ahead is None else ahead
    c = 0.5 * (a.ground + b.ground) + fwd * ahead
    c[1] = height
    return c, np.column_stack([x, UP, z])


def hold_piece(end, man, pos, rot, sign, low=False, flat=0.0, up=None):
    """A man's hands on his end of the piece (sign +1 A, -1 B): the outer one on its end's face (lower, carrying low;
    a nose resting low, on the ground or on the car: on its top near that end, his arm not round the car's corner),
    the inner one under its bottom when it is up in their hands, over its near edge onto its top when it rests low
    (no room under it), round the edge in between. flat: the outer hand opened flat on its end (0..1; as it goes
    onto the car, whose side that end is), its fingers off the car's side. up: how far the hands are round its edges
    towards its bottom (0 on its top, 1 under it; None: by its height, PIECE_LOW_Y)."""
    hw, hh, hd = end.half
    near_z = hd if end.face < 0 else -hd          # the piece's edge on the men's side
    out_z = 1.0 if near_z > 0 else -1.0           # in the piece's frame, out of its near face
    up = window(float(pos[1]) - hh, PIECE_LOW_Y, PIECE_LOW_Y + 0.2) if up is None else up
    x_in = sign * (hw - 0.30)
    under = pos + rot @ np.array([x_in, -hh - 0.005, near_z * UNDER_NEAR])
    face = pos + rot @ np.array([x_in, 0.0, near_z + out_z * 0.005])
    top = pos + rot @ np.array([x_in, hh + 0.005, near_z * 0.75])
    inner = lerp(top, face, 2.0 * up) if up < 0.5 else lerp(face, under, 2.0 * up - 1.0)
    outer = pos + rot @ np.array([sign * (hw + 0.005), 0.0 if not low else -hh * 0.6, near_z * 0.15])
    side = rot[:, 0] * sign
    # (each hand on his side of the piece it is on: the outer one on his right when the piece's middle is on his left
    # of it; never his arms crossed)
    s_in, s_out = ('l', 'r') if float(np.dot(pos - outer, left_of(man.yaw))) > 0 else ('r', 'l')
    into = rot[:, 2] * end.face                  # from the men's side into the piece
    palm = unit(UP * (2.0 * up - 1.0) + into * (1.0 - abs(2.0 * up - 1.0)))
    fingers = unit(into - UP * 0.3 * (1.0 - up))
    k = (1.0 - up) if end.face < 0 else 0.0
    if end.face < 0:
        # (a nose resting low, on the ground or on the car: its men bent over it, never squatting under it (the
        # author, 11 December 2026): the inner hand pressing on its top behind its front edge, the outer one on its
        # end high up; under it and round its end once it is up in their hands)
        z_in, z_end = near_z - out_z * NOSE_TOP_IN, near_z * 0.35
        q = float((rot.T @ (man.ground - pos))[2])      # his feet along its depth (its frame)
        if abs(q) < hd - NOSE_DEPTH_KEEP:
            keep = hd - NOSE_DEPTH_KEEP
            z_in = max(-keep, min(keep, q - out_z * NOSE_HANDS_AHEAD))
            z_end = max(-keep, min(keep, q - out_z * (NOSE_HANDS_AHEAD - NOSE_END_AHEAD_LESS)))
        top_front = pos + rot @ np.array([x_in, hh + GLOVE_OFF, z_in])
        inner = lerp(top_front, under, up)
        palm = unit(lerp(-UP + into * 0.1, UP, up))
        fingers = into
        below = pos + rot @ np.array([sign * (hw - NOSE_END_IN), -hh - 0.005, near_z * NOSE_END_NEAR])
        on_top = pos + rot @ np.array([sign * (hw - NOSE_END_TOP_IN), hh + GLOVE_OFF, z_end])
        outer = lerp(below, on_top, k) + side * NOSE_END_ROUND * math.sin(math.pi * k)
        # (its palm from up under it, round the end (towards the piece), to down on its top)
        palm_out = unit(lerp(UP, -side, 2.0 * k)) if k < 0.5 else unit(lerp(-side, -UP, 2.0 * k - 1.0))
        man.hand[s_in] = hand_on(inner, fingers, palm)
        man.hand[s_out] = hand_on(outer + side * (0.012 + 0.06 * flat) * k, into, palm_out)
    else:
        man.hand[s_in] = hand_on(inner, fingers, palm)
        man.hand[s_out] = hand_on(outer + side * (0.012 + 0.06 * flat), unit(into - UP * 0.2), -side)
    man.grip['l'] = man.grip['r'] = 0.85
    if end.face < 0:
        # (flat on its top, his other hand's fingers along its end, low; curled under it and round its end once up)
        man.grip[s_in] = 0.2 + 0.65 * up
        man.grip[s_out] = 0.85 - 0.35 * k
    man.grip[s_out] -= man.grip[s_out] * flat
    man.props['piece'] = (pos, rot)
    return man


def loaded(man, amount=1.0):
    """The posture of half a 20-odd kg piece: his back straight, leaning back a little, his knees softer."""
    man.lean -= 0.06 * amount
    man.hips = man.hips + np.array([0.0, -0.025 * amount, 0.0])
    return man


def drill_fasteners(B, end, solver, style, spot, yaw, crouched, turns_dir=1.0):
    """The drill drawn from its holster, then at each fastener in turn: the bit on it, a buzz, his left hand on the
    piece beside it, the next (a nose's: a shuffle sideways towards each); the drill still in his hand at the end."""
    draw_drill(B, solver)
    for i, f in enumerate(end.fasteners):
        t1 = crouched.copy()
        if end.face < 0:
            shift_body(t1, np.array([(f[0] - spot[0]) * FASTENER_SHUFFLE, 0.0, 0.0]))
        steady = steady_hand(solver, t1, end.lo, end.hi, f, end.drill_dir)
        drill_at(t1, f, end.drill_dir, out=0.05, steady=steady)
        drill_to(B, solver, t1, 0.35)
        s0 = B.cur

        def run(u, t, s, f=f, s0=s0, steady=steady):
            return drill_at(s0.copy(), f, end.drill_dir, buzz=acts.buzz(t) * turns_dir,
                            out=0.05 * (1.0 - ease(min(1, u * 4))), steady=steady)
        B.act(0.55, run)
    B.mark('undone')


# ---- the old piece's man

def make_old(solver, style, role, end):
    yaw_home = math.pi / 2
    b = standing(solver, style, end.old_home, yaw_home)
    st = Story(solver, role, style, b)
    st.piece_half = end.half

    def clip(step, suffix, fn, loop=False):
        def made(B):
            fn(B)
            clear_of_holster(solver, B)
        c = st.clip(step, suffix, made, loop)
        c.post.append(drill_on_belt)
        return c

    def carry_old(bb, u=None, s=None, p=None):
        fwd = rot_y(bb.yaw) @ np.array([0.0, 0.0, 1.0])
        left = left_of(bb.yaw)
        x = left if end.face > 0 else -left
        z = np.cross(x, UP)
        c = bb.ground + fwd * (end.half[2] + 0.32) + UP * (CARRY_HANDS_Y + end.half[1] + 0.005)
        rot = np.column_stack([x, UP, z])
        bb.props['piece'] = (c, rot)
        for s_, sg in (('l', 1.0), ('r', -1.0)):
            p = c + left * 0.30 * sg - UP * (end.half[1] + 0.005) - fwd * (end.half[2] * 0.6)
            bb.hand[s_] = hand_on(p, unit(fwd), UP)
        bb.lean -= 0.08
        return bb

    looks = [np.array([-2.0, 1.2, 0.0])]
    clip('Garage', 'garage', lambda B: idle(B, loop_len(style, 6.0), style, looks), loop=True)
    def out(B):
        let_pass(B, style, end, more=OLD_PASS_S)   # (he runs: the far gun man first)
        B.walk(end.old_go + [end.old_wait], style.run_speed, style.gait,
               end_yaw=facing(end.old_wait, end.centre * np.array([1, 0, 1])))
    clip('Out', 'out', out)
    clip('Ready', 'ready', lambda B: idle(B, loop_len(style, 5.0), style, [end.centre, np.array([0.0, 1.0, -8.0])]),
         loop=True)
    at = end.old_at()
    front = end.face < 0
    # (a nose's: his feet close and his knees ahead of him, not out to his sides: clear of the new nose's men holding
    # it at its sides)
    worker = crouch(solver, at, end.yaw_fit, depth=0.85, lean=0.2, width=OLD_CROUCH_W, toe_out=0.15) if front else \
        standing(solver, style, at, end.yaw_fit)
    if front:
        for s_, x in (('l', 1.0), ('r', -1.0)):
            worker.foot[s_].pole = point_at(worker.ground, worker.yaw, (x * OLD_KNEES_OUT, 0.6, 1.0))
    if not front:
        worker.lean += 0.25

    def go(B):
        B.walk(end.old_in + [at], style.hurry_speed, style.gait, end_yaw=end.yaw_fit)
        B.mark('reach')   # (his Unplug's walk the same: from where he waits, old_rest)
        drill_fasteners(B, end, solver, style, at, end.yaw_fit, worker)
        # the drill back in its holster
        stow_drill(B, solver, worker.copy(), DRAW_LEAST, 0.2)
    ready = st.cur
    clip('Go', 'undo', go)
    # a repair of his end's dents alone (the port's DentsGo, MendIn, Mend, MendUp and Home: crew_jobs.c body_dents):
    # out from where he waits to the car's end with nothing to undo and no tool in his hands, down on his knee there,
    # his gestures (gt_mend.py), up where he knelt, then his walk home from there with nothing in his hands (made
    # beside his other clips: his Plug goes on from his Go's end)
    pos_fit, rot_fit = end.fit_pose()
    sg = 1.0 if float(np.dot(at - pos_fit, rot_fit[:, 0])) >= 0 else -1.0
    go_end = st.cur
    st.cur = ready
    kneel_at = kneel_ground(end.dents(), solver, style, at, end.yaw_fit)
    clip('DentsGo', 'dents_go', lambda B: B.walk(end.old_in + [kneel_at], style.walk_speed, style.gait,
                                                 end_yaw=end.yaw_fit))
    site = MendSite(end.dents(), solver, style, st.cur, sg, 0, 0.0, drill_at, kneels=True)
    # (his hands on the reference car's face there hold the car: the port brings them onto the real car's body)
    on_car = (site.pos, site.rot, np.asarray(end.dents().half))
    clip('MendIn', 'mend_in', lambda B: mend_in(B, site)).on_car = on_car
    for name, gesture in KNEEL_GESTURES:
        clip('Mend', name, lambda B, gesture=gesture: gesture(B, site), loop=True).on_car = on_car
    clip('MendUp', 'mend_up', lambda B: mend_up(B, site)).on_car = on_car
    clip('Home', 'home', lambda B: B.walk(end.old_out + [end.old_back], style.walk_speed, style.gait,
                                          end_yaw=end.old_back_yaw))
    st.cur = go_end

    def plug(B):
        # both hands on it, pulled off (OffAt), carried to the garage's side and laid there
        s0 = B.cur
        pos, rot = end.fit_pose()
        # (back to its middle from its last fastener; a nose's: a little nearer it, to reach down to its lip)
        grab_at = at + np.array([0.0, 0.0, NOSE_GRAB_NEARER if end.face < 0 else 0.0])
        t1 = shift_body(s0.copy(), grab_at - s0.ground)
        hold_old(t1, end, pos, rot)
        B.to(0.45, t1)
        B.mark('grab')

        def pull(u, t, s):
            b = t1.copy()
            k = ease(u)
            p = pos + (UP * 0.05 + np.array([0.0, 0.0, -end.face * 0.28])) * k
            hold_old(b, end, p, rot)
            b.lean = t1.lean - 0.15 * k
            return b
        B.act(0.6, pull)
        B.mark('off')
        # (a step back with it before he turns away: it clears the car's end)
        st_up = standing(solver, style, B.cur.ground - forward_of(B.cur.yaw) * 0.25, B.cur.yaw)
        carry_old(st_up)
        p1, r1 = B.cur.props['piece']
        B.to(0.7, st_up, fn=lambda bb, u: _piece_lerp(bb, p1, r1, u, carry_old), order='lr')
        lay_at = end.old_spot - unit(end.old_spot - end.old_way[-1]) * (end.half[2] + 0.32)
        n0 = len(B.frames)
        B.walk(end.old_way + [lay_at], style.walk_speed, style.gait, fn=carry_old)
        # (clear of the car's end once he is that far from where he worked: the new one's men set off then)
        off = [n0 + i for i, f in enumerate(B.frames[n0:])
               if np.linalg.norm((f.ground - at)[[0, 2]]) > OLD_CLEAR_M[end.name]]
        B.events['clear'] = round(((off or [len(B.frames)])[0] - 1) / FPS, 4)
        s2 = B.cur
        lay = crouch(solver, s2.ground, s2.yaw, depth=0.8)
        pg, rg = end.ground_pose(end.old_spot, s2.yaw)
        lay.props['piece'] = (pg, rg)
        p2, r2 = s2.props['piece']
        B.to(0.8, lay, fn=lambda bb, u: _lay(bb, p2, r2, pg, rg, u))
        B.mark('laid')
        t3 = standing(solver, style, s2.ground, s2.yaw)
        t3.props['piece'] = (pg, rg)
        B.to(0.5, t3)
        B.walk([end.old_rest], style.walk_speed, style.gait,
               end_yaw=facing(end.old_rest, end.centre * np.array([1, 0, 1])))
    clip('Plug', 'take_off', plug)
    clip('Fill', 'wait', lambda B: idle(B, loop_len(style, 4.0), style, [end.centre]), loop=True)

    def screw(B):
        B.walk(end.old_in + [at], style.hurry_speed, style.gait, end_yaw=end.yaw_fit)
        drill_fasteners(B, end, solver, style, at, end.yaw_fit, worker, turns_dir=-1.0)
        t1 = standing(solver, style, end.old_rest, facing(end.old_rest, end.centre * np.array([1, 0, 1])))
        B.mark('screwed')
        # (up from his crouch, the drill back in its holster on the way, then his wait there: OLD_AFTER_SCREW_S)
        stow_drill(B, solver, standing(solver, style, at, end.yaw_fit), 0.4, 0.2)
        B.mark('wait')
        if OLD_AFTER_SCREW_S[end.name]:
            idle(B, OLD_AFTER_SCREW_S[end.name], style, [end.centre])
        B.mark('leave')
        B.walk(end.old_out + [end.old_rest], style.walk_speed, style.gait, end_yaw=t1.yaw)
    clip('Unplug', 'screw', screw)
    clip('Done', 'done', lambda B: idle(B, loop_len(style, 5.0), style, [end.centre, np.array([1.4, 1.6, 0.6])]),
         loop=True)

    looks_home = [end.old_spot + UP * 0.2, end.old_spot + UP * 1.2]

    def back(B):
        # home beside the old one where he laid it (it stays there: the port draws it there, crew_jobs.c end_pieces),
        # his hands free, a look at it there; before (the coordinator's review of 15 December 2026): he squatted to
        # it, took it up and stood squatting at his place with it in his arms through his End, the port drawing
        # nothing there (nor anything at all when his end's piece had come off on the track)
        if end.name == 'Rear':
            # (the new wing's men leave first: they stood between him and his old one)
            idle(B, BACK_AFTER_S, style, [end.old_spot])
        B.walk([end.old_back], style.walk_speed, style.gait, end_yaw=end.old_back_yaw)
        B.mark('pick')
        idle(B, OLD_BACK_S[end.name] - B.t, style, looks_home)
        if OLD_BACK_S[end.name] - B.t > 0.5 / FPS:
            B.hold(OLD_BACK_S[end.name] - B.t)   # (the wait's own length rounded: its last frames)
    clip('Back', 'back', back)
    clip('End', 'end', lambda B: idle(B, loop_len(style, 5.0), style, looks_home), loop=True)
    # the moments the port reads, each in its step's clip: the old piece taken in his hands and off the car (Plug),
    # him clear of the car's end and the piece laid down (Plug), him beside it again on his way home (Back), the new one
    # screwed, his wait there and him away from the car's end (Unplug), him at the car's end (Go, Unplug:
    # crew_frame.c piece_weight)
    st.keys = ['Kind=Body', 'Piece=%s' % end.name, 'Job=Old', 'Anchor=%s' % end.name, 'Lite=0', 'StopGo=0',
               'PieceNode=piece'] + ['%s=%.3f' % (k, st.marks[m][1]) for k, m in
                                     (('GrabAt', 'grab'), ('OffAt', 'off'), ('ClearAt', 'clear'), ('LaidAt', 'laid'),
                                      ('PickAt', 'pick'), ('ScrewedAt', 'screwed'), ('ReachAt', 'reach'),
                                      ('WaitAt', 'wait'), ('LeaveAt', 'leave'))]
    if end.name == 'Rear':
        # (his ways to the car and away cross the air-jack man's, and pass between him at the lance and the new one's
        # far man)
        st.keys.append('JackCross=Go,Steady,Plug,Unplug,Back')
    st.meshes = ['prop_drill']
    st.nodes = ['piece']
    return st


def hold_old(man, end, pos, rot):
    """His two hands on the old piece on the car, a shoulder's width apart: under its edge on his side (a nose's: flat
    on its front face low down, the fingers curled under its lip, so that he need not bend in under it)."""
    hw, hh, hd = end.half
    into = rot[:, 2] * end.face
    for s, x in (('l', 0.30), ('r', -0.30)):
        xx = x if end.face > 0 else -x
        if end.face < 0:
            p = pos + rot @ np.array([xx, -hh + LIP_GRIP_Y, hd + GLOVE_OFF])
            man.hand[s] = hand_on(p, -UP, unit(into))
            man.grip[s] = 0.2   # (his fingertips just under its lip: not curled in under the car)
        else:
            p = pos + rot @ np.array([xx, -hh - 0.005, -hd * 0.7])
            man.hand[s] = hand_on(p, unit(into - UP * 0.2), UP)
            man.grip[s] = 0.85
    man.props['piece'] = (pos, rot)
    man.props.pop('drill', None)
    man.held.pop('drill', None)
    return man


def _piece_lerp(bb, p0, r0, u, then):
    then(bb)
    p1, r1 = bb.props['piece']
    k = ease(u)
    bb.props['piece'] = (lerp(p0, p1, k), slerp(r0, r1, k))
    return bb


def _lay(bb, p0, r0, p1, r1, u):
    k = ease(u)
    bb.props['piece'] = (lerp(p0, p1, k), slerp(r0, r1, k))
    return bb


# ---- the new piece's two men

def make_pair(solver, styles, roles, end):
    """Both men's stories at once (they walk in step and hold one piece)."""
    yaw_home = math.pi / 2
    home_c = end.garage
    gait = styles[0].gait
    a0 = standing(solver, styles[0], home_c + end.across(yaw_home) * MEN_APART, yaw_home)
    b0 = standing(solver, styles[1], home_c - end.across(yaw_home) * MEN_APART, yaw_home)
    sts = [Story(solver, roles[0], styles[0], a0), Story(solver, roles[1], styles[1], b0)]
    for st in sts:
        st.piece_half = end.half
    tc, tr = end.ground_pose(home_c, yaw_home)
    trestle = (np.array([tc[0], 0.62, tc[2]]), tr)
    for st in sts:
        st.cur.props['piece'] = trestle

    def both(step, suffix, fn, loop=False):
        """fn(BA, BB) builds both clips together."""
        BA = Builder(solver, sts[0].cur, 'gt_%s_%s' % (roles[0], suffix), loop)
        BB = Builder(solver, sts[1].cur, 'gt_%s_%s' % (roles[1], suffix), loop)
        fn(BA, BB)
        for st, Bx in zip(sts, (BA, BB)):
            st.clip(step, suffix, lambda B, Bx=Bx: _copy(B, Bx), loop, settle=not loop)

    def idle2(dur_base, looks, extra=None):
        def fn(BA, BB):
            for B, s in ((BA, styles[0]), (BB, styles[1])):
                idle(B, loop_len(styles[0], dur_base), s, looks, extra=extra)
        return fn

    both('Garage', 'garage', idle2(6.0, [np.array([-2.0, 1.2, 0.0])]), loop=True)

    def out(BA, BB):
        # lifted off the trestle together, carried out between them, laid down beside the stall (the nose's men
        # wait for the far side's men with their hands on their ends of it: ready_to_lift)
        ready = end.name == 'Front'
        for B, s, sg in ((BA, styles[0], 1.0), (BB, styles[1], -1.0)):
            if ready:
                ready_to_lift(B, end, solver, s, trestle, sg)
            else:
                let_pass(B, s, end)
        lift_and_carry(BA, BB, end, solver, styles, trestle,
                       [end.garage + np.array([0.5, 0.0, 0.0]), end.wait], gait, end.wait_yaw, 'out', ready=ready)
        lay_down(BA, BB, end, solver, styles, end.wait, end.wait_yaw)
    both('Out', 'out', out)
    both('Ready', 'ready', idle2(5.0, [end.centre, np.array([0.0, 1.0, -8.0])],
                                 extra=lambda bb, t: bb), loop=True)

    def go(BA, BB):
        # up with it, round to the car, fitted (FitAt)
        fit_c = np.array([0.0, 0.0, end.fit_z])
        # (a nose lowered towards the car's height as they come to it: before (the coordinator's review of 14 December
        # 2026) carried at their arms' hang right to the car, the near man's head came up into the board held over
        # its nose)
        lift_and_carry(BA, BB, end, solver, styles, None, end.go_way + [fit_c], gait, end.yaw_fit, 'go', fast=True,
                       turn_first=end.face < 0, down_to=NOSE_ARRIVE_Y if end.face < 0 else None)
        fit(BA, BB, end, solver, styles)
    both('Go', 'fit', go)

    def hold(BA, BB):
        for B, s, sg in ((BA, styles[0], 1.0), (BB, styles[1], -1.0)):
            pos, rot = end.fit_pose()
            idle(B, loop_len(styles[0], 3.0), s, [end.centre], amount=0.4,
                 extra=lambda bb, t, sg=sg: hold_piece(end, bb, pos, rot, sg, flat=1.0))
    both('Fill', 'hold', hold, loop=True)

    def release(BA, BB):
        for B, s, sg in ((BA, styles[0], 1.0), (BB, styles[1], -1.0)):
            s0 = B.cur
            # (a nose's: back from it; a rear wing's: out to the car's corners, the air jack's man behind them)
            if end.face < 0:
                back = s0.ground - forward_of(end.yaw_fit) * 0.55
            else:
                out, behind = REAR_STEP_BACK[sg]
                back = s0.ground + np.array([sg * out, 0.0, -behind])
            t1 = standing(solver, s, back, end.yaw_fit)
            pos, rot = end.fit_pose()
            t1.props['piece'] = (pos, rot)
            B.to(0.7, t1)
            B.mark('off')
    both('Unplug', 'step_back', release)

    # their work on it through the rest of a long repair (gt_mend.py): down at it once, their gestures there (the
    # port plays each man's in his own order), up once
    sites = [MendSite(end, solver, s, st.cur, sg, k, MEND_STEP_IN)
             for k, (st, s, sg) in enumerate(zip(sts, styles, (1.0, -1.0)))]
    both('MendIn', 'mend_in', lambda BA, BB: [mend_in(B, S) for B, S in zip((BA, BB), sites)])
    for name, gesture in NEW_GESTURES:
        both('Mend', name, lambda BA, BB, gesture=gesture: [gesture(B, S) for B, S in zip((BA, BB), sites)],
             loop=True)
    both('MendUp', 'mend_up', lambda BA, BB: [mend_up(B, S) for B, S in zip((BA, BB), sites)])
    both('Done', 'done', idle2(5.0, [end.centre, np.array([1.4, 1.6, 0.6])]), loop=True)

    def back(BA, BB):
        for i, (B, s, home) in enumerate(((BA, styles[0], a0.ground), (BB, styles[1], b0.ground))):
            way = [np.array([-3.0, 0.0, home[2]]), home]
            if end.name == 'Rear':
                idle(B, PAIR_BACK_AFTER_S, s, [np.array([0.0, 1.0, 6.0])])   # (the air-jack man by first)
                if B.cur.ground[0] > 0:
                    # (the far one across behind the car: behind the air-jack man's lance and where he waits while
                    # the car is up, ahead of the old wing's man waiting by the garage)
                    way = REAR_WAY_BEHIND + [home]
            else:
                way = FRONT_WAY_AHEAD[i] + [home]
            n0 = len(B.frames)
            B.walk(way, s.walk_speed, s.gait, end_yaw=yaw_home)
            # (past the old piece's man's way to the car once he stays that far from it: his next round waits)
            near = [n0 + k for k, f in enumerate(B.frames[n0:])
                    if way_dist(f.ground, [end.old_rest] + end.old_in + [end.old_at()]) < PAST_M]
            B.events['past'] = round((near[-1] + 1 if near else 0) / FPS, 4)
    both('Back', 'back', back)
    both('End', 'end', idle2(5.0, [np.array([-2.0, 1.2, 0.0])]), loop=True)
    for i, st in enumerate(sts):
        st.keys = ['Kind=Body', 'Piece=%s' % end.name, 'Job=New', 'Lead=%d' % (1 - i), 'Anchor=%s' % end.name,
                   'Partner=%s' % roles[1 - i], 'Lite=0', 'StopGo=0', 'PieceNode=piece',
                   'LiftAt=%.3f' % st.marks['lift_go'][1], 'FitAt=%.3f' % st.marks['fit'][1],
                   'ClearAt=%.3f' % st.marks['past'][1]]
        if end.name == 'Rear':
            # (the air-jack man's walks behind the car that cross his own: the far one's ways cross the air-jack man's
            # to his place aside and back, the near one's his way from his post and home beside it; the far one's way
            # home crosses the old wing's man's too: he goes first)
            st.keys += ['AfterOld=1', 'JackCross=Go,Plug,Unplug'] if i == 0 else ['JackCross=Go,Back']
        st.meshes = []
        st.nodes = ['piece']
    return sts


def way_dist(p, way):
    """How far point p is from a way (its points in turn) on the ground."""
    best = math.inf
    for a, b in zip(way, way[1:]):
        ab, ap = (b - a)[[0, 2]], (p - a)[[0, 2]]
        k = min(1.0, max(0.0, float(ap @ ab) / max(float(ab @ ab), 1e-9)))
        best = min(best, float(np.linalg.norm(ap - ab * k)))
    return best


def _copy(B, Bx):
    B.frames[:] = Bx.frames
    B.events.update(Bx.events)
    B.post.extend(Bx.post)
    B._end(Bx.frames[-1])


def to_lift(solver, style, s0, end, rest, sg):
    """Man s0's pose with his hands on his end of the piece where it rests (rest: its pose), to lift it."""
    p0, r0 = rest
    low = rest[0][1] < 0.4
    t1 = crouch(solver, s0.ground, s0.yaw, depth=0.8 if low else 0.3, lean=0.3) if low else \
        standing(solver, style, s0.ground, s0.yaw)
    # (a nose on its trestle: bent over it, his hands on its top and on its end as on the ground, never squatting with
    # them under its bottom: the drawn nose's ends there are its wheel arches, open below; before (the coordinator's
    # review of 14 December 2026) he squatted 2.6 s with his hands in the air under them)
    return hold_piece(end, t1, p0, r0, sg, up=0.0 if end.face < 0 else None)


def ready_to_lift(B, end, solver, style, rest, sg):
    """The nose's man at the trestle, waiting for the far side's men to cross the lane ahead of the car (let_pass's
    wait): his hands on his end of the piece at once, then breathing, his look on the lane. Before (the coordinator's
    review of 14 December 2026): he waited upright as captured, his hands hanging onto the piece's middle."""
    B.to(0.55, to_lift(solver, style, B.cur, end, rest, sg))
    looks = [np.array([-2.6, 1.2, 2.8]), np.array([2.6, 1.2, 2.8])]

    def fn(b, t):
        acts.breathe(b, t, amount=0.6)
        return acts.glance(b, t, looks, LET_PASS_S, hold=0.6)
    B.hold(LET_PASS_S, fn)


def lift_and_carry(BA, BB, end, solver, styles, rest, centre_pts, gait, end_heading, label, fast=False,
                   turn_first=False, ready=False, down_to=None):
    """Both squat to the piece where it rests (rest: its pose; None: lying where they stand; ready: their hands on it
    already), lift it together, and carry it along centre_pts (in step: pair_walk, turn_first), turning to
    end_heading; down_to: its middle's height at their way's end, lowered to it over its last CARRY_DOWN_SHARE."""
    if rest is None:
        rest = BA.cur.props['piece']
    p0, r0 = rest
    low = rest[0][1] < 0.4
    for B, s, sg in ((BA, styles[0], 1.0), (BB, styles[1], -1.0)):
        if not ready:
            B.to(0.55, to_lift(solver, s, B.cur, end, rest, sg))
        B.mark('lift_' + label)
    hA, hB = BA.cur.copy(), BB.cur.copy()
    up = end.carry_y

    def lift(u, t, s, man, sg):
        b = man.copy()
        k = ease(u)
        # (drawn from where it rests to where they carry it, ahead of them, as it comes up: before (the coordinator's
        # review of 14 December 2026) a nose went 0.57 m off its trestle in a frame as it left it, their hands with it)
        pos, rot = piece_between(end, hA, hB, p0[1] + (up - p0[1]) * k)
        pos = lerp(p0, pos, k)
        pos[1] = p0[1] + (up - p0[1]) * k
        stand_up = standing(solver, styles[0 if sg > 0 else 1], man.ground, man.yaw)
        for sd in 'lr':
            # (standing up where his feet are: they stay planted)
            stand_up.foot[sd] = Limb(man.foot[sd].pos, stand_up.foot[sd].pole, man.foot[sd].orient)
        b = blend_body(man, solver.resolve(stand_up), k) if low else b
        loaded(b, k)
        # (a nose lifted off its trestle: his hands round its edges from its top to under it as it comes up)
        return hold_piece(end, b, pos, slerp(r0, rot, k), sg, up=k if end.face < 0 and not low else None)
    BA.act(0.7, lambda u, t, s: lift(u, t, s, hA, 1.0))
    BB.act(0.7, lambda u, t, s: lift(u, t, s, hB, -1.0))

    def place(a, b, u):
        k = 0.0 if down_to is None else ease(window(u, 1.0 - CARRY_DOWN_SHARE, 1.0))
        pos, rot = piece_between(end, a, b, up + (down_to - up) * k if k else up)
        loaded(a)
        loaded(b)
        hold_piece(end, a, pos, rot, 1.0)
        hold_piece(end, b, pos, rot, -1.0)
    speed = styles[0].hurry_speed * 0.8 if fast else styles[0].walk_speed * 0.95
    pair_walk(BA, BB, end, centre_pts, speed, gait, end_heading, place, turn_first)


def lay_down(BA, BB, end, solver, styles, spot, heading):
    """Both squat and lay the piece on the ground ahead of them."""
    pos, rot = BA.cur.props['piece']
    pg, rg = end.ground_pose(spot + forward_of(heading) * (end.half[2] + 0.30), heading)
    for B, sg in ((BA, 1.0), (BB, -1.0)):
        s0 = B.cur
        t1 = crouch(solver, s0.ground, s0.yaw, depth=0.8, lean=0.3)
        hold_piece(end, t1, pg, rg, sg)

        def down(bb, u, sg=sg):
            k = ease(u)
            return hold_piece(end, bb, lerp(pos, pg, k), slerp(rot, rg, k), sg)
        B.to(0.8, t1, fn=down)
        B.mark('laid')
        t2 = standing(solver, styles[0 if sg > 0 else 1], s0.ground, s0.yaw)
        t2.props['piece'] = (pg, rg)
        B.to(0.6, t2)


def fit(BA, BB, end, solver, styles):
    """The last bit: the piece brought onto its place on the car (a little high and out, then home)."""
    pos0, rot0 = BA.cur.props['piece']
    pf, rf = end.fit_pose()
    for B, s, sg in ((BA, styles[0], 1.0), (BB, styles[1], -1.0)):
        s0 = B.cur
        if end.face < 0:
            # (bent over it, his knees a little bent: never a squat under it)
            t1 = crouch(solver, s0.ground, s0.yaw, depth=NOSE_FIT_DEPTH, lean=NOSE_FIT_LEAN)
        else:
            t1 = standing(solver, s, s0.ground, s0.yaw)
            t1.lean += 0.15
        hold_piece(end, t1, pf, rf, sg)

        def bring(bb, u, sg=sg):
            # brought to its height off the car's end, then pushed home (a rear wing over the boot; a nose lowered
            # to its height first, out of the bonnet's way)
            if end.face < 0:
                kv, kh = ease(min(1.0, u / 0.5)), ease(max(0.0, (u - 0.5) / 0.5))
            else:
                kv, kh = ease(min(1.0, u / 0.65)), ease(max(0.0, (u - 0.35) / 0.65))
            p = pf + (pos0 - pf) * np.array([1.0 - kh, 1.0 - kv, 1.0 - kh])
            if end.face > 0:
                p = p + UP * 0.06 * math.sin(math.pi * kh)
            return hold_piece(end, bb, p, slerp(rot0, rf, ease(u)), sg, flat=ease(min(1.0, u / 0.25)))
        B.to(0.9, t1, fn=bring)
        B.mark('fit')


# ---- the corner man

# the corner man's knee spot (out from the car's middle, ahead of the hub), each side's: the near one kneels along the
# car facing its back, his right side to it (0.8 m from the new nose's near man fitting it), the far one faces the car
# (each his right hand to the arch)
CORNER_SPOT = {True: (1.28, 0.82), False: (1.57, 0.68)}
CORNER_LOOK_UP = 0.30  # m: where he looks, above the lower arm's joint
CORNER_ARM = (0.20, -0.14, 0.31)  # m: the lower arm's joint from the hub: in, down, ahead (in the arch, by the tyre)
# the wrench's bar out of the arch from the joint (outwards, up, forwards): the near one's along the car's side, the
# far one's (facing the car) steeper, his forearm over the sill
CORNER_BAR = {True: (0.885, 0.30, 0.0), False: (0.866, 0.50, 0.0)}
CORNER_GO_AFTER_S = 0.1    # s: his wait once the car stands
# s: his quick moves at the wheel (the clock runs: the jacks wait for him, crew_min_stop): down on his knee with the
# wrench aimed (his kneeling leg's foot first: his hips go down as it comes back under him, never all at once at the
# end), the wrench in along its bar; out of the arch, up from his knee in 0.65 s (in 0.5 s his hips rose 15 cm in a
# frame and his kneeling leg's foot came down sliding, 39 mm)
CORNER_KNEEL_S, CORNER_IN_S, CORNER_OUT_S, CORNER_UP_S = 0.6, 0.25, 0.2, 0.65
CORNER_PUMP_S = 0.5        # s: one pull and back of his wrench on the arm's bolt
CORNER_PUMPS = 3           # his pulls in one loop of his work (the jacks wait for one loop at least)
# m: on his way back this far from his place at the wheel he is out of the ways of the men who come after him (the near
# one where he waits ahead of his gun man's way out, the far one up the car's side past where the far side's wheel men
# come round the nose to go down it: gt_wheels.py FAR_GUN_OUT)...
CORNER_CLEAR = {True: 2.1, False: 2.0}
# s: ...that long before they come by (ClearAt: his wheel's gun man's way out and Close end as the jacks lift the car,
# which wait for it, crew_min_stop): the near gun man's way out passes 1 m from where the near one waits 1.8 s before
# it ends; the far one's reaches its turn ahead of the nose, 0.9 m from the far one then, 3.75 s before it ends (the
# far carrier's later); the windscreen man (the far side's) sets off then too
CORNER_CLEAR_LEAD = {True: 1.8, False: 3.75}
# s: the far one's wait in the garage at the call: the far side's gun man, carrier and windscreen man cross the stall
# first (he waits inside the ways they come down to their places)
CORNER_OUT_AFTER_S = 5.5
CORNER_AIM = 0.25          # m: the wrench out of the arch along its bar, before it goes in and after it comes out


def make_corner(solver, style, role):
    near = role.endswith('near')
    sx = -1.0 if near else 1.0
    w = 'FR' if near else 'FL'
    hub = GT.hub(w, lifted=False)   # (he works while the car stands on its wheels)
    # (the far one's at the back of the garage behind the windscreen man's, 1.1 m from it, at the end of their line
    # across the stall)
    home = np.array([GT.garage_x - 0.5, 0.0, -3.0]) if near else np.array([GT.garage_x - 1.05, 0.0, 3.65])
    # he waits beside his gun man, out of his and his carrier's way, and goes to the wheel and back round him: that one
    # comes to it once he is clear. The far one crosses the stall last of the far side's men, on his own line 2.9 m
    # ahead of the car (beyond the windscreen man's, within 3.2 m of the car's front with his arms: clear of a car
    # standing by ahead, the safety car parked 3.5 m ahead of the author's stall), and waits inside them ahead of the
    # nose; once done he goes up the car's far side outside the nose's crew and the windscreen man at his post (who
    # comes down that way only once he is clear), and home along that line: never through the nose's crew, nothing of
    # his in the car's way out
    if near:
        # (behind the board man's post, 0.8 m from it, and off the near gun man's way out: the wheel men come out at
        # their turn, once he is done)
        wait = np.array([-3.2, 0.0, -0.75])
        out_way = [np.array([-4.3, 0.0, 0.3]), wait]
        via = [np.array([-1.85, 0.0, -0.65])]
        # (once done, quickly out from under the board's pole and behind the board man, before the gun man comes out
        # (ClearAt), to wait ahead of the gun man's way, 0.9 m from it, and 0.8 m from the board man)
        done_at = np.array([-3.45, 0.0, -0.05])
        leave_way = [np.array([-1.7, 0.0, -0.55]), np.array([-2.4, 0.0, -0.65]), np.array([-3.1, 0.0, -0.55]), done_at]
        # (home once the wheel men are at the car (crew_jobs.c corner_segments), behind the board man and ahead of the
        # fuel man at his rig)
        home_way = [np.array([-4.2, 0.0, -0.45]), np.array([-5.3, 0.0, -1.4]), home]
    else:
        # (1 m and more from the windscreen man at his post, and his way to the wheel 0.95 m: 0.64 m on a car whose
        # glass stands 0.3 m nearer the car's middle than the clips')
        wait = np.array([0.15, 0.0, 1.35])
        line = [np.array([-6.5, 0.0, 2.9]), np.array([-2.6, 0.0, 2.9]), np.array([0.6, 0.0, 2.9])]
        out_way = line + [wait]
        via = [np.array([0.6, 0.0, 0.75]), np.array([1.35, 0.0, 0.35])]
        # (at once and at a jog up the car's side ahead of the far wheel men coming out at their turn, within the box:
        # never into the fast lane of a narrow pit lane; then home at a walk along the line he came by)
        up_side = [np.array([1.85, 0.0, 0.25]), np.array([1.85, 0.0, 1.3]), np.array([1.85, 0.0, 2.3]),
                   np.array([1.3, 0.0, 2.9])]
        leave_way = up_side
        # (into his place from behind it, along his line to the garage's back first: the nose's far new piece man comes
        # out of his place, 0.85 m ahead of it, as he comes home; GTPC at Brianza_ItalianGP, his wrench 20 mm into him)
        home_way = line[-2::-1] + [np.array([home[0], 0.0, line[0][2]]), home]
    # he kneels beside the front of the arch (where the gun man kneels later, by the hub), his arm in through the arch
    spot = np.array([sx * CORNER_SPOT[near][0], 0.0, hub[2] + CORNER_SPOT[near][1]])
    b = standing(solver, style, home, math.pi / 2)
    st = Story(solver, role, style, b)
    looks = [np.array([-2.0, 1.2, 0.0])]
    st.clip('Garage', 'garage', lambda B: idle(B, loop_len(style, 6.0), style, looks), loop=True)
    def out(B):
        if not near:
            idle(B, CORNER_OUT_AFTER_S, style, looks)
        B.walk(out_way, style.run_speed, style.gait, end_yaw=facing(wait, hub))
    st.clip('Out', 'out', out)
    st.clip('Ready', 'ready', lambda B: idle(B, loop_len(style, 5.0), style, [hub, np.array([0.0, 1.0, -8.0])]),
            loop=True)
    arm = hub + np.array([-sx * CORNER_ARM[0], CORNER_ARM[1], CORNER_ARM[2]])  # (the lower arm's joint)
    face = spot + np.array([-sx * 0.35, 0.0, -1.0]) if near else arm
    # (the far one facing the car: more upright, his head clear of the wing)
    knee = kneel(solver, spot, facing(spot, face), knee='r' if near else 'l', front=0.30, lean=0.45 if near else 0.3)
    # the wrench's bar from his grip in through the arch's opening to the joint, square to the car's side (its middle
    # within the opening: nothing of it through the wing)
    bar = CORNER_BAR[near]
    d = -unit(np.array([sx * bar[0], bar[1], bar[2]]))
    wing_z = hub[2] + 0.52
    wing = np.array([sx * (GT.half_w - 0.13), float(GT.bonnet_y(wing_z)) + 0.08, wing_z])  # his left hand on its top
    own_knee = solver.rig.chain(solver.pose(knee), 'calf_l')[1] + UP * KNEE_HAND_UP

    def wrench_at(bb, ang, out=0.0):
        """His wrench on the joint turned by ang (or out along its bar, out of the arch), his other hand on the wing."""
        rot = rot_y(math.atan2(d[0], d[2])) @ rot_x(-math.asin(d[1]))
        rot = rot @ axis_angle((0, 0, 1), ang)
        pos = arm - rot @ np.array([0.0, 0.0, WRENCH_TIP]) - d * out
        # (the wrench in his grip turned round: his grip on the wrench)
        bb.hand['r'] = hand_holding(pos, rot, held_from_grip(WRENCH_IN_GRIP))
        bb.grip['r'] = 0.9
        if near:
            # (the car on his right: his left hand on his own knee, never across him to the wing)
            bb.hand['l'] = hand_on(own_knee, forward(knee.yaw), -UP)
        else:
            bb.hand['l'] = hand_on(wing, unit(np.array([-sx, 0.0, -0.3])), -UP)
        bb.grip['l'] = 0.05   # (flat on the wing or the knee)
        bb.look = arm + UP * CORNER_LOOK_UP   # (at the arch's opening: his helmet clear of the wing)
        return bb

    def go(B):
        idle(B, CORNER_GO_AFTER_S, style, [hub])
        B.walk(via + [spot], style.run_speed, style.gait, end_yaw=knee.yaw)
        # down on his knee, the wrench aimed at the arch's opening, then in along its bar
        B.to(CORNER_KNEEL_S, wrench_at(knee.copy(), 0.0, out=CORNER_AIM), order='rl' if near else 'lr')
        B.to(CORNER_IN_S, wrench_at(knee.copy(), 0.0))
    st.clip('Go', 'go', go)

    def work(B):
        def fn(u, t, s):
            bb = knee.copy()
            ang = 0.9 * math.sin(math.pi * u * CORNER_PUMPS) ** 2
            wrench_at(bb, ang)
            acts.breathe(bb, t, amount=1.4)
            return bb
        B.act(CORNER_PUMP_S * CORNER_PUMPS, fn)
    st.clip('Fill', 'work', work, loop=True)

    def leave(B):
        B.to(CORNER_OUT_S, wrench_at(knee.copy(), 0.0, out=CORNER_AIM))   # (the wrench drawn out of the arch first)
        c = B.cur
        up = stand(solver, c.ground, c.yaw)
        up.props, up.held, up.look = dict(c.props), dict(c.held), c.look
        B.to(CORNER_UP_S, up, order='rl' if c.foot['r'] is not None and c.foot['r'].mid is not None else 'lr')
        n0 = len(B.frames)
        # (hurried: out of the wheel men's ways before they come)
        if near:
            B.walk(leave_way, style.run_speed, style.gait, end_yaw=facing(done_at, hub))
            # (and waits there while the near wheel men come out: his Unplug is as long as his ClearAt and more, or the
            # port would take all of it for his clear, crew_jobs.c corner_clear_s)
            idle(B, CORNER_CLEAR_LEAD[near] + 0.3, style, [hub])
        else:
            B.walk(leave_way, style.run_speed, style.gait)
            B.walk(home_way, style.walk_speed, style.gait, end_yaw=math.pi / 2)
        # (on his way and out of theirs: his gun man sets off for the wheel then, and finds it clear)
        off = [n0 + i for i, b in enumerate(B.frames[n0:])
               if np.linalg.norm((b.ground - spot)[[0, 2]]) > CORNER_CLEAR[near]]
        B.events['clear'] = round(((off or [len(B.frames)])[0] - 1) / FPS + CORNER_CLEAR_LEAD[near], 4)
    st.clip('Unplug', 'leave', leave)
    st.clip('Done', 'done', lambda B: idle(B, loop_len(style, 5.0), style, [hub] if near else looks), loop=True)
    def back(B):
        # (the car gone: home from the garage's side; the far one is home already)
        if near:
            B.walk(home_way, style.walk_speed, style.gait, end_yaw=math.pi / 2)
        else:
            idle(B, 1.0, style, looks)
    st.clip('Back', 'back', back)
    st.clip('End', 'end', lambda B: idle(B, loop_len(style, 5.0), style, looks), loop=True)
    # (HomeEarly: the near one's way home stays on the garage's side, clear of the car: home before the release of a
    # long stop)
    st.keys = ['Kind=Corner', 'Anchor=%s' % w, 'Lite=0', 'StopGo=0'] + (['HomeEarly=1'] if near else []) + [
        'ClearAt=%.3f' % st.marks['clear'][1]]
    st.meshes = ['prop_wrench']
    return st


_PAIRS = {}


def make(solver, style, role):
    """One role's story; the new piece's two men are made together (the second taken from the first's making)."""
    from style import Style
    if role.startswith('corner'):
        return make_corner(solver, style, role)
    end = End('Front' if role.startswith('nose') else 'Rear')
    if role.endswith('old'):
        return make_old(solver, style, role, end)
    pre = role.split('_')[0]
    key = (id(solver), pre)
    if key not in _PAIRS:
        roles = (pre + '_a', pre + '_b')
        _PAIRS[key] = dict(zip(roles, make_pair(solver, [Style(r) for r in roles], roles, end)))
    return _PAIRS[key][role]

