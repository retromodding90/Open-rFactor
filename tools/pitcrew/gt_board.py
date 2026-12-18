# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""The board man (crew.ini Kind=Lollipop, Anchor=Front): he walks out with the pit board to the box's front on the
garage's side, out of the car's way in (an AI car comes in at an angle, its nose swinging wide towards the garage),
waits looking down the lane, lowers the board out over the car's stop before it comes in (the port starts it from the
car's arrival foreseen: crew.ini GuideLead) so that the driver aims at it ("BRAKES ON") and stops with it before his
eyes, holds it there through the stop, watching his men (the far side's cross the stall ahead of the nose, under it),
looks down the lane for traffic, turns the board ("1 GEAR") and lifts it away (the release: ReleaseAt), steps back as
the car leaves, then walks home with it.
"""
import math

import numpy as np

from body import hand_holding
from gt_common import Story, idle, lane_ahead, lane_back, loop_len, standing
from mathx import axis_angle, ease, lerp, rot_y, slerp, unit
from motion import blend_body
from postures import facing
from props import BOARD_POLE, round_grip

# his place beside the car's nose, the garage's side: out of the car's way in (an AI car's nose swings towards the
# garage as it comes in at an angle: only the board over its way, above its roof) and out (it leaves forwards,
# turning away from the garage), behind the far carrier crossing back ahead of the nose,
# ahead of and 0.6 m and more out from the near gun man kneeling at the front wheel (their hips: crew_bodies.c APART_M),
# clear of its old wheel laid flat inside him (gt_wheels.py OLD_*), and his reach (his step back at the release
# included) inside a short box's garage front with room to spare
# (crew.ini Reach: 2.9 m and more from the car's middle needs no turn; a nearer front turns him about the mark towards
# the car's front)
POST = np.array([-2.62, 0.0, -0.15])
# the board's middle as he holds it out: over the bonnet's front on his side, in front of the driver's eyes (seen
# through the top of his windscreen as he comes in and once he stands), its plate's low edge 0.2 m over a GT car's roof
# (the car comes in under it, also one that slides past its mark), his pole its length from his hands and ahead of the
# near gun man kneeling at the front wheel; held high at his pole's end (the real board men's: their hands up, the
# board well over the roof; before (the coordinator's review of 14 December 2026) 0.10 m lower, his hands 0.06 m
# lower: OUT_HANDS)
OVER = np.array([-0.82, 1.80, -0.22])
OUT_HANDS = np.array([-0.10, 1.18, 0.22])   # m: his hands on the pole held out (his own frame: x left, y up, z forward)
# s: the board out over the car's stop that long at least before the car stands (crew.ini GuideLead: the port starts
# his guide from the car's way in, crew_steps.c lower_at)
GUIDE_LEAD = 2.0
# his wait in the garage at the call (the far side's men across the stall ahead of his place first) and his way out
# (between the windscreen man at his place, gt_screen.py POST, and the far gun man waiting in the garage, a metre
# from each)
OUT_AFTER_S = 10.0
# m: the room his box keeps ahead of his reach when the port turns him about the mark at a garage's front nearer than
# his reach (crew_frame.c front_turns, crew.ini TurnAheadMax): the far side's wheel men crossing ahead of the car's nose
# with their wheels, between him and the box's front (at Brianza, the box's front 1.2 m ahead of the nose: turned 23
# degrees, his reach 0.8 m from it, he had their wheels against his shins)
TURN_ROOM = 0.90
# the point he is turned about (TurnAbout): over the bonnet, 0.45 m in from his board towards the car's middle. His
# board goes ahead of the mark by 0.15 m at a turn of 20 degrees (0.23 m at 30), its pole ahead of the near gun man
# standing up from his front wheel under it, he and his board behind the nose's crew at work in front of the car.
# (Turned about the board itself, his pole crossed that gun man's shoulder at Brianza_JR, 73 mm; about the set's
# origin, his board 0.4 m ahead at 31 degrees, he and his board went into the nose's men, 105 mm: GTPC at
# Brianza_ItalianGP.)
TURN_ABOUT = np.array([OVER[0] + 0.45, 0.0, OVER[2]])
OUT_WAY = [np.array([-5.35, 0.0, 0.50])]
# the board held up in front of him after the release: its pole upright before his chest
UP_AT = np.array([-0.05, 0.98, 0.30])
UP_TILT = -0.15
# his place in the garage: 0.7 m ahead of the windscreen man's (gt_screen.py HOME; 0.6 at 0.95, the two men's idles
# swaying into each other's room) and 1.1 m behind the nose's far new piece man's
HOME = np.array([-6.0, 0.0, 1.05])
LIFT_AWAY = 0.15                     # m: the board lifted that much more on its way off the car's nose
# his half step at the release: forwards and a little out, clear of the car's front corner as it leaves (that corner
# never comes out towards the garage on its way out), his reach within the garage front's room (POST)
RELEASE_STEP = np.array([0.0, 0.0, 0.20])
POLE_FOOT = -0.30                    # the pole's foot below the board node's origin (prop_meshes.py board)
HIGH = 0.42                          # m: his left hand that far up the pole from his right one
# his fists round the pole (pole_hold): the fingers as near these (his own frame: x left, y up, z forward) as the pole
# lets them, the palm on the side of it these say; the right hand's from the pole up before him or out over the car
# (RIGHT_HOLD) to the pole carried upright at his side (RIGHT_SIDE: his forearm along it, the pole across his fist), the
# left's from the board up before him (LEFT_UP) to out over the car (LEFT_OUT). Found with the
# solver (tools/pitcrew/limits.py's ranges): each wrist within 20 degrees of its middle, the forearm turned 60 at most,
# the fist on the pole (the board's first grips, its frame's own, left his left wrist bent back 70 degrees, at the end
# of its ranges, and out of reach of the pole held out: his hand open beside it)
RIGHT_HOLD = ((0.55, -0.40, 0.73), (1.0, 0.0, 0.0))
RIGHT_SIDE = ((0.0, -0.55, 0.83), (1.0, 0.0, 0.0))
LEFT_UP = ((-0.84, 0.53, 0.15), (-0.26, -0.14, -0.96))
LEFT_OUT = ((-0.70, 0.07, 0.71), (0.25, -0.91, 0.33))
POLE_SLANT = math.radians(40.0)      # the pole across his palm aslant by this much at most (a fist's own slant)
POLE_GRIP = 1.1   # his fingers round the pole: closed until each touches it (hands.py)


def pole_hold(b, pos, rot, s, y, out=0.0, side=0.0):
    """His hand s round the pole of the board at (pos, rot) at height y of its frame (the pole along its +Y), held
    as RIGHT_HOLD, RIGHT_SIDE, LEFT_UP and LEFT_OUT say (out: the left's from up to out; side: the right's from the
    board held before him to carried at his side)."""
    a = rot[:, 1]
    turn = rot_y(b.yaw)
    if s == 'r':
        fingers, palm = (lerp(np.array(h), np.array(d), side) for h, d in zip(RIGHT_HOLD, RIGHT_SIDE))
    else:
        fingers, palm = (lerp(np.array(u), np.array(o), out) for u, o in zip(LEFT_UP, LEFT_OUT))
    want = turn @ unit(fingers)
    across = unit(want - a * float(np.dot(want, a)))
    slant = max(-POLE_SLANT, min(POLE_SLANT, math.asin(max(-1.0, min(1.0, float(np.dot(want, a)))))))
    f = across * math.cos(slant) + a * math.sin(slant)
    n = np.cross(a, across)
    if float(np.dot(n, turn @ palm)) < 0.0:
        n = -n
    return hand_holding(pos, rot, round_grip(rot.T @ f, rot.T @ n, (0.0, y, 0.0), BOARD_POLE[3], s))


def board_at_side(b, lift=0.0):
    """The board carried upright at his right side (its pole off the ground by lift: 0 its foot on the ground)."""
    yaw = b.yaw
    foot = b.ground + rot_y(yaw) @ np.array([-0.30, 0.0, 0.10])
    pos = foot + np.array([0.0, -POLE_FOOT + lift, 0.0])
    rot = rot_y(yaw) @ axis_angle((1, 0, 0), 0.06)
    return pos, rot


def board_out(b, over, tilt=0.0, flip=False):
    """The board held out over the car's nose: its pole from his hands towards 'over' (the board's middle), its
    face towards the car (the driver: -Z), turned to its back face (flip) for "1 GEAR"."""
    hands = b.ground + rot_y(b.yaw) @ OUT_HANDS
    d = unit(over - hands)
    zf = np.array([0.0, 0.0, 1.0 if flip else -1.0])
    zf = unit(zf - d * float(np.dot(zf, d)))
    x = np.cross(d, zf)
    rot = np.column_stack([x, d, zf]) @ axis_angle((0, 1, 0), tilt)
    pos = over - d * 1.66
    return pos, rot


def hold_board(b, pos, rot, two=True, low=0.0, high=HIGH, spin=0.0, out=0.0, side=0.0):
    """The board at (pos, rot) in his hands round its pole (out, side: his hold, pole_hold), the board turned about its
    pole by spin (radians) in them (the pole turned in his fists: his hands keep their hold)."""
    b.props['board'] = (pos, rot @ axis_angle((0, 1, 0), spin))
    b.hand['r'] = pole_hold(b, pos, rot, 'r', low, side=side)
    b.grip['r'] = POLE_GRIP
    if two:
        b.hand['l'] = pole_hold(b, pos, rot, 'l', high, out)
        b.grip['l'] = POLE_GRIP
    else:
        b.hand['l'] = None
    return b


def make(solver, style, role='board'):
    yaw_home = math.pi / 2
    b = standing(solver, style, HOME, yaw_home)
    pos, rot = board_at_side(b)
    hold_board(b, pos, rot, two=False, low=0.75, side=1.0)
    st = Story(solver, role, style, b)
    garage_loop = loop_len(style, 6.0)
    look_lane = [np.array([0.0, 1.3, 2.0]), np.array([-3.0, 1.5, 3.0]), np.array([1.0, 1.4, 6.0])]

    def keep_board_side(two=False, low=0.75, lift=0.0):
        def fn(bb, *a):
            p, r = board_at_side(bb, lift)
            return hold_board(bb, p, r, two=two, low=low, side=1.0)
        return fn

    st.clip('Garage', 'garage', lambda B: idle(B, garage_loop, style, look_lane, extra=keep_board_side()), loop=True)

    # out: the board lifted off the floor, walked out round the car's place to his post, put down on its foot
    def out(B):
        idle(B, OUT_AFTER_S, style, look_lane, extra=keep_board_side())
        B.act(0.5, lambda u, t, s0: keep_board_side(low=0.0, lift=0.75 * ease(u))(blend_body(s0, s0, 0.0)))
        # (turned to where he holds the board out, his head down the lane)
        yaw_post = facing(POST, OVER * np.array([1.0, 0.0, 1.0]))
        B.walk(OUT_WAY + [POST], style.run_speed, style.gait, end_yaw=yaw_post,
               fn=lambda bb, u, s, p: keep_board_side(low=0.0, lift=0.75)(bb))
        B.act(0.45, lambda u, t, s0: keep_board_side(low=0.75 * ease(u), lift=0.75 * (1 - ease(u)))(s0.copy()))
    st.clip('Out', 'out', out)
    ready_loop = loop_len(style, 6.0)
    lane = lane_back()
    st.clip('Ready', 'ready', lambda B: idle(B, ready_loop, style, [lane, lane + np.array([2.0, 0, 6.0]),
                                                                     np.array([-2.0, 1.2, -4.0])],
                                             extra=keep_board_side()), loop=True)
    # the guide, as the car comes (GUIDE_LEAD before it stands): a half step towards its place, the board lifted off
    # the floor and lowered out over its stop, his left hand taking the pole on its way, his eyes on the car coming
    over = OVER

    def guide(B):
        s0 = B.cur
        t1 = s0.copy()
        # (a short one: his left arm stays out of the near gun man's way to his place)
        t1.ground = s0.ground + rot_y(s0.yaw) @ np.array([0.0, 0.0, 0.04])
        t1.foot['l'].pos = t1.foot['l'].pos + rot_y(s0.yaw) @ np.array([0.0, 0.0, 0.08])
        t1.lean += 0.05
        p1, r1 = board_out(t1, over)
        hold_board(t1, p1, r1, out=1.0)
        t1.look = lane_back()
        p0, r0 = s0.props['board']

        def lower(bb, u):
            # (its plate up past his shoulder, then down over the car's place)
            k = ease(u)
            pp = lerp(p0, p1, k) + np.array([0.0, 0.25 * math.sin(math.pi * k), 0.0])
            # (his left hand takes the pole in its hold out over the car)
            return hold_board(bb, pp, slerp(r0, r1, k), two=u > 0.3, low=0.75 * (1 - k), out=1.0, side=1.0 - k)
        B.to(1.5, t1, fn=lower)
        B.hold(0.2, lambda bb, t: bb)
    st.clip('Guide', 'guide', guide)
    held = st.cur
    points = [np.array([-0.3, 1.05, -2.6]), np.array([-1.5, 1.0, -3.4]), np.array([-1.6, 0.5, -1.2]),
              np.array([1.6, 0.5, -1.2]), np.array([3.0, 1.2, -20.0]), np.array([-0.3, 1.05, -2.6])]
    for k in range(3):
        dur = loop_len(style, 5.0 + k)
        pts = points[k:] + points[:k]

        def steady(B, pts=pts, dur=dur, k=k):
            def wob(bb, t):
                a = 0.02 * math.sin(2 * math.pi * t / dur) * style.fidget
                p, r = board_out(bb, over + np.array([a, a * 0.5, 0.0]), tilt=a * 2)
                return hold_board(bb, p, r, out=1.0)
            idle(B, dur, style, pts, extra=wob)
        st.cur = held
        st.clip('Steady', 'steady%d' % (k + 1), steady, loop=True)
    st.cur = held

    # the release: a look down the lane, the board turned ("1 GEAR"), then lifted up and away as he steps back; the
    # car goes once it is up (his hands then out of its way: ReleaseAt)
    def release(B):
        s0 = B.cur
        B.hold(0.9, lambda bb, t: setattr(bb, 'look', lane_back() + np.array([3.0, 0.0, 0.0])) or bb)

        def turn(bb, u):
            p, r = board_out(bb, over)
            bb.look = np.array([-0.3, 1.05, -2.6])
            return hold_board(bb, p, r, spin=math.pi * ease(u), out=1.0)
        B.act(0.55, lambda u, t, s: turn(s.copy(), u))
        # (his step back, away from the car's way out)
        t2 = s0.copy()
        t2.ground = s0.ground + RELEASE_STEP
        t2.foot['l'].pos = t2.foot['l'].pos + RELEASE_STEP
        t2.foot['r'].pos = t2.foot['r'].pos + RELEASE_STEP * 0.8
        t2.lean = s0.lean - 0.08
        t2.look = lane_ahead()
        # (lifted away, then held up in front of his chest: his hands at chest and shoulder height, never over his
        # head while he waits for the car to go)
        pu = t2.ground + rot_y(t2.yaw) @ UP_AT
        ru = rot_y(t2.yaw) @ axis_angle((1, 0, 0), UP_TILT)
        hold_board(t2, pu, ru)
        p0, r0 = board_out(s0, over)

        def up(bb, u):
            # (turned back in his hands as he lifts it)
            k = ease(u)
            # (his left hand off the pole as he lifts it, back on it once it is up: its hold out, then up)
            return hold_board(bb, lerp(p0, pu, k) + np.array([0.0, LIFT_AWAY * math.sin(math.pi * k), 0.0]),
                              slerp(r0, ru, k), spin=math.pi * (1.0 - k), two=u < 0.2 or u > 0.8,
                              out=1.0 if u < 0.5 else 0.0)
        B.to(1.1, t2, fn=up)
        B.mark('release')
    st.clip('Release', 'release', release)
    st.keys.append('ReleaseAt=%.3f' % st.marks['release'][1])

    def board_up(bb, t=None):
        p, r = bb.props['board']
        return hold_board(bb, p, r)
    st.clip('Await', 'await', lambda B: idle(B, loop_len(style, 3.0), style, [lane_ahead(), lane_ahead()],
                                            extra=board_up), loop=True)

    # departed: the board brought down to his side, a turn towards the garage
    def departed(B):
        s0 = B.cur
        t3 = s0.copy()
        t3.yaw = s0.yaw + 0.6
        p, r = board_at_side(t3, 0.75)
        hold_board(t3, p, r, two=False, low=0.0, side=1.0)
        t3.look = np.array([-4.0, 1.4, 0.0])
        t3.lean = style.height_lean
        p0, r0 = s0.props['board']

        def down(bb, u):
            k = ease(u)
            # (his left hand off the pole first, before it swings to his right side)
            return hold_board(bb, lerp(p0, p, k), slerp(r0, r, k), two=u < 0.2, low=0.0, side=k)
        B.to(1.3, t3, fn=down)
    st.clip('Departed', 'departed', departed)

    def back(B):
        B.walk([HOME], style.walk_speed, style.gait, end_yaw=yaw_home,
               fn=lambda bb, u, s, p: keep_board_side(low=0.0, lift=0.75)(bb))
        B.act(0.45, lambda u, t, s0: keep_board_side(low=0.75 * ease(u), lift=0.75 * (1 - ease(u)))(s0.copy()))
    st.clip('Back', 'back', back)
    st.clip('End', 'end', lambda B: idle(B, loop_len(style, 5.0), style, look_lane, extra=keep_board_side()),
            loop=True)
    st.keys = ['Kind=Lollipop', 'Anchor=Front', 'Lite=1', 'StopGo=1', 'TurnAheadMax=99.000,%.3f' % TURN_ROOM,
               'TurnAbout=%.3f,%.3f' % (TURN_ABOUT[0], TURN_ABOUT[2]), 'GuideLead=%.3f' % GUIDE_LEAD] + st.keys
    st.meshes = ['prop_board']
    return st
