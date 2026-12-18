# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""The two men of a side (crew.ini Kind=Gun and Kind=Carrier, Wheel=first,second): the gun man kneels at the first
wheel, runs the nut off once the car is up (his gun's socket turning), pulls the old wheel and lets it roll clear, runs
the new one's nut on, then does the second wheel; the carrier brings each new wheel (standing by its hub, lifted onto
it). In GT the wheel men wait in their garage, each with one new wheel standing at his left, and come out only at
their turn (crew.ini OutAtTurn=1: their way out ends as their side's first wheel goes up, never before the car
stands; a side with no tyre to change stays in): each runs his wheel rolled beside him straight to its corner, once
(roll_out): the gun man his first wheel's, let go by its hub, the carrier his second wheel's, stood by its hub, then on
to his place at the first wheel, where he takes the one his gun man let go. A new wheel off its hub stands on its
tread next to its own hub; an old one rolls clear and falls flat beside the car (OldRoll; docs/PORTING.md, "The wheels
on the ground"). The garage's side (near: -X) does the front wheel first. The far side has only a narrow strip
between the car and the fast lane, where two men cannot pass each other: its work is the near side's turned round (the
rear wheel first, the gun man behind each axle, the carrier ahead of it), so that every man there walks only away from
the one behind him; its men cross ahead of the nose inside the box once the car stands and bring their wheels down its
far side (docs/PORTING.md, "The GT set's places in the box").
"""
import copy
import math

import numpy as np

import acts
import mocap_work
from body import Limb, hand_flat, hand_holding, held_from_grip
from car import GT
from gt_common import (Story, gun_in_right, gun_on_nut, idle, lane_back, loop_len, socket_spin,
                       standing, turned_to_look, wheel_held, wheel_upright)
from mathx import axis_angle, ease, forward, left_of, lerp, rot_y, slerp, smooth, unit, window, wrap_angle
from mocap_walk import as_act
from motion import FPS, PIVOT_FROM, blend_body, blend_limb, take_placed
from postures import crouch, facing, kneel
from props import GUN_RIGHT

UP = np.array([0.0, 1.0, 0.0])
WHEEL_SIDE_HOLD = 1.0    # the hands' slope up and down from the middle of an upright wheel's near half (45 degrees)
WHEEL_EDGE_HANDS = 0.10  # m: each hand from the middle of a lying wheel's near edge (inside his knees)
WHEEL_SHOULDER = 0.6     # of the tyre's half width: his fingers round its tread's near shoulder, its face towards him


FAR_KNEEL_X = 1.58  # m: the far gun man kneels this far from the car's middle (kneel_spot)
FAR_CLEAR_X = 1.80  # m: the far side's men wait this far from the car's middle once their wheels are done (the same)
# The wheel men wait in the garage, each with one new wheel standing at his left, his hand on its top (the gun men
# their guns in their right hands), while the car comes and is fuelled, and come out at their turn only (crew.ini
# OutAtTurn: at their places as their side's first wheel goes up, never before the car stands: the author's rule of
# 10 December 2026, as GT crews do), running with their wheels rolled beside them, each straight to the corner where
# his wheel goes and once only: the gun man his first wheel's (stood by its hub there, then to his place by it), the
# carrier his second's (stood by its hub, then to his place at the first wheel, where his gun man's stands). The far
# side's (lane side) go round the car's nose together, the gun man first (the farther, to the rear wheel), his carrier
# CARRIER_FAR_AFTER_S behind him: their middles this far ahead of the car's front as they cross it, their wheels
# between them and it and clear of the board man's shins beside the nose (the room ahead of the nose: crew.ini
# FrontRoom), then down its side (the windscreen man home before: crew_jobs.c screen_segments); the near carrier
# leaves at his own time (his way the longer: at his place as the first wheel goes up), ahead of the fuel man going
# back to his rig
FAR_OUT_Z = 1.00
CARRIER_FAR_AFTER_S = 0.35   # s: the far carrier out of the garage this long after his gun man (OutAfter)
# the far side's ways out of the garage round the car's nose (their last points the places their wheels stand by
# their hubs): the gun man's down to the rear wheel along this line from the car's middle, his gun hand and his
# shoulders inside the box's lane-side edge where the fast lane comes nearest (the author's stop at Brianza: 2.25 m),
# their wheels rolled between them and the car; the carrier's to the front wheel, turning down along the car as he
# comes to it. Before (the author's review of 12 December 2026): along 2.10 m, an arm in the fast lane.
FAR_RUN_X = 1.80
# (the gun man's turn down the car's side at its nose: its outside foot inside that edge)
FAR_TURN_X = 1.78
FAR_GUN_OUT = [np.array([-2.6, 0.0, FAR_OUT_Z]), np.array([1.2, 0.0, FAR_OUT_Z]), np.array([FAR_TURN_X, 0.0, -0.1]),
               np.array([FAR_RUN_X, 0.0, -2.6])]
# m: the near gun man lets his front wheel go this much farther back than its carrier's place before it: he stops
# behind the board man's place, his gun out of it, and walks on to his kneeling place outside the board's pole
NEAR_GUN_BACK = 0.15
FAR_TYRE_OUT = [np.array([-2.6, 0.0, FAR_OUT_Z]), np.array([1.0, 0.0, FAR_OUT_Z])]
# their ways on once their wheels stand: the gun man's past its outside to his place behind its hub, a step out
# first (his knees clear of its tread: the wheel let go as it rolled, its carrier turning it to its hub as he takes
# it: no stop to turn it), the carrier's out round his and down outside the car's side to his place at the rear one
FAR_GUN_PAST = [np.array([1.80, 0.0, -3.45]), np.array([1.78, 0.0, -3.95])]
FAR_TYRE_ON = [np.array([1.80, 0.0, -0.95]), np.array([1.82, 0.0, -2.45])]
# the wheel men's places at their turn, each at his own wheel: the far gun man at his first wheel's kneeling place, a
# little out and back from it (his knee then goes down there)
FAR_GUN_READY = (0.15, 0.10)   # m: out and back from his first kneeling place
# where the far side's men are, out of the car's way as it leaves (it turns out across the far side at once, its side
# by the front wheel swung out, by the rear one hardly: at Brianza it covers the far side's strip as far as 2 m behind
# the front hubs), while the jacks come down (the author's rule of 10 December 2026: a real lane-side man steps back a
# metre or so out of the car's way, never round its nose): the carrier a step straight out from the wheel he has put
# on first (FAR_TYRE_STEP), while his gun man screws, then turned down the car; the gun man, his wheel done, up from
# his knee and down the car's side to the rear of the corner (FAR_GUN_CLEAR); his carrier behind him once he is on his
# way (FAR_TYRE_GO_S from the carrier's Signal2's start: his gun man's Screw2 ends 0.87 s into it, he walks off
# 0.7 s later), never past him
# kneeling (the strip is too narrow at Le Mans) nor turning by the fast lane: both turned down the car there (the
# carrier's step 0.9 m out from the car's side: before (12 December 2026) 1 m, his chest 43 mm over the fast lane's
# edge at the author's GTPC stall as he stepped back)
FAR_TYRE_STEP = np.array([1.98, 0.0, -0.45])
FAR_TYRE_CLEAR = np.array([2.05, 0.0, -2.25])
FAR_GUN_CLEAR = np.array([2.15, 0.0, -3.10])
FAR_TYRE_GO_S = 1.9
# s: the far carrier's ways to his second wheel (Move after his first, Pickup when his first was not changed) and out
# of the car's way after it (Signal2: crew.ini Clear), played within the times they took before his places came in by
# the car (FAR_BY_X, 14 December 2026: 0.03 to 0.10 s longer each, an AI's stop 0.03 s longer): the stop's time sets
# his pace, never the other way
FAR_MOVE_S, FAR_PICKUP_S, FAR_CLEAR_S = 2.733, 3.533, 3.40
# the carriers' ways from their first wheel to their second's new one, outside their gun men's: the near one's round
# his gun man's way to the rear wheel, wide of its new wheel standing by its hub (his feet 0.45 m and more from its
# tread's outer edge), the far one's up the car's side outside the front one's new wheel standing by its hub
NEAR_SECOND_WAY = [np.array([-2.95, 0.0, -3.75])]
FAR_SECOND_WAY = [np.array([1.82, 0.0, -2.0]), np.array([1.82, 0.0, -0.75])]
# the near carrier's way out from the rear wheel he has stood by its hub to his place at the front one: round the fuel
# man filling, wide of him
NEAR_OUT_WAY = [np.array([-2.80, 0.0, -3.08])]
# m: the near gun man kneels this far ahead of the rear wheel's axle (0.48 at the others): his knee clear of the new
# wheel his carrier brings in from behind him
NEAR_REAR_KNEEL_AHEAD = 0.54
# m: and the far gun man this far behind the front wheel's axle: his head clear of his carrier's hand round the back
# of the new wheel as it comes onto the hub (0.48: 21 mm into it with Le Mans's Jaguar)
FAR_FRONT_KNEEL_BEHIND = 0.53
STEP_BACK_EACH = 0.40   # m: each step back of his (both feet) as he steps out of the car's way facing it
# The wheels off their hubs stand on their treads by them, as a crew sets them down (docs/PORTING.md, "The wheels on
# the ground").
NEAR_BY_X = 2.15     # m: the near side's new wheels stand by their hubs, their carrier this far from the car's middle
                     # (his Mount's way in to the hub one step at most: MOUNT_STEP_M; the wheel clear of the old one
                     # pulled off its hub)
FAR_BY_X = 1.80      # m: the far side's, each stood straight in front of him across the car as it goes on its hub
#                      (its tread 75 mm from the car's side, the side's walks outside it: FAR_RUN_X)
# m: the far side's new wheels stand this far ahead of their hubs (the old ones pulled straight out past them)
FAR_BY_AHEAD = {1: 0.75, 2: 0.70}
# m: their carrier this far behind a rear hub as he stands its wheel by it (the near one: 0.6 m and more from the fuel
# man filling ahead of him, whatever the real car's filler and hub, gt_fuel.py STAND_OFF)
REAR_BY_BACK = {'near': 0.78, 'far': 0.70}
# down to a wheel standing before him: bent at the hips, his knees apart and little bent (clear of its face)
PICK_CROUCH = dict(depth=0.28, lean=1.3, width=0.28)
BY_AHEAD = 0.50      # m: a wheel standing by, in front of its man
# An old wheel pulled off its hub is let down onto its tread in front of the gun man, OLD_OUT out from the hub, and
# pushed off along the car past him, between his knees and the car's side: his hands on it as far as OLD_PUSH_M, then
# it rolls on by itself, straight on past his knees (OLD_PASS from the hub), then turning out (OLD_TURN_R) till its rim
# is turned OLD_TURN from the car's side, slows to a stop OLD_REST_X from the car's middle and falls over outwards
# (OLD_TIP_S) to lie flat beside the car, face up, about a metre along from its hub (OldRoll): never lifted round him
# (a wheel and tyre weighs about 23 kg). As the reference crew lays its old wheels (docs/PORTING.md, "The GT set's
# windscreen, air jack and damage crews"): flat about 1.9 m from the car's middle, its whole tyre inside the box's
# lane edge, out of the car's way out and of the men's places. Each by the side's key and the wheel (1 its first, 2 its
# second: the near side's FR then RR, the far side's RL then FL); every one alike (the far side's turned round) but
# the near front one: rolled straight on and laid nearer the car, inside the board man beside its nose (gt_board.py).
OLD_OUT = 0.32
# m along the car from its hub (past his down knee's foot before it turns out; the far front one 0.17 m farther than
# before (the coordinator's review of 14 December 2026): it lay 0.39 m from the far gun man's toes where he waits,
# FAR_GUN_CLEAR, which the real car at Brianza_JR brought to them)
OLD_PASS = {('near', 1): 0.85, ('near', 2): 0.52, ('far', 1): 0.55, ('far', 2): 0.72}
OLD_TURN_R = {('near', 1): 0.8, ('near', 2): 0.8, ('far', 1): 0.8, ('far', 2): 0.8}   # m: then turning on this radius
OLD_REST_X = {('near', 1): 1.30, ('near', 2): 1.55, ('far', 1): 1.50, ('far', 2): 1.50}
# radians about the upright: its rim turned from the car's side, outwards and away from the hub
OLD_TURN = {('near', 1): 0.4, ('near', 2): 0.4, ('far', 1): 0.4, ('far', 2): 0.15}
OLD_TIP_S = 0.55     # s: its fall from standing to lying flat (faster and faster, as it falls)
# A real GT corner (the user's, 10 December 2026): the nut off in about a second, the old wheel off and the new one on
# in about a second and a half, the new one on the moment the old one is off its hub, screwed at once in about a
# second (the carrier's Mount starts as the old wheel's way leaves room: FreeAt, wheels_clear)
GUN_ON_S = 0.15      # s: his gun onto the nut
GUN_SPIN_S = 0.5     # s: the nut run off
GRAB_S = 0.2         # s: his left hand round onto the old wheel's tread
OLD_DROP_S = 0.05    # s: let down from the hub onto its tread (let go onto it)
OLD_PUSH_M = 0.2     # m: his hands on it this far as he pushes it off
OLD_PUSH_V = 4.0     # m/s: its speed as it leaves his hands (slowing to a stop where it rests)
OLD_PULL = 0.32      # m: pulled this far off its hub along its axle
OLD_PULL_FWD = 0.22  # m: and this far along the car as it comes off (straight out first, past the hub's spigot), on
                     # its way: the new wheel's way in clear the sooner (its roll's way from there the same, OLD_PASS)
OLD_PULL_S = 0.3     # s: its pull
OLD_GUN_UP_S = 0.25  # s: his gun back up at the hub once his hand is off the wheel
PULL_BACK = 1.0      # radians: his left hand on the old wheel's tread this far round from its top, away from him
                     # (low enough on its back that his fingers and arm stay out of the wheel's arch)
PUSH_BACK = 1.45     # radians: and this far once he has pushed it off (his arm out along the car, his palm behind it)
PUSH_FOLLOW = 0.15   # m: his hand on after it as he takes it off, HAND_BACK back towards him, HAND_LOW lower
HAND_BACK, HAND_LOW = 0.12, 0.08
PULL_IN = 0.04       # m: and this far in from its outer face
PULL_GRIP = 0.35
# m: the gun's handle (his right fist) from his right hip as he pulls the old wheel: out to his right, ahead, down
GUN_ASIDE = (0.12, 0.06, 0.12)
GRAB_ROUND = 0.10    # m: his left hand's arc out and up round the old wheel's face, onto its tread and off it
OLD_PUSH_TWIST = 0.30  # radians: his chest turned after it as he pushes it to his side
ROLL_STEP = 0.01     # m between the points of an old wheel's way (OldRoll)
NEAR_CLOSE_S = 0.6   # s: the near carrier's close: his wheel stands by its hub already
# the new wheels stood by their hubs by the men who brought them, by (the side's key, the wheel: 1 or 2): the first by
# the gun man (crew.ini Carry spans of two men: his ends where he lets it go, his carrier's starts there; made with
# the gun man's clips, gt_set.ROLES: before the carrier's)
_STOOD = {}
# the gun man's Work of each side's wheel (the side's key, its slot): each frame's old wheel (on its hub before he takes
# it) and his left hand's place once on it (None before) (_old_way: the carrier's FreeAt)
_OLD = {}
WHEELS_CLEAR = 0.05  # m: a new wheel coming in never nearer than this to the old one going, or to the hand on it
HAND_R = 0.12        # m: a hand's size about its place
LET_GO_S = 0.3   # s: his hand off the top of the wheel he has rolled to its place
STAND_TURN_S = 0.35   # s: a wheel he has rolled turned where it stands (its way on its hub)


class Side:
    """A side's places (set frame): sx -1 the garage's side (near), +1 the far side; sz +1 the near side's work as
    the clips' car's front faces, -1 the far side's turned round (its first wheel the rear one: everything there
    along the car mirrored about each axle, the men's own gestures the near side's). Wheel slots: 1 the first wheel a
    side's men do, 2 the second."""

    def __init__(self, near):
        self.near = near
        self.sx = -1.0 if near else 1.0
        self.sz = 1.0 if near else -1.0
        sx = self.sx
        self.key = 'near' if near else 'far'
        self.first, self.second = ('FR', 'RR') if near else ('RL', 'FL')
        # (the far gun man's place at his turn; the near one's where he has stood his wheel by its hub)
        self.gun_wait = None if near else self.kneel_spot(1) + np.array([sx * FAR_GUN_READY[0], 0.0,
                                                                          self.sz * FAR_GUN_READY[1]])
        hub = {a: GT.hub(self.wheel(a))[2] for a in (1, 2)}
        by_x = NEAR_BY_X if near else FAR_BY_X
        # (the far rear one's a little farther ahead: its tyre clear of the gun man's arms, kneeling behind that hub)
        if near:
            self.stand_by = {1: np.array([sx * by_x, 0.0, hub[1] - self.sz * 0.57]),
                             2: np.array([sx * by_x, 0.0, hub[2] - self.sz * REAR_BY_BACK['near']])}
        else:
            self.stand_by = {a: np.array([sx * by_x, 0.0, hub[a] + FAR_BY_AHEAD[a]]) for a in (1, 2)}
        # the old wheels: let down in front of the gun man, then rolled to where they rest (OldRoll)
        self.old_drop = {a: np.array([sx * (GT.track[0 if self.wheel(a)[0] == 'F' else 1] * 0.5 + OLD_OUT), 0.0,
                                      hub[a] + self.sz * OLD_PULL_FWD]) for a in (1, 2)}
        # his step out from the second wheel once it is done (the far one's out of the car's way as it leaves)
        self.step_out = 0.55 if near else FAR_CLEAR_X - 1.58
        # the carrier's ways: from the first wheel to the second's new one, and the near one's out (FAR_TYRE_ON the
        # far one's)
        self.second_way = NEAR_SECOND_WAY if near else FAR_SECOND_WAY
        self.out_way = NEAR_OUT_WAY if near else FAR_TYRE_ON
        # (their places in the garage, facing the car, each man's wheel at his left: the gun men's at the front of
        # it (the far one's ahead of the near one's), the far carrier behind his gun man, the near one at its rear,
        # each man and wheel 0.1 m and more from the next and from the fuel man's, the board man's and the jack man's
        # places and ways)
        if near:
            self.home_gun = np.array([GT.garage_x + 0.1, 0.0, -1.30])
            self.home_tyres = np.array([GT.garage_x + 0.1, 0.0, -3.90])
        else:
            self.home_gun = np.array([GT.garage_x + 0.1, 0.0, -0.15])
            self.home_tyres = np.array([GT.garage_x - 0.7, 0.0, -0.25])
        self.face_car = -sx * math.pi / 2   # facing the car's side

    def old_pose(self, a):
        """An old wheel lying flat where it fell once the gun man has pushed it off (OldRoll)."""
        return OldRoll(self, a).rest()

    def by_axle(self, a):
        """The axle of a new wheel standing by its hub: towards the hub from its carrier's place, its way the one it
        has on the hub (its frame the hub's but for a turn about the upright)."""
        return self._to_hub(a) * -self.sx

    def _to_hub(self, a):
        """From a new wheel's carrier's place towards it: towards its hub (the far side's straight across the car, as
        it goes on it: FAR_BY_X)."""
        d = GT.hub(self.wheel(a)) * np.array([1.0, 0.0, 1.0]) - self.stand_by[a]
        if not self.near:
            d[2] = 0.0
        return unit(d)

    def by_place(self, a):
        """Where a new wheel stands by its hub: in front of its carrier at his place, facing the hub."""
        return self.stand_by[a] + self._to_hub(a) * BY_AHEAD

    def wheel(self, a):
        return self.first if a == 1 else self.second

    def roll_yaw(self, a):
        """The facing of a man rolling a new wheel at his left (its axle against his left: Side.by_axle's way) that
        leaves it standing by its hub as it is on it, no turn."""
        axle = self.by_axle(a)
        return math.atan2(float(axle[2]), -float(axle[0]))

    def axle_in(self):
        return np.array([-self.sx, 0.0, 0.0])

    def kneel_spot(self, a):
        """Where the gun man kneels at a wheel: out from its face, a little ahead of its axle (the far side: behind,
        nearer the car: the neighbours' cars leave and come in along the box's lane side)."""
        h = GT.hub(self.wheel(a))
        # (each side's second wheel: the near rear, the far front)
        ahead = (NEAR_REAR_KNEEL_AHEAD if self.near else FAR_FRONT_KNEEL_BEHIND) if a == 2 else 0.48
        return np.array([self.sx * (1.66 if self.near else FAR_KNEEL_X), 0.0, h[2] + self.sz * ahead])

    def mount_spot(self, a):
        """Where the carrier stands to put the new wheel on: on the axle's other side, beside the gun man, as far out
        (his knees clear of the wheel's face as it comes onto the hub)."""
        h = GT.hub(self.wheel(a))
        return np.array([self.sx * 1.58, 0.0, h[2] - self.sz * 0.47])


class OldRoll:
    """An old wheel's roll from where the gun man lets it down in front of him (Side.old_drop) to where it stops:
    along the car (the rim's plane as it came off the hub) OLD_PASS from its hub, then turning out on OLD_TURN_R till
    its rim is turned OLD_TURN from the car's side, then straight on till it is OLD_REST_X from the car's middle; the
    wheel turning about its axle as far as it rolls (its top forwards). Pushed: its speed up to OLD_PUSH_V over his
    push (OLD_PUSH_M), then down to nothing where it stops, evenly."""

    def __init__(self, side, a):
        p0, key = side.old_drop[a], (side.key, a)
        along, out = np.array([0.0, 0.0, side.sz]), np.array([side.sx, 0.0, 0.0])
        turn, radius, rest_x = OLD_TURN[key], OLD_TURN_R[key], OLD_REST_X[key]
        pts = [p0 + along * s for s in np.arange(0.0, OLD_PASS[key] - OLD_PULL_FWD, ROLL_STEP)]
        start = p0 + along * (OLD_PASS[key] - OLD_PULL_FWD)
        for ang in np.arange(0.0, turn, ROLL_STEP / radius):
            p = start + out * radius * (1.0 - math.cos(ang)) + along * radius * math.sin(ang)
            if abs(float(p[0])) >= rest_x:
                break
            pts.append(p)
        heading = out * math.sin(turn) + along * math.cos(turn)
        last = pts[-1]
        while rest_x - abs(float(last[0])) > 1e-6:
            last = last + heading * min(ROLL_STEP, (rest_x - abs(float(last[0]))) / math.sin(turn))
            pts.append(last)
        self.pts = np.array(pts)
        self.along = np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(self.pts, axis=0), axis=1))])
        self.length = float(self.along[-1])
        self.sz, self.sx = side.sz, side.sx
        self.duration = 2.0 * self.length / OLD_PUSH_V
        self.push_share = min(1.0, OLD_PUSH_M / self.length)

    def at(self, s):
        """Its pose (centre, rotation) s metres along its way."""
        s = min(max(s, 0.0), self.length)
        p = np.array([np.interp(s, self.along, self.pts[:, k]) for k in range(3)])
        i = min(len(self.pts) - 2, max(0, int(np.searchsorted(self.along, s, side='right')) - 1))
        axle = np.cross(UP, unit(self.pts[i + 1] - self.pts[i])) * self.sz
        return wheel_upright(p, axle, self.sz * s / GT.tyre_r)

    def tipped(self, k):
        """Its pose k of the way through its fall from where it stopped (0 standing, 1 flat): turned about the
        shoulder of its tread on the side it falls to (outwards, along its axle)."""
        c, r = self.at(self.length)
        axle = r[:, 0]
        fall = axle if float(axle[0]) * self.sx > 0 else -axle
        pivot = c - UP * GT.tyre_r + fall * GT.tyre_hw
        turn = axis_angle(unit(np.cross(UP, fall)), 0.5 * math.pi * k)
        return pivot + turn @ (c - pivot), turn @ r

    def pose_at(self, t):
        """Its pose t seconds after his push began: rolling, then falling over where it stopped."""
        if t <= self.duration:
            return self.at(self.travelled(t))
        u = min(1.0, (t - self.duration) / OLD_TIP_S)
        return self.tipped(u * u)

    def travelled(self, t):
        """How far it has rolled t seconds after his push began."""
        u, h = min(max(t / self.duration, 0.0), 1.0), self.push_share
        if u <= h:
            return self.length * u * u / h
        w = (u - h) / (1.0 - h)
        return self.length * (h + (1.0 - h) * (1.0 - (1.0 - w) ** 2))

    def push_time(self):
        """How long his hands are on it."""
        return self.duration * self.push_share

    def rest(self):
        """Where it lies flat once fallen."""
        return self.tipped(1.0)

    def standing(self):
        """Where it stands once stopped, before it falls."""
        return self.at(self.length)


def spin_of(rot):
    """A wheel's turn about its axle (wheel_upright's spin) in its frame rot."""
    a = rot[:, 0]
    return math.atan2(float(np.dot(rot[:, 1], np.cross(a, UP))), float(np.dot(rot[:, 1], UP)))


def turned_to(rot, axle):
    """A wheel's frame turned about the upright until its axle lies along axle (level): its turn about its axle kept."""
    a = unit(np.array([rot[0, 0], 0.0, rot[2, 0]]))
    b = unit(np.array([axle[0], 0.0, axle[2]]))
    ang = math.atan2(float(np.dot(np.cross(a, b), UP)), float(np.dot(a, b)))
    return axis_angle(UP, ang) @ rot


def held(b, sign, spin=0.0):
    """A wheel carried upright in front of his belly (wheel_held), its axle sign along his facing, turned spin about
    it: (pos, rot) and his two hands on it."""
    (pos, rot), hands = wheel_held(b, axle=forward(b.yaw) * sign)
    return (pos, rot @ axis_angle((1, 0, 0), spin)), hands


def hub_pose(side, a, out=0.0, spin=0.0):
    """The wheel node on its hub (out: pulled that far along the axle), its rim outwards: the port's own frame for it
    (props.py wheel_rot: on its hub the identity, turned by spin)."""
    w = side.wheel(a)
    h = GT.hub(w) + np.array([side.sx * out, 0.0, 0.0])
    return h, axis_angle((1, 0, 0), spin)


def hands_on_wheel(b, pos, rot, up=0.06):
    """His two hands on a wheel: at its sides as he faces it (on the tread where the wheel's plane meets his left and
    right, a little above its middle, palms in); standing beside an upright wheel (its plane towards him), on its
    near half above and below its middle (the hand on the wheel's side above); the wheel lying flat low down, on its
    near edge's top, palms down (a man tips a wheel up from the ground, or lets it down, by its edge nearest him); in
    between, blended."""
    left = rot_y(b.yaw) @ np.array([1.0, 0.0, 0.0])
    fwd = rot_y(b.yaw) @ np.array([0.0, 0.0, 1.0])
    axle = rot[:, 0]
    lying = window(abs(float(axle[1])), 0.55, 0.95) * (1.0 - window(float(pos[1]), 0.30, 0.55))
    # towards him: from the wheel to a point a little behind his feet (never under a wheel he holds in front of him)
    ref = b.ground - fwd * 0.35
    to_man = np.array([ref[0] - pos[0], 0.0, ref[2] - pos[2]])
    to_man = unit(to_man) if np.linalg.norm(to_man) > 0.05 else -fwd
    in_plane = to_man - axle * float(np.dot(to_man, axle))
    off = float(np.dot(left, pos - b.ground))   # the wheel to his left (+) or right (-)
    beside = window(float(np.linalg.norm(in_plane)), 0.2, 0.6) * (1.0 - lying) * window(abs(off), 0.10, 0.25)
    upper = 'l' if off > 0 else 'r'
    out = {}
    vert_in = UP - axle * float(np.dot(UP, axle))
    # (a wheel's face turned towards him: his hands on its tread's near shoulder, not its middle)
    shoulder = axle * max(-1.0, min(1.0, float(np.dot(axle, to_man)) / 0.5)) * GT.tyre_hw * WHEEL_SHOULDER
    for s, sgn in (('l', 1.0), ('r', -1.0)):
        d = left * sgn
        d = d - axle * float(np.dot(d, axle))
        # the wheel's face turned towards his side (its sides then before and behind him): the hands slid to its
        # near half, the left one above, the right below (never swapping sides as the wheel turns through it)
        m = min(1.0, float(np.linalg.norm(d)))
        d = d + (1.0 - m) * (0.6 * in_plane + 0.4 * sgn * vert_in)
        if np.linalg.norm(d) < 1e-3:
            d = np.cross(axle, UP) * sgn
        radial = unit(unit(d) + UP * up)
        if beside > 0:
            vert = unit(UP - axle * float(np.dot(UP, axle)))
            near = unit(unit(in_plane) + vert * (WHEEL_SIDE_HOLD if s == upper else -WHEEL_SIDE_HOLD))
            radial = unit(lerp(radial, near, beside))
        point = pos + radial * GT.tyre_r + shoulder
        f = fwd - radial * float(np.dot(fwd, radial))
        f = unit(f + UP * 0.2) if np.linalg.norm(f) > 0.1 else unit(axle)
        side = hand_flat(point, f, -radial)
        if lying <= 0.0:
            out[s] = side
            continue
        top = abs(float(axle[1])) * GT.tyre_hw
        edge = pos + to_man * (GT.tyre_r * 0.80) + left * sgn * WHEEL_EDGE_HANDS + UP * top
        out[s] = blend_limb(side, hand_flat(edge, unit(-to_man - UP * 0.35), -UP), lying)
    return out


def with_him(b, s0, at0, s1, at1, k):
    """A thing he carries from at0 (its place and rotation as he stands in s0) to at1 (as he stands in s1), k of the
    way, as he stands in b between them: the way taken in his own frame (it turns with him, never across him)."""
    r0t, r1t = rot_y(s0.yaw).T, rot_y(s1.yaw).T
    rel = lerp(r0t @ (at0[0] - s0.ground), r1t @ (at1[0] - s1.ground), k)
    rot = slerp(r0t @ at0[1], r1t @ at1[1], k)
    return b.ground + rot_y(b.yaw) @ rel, rot_y(b.yaw) @ rot


def set_wheel(b, pos, rot, hands=True, grip=0.7, up=0.06):
    b.props['wheel'] = (np.asarray(pos, dtype=np.float64), rot)
    if hands:
        h = hands_on_wheel(b, pos, rot, up)
        b.hand['l'], b.hand['r'] = h['l'], h['r']
        b.grip['l'] = b.grip['r'] = grip
    return b


ROLL_OUT = 0.54          # m: a wheel he rolls at his left, from his middle
ROLL_AHEAD = 0.22        # m: and ahead of him
ROLL_HAND_IN = 0.05      # m: his hand on its tread's top this much on his side of its middle (his arm not straight)
ROLL_LEAN, ROLL_SIDE_LEAN = 0.15, 0.07   # his chest forward over it and towards it as he rolls it
ROLL_FEET = 0.6          # of his feet's width apart as he rolls it
# the carriers' ways to the first old tyre, the car gone: the near one's up the stall's garage-side half, the far
# one's down where the car stood, inside his gun man waiting, round the car's side of the old front wheel lying there
NEAR_BACK_WAY = [np.array([-1.00, 0.0, -3.60]), np.array([-0.85, 0.0, -1.20])]
FAR_BACK_WAY = [np.array([1.35, 0.0, -2.60]), np.array([1.30, 0.0, -3.60]), np.array([1.35, 0.0, -4.30])]
FAR_GUN_BACK_AFTER_S = 8.0   # s: the far gun man's wait before he goes for his old tyre (his carrier's by first)
# a long repair (the port's Home, Rest and Fetch: crew_steps.c wheel_home): each man's way home from where his wheels
# left him (Done) with the car still standing there, never through its box: the near side's along the car's garage
# side, outside the old wheels lying there and the fuel rig, ahead of the air-jack man's post; the far side's up the
# car's far side within the box's lane-side edge, round its nose 1.75 m ahead of it (clear of the nose's crew at work
# there), past the board man into the garage's door ahead of the old nose's man waiting there (before (12 December
# 2026) straight in from the board man, through him by an open-wheeler), the carrier first (he stands nearer the
# nose: his gun man lets him go, FAR_HOME_AFTER_S)
HOME_WAY = {('gun', True): [np.array([-2.75, 0.0, -2.6]), np.array([-3.3, 0.0, -0.95]), np.array([-5.2, 0.0, -1.2])],
            ('tyres', True): [np.array([-3.1, 0.0, -4.2]), np.array([-5.4, 0.0, -3.95])],
            ('gun', False): [np.array([1.80, 0.0, -2.4]), np.array([1.80, 0.0, 1.0]), np.array([1.2, 0.0, 1.75]),
                             np.array([-3.4, 0.0, 1.75]), np.array([-4.6, 0.0, 0.55]), np.array([-5.4, 0.0, 0.0])],
            ('tyres', False): [np.array([1.80, 0.0, -1.6]), np.array([1.80, 0.0, 1.0]), np.array([1.2, 0.0, 1.75]),
                               np.array([-3.4, 0.0, 1.75]), np.array([-4.6, 0.0, 0.55]), np.array([-6.4, 0.0, 0.45])]}
FAR_HOME_AFTER_S = 2.5
# and his way out again once the car has gone, from his place in the garage to where his wheels left him (his Back from
# there): the far side's across the empty stall behind the board man's way home
FETCH_WAY = {('gun', True): [], ('tyres', True): [],
             ('gun', False): [np.array([-3.0, 0.0, -1.2])], ('tyres', False): [np.array([-3.0, 0.0, -0.8])]}
LET_GO = 0.4            # of a wheel's tipping over: his hand off it from there
SIGNAL_S = 0.5          # s: his hand up and down again, the wheel done
STEP_BACK_S = 0.35      # s: then his step back out of the car's way
GUN_KNEE_SIDE = -0.04   # m: a kneeling gun man's front foot out to its side (his knee wide of the gun, short of the
                        # wheel's face: the old wheel pulled off and the new one put on past it)
GUN_KNEE_FRONT = 0.30  # m: and ahead of him (his knee short of the new wheel's face as it comes onto the hub)
HOLD_BACK_LEAN = 0.14   # radians: a gun man waiting for the new wheel sits up this much from his lean to the nut
HOLD_BACK_M = 0.06      # m: and his hips this much back, towards his heel (his head out of the new wheel's way)
KNEE_REST_BACK = 0.12   # m: his left palm on his front thigh this far back from its knee...
KNEE_REST_UP = 0.075    # m: ...on its top (the thigh's half thickness in the overalls)
KNEE_REST_GRIP = 0.35   # his fingers there, round the thigh a little
GUN_BACK_S = 0.25       # s: his gun from his hip back onto the nut
SCREW_S = (0.5, 0.1, 0.2)  # s: the nut run on, its last turn, the gun drawn off it
# The gun's kick as the nut seats (its last turn): the gun turned about its socket against its run, his shoulders
# turned and his chest pushed back with it (the effort the real gun men's arms take, the coordinator's review of 14
# December 2026), up in GUN_KICK_UP_S, dying away over GUN_KICK_FADE_S; within the screw's own time.
GUN_KICK_ROLL = math.radians(9.0)
GUN_KICK_TWIST = 0.05   # radians
GUN_KICK_LEAN = 0.04    # radians
GUN_KICK_UP_S = 0.04
GUN_KICK_FADE_S = 0.09
SCREW_LEAN = 0.04       # radians: leant into the gun as the nut runs on
GUN_KNEE_TOE_OUT = 0.45  # radians: its toes turned out (his knee over them)


def roll_pose(ground, yaw, sign, spin):
    """A wheel he rolls at his left: standing, its axle sign along his left, turned spin about it."""
    left = left_of(yaw)
    return wheel_upright(ground + left * ROLL_OUT + forward(yaw) * ROLL_AHEAD, left * sign, spin)


def top_hand(pos, yaw):
    """His left hand on the top of a wheel standing at his left (fingers forwards, palm down)."""
    left = left_of(yaw)
    return hand_flat(pos + UP * GT.tyre_r - left * ROLL_HAND_IN, unit(forward(yaw) + left * 0.2), -UP)


def roll_to(B, pts, speed, style, end_yaw=None):
    """Walks to pts rolling the wheel standing at his left (his hand on its top): it turns about its axle as far as
    it goes, its top forwards (the way it rolls)."""
    s0 = B.cur
    p0, r0 = s0.props['wheel']
    sign = 1.0 if float(np.dot(r0[:, 0], left_of(s0.yaw))) >= 0 else -1.0
    spin0 = spin_of(r0)

    def fn(bb, u, s, p):
        pos, rot = roll_pose(bb.ground, bb.yaw, sign, spin0 + sign * s / GT.tyre_r)
        bb.props['wheel'] = (pos, rot)
        bb.hand['l'] = top_hand(pos, bb.yaw)
        bb.grip['l'] = 0.5
        bb.lean += ROLL_LEAN
        bb.side_lean += ROLL_SIDE_LEAN
        return bb
    # (his feet nearer his path's line: the one on the wheel's side clear of it as he turns with it)
    gait = copy.copy(style.gait)
    gait.width *= ROLL_FEET
    B.walk(pts, speed, gait, end_yaw=end_yaw, fn=fn)


WAY_CLEAR = 0.30   # m: a man walking past a wheel standing on the ground keeps his middle this far from it
FLAT_CLEAR = 0.20  # m: and this far from the tread of one lying flat
FLAT_STEP = math.radians(40.0)   # the way round one lying flat: a point at most this far round from the last


def round_flat(start, spot, pos):
    """The way's points from start to spot round a wheel lying flat at pos: none when the straight way comes no
    nearer it than spot does (or keeps FLAT_CLEAR from its tread); else points round it, from start's side to spot's
    the shorter way, a little outside the circle through spot (never over the wheel he goes to)."""
    c = np.array([pos[0], 0.0, pos[2]])
    s0, s1 = np.array([start[0], 0.0, start[2]]), np.array([spot[0], 0.0, spot[2]])
    d = s1 - s0
    n = float(np.linalg.norm(d))
    if n < 1e-6:
        return []
    k = min(n, max(0.0, float(np.dot(c - s0, d)) / n))
    r_spot = float(np.linalg.norm(s1 - c))
    if np.linalg.norm(s0 + d * (k / n) - c) >= min(GT.tyre_r + FLAT_CLEAR, r_spot - 0.02):
        return []
    r = max(GT.tyre_r + FLAT_CLEAR, r_spot) * 1.08
    a0 = math.atan2(s0[2] - c[2], s0[0] - c[0])
    turn = wrap_angle(math.atan2(s1[2] - c[2], s1[0] - c[0]) - a0)
    m = max(1, int(math.ceil(abs(turn) / FLAT_STEP)))
    return [c + r * np.array([math.cos(a0 + turn * j / m), 0.0, math.sin(a0 + turn * j / m)]) for j in range(m)]


def round_wheel(start, spot, pos, rot):
    """The way's points from start to spot round a wheel standing at (pos, rot): none when the straight way keeps
    WAY_CLEAR from it; else a corner of its footprint so widened, on spot's side along its axle and start's along its
    plane (he never walks through the wheel he goes to). One lying flat (its axle upright): round_flat."""
    if abs(float(rot[1, 0])) > 0.7:
        return round_flat(start, spot, pos)
    axle = unit(np.array([rot[0, 0], 0.0, rot[2, 0]]))
    plane = np.cross(UP, axle)
    half = (GT.tyre_hw + WAY_CLEAR, GT.tyre_r + WAY_CLEAR)

    def local(p):
        d = np.array([p[0] - pos[0], 0.0, p[2] - pos[2]])
        return float(np.dot(d, axle)), float(np.dot(d, plane))
    a0, b0 = local(start)
    a1, b1 = local(spot)
    for k in np.linspace(0.0, 1.0, 41):
        a, b = a0 + (a1 - a0) * k, b0 + (b1 - b0) * k
        if abs(a) < half[0] and abs(b) < half[1]:
            break
    else:
        return []
    corner = (math.copysign(max(half[0], abs(a1)), a1 if abs(a1) > 1e-6 else a0),
              math.copysign(half[1], b0 if abs(b0) > 1e-6 else 1.0))
    p = np.array([pos[0], 0.0, pos[2]]) + axle * corner[0] + plane * corner[1]
    # (from start's side round to spot's: a second corner when start is on the axle's other side)
    if a0 * corner[0] < 0 and abs(a0) >= half[0]:
        q = np.array([pos[0], 0.0, pos[2]]) - axle * corner[0] + plane * corner[1]
        return [q, p]
    return [p]


def beside_out(yaw, axle):
    """How far from his middle a wheel standing at his left (facing yaw) is with its axle along axle: its near edge
    where it is when he rolls it (ROLL_OUT less its half width), whatever its turn (a wheel turned where it stands
    slides out as it turns, never swept into his leg)."""
    c = min(1.0, abs(float(np.dot(unit(np.array([axle[0], 0.0, axle[2]])), left_of(yaw)))))
    return ROLL_OUT - GT.tyre_hw + GT.tyre_hw * c + GT.tyre_r * math.sqrt(1.0 - c * c)


def beside_him(b, rot, y):
    """Where a wheel standing at his left (b, its frame rot, its middle y high) is (beside_out, ROLL_AHEAD ahead)."""
    p = b.ground + left_of(b.yaw) * beside_out(b.yaw, rot[:, 0]) + forward(b.yaw) * ROLL_AHEAD
    return np.array([p[0], y, p[2]])


def stay_on_feet(b, was):
    """b's feet where they stood in was when he has not moved (his walk ended there): no step on the spot."""
    if float(np.linalg.norm(b.ground - was.ground)) < 0.05 and abs(wrap_angle(b.yaw - was.yaw)) < 0.1:
        for s in 'lr':
            b.foot[s] = copy.copy(was.foot[s])
    return b


def raise_flat(B, solver, style, toward, dress=None, mark=None):
    """To a wheel lying flat: beside it, bent down with his left hand under its near edge, he stands it up on its
    tread at his left as he straightens (its axle across his way towards toward), his hand onto its top to roll it."""
    s0 = B.cur
    pos, rot = s0.props['wheel']
    d = unit(np.array([toward[0] - pos[0], 0.0, toward[2] - pos[2]]))
    yaw = math.atan2(d[0], d[2])
    left = left_of(yaw)
    up_pos, up_rot = wheel_upright(pos, left)
    spot = np.array([pos[0], 0.0, pos[2]]) - left * beside_out(yaw, left) - d * ROLL_AHEAD
    up_pos = beside_him(standing(solver, style, spot, yaw), up_rot, GT.tyre_r)
    if np.linalg.norm(spot - s0.ground) > 0.25:
        B.walk(round_wheel(s0.ground, spot, pos, rot) + [spot], style.walk_speed, style.gait, end_yaw=yaw)
    elif abs(wrap_angle(yaw - s0.yaw)) > PIVOT_FROM:
        B.pivot(yaw)
    t0 = crouch(solver, spot, yaw, **PICK_CROUCH)
    if dress:
        dress(t0)
    t0.props['wheel'] = (pos, rot)
    low = hands_on_wheel(t0, pos, rot)['l']
    t0.hand['l'] = low
    t0.grip['l'] = 0.8
    B.to(0.45, t0)
    if mark:
        B.mark(mark)
    t1 = standing(solver, style, spot, yaw)
    if dress:
        dress(t1)
    t1.props['wheel'] = (up_pos, up_rot)
    t1.hand['l'] = top_hand(up_pos, yaw)
    t1.grip['l'] = 0.5
    t1.lean += ROLL_LEAN
    t1.side_lean += ROLL_SIDE_LEAN

    def lift(bb, u):
        k = ease(u)
        p = lerp(pos, up_pos, k) + UP * 0.04 * math.sin(math.pi * k)
        r = slerp(rot, up_rot, k)
        bb.props['wheel'] = (p, r)
        bb.hand['l'] = blend_limb(on_wheel(low, (pos, rot), (p, r)), top_hand(p, bb.yaw), window(u, 0.5, 1.0))
        return bb
    B.to(0.8, t1, fn=lift)


def stand_it(B, solver, style, axle=None, dress=None):
    """The wheel he has rolled at his left turned where it stands (its axle along axle: its way the one it has on
    its hub; None: as it is) and let go, his hand off its top back to his side. Returns its place and frame."""
    s0 = B.cur
    p0, r0 = s0.props['wheel']
    r1 = r0 if axle is None else turned_to(r0, axle)

    def turn(bb, u):
        r = slerp(r0, r1, ease(u))
        p = beside_him(bb, r, p0[1])
        bb.props['wheel'] = (p, r)
        bb.hand['l'] = top_hand(p, bb.yaw)
        return bb
    if axle is not None:
        B.act(STAND_TURN_S, lambda u, t, s: turn(s.copy(), u))
    p0 = beside_him(s0, r1, p0[1])
    grip = top_hand(p0, s0.yaw)
    t1 = standing(solver, style, s0.ground, s0.yaw)
    stay_on_feet(t1, s0)
    if dress:
        dress(t1)
    t1.props['wheel'] = (p0, r1)

    def off(bb, u):
        bb.hand['l'] = None
        bb.hand_from = dict(bb.hand_from, l=(grip, 1.0 - ease(u)))
        return bb
    B.to(LET_GO_S, t1, fn=off)
    return p0, r1


def roll_out(B, solver, style, side, a, way, yaw, dress=None, turn=True, shift=None):
    """His new wheel (standing at his left, his hand on its top) run along way to where it stands by its hub (the
    side's wheel a: Side.by_place, moved by shift), he facing yaw as he comes to it; turned there unless it already
    stands so (Side.roll_yaw) or turn is False (let go as it rolled: its carrier turns it as he takes it), and let go
    (mark set_n<a>). Kept in _STOOD."""
    axle = side.by_axle(a)
    turn = turn and abs(float(np.dot(axle, left_of(yaw)))) < 0.99
    place = side.by_place(a) if shift is None else side.by_place(a) + shift
    end = place - left_of(yaw) * beside_out(yaw, axle if turn else -left_of(yaw)) - forward(yaw) * ROLL_AHEAD
    roll_to(B, list(way) + [end], style.run_speed, style, end_yaw=yaw)
    _STOOD[(side.key, a)] = stand_it(B, solver, style, axle if turn else None, dress=dress)
    B.mark('set_n%d' % a)


def gun_back(solver, b):
    """Kneeling, sat up a little with the gun down by his right hip and his left hand off the wheel, on his front
    thigh (knee_rest): the hub and the way to it free for the new wheel and its carrier (b changed and returned).
    Before (the coordinator's review of 12 December 2026): his left hand hung where his arm fell, open in the air by
    the wheel."""
    b.lean -= HOLD_BACK_LEAN
    b.hips = b.hips + rot_y(b.yaw) @ np.array([0.0, 0.0, -HOLD_BACK_M])
    g = gun_aside(solver, b)
    b.held.pop('gun', None)
    b.props['gun'] = g
    b.hand['r'] = hand_holding(g[0], g[1], GUN_RIGHT)
    b.grip['r'] = 0.85
    b.hand['l'] = None
    b.hand['l'] = knee_rest(solver, b)
    b.grip['l'] = KNEE_REST_GRIP
    return b


def knee_rest(solver, b):
    """His left palm resting on his front (left) thigh by its knee as b kneels, his fingers along it over the knee."""
    pose = solver.pose(b)
    hip = solver.rig.chain(pose, 'thigh_l')[1]
    knee = solver.rig.chain(pose, 'calf_l')[1]
    along = unit(knee - hip)
    top = unit(UP - along * float(np.dot(UP, along)))
    return hand_flat(knee - along * KNEE_REST_BACK + top * KNEE_REST_UP, along, -top)


def gun_ready(b, side, a, off=0.06, roll=0.0):
    """The gun held at the nut in both his hands, its socket a little out from it."""
    nut = GT.nut(side.wheel(a)) + np.array([side.sx * off, 0.0, 0.0])
    return gun_on_nut(b, nut, side.axle_in(), roll=roll)


def kick(t):
    """The gun's torque kick as the nut seats, t s after it (0 to 1): up at once, then dying away (GUN_KICK_*)."""
    if t < 0.0:
        return 0.0
    return t / GUN_KICK_UP_S if t < GUN_KICK_UP_S else math.exp(-(t - GUN_KICK_UP_S) / GUN_KICK_FADE_S)


def kicked(b, side, k):
    """His body taking the gun's kick k (0 to 1): his shoulders turned against it and his chest pushed back."""
    b.twist -= side.sx * GUN_KICK_TWIST * k
    b.lean -= GUN_KICK_LEAN * k
    return b


def lay_flat(B, solver, style):
    """Home with the old wheel rolled beside him: it tipped over outwards to lie flat at his left, his hand riding on
    it and let go as it goes, while he stands up with the gun in his right hand (his End upright, never bent over a
    wheel he still holds)."""
    s1 = B.cur
    p1, r1 = s1.props['wheel']
    grip0 = s1.hand['l']
    contact = np.array([p1[0], 0.0, p1[2]])
    # (turned about the line its tread stands on: its top towards his left)
    axis = unit(np.cross(UP, rot_y(s1.yaw) @ np.array([1.0, 0.0, 0.0])))

    def tipped(k):
        th = 0.5 * math.pi * k
        turn = axis_angle(axis, th)
        return contact + turn @ (p1 - contact) + UP * (GT.tyre_hw * math.sin(th)), turn @ r1
    let_go = on_wheel(grip0, (p1, r1), tipped(ease(LET_GO)))
    t1 = standing(solver, style, s1.ground, s1.yaw)
    gun_in_right(t1)
    t1.props['wheel'] = tipped(1.0)

    def lay(bb, u):
        bb.props['wheel'] = tipped(ease(u))
        if u < LET_GO:
            bb.hand['l'] = on_wheel(grip0, (p1, r1), bb.props['wheel'])
        else:
            bb.hand['l'] = None
            bb.hand_from = dict(bb.hand_from, l=(let_go, 1.0 - window(u, LET_GO, 1.0)))
        return bb
    B.to(0.9, t1, fn=lay)


def on_wheel(limb, was, now):
    """A hand's target moved with a wheel from one of its poses (position, rotation) to another: carried with its
    centre and turned as its axle turns (the shortest way; the wheel's spin about its axle leaves the hand alone)."""
    a0, a1 = was[1][:, 0], now[1][:, 0]
    axis = np.cross(a0, a1)
    sin_a = float(np.linalg.norm(axis))
    turn = axis_angle(axis / sin_a, math.atan2(sin_a, float(np.dot(a0, a1)))) if sin_a > 1e-6 else np.eye(3)
    orient = None if limb.orient is None else tuple(turn @ v for v in limb.orient)
    return Limb(now[0] + turn @ (limb.pos - was[0]), None, orient)


def pull_hand(side, pos, rot, back=PULL_BACK):
    """His left hand on an old wheel he pulls off its hub and pushes along the car with one hand (the gun in his
    right): on its tread back radians round from the top on the side away from him (the way it goes: behind it),
    PULL_IN in from its outer face, his palm on it and his fingers along the tread, hardly towards the car (never
    into the arch above it)."""
    along = np.array([0.0, 0.0, side.sz])
    out = rot[:, 0] * side.sx
    radial = UP * math.cos(back) - along * math.sin(back)
    point = pos + radial * GT.tyre_r + out * (GT.tyre_hw - PULL_IN)
    tangent = -along * math.cos(back) - UP * math.sin(back)
    return hand_flat(point, unit(tangent - out * 0.15), -radial)


GUN_BY_HIP = (0.14, 0.10, 0.0)   # m: his fist this far right of, ahead of and below his right hip's joint (gun_by_hip)


def gun_by_hip(solver):
    """A dress(body) for a gun man getting up, walking and kneeling with his gun: it hangs from his right fist by his
    right hip, his elbow a little bent (GUN_BY_HIP: in his reach as he walks), never swung out with his arm; held, it
    goes where his hand goes."""
    def dress(b):
        pos, rot = gun_aside(solver, b, GUN_BY_HIP)
        b.props.pop('gun', None)
        b.held['gun'] = ('r', held_from_grip(GUN_RIGHT))
        b.hand['r'] = hand_holding(pos, rot, GUN_RIGHT)
        b.grip['r'] = 0.85
        return b
    return dress


def gun_aside(solver, b, aside=GUN_ASIDE):
    """The gun in his right hand down by his right hip (kneeling, b), hanging from his fist, its socket down and a
    little forwards: (pos, rot); aside: his fist's place from his hip's joint (right, ahead, down)."""
    hip = solver.rig.chain(solver.pose(b), 'thigh_r')[1]
    fwd, left = forward(b.yaw), left_of(b.yaw)
    pos = hip - left * aside[0] + fwd * aside[1] - UP * aside[2]
    # (his palm towards his thigh, his fingers down: the grip's frame in the gun's turned onto those)
    grip_rot = GUN_RIGHT[0]
    palm = left
    fingers = unit(-UP * 0.9 + fwd * 0.3)
    fingers = unit(fingers - palm * float(np.dot(fingers, palm)))
    world = np.column_stack([fingers, palm, np.cross(fingers, palm)])
    return pos, world @ grip_rot.T


# A gun man goes down onto his right knee and up from it as CMU's trial 23_03 does (mocap_work.kneel_frames): its
# way down (its first step at its own pace) and GUN_RISE frames of its way up (his knee off the ground to standing),
# each played in the time a gun man has for it (down: GUN_CLOSE_FAR_S, GUN_CLOSE_NEAR_S at his first wheel,
# GUN_MOVE_DOWN_S at his second; up: GUN_UP_S, the times the stop's pace had before the capture) and joined to his
# kneeling pose at the wheel (kneeling: his knee where his gun reaches the nut, bent over it) over GUN_SETTLE_S, and
# from it into the captured kneel over GUN_RISE_SETTLE_S. Before (the author's review of 12 December 2026): blended
# from standing to kneeling and back, the same stiff way each time; then (the coordinator's review of 12 December 2026)
# the capture played at its own pace made each way 0.2 s longer and an AI's stop 0.43 s longer: the gestures fit the
# stop's time, never the other way; then (14 December 2026) played in 0.6 s each way the AI's stop was 0.17 s shorter
# than main's, and his bend over the nut, given 0.1 s, came at the start of his work (his head down 32 cm in a quarter
# of a second, into the tyre man's hand).
GUN_DROP_RATE = 3.0
GUN_RISE = 20
GUN_CLOSE_FAR_S = 0.8   # s: the far gun man's knee down at his first wheel (he is there: no step in)
GUN_CLOSE_NEAR_S = 0.7  # s: the near one's after his step in
GUN_MOVE_DOWN_S = 0.6   # s: at his second wheel, after his walk along the car
GUN_UP_S = 0.65
GUN_SETTLE_S = 0.2      # s: from the capture into his bend over the nut
GUN_RISE_SETTLE_S = 0.2   # s: from his bend over the nut into the captured kneel he rises from
GUN_STAND_SETTLE_S = 0.1  # s: and from its end into his standing pose
KNEE_PUSH_TO = 0.5        # his way up: his left hand on his front thigh to this share of it, then to his side
UP_TOWARDS_M = 0.15       # m: the near gun man up from his first wheel this far towards his second


def _in_frames(frames, n):
    """Captured frames played in n frames, each blended between the two it falls between."""
    at = np.linspace(0.0, len(frames) - 1.0, max(2, n))
    return [blend_body(frames[int(i)], frames[min(len(frames) - 1, int(i) + 1)], i - int(i)) for i in at]


def knee_down(B, solver, t1, dress, dur):
    """Down onto his right knee where he stands as captured (GUN_DROP_RATE), dress(body) on each frame (his gun in his
    hand), then into his kneeling pose t1: dur seconds in all, the last GUN_SETTLE_S of them that settle."""
    frames, k_down, _k_up = mocap_work.kneel_frames(solver, B.cur, hold=0.0, fn=lambda b, *_k: dress(b) or b,
                                                    rate=GUN_DROP_RATE, step_rate=1.0)
    B.act(*as_act(_in_frames(frames[:k_down + 1], int(round((dur - GUN_SETTLE_S) * FPS)))))
    B.to(GUN_SETTLE_S, t1)


FOOT_TOE_M = 0.17   # m: a shoe's tip ahead of its ankle along its toes
# m: and each of them this far off the old wheel's tyre at least on his way up (the port lays the old wheel by the real
# car's hub: 4 to 5 cm nearer him at Brianza_JR's touring car; before (the coordinator's review of 14 December 2026)
# no nearer than as he knelt, 3 cm, his right foot into it there)
FOOT_WHEEL_GAP = 0.10
FOOT_OFF_Y = (0.02, 0.08)   # m: from its height as he knelt: off the ground (the gap kept from its lift on)


def _foot_near(limb, yaw, centre):
    """How near a foot (its ankle, or its shoe's tip: FOOT_TOE_M along its toes, its body's yaw when it has no
    orientation) comes to a point along the ground, and the way out from the point at its nearest: (distance, unit)."""
    toes = limb.orient[0] if limb.orient is not None else forward(yaw)
    best = None
    for p in (limb.pos, limb.pos + np.asarray(toes, dtype=np.float64) * FOOT_TOE_M):
        d = np.array([p[0] - centre[0], 0.0, p[2] - centre[2]])
        r = float(np.linalg.norm(d))
        if best is None or r < best[0]:
            best = (r, d / max(r, 1e-6))
    return best


def _feet_off_wheel(b, kneeling, centre):
    """Body b (his captured way up) with each foot, its ankle and its shoe's tip, no nearer the old wheel lying flat at
    centre than it was as he knelt (kneeling), nor than FOOT_WHEEL_GAP off its tyre once off the ground: moved
    straight out from it along the ground. Before (the coordinator's review of 14 December 2026) its ankle only: the
    near gun man's toes turned onto the old front wheel as he rose."""
    for s in 'lr':
        f, k = b.foot[s], kneeling.foot[s]
        if f is None or k is None:
            continue
        r0 = _foot_near(k, kneeling.yaw, centre)[0]
        # (as it comes off the ground: where it stands it stays)
        lift = window(float(f.pos[1]), float(k.pos[1]) + FOOT_OFF_Y[0], float(k.pos[1]) + FOOT_OFF_Y[1])
        r0 = max(r0, r0 + (GT.tyre_r + FOOT_WHEEL_GAP - r0) * lift)
        r, way = _foot_near(f, b.yaw, centre)
        if r >= r0:
            continue
        off = way * (r0 - r)
        b.foot[s] = Limb(f.pos + off, None if f.pole is None else f.pole + off, f.orient,
                         None if f.mid is None else f.mid + off)
    return b


def knee_up(B, solver, style, t_up, dress, fn=None, clear_of=()):
    """Up from his right knee as captured (GUN_RISE frames of its way up), from the captured kneel where he kneels,
    then into his standing pose t_up; dress(body) on each frame, fn(body, u) after (u: 0..1 over the whole). His feet
    on their way up never nearer an old wheel lying flat (clear_of: their places) than as he knelt (before (12
    December 2026) the captured right foot came forward into the one he had just pushed off, by 98 to 129 mm)."""
    # (a gun placed on the nut in his right hand taken up as it lies there, held from his first frame up: blended from
    # placed to held, it stayed on the nut half his way up as his hand rose from it, 16 cm out of his palm)
    if 'gun' in B.cur.props and 'gun' in dress(B.cur.copy()).held:
        B._end(take_placed(B.cur, 'gun', 'r', GUN_RIGHT))
    start = standing(solver, style, B.cur.ground, B.cur.yaw)
    frames, _k_down, k_up = mocap_work.kneel_frames(solver, start, hold=0.0, fn=lambda b, *_k: dress(b) or b)
    # (whole frames: GUN_UP_S's half frame rounded up, the two settles' as Builder.to counts them)
    settles = int(round(GUN_RISE_SETTLE_S * FPS)) + int(round(GUN_STAND_SETTLE_S * FPS))
    up = _in_frames(frames[k_up:k_up + GUN_RISE], int(GUN_UP_S * FPS + 0.5) - settles)
    for c in clear_of:
        up = [_feet_off_wheel(b, B.cur, c) for b in up]
    # (his left hand off the gun onto his front thigh by its knee as he pushes himself up from it, then to his side as
    # he stands; before (the coordinator's review of 14 December 2026) it rose from the gun's side through the air,
    # open, its fingers spread; a left hand hanging free as he knelt, or raised as he gets up (fn: the far one's
    # signal; pushed down to his knee first, his right wrist turned over as he sat up), left so)
    for k, b in enumerate(up):
        if fn is None and B.cur.hand['l'] is not None and b.hand['l'] is not None:
            w = window(k, len(up) * KNEE_PUSH_TO, len(up) - 1.0)
            b.hand['l'] = blend_limb(knee_rest(solver, b), b.hand['l'], w)
            b.grip['l'] = KNEE_REST_GRIP + (b.grip['l'] - KNEE_REST_GRIP) * w
    n = len(up) + settles
    k0 = len(B.frames)

    def along(bb, u, k=0):
        return fn(bb, (len(B.frames) - k0) / n) if fn else bb
    B.to(GUN_RISE_SETTLE_S, up[0], fn=along)
    B.act(len(up) / FPS, lambda u, t, s: along(up[min(len(up) - 1, max(0, int(round(u * len(up))) - 1))].copy(), u))
    B.to(GUN_STAND_SETTLE_S, t_up, fn=along)


def kneeling(solver, style, side, a):
    spot = side.kneel_spot(a)
    # (his front knee out over its toes, wide of the gun his hands hold at the nut between them)
    b = kneel(solver, spot, facing(spot, GT.nut(side.wheel(a))), knee='r', front=GUN_KNEE_FRONT, lean=0.18,
              front_side=GUN_KNEE_SIDE, front_toe_out=GUN_KNEE_TOE_OUT)
    b.nod += 0.1
    return b


# ---- the gun man


def gun_work(st, step, suffix, side, a):
    """The nut run off, the old wheel pulled straight out with his left hand (the gun down by his right hip), let down
    onto its tread and pushed off along the car past him, rolling on to where it rests (Carry o<wheel>: until it
    stops), while he puts his gun back up at the hub."""
    w = side.wheel(a)

    def make(B):
        s0 = B.cur
        nut = GT.nut(w)

        def on(bb, u):
            gun_ready(bb, side, a, off=0.06 * (1 - ease(u)))
            bb.look = nut
            return bb
        B.act(GUN_ON_S, lambda u, t, s: on(s.copy(), u))
        t_spin = B.t
        B.act(GUN_SPIN_S, lambda u, t, s: gun_on_nut(s.copy(), nut, side.axle_in(), buzz=acts.buzz(t)))
        socket_end = B.t
        # the gun drawn off the nut and down by his right hip (in his hand: he puts it back on the new wheel's nut),
        # his left hand onto the old wheel's tread
        g_side = gun_aside(st.solver, s0)
        t_grab = s0.copy()
        t_grab.props['wheel'] = hub_pose(side, a)
        # (the gun in his hand from the nut to his hip, going where it goes: placed at both ends and blended between,
        # it went another way than his hand, 0.1 m out of it)
        B._end(take_placed(B.cur, 'gun', 'r', GUN_RIGHT))
        t_grab.props.pop('gun', None)
        t_grab.held['gun'] = ('r', held_from_grip(GUN_RIGHT))
        t_grab.hand['r'] = hand_holding(g_side[0], g_side[1], GUN_RIGHT)
        t_grab.hand['l'] = pull_hand(side, *t_grab.props['wheel'])
        t_grab.grip['l'] = PULL_GRIP
        t_grab.lean = s0.lean + 0.05
        out = np.array([side.sx, 0.0, 0.0])

        def round_tread(bb, u):
            # (his left hand from the gun out round the wheel's face and over its tread, never through it)
            h = bb.hand['l']
            if h is not None:
                bb.hand['l'] = Limb(h.pos + (out * GRAB_ROUND + UP * GRAB_ROUND) * math.sin(math.pi * u), pole=h.pole,
                                    orient=h.orient)
            return bb
        B.to(GRAB_S, t_grab, fn=round_tread)
        B.mark('grab_o' + w)
        f_grab = len(B.frames) - 1
        s1 = B.cur

        def hand_with(bb, pos, rot, lean, back=PULL_BACK):
            bb.props['wheel'] = (pos, rot)
            bb.props['gun'] = g_side
            bb.hand['r'] = hand_holding(g_side[0], g_side[1], GUN_RIGHT)
            bb.hand['l'] = pull_hand(side, pos, rot, back)
            bb.grip['l'] = PULL_GRIP
            bb.lean = s1.lean + lean
            bb.look = pos
            return bb

        along = np.array([0.0, 0.0, side.sz])

        def pull(bb, u):
            # (straight off the hub along its axle, then along the car on its way too, his weight back)
            k = ease(u)
            p, r = hub_pose(side, a, OLD_PULL * k)
            hand_with(bb, p + along * OLD_PULL_FWD * ease(max(0.0, (u - 0.3) / 0.7)), r, lean=-0.06 * k)
            bb.hips = s1.hips + rot_y(s1.yaw) @ np.array([0.0, 0.0, -0.05 * k])
            return bb
        B.act(OLD_PULL_S, lambda u, t, s: pull(s.copy(), u))
        s2 = B.cur
        # the wheel let down onto its tread in front of him, then pushed off along the car past his right knee: it
        # rolls on by itself as he puts his gun back up, and stands where it stops (OldRoll)
        roll = OldRoll(side, a)
        pa, ra = hub_pose(side, a, OLD_PULL)
        pa = pa + along * OLD_PULL_FWD
        pd, rd = roll.at(0.0)
        B.act(OLD_DROP_S, lambda u, t, s: hand_with(s.copy(), lerp(pa, pd, ease(u)), slerp(ra, rd, ease(u)),
                                                        lean=-0.06 + 0.06 * ease(u)))
        t_push = roll.push_time()

        def push(bb, u):
            hand_with(bb, *roll.at(roll.travelled(u * t_push)), lean=0.08 * ease(u),
                      back=lerp(PULL_BACK, PUSH_BACK, ease(u)))
            bb.hips = s2.hips
            bb.twist = s2.twist - OLD_PUSH_TWIST * ease(u)
            return bb
        B.act(t_push, lambda u, t, s: push(s.copy(), u))
        f_go = len(B.frames) - 1
        rest = roll.rest()
        # his hand off it as it goes, sat up with the gun by his hip: the hub free for the new wheel (gun_back)
        t_ready = gun_back(st.solver, s0.copy())
        t_ready.props['wheel'] = rest

        def hand_up(bb, u):
            # (his left hand off the rolling wheel first: on after it and back to his knee, low, never left in it as
            # it goes nor up in the way of the new wheel coming down onto the hub)
            h = bb.hand['l']
            if h is not None:
                away = math.sin(math.pi * (1.0 - (1.0 - u) ** 2))   # (quick off it, slowly back down to his side)
                bb.hand['l'] = Limb(h.pos + (along * PUSH_FOLLOW + out * HAND_BACK - UP * HAND_LOW) * away,
                                    pole=h.pole, orient=h.orient)
            return bb
        B.to(OLD_GUN_UP_S, t_ready, fn=hand_up)
        # (his part over: sat up as his Hold begins, the rest of the clip only the wheel's roll: crew.ini DoneAt)
        B.mark('done_o' + w)
        # (the wheel rolling on as he does, to where it stops and falls flat: the frames after his push given its
        # place then, his gun held by his hip until it lies)
        t_free = roll.duration + OLD_TIP_S - t_push
        if B.t - f_go / FPS < t_free:
            B.hold(t_free - (B.t - f_go / FPS) + 1.0 / FPS)
        for f in range(f_go + 1, len(B.frames)):
            B.frames[f].props['wheel'] = roll.pose_at(t_push + (f - f_go) / FPS)
        B.cur.props['wheel'] = rest
        B.events['laid_o' + w] = round(f_go / FPS + t_free, 4)
        n0 = f_go
        st.socket = (t_spin, socket_end)
        st.work_frames = (n0, len(B.frames) - 1)
        on_hub = hub_pose(side, a)
        _OLD[(side.key, a)] = [(on_hub if f < f_grab else B.frames[f].props['wheel'],
                                B.frames[f].hand['l'].pos if f >= f_grab and B.frames[f].hand['l'] is not None
                                else None) for f in range(len(B.frames))]
    c = st.clip(step, suffix, make)
    socket_spin(c, st.socket[0], st.socket[1], 3.0, -side.sx)
    return c


def gun_screw(st, step, suffix, side, a):
    w = side.wheel(a)

    def make(B):
        nut = GT.nut(w)
        # (from his hip back onto the nut, leaning in to it again: gun_back's sitting up undone)
        t_on = B.cur.copy()
        t_on.lean += HOLD_BACK_LEAN
        t_on.hips = t_on.hips + rot_y(t_on.yaw) @ np.array([0.0, 0.0, HOLD_BACK_M])
        B.to(GUN_BACK_S, gun_ready(t_on, side, a, off=0.02))
        st.socket = (B.t, B.t + SCREW_S[0])

        def run_on(bb, u, t):
            # (leant into it as it runs the nut on: the effort)
            bb.lean += SCREW_LEAN * math.sin(math.pi * min(1.0, u * 1.3))
            return gun_on_nut(bb, nut, side.axle_in(), buzz=acts.buzz(t) * 1.3)

        def seat(bb, t, off):
            # (the nut seated: the kick, the gun turned back about its socket against its run)
            k = kick(t)
            bb = gun_ready(bb, side, a, off=off, roll=-side.sx * GUN_KICK_ROLL * k)
            return kicked(bb, side, k)
        B.act(SCREW_S[0], lambda u, t, s: run_on(s.copy(), u, t))
        B.act(SCREW_S[1], lambda u, t, s: seat(s.copy(), u * SCREW_S[1], 0.0))
        B.act(SCREW_S[2], lambda u, t, s: seat(s.copy(), SCREW_S[1] + u * SCREW_S[2], 0.08 * ease(u)))
    c = st.clip(step, suffix, make)
    socket_spin(c, st.socket[0], st.socket[1], 3.0, side.sx)
    return c


def steps_back(B, solver, style, to, yaw, dress=None):
    """Steps to a place close by facing yaw all the way (out of a car's way, facing it): both feet a step at a time,
    STEP_BACK_EACH at most each (dress: what his hands hold)."""
    s0 = B.cur
    d = np.array([to[0], 0.0, to[2]]) - s0.ground
    n = max(1, int(math.ceil(float(np.linalg.norm(d)) / STEP_BACK_EACH - 1e-6)))
    for k in range(1, n + 1):
        t = standing(solver, style, s0.ground + d * k / n, yaw)
        if dress:
            dress(t)
        B.to(STEP_BACK_S, t)


def gun_signal(B, side, solver, stand_up_to=None, style=None):
    """His left hand up (the wheel done), then up from his knee, a step back out of the car's way."""
    s0 = B.cur
    sh = solver.rig.chain(solver.pose(s0), 'upperarm_l')[1]   # (his shoulder where he kneels)

    def up(bb, u):
        k = ease(min(1.0, u * 2.0)) * (1 - ease(max(0.0, u * 2.0 - 1.0)))
        acts.raised_hand(bb, 'l', sh, 'open', k, rot_y(bb.yaw) @ np.array([0.0, 0, 1]),
                         rot_y(bb.yaw) @ np.array([1.0, 0, 0]))
        return bb
    B.act(SIGNAL_S, lambda u, t, s: up(s.copy(), u))
    if stand_up_to is not None:
        # up from his knee where he kneels (knee_up), then the step back: never his body carried back before his front
        # foot follows (a leg stretched out of its reach)
        # (the gun hanging by his hip as he gets up: before (the coordinator's review of 14 December 2026) as the
        # captured man's empty hand, up at his chest from the nut in 0.17 s)
        by_hip = gun_by_hip(solver)
        t_up = standing(solver, style, s0.ground, s0.yaw)
        t1 = standing(solver, style, stand_up_to, s0.yaw)
        for t in (t_up, t1):
            by_hip(t)
            t.hand['l'] = None
        knee_up(B, solver, style, t_up, by_hip, clear_of=[side.old_pose(2)[0]])
        B.to(STEP_BACK_S, t1)


def early_home(st, solver, style, side, job, home, yaw_home):
    """A long repair's walks (the port's Home, Rest and Fetch: crew_steps.c wheel_home), made from where his wheels left
    him (st.cur, his Done): home round the car standing there (HOME_WAY) with nothing in his hands but his tool, his
    wait there, then out again to where he was once it has gone (FETCH_WAY); st.cur left there for his Back."""
    done = st.cur
    looks = [np.array([-2.0, 1.2, 0.0]), np.array([0.0, 1.0, -2.0])]

    def home_walk(B):
        if job == 'gun' and not side.near:
            idle(B, FAR_HOME_AFTER_S, style, [np.array([0.0, 1.0, 3.0])])
        B.walk(HOME_WAY[(job, side.near)] + [home], style.walk_speed, style.gait, end_yaw=yaw_home)
    st.clip('Home', 'home', home_walk)
    st.clip('Rest', 'rest', lambda B: idle(B, loop_len(style, 6.0), style, looks), loop=True)
    st.clip('Fetch', 'fetch', lambda B: B.walk(FETCH_WAY[(job, side.near)] + [done.ground], style.walk_speed,
                                               style.gait, end_yaw=done.yaw))
    st.cur = done


def make_gun(solver, style, role, side):
    yaw_home = math.pi / 2
    b = standing(solver, style, side.home_gun, yaw_home)
    gun_in_right(b)
    far = not side.near
    # his side's first new wheel standing at his left in the garage, his left hand on its top (its axle the way it
    # has on its hub once he has rolled it out and stood it by)
    b.props['wheel'] = roll_pose(side.home_gun, yaw_home, -1.0, 0.0)
    b.hand['l'] = top_hand(b.props['wheel'][0], yaw_home)
    b.grip['l'] = 0.5
    st = Story(solver, role, style, b)
    st.clip('Garage', 'garage', lambda B: idle(B, loop_len(style, 6.0), style,
                                               [np.array([-2.0, 1.2, 0.0]), np.array([-3.0, 1.0, -4.0])]), loop=True)

    def out(B):
        # at his turn, running with his wheel to its hub and standing it by it (its carrier's place outside it)
        if far:
            # (round the car's nose and down its side, then round his wheel to his place behind its hub)
            roll_out(B, solver, style, side, 1, FAR_GUN_OUT, math.pi, dress=gun_in_right, turn=False)
            B.walk(FAR_GUN_PAST + [side.gun_wait], style.run_speed, style.gait,
                   end_yaw=kneeling(solver, style, side, 1).yaw)
        else:
            # (straight to it from the garage, a little behind its place: his own place by it, ahead of it, there)
            roll_out(B, solver, style, side, 1, [], math.pi / 2, dress=gun_in_right,
                     shift=np.array([0.0, 0.0, -NEAR_GUN_BACK]))
    st.clip('Out', 'out', out)
    # (standing at his place with natural idles while the car is far, a look up the lane where it comes from)
    st.clip('Ready', 'ready', lambda B: idle(B, loop_len(style, 5.0), style,
                                             [lane_back(), np.array([0.0, 0.8, -3.0])]), loop=True)

    # (out at his turn, he is at his place as his wheel goes up: ready as he stands, straight into his Close)
    st.clip('Guide', 'guide', lambda B: B.hold(0.3, lambda bb, t: bb))

    def close(B):
        t1 = kneeling(solver, style, side, 1)
        gun_ready(t1, side, 1, off=0.06)
        # (going down, the gun hanging by his hip, then to the nut: before (the coordinator's review of 14 December
        # 2026) in the captured man's empty hand, at his chest, then down 0.65 m onto the nut in 0.2 s)
        by_hip = gun_by_hip(solver)
        if far:
            # (his knee down where he stands, his gun to the nut)
            knee_down(B, solver, t1, by_hip, GUN_CLOSE_FAR_S)
            return
        # (a step in to the wheel and down on his knee)
        spot = side.kneel_spot(1) + np.array([side.sx * 0.35, 0.0, side.sz * 0.1])
        B.walk([spot], style.hurry_speed, style.gait, end_yaw=t1.yaw)
        knee_down(B, solver, t1, by_hip, GUN_CLOSE_NEAR_S)
    st.clip('Close', 'close', close)
    pts_wait = [np.array([-1.3, 1.0, -3.4]), GT.nut(side.first), np.array([1.4, 1.5, 0.6]), GT.nut(side.first)]
    st.clip('Steady', 'steady', lambda B: idle(B, loop_len(style, 6.0), style, pts_wait, amount=0.6,
                                               extra=lambda bb, t: gun_ready(bb, side, 1)), loop=True)
    gun_work(st, 'Work', 'work_first', side, 1)
    after_work = st.cur
    st.clip('Hold', 'hold_first', lambda B: idle(B, loop_len(style, 3.0), style, [GT.hub(side.first)], amount=0.5),
            loop=True)
    st.cur = after_work
    gun_screw(st, 'Screw', 'screw_first', side, 1)
    screwed = st.cur
    st.clip('Signal', 'signal_first', lambda B: gun_signal(B, side, solver))
    st.cur = screwed

    def move(B):
        # (the gun drawn back off the nut towards him first, then he stands up with it hanging by his right hip, and
        # walks and kneels again with it there: before (the coordinator's review of 14 December 2026) it swung in his
        # hand as he got up and walked, through the car's nose beside him)
        by_hip = gun_by_hip(solver)
        B.act(0.2, lambda u, t, s: gun_ready(s.copy(), side, 1, off=0.08 + 0.22 * ease(u)))
        # (the near one up a step out and towards his second wheel: before (the coordinator's review of 14 December
        # 2026) straight up where he knelt, his shoulder under the board man's pole beside the car's nose at
        # Brianza_JR; the far one's first old wheel rolls on that way, under his toes as he got up so)
        towards = unit(side.kneel_spot(2) - side.kneel_spot(1)) * (UP_TOWARDS_M if side.near else 0.0)
        t_up = standing(solver, style, B.cur.ground + np.array([side.sx * 0.15, 0.0, 0.0]) + towards, B.cur.yaw)
        by_hip(t_up)
        knee_up(B, solver, style, t_up, by_hip, clear_of=[side.old_pose(1)[0]])
        t2 = kneeling(solver, style, side, 2)
        gun_ready(t2, side, 2, off=0.06)
        # (along the car's side, inside the fuel man's place)
        B.walk([side.kneel_spot(2) + np.array([side.sx * 0.1, 0.0, side.sz * 0.35])], style.hurry_speed, style.gait,
               end_yaw=t2.yaw, fn=lambda bb, u, s, p: by_hip(bb))
        knee_down(B, solver, t2, by_hip, GUN_MOVE_DOWN_S)
    st.clip('Move', 'move', move)
    gun_work(st, 'Work2', 'work_second', side, 2)
    after_work2 = st.cur
    # (as at the first wheel: the game's Hold2 follows Work2, sat up with the gun by his hip)
    st.clip('Hold2', 'hold_second', lambda B: idle(B, loop_len(style, 4.0), style,
                                                   pts_wait[:1] + [GT.hub(side.second)], amount=0.5), loop=True)
    st.cur = after_work2
    gun_screw(st, 'Screw2', 'screw_second', side, 2)
    # (the far one's step back out and towards the car's middle, behind his carrier's: both out of the sweep of its
    # nose as it leaves)
    done_at = side.kneel_spot(2) + np.array([side.sx * side.step_out, 0.0, -side.sz * (0.2 if side.near else -0.29)])

    def signal2(B):
        if not far:
            gun_signal(B, side, solver, done_at, style)
            return
        # his hand up as he gets up from his knee (the wheel done), then down the car's side to the rear of his
        # corner ahead of his carrier, out of its way as it leaves (crew.ini Clear, the jacks coming down): no turn
        # to the car as he pulls up there (his outside foot swung out towards the fast lane)
        by_hip = gun_by_hip(solver)
        t_up = standing(solver, style, B.cur.ground, B.cur.yaw)
        by_hip(t_up)
        t_up.hand['l'] = None

        def hand_up(bb, u):
            k = ease(min(1.0, u * 2.0)) * (1 - ease(max(0.0, u * 2.0 - 1.0)))
            sh = solver.rig.chain(solver.pose(bb), 'upperarm_l')[1]
            acts.raised_hand(bb, 'l', sh, 'open', k, rot_y(bb.yaw) @ np.array([0.0, 0, 1]),
                             rot_y(bb.yaw) @ np.array([1.0, 0, 0]))
            return bb
        knee_up(B, solver, style, t_up, by_hip, fn=hand_up, clear_of=[side.old_pose(2)[0]])
        B.walk([FAR_GUN_CLEAR], style.hurry_speed, style.gait)
    st.clip('Signal2', 'signal_second', signal2)
    st.clip('Done', 'done', lambda B: idle(B, loop_len(style, 5.0), style,
                                           [np.array([1.4, 1.6, 0.6]), np.array([0.0, 1.0, 3.0])]), loop=True)
    early_home(st, solver, style, side, 'gun', side.home_gun, yaw_home)

    def back(B):
        # the second old wheel, lying where it fell, stood up on its tread at his left and rolled home beside him (the
        # car gone), laid flat there (the far one once his carrier has his and is on his way: their ways home cross)
        if far:
            idle(B, FAR_GUN_BACK_AFTER_S, style, [np.array([0.0, 1.0, 6.0])], extra=lambda bb, t: gun_in_right(bb))
        B.cur.props['wheel'] = side.old_pose(2)
        raise_flat(B, solver, style, side.home_gun, dress=gun_in_right, mark='pick_o2')
        roll_to(B, [side.home_gun], style.walk_speed, style, end_yaw=yaw_home)
        lay_flat(B, solver, style)
    st.clip('Back', 'back', back)
    st.clip('End', 'end', lambda B: idle(B, loop_len(style, 5.0), style, [np.array([-2.0, 1.2, 0.0])]), loop=True)
    names = {c.name: c for c in st.order}
    lines = ['Kind=Gun', 'Tool=gun,gun_tip', 'Wheel=%s,%s' % (side.first, side.second), 'Anchor=%s' % side.first,
             'Anchor2=%s' % side.second, 'Partner=%s' % role.replace('gun', 'tyres'), 'Lite=0', 'StopGo=0',
             'WheelNode=wheel', 'OutAtTurn=1'] + (['Clear=1'] if far else []) + [
             # (his part of the Work over, the old wheel rolling on: his Hold from then)
             'DoneAt=%.3f' % st.marks['done_o' + side.first][1], 'DoneAt2=%.3f' % st.marks['done_o' + side.second][1],
             'Carry=n%s,%s@0.000,%s' % (side.first, 'gt_%s_garage' % role, st.at('set_n1')),
             'Unused=n%s,%s@0.000,%s' % (side.first, 'gt_%s_garage' % role, st.at('set_n1')),
             'Carry=o%s,%s,%s' % (side.first, st.at('grab_o' + side.first), st.at('laid_o' + side.first)),
             'Carry=o%s,%s,%s' % (side.second, st.at('grab_o' + side.second), st.at('laid_o' + side.second)),
             'Carry=o%s,%s,%s' % (side.second, st.at('pick_o2'), st.end_of(names['gt_%s_back' % role]))]
    st.keys = lines
    st.meshes = ['prop_gun']
    st.nodes = ['wheel']
    return st


# ---- the carrier

# A wheel taken from the ground or laid there: down and up again as CMU's trial 69_75 squats (mocap_work.bend_frames:
# his feet where they stand, his back, hips and knees as captured, as deep as the wheel asks), played in the time the
# hand-made bend took (BEND_S); his hands go onto the wheel over HANDS_ON frames before the lowest and leave it over
# as many after it (laying it down). Before (12 December 2026) a straight blend to a crouch and back: mechanical.
BEND_S = {'upright': 1.0, 'flat': 1.2, 'down': 1.2}
HANDS_ON = 8


def _bend(B, solver, kind, low, place, mark, start=None):
    """The captured bend to a wheel (BEND_S[kind] s, his hands down to low m; start: him as the capture begins, B.cur
    by default); place(b, k, k_low, last) puts the wheel and his hands each frame (k 0..last); mark at the lowest."""
    last = max(8, int(round(BEND_S[kind] * FPS)) + 1) - 2
    frames, k_low = mocap_work.bend_frames(solver, B.cur if start is None else start, low=low, dur=BEND_S[kind],
                                           fn=lambda b, k, kl: place(b, k, kl, last) or b)
    B.act(*as_act(frames[:k_low + 1]))
    B.mark(mark)
    B.act(*as_act(frames[k_low + 1:]))


def _on_wheel(b, pos, rot, w, grip, up=0.06):
    """The wheel at pos, rot and his hands w of the way from where the capture has them onto it."""
    t = set_wheel(b.copy(), pos, rot, grip=grip, up=up)
    for s in 'lr':
        b.hand[s] = blend_limb(b.hand[s], t.hand[s], w)
        b.grip[s] = b.grip[s] + (grip - b.grip[s]) * w
    b.props['wheel'] = t.props['wheel']
    return b


def _hands_low(b, pos, rot, up=0.06):
    """How low his hands go on a wheel at pos, rot (m above the ground)."""
    h = hands_on_wheel(b, pos, rot, up)
    return float(min(h['l'].pos[1], h['r'].pos[1]))


def _empty_handed(solver, style, b):
    """b with his hands as he stands empty-handed and nothing in them (a bend that lays a wheel down ends so)."""
    s = standing(solver, style, b.ground, b.yaw)
    o = b.copy()
    for side in 'lr':
        o.hand[side], o.grip[side] = s.hand[side], s.grip[side]
    o.props.pop('wheel', None)
    return o


def pick_up_upright(B, solver, style, pos, rot):
    """To a wheel standing on its tread: in front of its face (the nearer one), bent down with his back straight, his
    hands at its sides, and up with it in front of him. Returns the way its axle lies along his facing (+1 or -1: a
    wheel is never turned end for end in his hands)."""
    s0 = B.cur
    axle = unit(np.array([rot[0, 0], 0.0, rot[2, 0]]))
    face = 1.0 if float(np.dot(s0.ground - pos, axle)) >= 0 else -1.0
    spot = np.array([pos[0], 0.0, pos[2]]) + axle * face * BY_AHEAD
    yaw = facing(spot, pos)
    if np.linalg.norm(spot - s0.ground) > 0.25:
        B.walk(round_wheel(s0.ground, spot, pos, rot) + [spot], style.hurry_speed, style.gait, end_yaw=yaw)
    elif abs(wrap_angle(yaw - s0.yaw)) > PIVOT_FROM:
        B.pivot(yaw)   # (a big turn to it on the spot first, step by step: never on a planted foot as he goes down)
    t_up = standing(solver, style, spot, yaw)
    (pc, rc), _h = held(t_up, -face, spin_of(rot))

    def place(b, k, kl, last):
        if k <= kl:
            return _on_wheel(b, pos, rot, window(k, kl - HANDS_ON, kl), 0.9, up=PICK_HANDS_UP)
        u = ease((k - kl) / max(1, last - kl))
        return _on_wheel(b, lerp(pos, pc, u) + UP * MOUNT_LIFT * math.sin(math.pi * u), slerp(rot, rc, u), 1.0, 0.9,
                         up=lerp(PICK_HANDS_UP, 0.06, u))
    _bend(B, solver, 'upright', _hands_low(B.cur, pos, rot, PICK_HANDS_UP), place, 'pick')
    return -face


def pick_up_flat(B, solver, style, pos, rot):
    """To a wheel lying flat: before its near edge, bent down, his hands under that edge, and up with it in front of
    him (its axle along his facing). Returns that way (+1)."""
    s0 = B.cur
    d = np.array([pos[0] - s0.ground[0], 0.0, pos[2] - s0.ground[2]])
    d = unit(d) if np.linalg.norm(d) > 0.05 else forward(s0.yaw)
    spot = np.array([pos[0], 0.0, pos[2]]) - d * (GT.tyre_r + BY_AHEAD * 0.5)
    yaw = facing(spot, pos)
    if np.linalg.norm(spot - s0.ground) > 0.25:
        B.walk(round_wheel(s0.ground, spot, pos, rot) + [spot], style.hurry_speed, style.gait, end_yaw=yaw)
    elif abs(wrap_angle(yaw - s0.yaw)) > PIVOT_FROM:
        B.pivot(yaw)
    t_up = standing(solver, style, spot, yaw)
    (pc, rc), _h = held(t_up, 1.0, 0.0)

    def place(b, k, kl, last):
        if k <= kl:
            return _on_wheel(b, pos, rot, window(k, kl - HANDS_ON, kl), 0.9)
        u = ease((k - kl) / max(1, last - kl))
        return _on_wheel(b, lerp(pos, pc, u) + UP * 0.10 * math.sin(math.pi * u), slerp(rot, rc, u), 1.0, 0.9)
    _bend(B, solver, 'flat', _hands_low(B.cur, pos, rot), place, 'pick')
    return 1.0


def put_down_flat(B, solver, style, pos, rot):
    """The wheel he holds in front of him laid flat on the ground before him (pos, rot: as it lies), his hands off it
    as he stands up."""
    s0 = B.cur
    p0, r0 = s0.props['wheel']

    def place(b, k, kl, last):
        if k <= kl:
            u = ease(k / max(1, kl))
            return _on_wheel(b, lerp(p0, pos, u) + UP * 0.06 * math.sin(math.pi * u), slerp(r0, rot, u), 1.0, 0.85)
        return _on_wheel(b, pos, rot, 1.0 - window(k, kl, kl + HANDS_ON), 0.85)
    _bend(B, solver, 'down', _hands_low(s0, pos, rot), place, 'put', start=_empty_handed(solver, style, s0))


def carry_to(B, style, spot, yaw, speed=None, sign=1.0):
    """Walks to spot (a place or a list of them) with the wheel held in front of him (its axle sign along his facing,
    its turn about it kept)."""
    pts = spot if isinstance(spot, list) else [spot]
    w = B.cur.props.get('wheel')
    spin = spin_of(w[1]) if w is not None else 0.0

    def fn(bb, u, s, p):
        (pc, rc), _h = held(bb, sign, spin)
        set_wheel(bb, pc, rc, grip=0.85)
        bb.lean -= 0.07
        return bb
    B.walk(pts, speed or style.hurry_speed * 0.9, style.gait, end_yaw=yaw, fn=fn)


def bent_by(solver, style, s0):
    """Man s0 bent over the wheel standing where it is in front of him (s0's props), his hands flat on its top: a new
    pose (wheel_by's, the wheel left where it stands)."""
    pos, rot = s0.props['wheel']
    to = pos - s0.ground
    to[1] = 0.0
    fwd = unit(to)
    t1 = standing(solver, style, s0.ground, s0.yaw)
    t1.props['wheel'] = (pos, rot)
    t1.hand['l'], t1.hand['r'] = on_top(pos, fwd, np.array([fwd[2], 0.0, -fwd[0]]))
    t1.grip['l'] = t1.grip['r'] = BY_GRIP
    t1.lean += BY_LEAN
    t1.hips = t1.hips + UP * -BY_KNEES
    return t1


STEADY_BY_IN_S = 0.6   # s: bent down to the wheel by its hub (and back up at the loop's end)


def steady_by(B, solver, style, side):
    """The carrier waiting by his second wheel (stood by its hub) while his gun man takes the old one off: he bends
    over it, his hands on its top, his weight shifting, his look going from the gun at the hub to the old wheel coming
    off and back to the first wheel; up again at the loop's end (its start). Before (the coordinator's review of 14
    December 2026): he stood stiff by it, his head up towards nothing."""
    s0 = B.cur
    bent = bent_by(solver, style, s0)
    dur = loop_len(style, 5.0)
    hub = GT.hub(side.second)
    looks = [hub, hub + np.array([side.sx * 0.6, -0.2, 0.0]), GT.hub(side.first), hub]

    def fn(b, t):
        w = smooth(t / STEADY_BY_IN_S) * smooth((dur - t) / STEADY_BY_IN_S)
        o = blend_body(b, bent, w)
        acts.breathe(o, t, loop=dur, amount=0.7)
        acts.sway(o, t, loop=dur, amount=style.sway * 0.8, period=dur / max(1, round(dur / 4.0)))
        acts.glance(o, t, looks, dur, hold=0.6)
        return turned_to_look(o)
    B.idle = True
    B.hold(dur, fn)


BY_HANDS = 0.30   # radians: each hand from the top of the wheel he waits with, round its tread
BY_GRIP = 0.3     # his fingers curled a little over it
BY_LEAN = 0.45    # radians: a man bent over the wheel standing in front of him, his hand on its top
BY_KNEES = 0.06   # m: and his knees bent this much


def on_top(pos, fwd, left):
    """His two hands flat on the top of a wheel standing before him (its axle along fwd), on either side of its top
    (BY_HANDS radians round its tread), his fingers forwards along it: (left hand, right hand)."""
    out = []
    for sgn in (1.0, -1.0):
        radial = UP * math.cos(BY_HANDS) + left * sgn * math.sin(BY_HANDS)
        out.append(hand_flat(pos + radial * GT.tyre_r, unit(fwd - left * sgn * 0.15), -radial))
    return out


def wheel_by(solver, style, s0, sign):
    """Man s0 (holding a wheel) as he waits with it stood on its tread in front of him (BY_AHEAD), his hands flat on
    its top, bent over it (his arms reach its top, never squatting to it): a new pose."""
    fwd = forward(s0.yaw)
    left = left_of(s0.yaw)
    pu, ru = wheel_upright(s0.ground + fwd * BY_AHEAD, fwd * sign, spin_of(s0.props['wheel'][1]))
    t1 = standing(solver, style, s0.ground, s0.yaw)
    t1.props['wheel'] = (pu, ru)
    t1.hand['l'], t1.hand['r'] = on_top(pu, fwd, left)
    t1.grip['l'] = t1.grip['r'] = BY_GRIP
    t1.lean += BY_LEAN
    t1.hips = t1.hips + UP * -BY_KNEES
    return t1


MOUNT_NEAR = 0.08   # m: a new wheel held this far out of its hub before he pushes it home (his knees clear of it)
PICK_HANDS_UP = 1.4  # his hands on the top half of a wheel before him as he takes it, puts it down or on its hub
# (half past ten and half past one: set_wheel's up)
MOUNT_LIFT = 0.24   # m: a new wheel lifted this much over the straight way from beside him to in front of him
MOUNT_DOWN_S = 0.3  # s: down to the wheel standing in front of him, his hands to its sides
MOUNT_UP_S = 0.3    # s: the new wheel up in front of him
MOUNT_IN_S = 0.35   # s: then carried onto the hub's way
MOUNT_HOME_S = 0.12  # s: pushed home onto the hub
MOUNT_AWAY_S = 0.35  # s: his step back from it
# his gun man screws once his hands are off the wheel and this much of his step back is done (his arms out of the
# gun man's way to the nut: crew.ini OnAt)
SCREW_AFTER_AWAY = 0.4
MOUNT_STEP_M = 0.75  # m: a way in to the hub longer than this: steps with it in front of him first, to this short of it
HANDS_OFF_M, HANDS_OFF_S = 0.12, 0.12   # m, s: his palms taken off the wheel's face straight out, before his step back


def mount(st, step, suffix, side, a, solver, style):
    """Bent down to the wheel standing in front of him and his hands to its sides, up with it, a step in beside the
    gun man, its middle onto the hub, pushed home (Carry ends on it)."""
    def make(B):
        s0 = B.cur
        p0, r0 = s0.props['wheel']
        spin = spin_of(r0)
        sign = 1.0 if float(np.dot(r0[:, 0], forward(s0.yaw))) >= 0 else -1.0
        t0 = crouch(solver, s0.ground, s0.yaw, **PICK_CROUCH)
        set_wheel(t0, p0, r0, grip=0.9, up=PICK_HANDS_UP)
        B.to(MOUNT_DOWN_S, t0)
        spot = side.mount_spot(a)
        hub, hrot = hub_pose(side, a, 0.0, spin)
        near, _r = hub_pose(side, a, MOUNT_NEAR, spin)
        # (turned to the hub beside the gun man: the wheel before him, both his arms forward, none across his chest;
        # his feet side by side, his knees apart: none under the wheel)
        t1 = standing(solver, style, spot, facing(spot, hub))
        rear = side.wheel(a).startswith('R')
        t1.hips = t1.hips + np.array([0.0, -0.20 if rear else -0.12, 0.0])   # (lower to a rear hub)
        t1.lean += 0.15
        set_wheel(t1, near, hrot, grip=0.9, up=PICK_HANDS_UP)

        # up in front of him where he stands (his hands to its sides as he faces it), then carried to the hub as he
        # steps in and turns to the car (round with him, never through his body)
        t_up = standing(solver, style, s0.ground, s0.yaw)
        (pc, rc), _h = held(t_up, sign, spin)
        set_wheel(t_up, pc, rc, grip=0.9)

        def lift(bb, u):
            k = ease(u)
            return set_wheel(bb, lerp(p0, pc, k) + UP * MOUNT_LIFT * math.sin(math.pi * k), slerp(r0, rc, k),
                             grip=0.9, up=lerp(PICK_HANDS_UP, 0.06, k))
        B.to(MOUNT_UP_S, t_up, fn=lift)
        gap = spot - s0.ground
        gap[1] = 0.0
        if float(np.linalg.norm(gap)) > MOUNT_STEP_M:
            mid = spot - unit(gap) * (MOUNT_STEP_M * 0.65)
            carry_to(B, style, [mid], facing(mid, hub), style.walk_speed, sign)
        s_from = B.cur
        pf, rf = s_from.props['wheel']

        def bring(bb, u):
            # (out in front of his knees first, then down to the hub's height: never down through his thighs)
            p, r = with_him(bb, s_from, (pf, rf), t1, (near, hrot), ease(min(1.0, u / 0.7)))
            low = with_him(bb, s_from, (pf, rf), t1, (near, hrot), ease(max(0.0, (u - 0.3) / 0.7)))[0]
            p = np.array([p[0], low[1], p[2]])
            return set_wheel(bb, p, r, grip=0.9, up=lerp(0.06, PICK_HANDS_UP, ease(u)))
        B.to(MOUNT_IN_S, t1, fn=bring)

        out = np.array([side.sx, 0.0, 0.0])

        def push(bb, u):
            # (pushed home along its axle by its tread, his hands where they hold it, their grip eased)
            k = ease(u)
            bb.lean = t1.lean + 0.05 * k
            return set_wheel(bb, lerp(near, hub, k), hrot, grip=0.9 - 0.4 * k, up=PICK_HANDS_UP)
        B.act(MOUNT_HOME_S, lambda u, t, s: push(s.copy(), u))
        B.mark('on')
        # (his palms off the wheel's face straight out from the car first: turning on to his sides, his fingers
        # never pass through the body beside the arch)
        off = B.cur.copy()
        for s in 'lr':
            h = off.hand[s]
            if h is not None:
                off.hand[s] = Limb(h.pos + out * HANDS_OFF_M, pole=h.pole, orient=h.orient)
        B.to(HANDS_OFF_S, off)
        B.mark('off')
        # (his step back from the car: the far one's out of its way as it leaves once his second wheel is on, short of
        # the fast lane)
        out = 0.25 if side.near else FAR_CLEAR_X - abs(float(spot[0])) if a == 2 else 0.35
        # (the far one's second: out and a little back, out of the sweep of the car's nose, 0.75 m and more from his
        # gun man kneeling behind the wheel all the way)
        back = 0.1 if side.near else 0.3 if a == 1 else -0.1
        t2 = standing(solver, style, spot + np.array([side.sx * out, 0.0, -side.sz * back]), side.face_car)
        t2.props['wheel'] = (hub, hrot)
        B.to(MOUNT_AWAY_S, t2)
    return st.clip(step, suffix, make)


def _gun_made(solver, side):
    """The side's gun man's clips made, what they leave in _STOOD and _OLD there (his clips are made first; made here
    when only the carrier's are)."""
    if (side.key, 1) not in _STOOD or (side.key, 1) not in _OLD:
        from style import Style
        role = 'gun_' + side.key
        make_gun(solver, Style(role), role, Side(side.near))


def stood_by(solver, side):
    """Where the gun man stood the side's first new wheel by its hub."""
    _gun_made(solver, side)
    return _STOOD[(side.key, 1)]


def _tyre_points(pos, rot, n=32):
    """Points on a wheel's tyre: round its tread at its two faces and between them (rot's first column its axle)."""
    ang = np.linspace(0.0, 2.0 * math.pi, n, endpoint=False)
    ring = np.cos(ang)[:, None] * rot[:, 1] + np.sin(ang)[:, None] * rot[:, 2]
    return np.concatenate([pos + ring * GT.tyre_r + rot[:, 0] * (k * GT.tyre_hw) for k in (-1, 0, 1)])


def _in_tyre(points, pos, rot, margin):
    """Whether any of points is within margin of a wheel's tyre (as a solid drum)."""
    d = np.asarray(points) - pos
    along = d @ rot[:, 0]
    radial = np.linalg.norm(d - along[:, None] * rot[:, 0], axis=1)
    return bool(np.any((np.abs(along) <= GT.tyre_hw + margin) & (radial <= GT.tyre_r + margin)))


def wheels_clear(a, b, margin=WHEELS_CLEAR):
    """Whether two wheels (pos, rot) are margin apart and more."""
    return not (_in_tyre(_tyre_points(*a), b[0], b[1], margin) or _in_tyre(_tyre_points(*b), a[0], a[1], margin))


def free_after(solver, side, a, mount_clip):
    """When the side's carrier may start his Mount of its wheel a (s into his gun man's Work: crew.ini FreeAt): the
    first frame from which his new wheel, all through his Mount, stays WHEELS_CLEAR from the old wheel and from the gun
    man's hand on it at the same moment of the Work (both where the Work leaves them after its end)."""
    _gun_made(solver, side)
    old = _OLD[(side.key, a)]
    new = [f.props['wheel'] for f in mount_clip.frames]

    def clear(d):
        for k, nw in enumerate(new):
            ow, hand = old[min(d + k, len(old) - 1)]
            if not wheels_clear(ow, nw) or (hand is not None and _in_tyre([hand], nw[0], nw[1], HAND_R)):
                return False
        return True
    return next((d for d in range(len(old)) if clear(d)), len(old)) / FPS


def make_carrier(solver, style, role, side):
    yaw_home = math.pi / 2
    b = standing(solver, style, side.home_tyres, yaw_home)
    far = not side.near
    # (his new wheels' axle along his facing on the near side, against it on the far side: the way it has on its hub,
    # never turned end for end)
    sign = -side.sx
    # (in the garage his side's second new wheel stands at his left, his left hand on its top)
    b.props['wheel'] = roll_pose(side.home_tyres, yaw_home, -1.0, 0.0)
    b.hand['l'] = top_hand(b.props['wheel'][0], yaw_home)
    b.grip['l'] = 0.5
    st = Story(solver, role, style, b)
    st.clip('Garage', 'garage', lambda B: idle(B, loop_len(style, 6.0), style, [np.array([-2.0, 1.2, 0.0])],
                                               amount=0.6), loop=True)
    spot = side.stand_by[1]

    def out(B):
        # at his turn, running with his wheel to its hub (the far one round the car's nose behind his gun man,
        # turning down along the car as he comes to it: no turn of the wheel there), stood by it, then on to his
        # place at the first wheel (round the wheels standing), facing the one his gun man has stood by its hub
        if far:
            roll_out(B, solver, style, side, 2, FAR_TYRE_OUT, side.roll_yaw(2))
        else:
            roll_out(B, solver, style, side, 2, [], math.pi / 2)
        # (the near one round the fuel man at the filler, the way he takes from one wheel to the other)
        B.walk(side.out_way + [spot], style.run_speed, style.gait,
               end_yaw=facing(spot, GT.hub(side.first)))
        B.cur.props['wheel'] = stood_by(solver, side)
    st.clip('Out', 'out', out)
    st.clip('Ready', 'ready', lambda B: idle(B, loop_len(style, 5.5), style, [GT.hub(side.first)], amount=0.5),
            loop=True)
    # (out at his turn, he is at his place as his gun man's wheel goes up: straight into his Close)
    st.clip('Guide', 'guide', lambda B: B.hold(0.3, lambda bb, t: bb))

    def close(B):
        # (bent over the wheel his gun man stood by its hub before him, his hands on its top: he has it from here,
        # turned to its hub as he takes it when it stands as it rolled)
        B.mark('take_n1')
        B.to(NEAR_CLOSE_S, wheel_by(solver, style, B.cur, sign))
    st.clip('Close', 'close', close)
    wait_first = st.cur
    st.clip('Steady', 'steady', lambda B: idle(B, loop_len(style, 6.5), style,
                                               [GT.hub(side.first), np.array([-1.3, 1.0, -3.4]),
                                                np.array([1.4, 1.5, 0.6])], amount=0.7,
                                               extra=lambda bb, t: bb), loop=True)
    free = [free_after(solver, side, 1, mount(st, 'Mount', 'mount_first', side, 1, solver, style))]
    st.marks['on_n1'], st.marks['off_n1'] = st.marks.pop('on'), st.marks.pop('off')
    mounted = st.cur
    st.clip('After', 'after_first', lambda B: idle(B, loop_len(style, 4.0), style, [GT.hub(side.first)]), loop=True)
    st.cur = mounted

    def to_second(B, within=None):
        """To the second wheel's new one standing by its hub where his gun man stood it (Move after the first one's
        mount, Pickup when the first was not changed), outside his gun man's way; the far one's within its time."""
        B.cur.props['wheel'] = _STOOD[(side.key, 2)]
        spot = side.stand_by[2]
        face = facing(spot, GT.hub(side.second))
        if side.near:
            B.walk(side.second_way + [spot], style.hurry_speed, style.gait, end_yaw=face)
        else:
            # (pulled up along his way, then turned on the spot to the wheel, his feet under him: never swung out
            # towards the fast lane as a turn made pulling up would)
            B.walk(side.second_way + [spot], style.hurry_speed, style.gait)
            B.pivot(face)
            B.within(within)
        B.mark('pick')
    st.clip('Move', 'move', lambda B: to_second(B, FAR_MOVE_S))
    st.marks['pick_n2_move'] = st.marks.pop('pick')
    wait_second = st.cur
    # the first not changed: its new wheel stood where its old one would rest, then the second one's taken (Pickup)
    st.cur = wait_first

    def putaway(B):
        # (laid flat where its old one would lie: his walk home takes it from there either way)
        pos, rot = B.cur.props['wheel']
        s = pick_up_upright(B, solver, style, pos, rot)
        dest, drot = side.old_pose(1)
        d = unit(np.array([dest[0] - B.cur.ground[0], 0.0, dest[2] - B.cur.ground[2]]))
        spot = np.array([dest[0], 0.0, dest[2]]) - d * (GT.tyre_r + BY_AHEAD * 0.5)
        carry_to(B, style, [spot], facing(spot, dest), sign=s)
        put_down_flat(B, solver, style, dest, drot)
    st.clip('Putaway', 'putaway', putaway)
    st.marks.pop('pick', None)
    st.marks['put_n1'] = st.marks.pop('put')
    st.clip('Pickup', 'pickup', lambda B: to_second(B, FAR_PICKUP_S))
    st.marks['pick_n2_pickup'] = st.marks.pop('pick')
    st.cur = wait_second
    st.clip('Steady2', 'steady_second', lambda B: steady_by(B, solver, style, side), loop=True)
    free.append(free_after(solver, side, 2, mount(st, 'Mount2', 'mount_second', side, 2, solver, style)))
    st.marks['on_n2'], st.marks['off_n2'] = st.marks.pop('on'), st.marks.pop('off')
    if far:
        def clear_second(B):
            # (out of the car's way before it leaves: a step straight back out from the front wheel, facing the car,
            # his gun man screwing it on behind him; turned down the car, then behind his gun man once he is on his
            # way: crew.ini Clear)
            steps_back(B, solver, style, FAR_TYRE_STEP, side.face_car)
            B.pivot(facing(FAR_TYRE_STEP, FAR_TYRE_CLEAR))
            if FAR_TYRE_GO_S - B.t > 0.05:
                idle(B, FAR_TYRE_GO_S - B.t, style, [GT.hub(side.second), FAR_GUN_CLEAR + np.array([0.0, 1.2, 0.0])])
            B.walk([FAR_TYRE_CLEAR], style.hurry_speed, style.gait)
            B.within(FAR_CLEAR_S)
        st.clip('Signal2', 'clear_second', clear_second)
    st.clip('Done', 'done', lambda B: idle(B, loop_len(style, 5.0), style, [np.array([1.4, 1.6, 0.6])]), loop=True)
    early_home(st, solver, style, side, 'tyres', side.home_tyres, yaw_home)

    def back(B):
        # (the car gone: the far one round the car's side of the old front wheel to the old rear one, before his gun
        # man goes for his; the near one up the empty stall to the old front wheel, clear of his gun man and of the
        # old rear wheel lying by the car's place, the gun man's way to it)
        B.walk(FAR_BACK_WAY if far else NEAR_BACK_WAY, style.walk_speed, style.gait)
        pos, rot = side.old_pose(1)
        B.cur.props['wheel'] = (pos, rot)
        s = pick_up_flat(B, solver, style, pos, rot)
        carry_to(B, style, side.home_tyres, math.pi / 2, style.walk_speed, s)
    st.clip('Back', 'back', back)
    st.marks['pick_o1'] = st.marks.pop('pick')
    st.clip('End', 'end', lambda B: idle(B, loop_len(style, 5.0), style, [np.array([-2.0, 1.2, 0.0])]), loop=True)
    names = {c.name: c for c in st.order}
    w1, w2 = side.first, side.second
    lines = ['Kind=Carrier', 'Wheel=%s,%s' % (w1, w2), 'Anchor=%s' % w1, 'Anchor2=%s' % w2,
             'Partner=%s' % role.replace('tyres', 'gun'), 'Lite=0', 'StopGo=0', 'WheelNode=wheel', 'OutAtTurn=1',
             # (his Mount once the old wheel leaves room, into his gun man's Work; the new wheel home in it, his
             # hands off it and his arms out of the gun man's way)
             'FreeAt=%.3f' % free[0], 'FreeAt2=%.3f' % free[1],
             'OnAt=%.3f' % (st.marks['off_n1'][1] + SCREW_AFTER_AWAY * MOUNT_AWAY_S),
             'OnAt2=%.3f' % (st.marks['off_n2'][1] + SCREW_AFTER_AWAY * MOUNT_AWAY_S)]
    if far:
        # (he follows his gun man round the car's nose)
        lines += ['Clear=1', 'OutAfter=%.3f' % CARRIER_FAR_AFTER_S]
    start = 'gt_%s_garage@0.000' % role
    back_end = st.end_of(names['gt_%s_back' % role])
    lines += ['Carry=n%s,%s,%s' % (w2, start, st.at('set_n2')),
              'Carry=n%s,%s,%s' % (w1, st.at('take_n1'), st.at('on_n1')),
              'Carry=n%s,%s,%s' % (w2, st.at('pick_n2_move'), st.at('on_n2')),
              'Carry=n%s,%s,%s' % (w2, st.at('pick_n2_pickup'), st.at('on_n2')),
              'Carry=o%s,%s,%s' % (w1, st.at('pick_o1'), back_end),
              'Unused=n%s,%s,%s' % (w1, st.at('take_n1'), st.at('put_n1')),
              'Unused=n%s,%s,%s' % (w1, st.at('pick_o1'), back_end)]
    st.keys = lines
    st.meshes = []
    st.nodes = ['wheel']
    return st


def make(solver, style, role):
    side = Side(role.endswith('near'))
    if role.startswith('gun'):
        return make_gun(solver, style, role, side)
    return make_carrier(solver, style, role, side)
