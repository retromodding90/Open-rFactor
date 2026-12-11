# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""The windscreen man (crew.ini Kind=Screen): out of the garage to the front of the box on the garage's side, the
first of the far side's men there (out of the car's way in, which may sweep all of the far side), he waits for the
car; while the fuel flows (the car on its wheels) he crosses the stall ahead of its nose, goes down its far side
(his alone: its wheel men still in the garage) to the windscreen's foot, and rubs the glass clean with a
folded cloth: his right palm flat on it in small overlapping circles, row after row from its top down over the half on
his side (the driver's, on the car's left) and on to its middle, his left hand on the A-pillar's foot, his trunk bent
over the car's side as far as the circles need. Home before the far side's wheel men come out (crew_jobs.c
screen_segments), he lifts the cloth off, steps back and goes back up the car's side and across ahead of its nose to
where he waited, then home (a stop without the glass: home from there once the car stands). The cloth stays in his
right hand on his walks. The port lays the cloth and his left hand on the real car's windscreen (crew.ini Glass=:
crew_jobs.c) and times him by the game's (crew_jobs.c).
"""
import copy
import math

import numpy as np

import acts
import mocap_walk
import mocap_work
from body import PALM_OFF, hand_on
from car import GT
from gt_common import Story, idle, lane_back, loop_len, standing
from mathx import axis_angle, unit
from postures import facing
from props import CLOTH_AHEAD, CLOTH_FACE, CLOTH_GRIP

UP = np.array([0.0, 1.0, 0.0])
ACROSS = np.array([1.0, 0.0, 0.0])   # the car's left: the glass's across (screen_point's u)
# his place in the garage's front: ahead of the far gun man's, behind the board man's (gt_board.py HOME) and not on
# his way out (the men's waits there stay the clips' whatever the car: crew_frame.c home_weight); his way out first
# away from the board man waiting there, then up to his POST (never nearer to him than they wait)
HOME = np.array([-5.90, 0.0, 0.35])
OUT_WAY = [np.array([-5.40, 0.0, 0.30])]
# where he waits for the car, and again after the glass: at the box's front on the garage's side, out of the car's
# way in, a metre ahead of the board man's way out (gt_board.py OUT_WAY) and of the far side's wheel men's way to the
# car's nose (gt_wheels.py FAR_GUN_OUT); home from it
POST = np.array([-4.95, 0.0, 1.45])
# s: his wait once his glass is asked (the car standing: the board swung out over its bonnet)
GO_AFTER_S = 1.0
# where he stands to clean: beside the A-pillar's foot, his hips against the car's side (he leans over it)
WORK = np.array([1.25, 0.0, -1.93])
# his way down the car's side to the glass and back up, the car's far side his alone (the far side's wheel men come
# out once he is home: crew_jobs.c screen_segments), his feet well inside the box's lane-side edge as he turns at the
# car's nose (the fast lane at its nearest, as at Le Mans)
DOWN = [np.array([1.80, 0.0, 0.42]), np.array([1.88, 0.0, -0.85]), np.array([1.65, 0.0, -1.75])]
# his way across the stall once the car stands: between its nose and the box's front edge (in front of the board
# man), to the far side's line
ACROSS_WAY = [np.array([-2.6, 0.0, 0.80]), np.array([1.55, 0.0, 0.80])]
# s: his wait at his post before he goes home: the far side's wheel men, out as the car stands when it has no fuel,
# cross the box's front first
BACK_AFTER_S = 2.0
# the cloth's circles: the rows their middle follows across the glass (screen_point's v), the top one first, each
# overlapping the last (the cloth reaches a circle's radius and half its width, about 0.12 m, each side)
ROWS = (0.86, 0.64, 0.42, 0.20)
CIRCLE_R = 0.055     # m: a circle's radius
CIRCLE_S = 0.5       # s: one circle (two a second: brisk rubbing, his forearm within a man's pace)
ADVANCE = 0.065      # m: the circles' middle moved on about this much a circle (each overlapping the last)
EDGE_IN = 0.15       # m: the circles' middle this far inside the glass's side edge at most
PILLAR_CLEAR = 0.24  # m: ... and this far on the rows beside his left hand (below PILLAR_ROWS_V)
PILLAR_ROWS_V = 0.45
FAR_STEP = 0.02      # m: far_x's search across a row
ROCK = 0.12          # radians: his hand rocked about the glass's normal with each circle (his wrist's play)
PILLAR_V = 0.18      # his left hand on the A-pillar this far up the glass's side edge (screen_point's v)
PILLAR_OUT = 0.02    # m: its palm's middle this far outside the glass's edge (on the pillar and the glass's edge)
REACHED_M = 0.003    # m: the cloth's face this near its place on the glass: within his reach (far_x)
CLOTH_SKIN = 0.004   # m: the cloth's face this far out of the glass (on it)
CLOTH_ROUNDS, CLOTH_CLOSE_M = 6, 0.003   # cloth_onto: its corrections at most, and the miss it stops at
HANDS_ARC = 0.12     # m: his hands' arc up as he brings them over the car's side onto the glass, or takes them off
LIFT_OFF = 0.12      # m: the cloth lifted this far off the glass before he steps back
GLASS_CLEAR = 0.01   # m: off_body's margin over the car
OFF_BODY_EASE = 10   # frames: off_body's raise begun this long before it is needed, ended after
SAMPLES = 24         # points of each straight piece of the circles' way (centre_way)


def holding(b, *_):
    """His right hand's fingers flat on the folded cloth in it (props.py CLOTH_GRIP); a walk's fn as well."""
    b.grip['r'] = CLOTH_GRIP
    return b


def stand_at(solver, style, spot, yaw, **kw):
    return holding(standing(solver, style, spot, yaw, **kw))


def half_width(v):
    """The glass's half width at v up it."""
    return GT.screen_lo[0] + (GT.screen_hi[0] - GT.screen_lo[0]) * v


def glass_at(x, v):
    """The glass's outer face at x across (metres from the car's middle, to its left) and v up it (screen_point's),
    and its normal there."""
    return GT.screen_point(x / half_width(v), v)


def plane_normal(v):
    """The glass's plane's normal at v (its bulge left out: the pillar beside it lies in that plane)."""
    return GT.screen_point(0.0, v)[1]


def near_x(v):
    """How far across the circles' middle goes on row v: inside the glass's side edge, clear of his left hand."""
    return half_width(v) - (PILLAR_CLEAR if v < PILLAR_ROWS_V else EDGE_IN)


def centre_way(far):
    """The circles' middle's way round the glass, closed: along each row in turn (inwards to far[row], then outwards),
    down to the next at its end, and from the last row's end up the near edge to the first's start. Returns its points
    (x, v) and the distance along it (on the glass) to each."""
    corners = []
    for k, v in enumerate(ROWS):
        ends = [(near_x(v), v), (far[v], v)]
        corners += ends if k % 2 == 0 else ends[::-1]
    corners.append(corners[0])
    pts = []
    for (x0, v0), (x1, v1) in zip(corners, corners[1:]):
        for k in range(SAMPLES):
            a = k / SAMPLES
            pts.append((x0 + (x1 - x0) * a, v0 + (v1 - v0) * a))
    pts.append(corners[-1])
    pts = np.array(pts)
    at = np.array([glass_at(x, v)[0] for x, v in pts])
    along = np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(at, axis=0), axis=1))])
    return pts, along


def on_pillar():
    """His left hand flat on the A-pillar's foot: its palm on the pillar beside the glass's edge, its fingers across
    onto the glass and a little up it."""
    v = PILLAR_V
    n = plane_normal(v)
    edge = glass_at(half_width(v), v)[0] + ACROSS * PILLAR_OUT
    up = unit(GT.screen_point(1.0, v + 0.1)[0] - GT.screen_point(1.0, v)[0])
    f = unit(-ACROSS + up * 0.6)
    f = unit(f - n * float(np.dot(f, n)))
    return hand_on(edge + n * PALM_OFF, f, -n)


def cloth_grip(x, v, f):
    """Where his right hand's grip is with the cloth's face flat on the glass at (x, v), his fingers along f: the
    place, the cloth's face's target, the glass's normal."""
    p, n = glass_at(x, v)
    target = p + n * CLOTH_SKIN
    return target + n * CLOTH_FACE - f * CLOTH_AHEAD, target, n


def cloth_onto(solver, b, target):
    """His right hand moved until the cloth's face, as his arm and wrist can hold it (his trunk bending over the car
    as far as his reach needs: body.py's reach assist), lies at target: the hand's place corrected by the face's miss,
    CLOTH_ROUNDS times at most. Returns the last miss (m)."""
    rig = solver.rig
    i = rig.index['cloth']
    miss = 0.0
    for _ in range(CLOTH_ROUNDS):
        P = rig.solve(solver.pose(b))[1]
        d = target - P[i]
        miss = float(np.linalg.norm(d))
        if miss < CLOTH_CLOSE_M:
            break
        hand = copy.copy(b.hand['r'])
        hand.pos = hand.pos + d
        b.hand['r'] = hand
    return miss


class Rubbing:
    """The circles round the glass (centre_way): his stance, how far across each row he reaches (far_x), the way's
    length and the circles' count (a whole number: the loop closes)."""

    def __init__(self, solver, style):
        self.solver = solver
        middle = glass_at(half_width(0.5) * 0.5, 0.5)[0]
        self.base = stand_at(solver, style, WORK, facing(WORK, middle))
        self.base.hand['l'] = on_pillar()
        self.base.hand_from['l'] = None
        self.base.grip['l'] = CLOTH_GRIP
        self.plan()

    def plan(self):
        """His reach across each row as he stands (far_x), the circles' way and their count."""
        self.shoulder = self.solver.rig.chain(self.solver.pose(self.base), 'upperarm_r')[1]
        self.far = {v: self.far_x(v) for v in ROWS}
        self.way, self.along = centre_way(self.far)
        self.length = float(self.along[-1])
        self.circles = max(1, int(round(self.length / ADVANCE)))
        self.duration = self.circles * CIRCLE_S

    def stand_as(self, b):
        """His feet where his walk to the glass left them (b): he rubs standing as he came, never a step more by the
        car's side (a foot lifted there brings its knee into the door); his reach planned again as he stands."""
        for s in 'lr':
            self.base.foot[s] = copy.copy(b.foot[s])
        self.plan()

    def placed(self, x, v, f):
        """His body with the cloth's face flat on the glass at (x, v), his fingers along f; and the face's miss."""
        grip, target, n = cloth_grip(x, v, f)
        b = self.base.copy()
        b.hand['r'] = hand_on(grip, f, -n)
        b.hand_from['r'] = None
        b.look = target
        return b, cloth_onto(self.solver, b, target)

    def reaches(self, x, v):
        """Whether the cloth's circles at (x, v) are within his reach: the circle's far side reached."""
        xc = x - CIRCLE_R
        return self.placed(xc, v, self.fingers(xc, v))[1] <= REACHED_M

    def far_x(self, v):
        """How far across row v his circles reach: from the near edge in, FAR_STEP at a time, while they are within
        his reach (the glass's middle at most)."""
        x = near_x(v)
        while x - FAR_STEP >= 0.0 and self.reaches(x - FAR_STEP, v):
            x -= FAR_STEP
        return x

    def centre(self, s):
        """The circles' middle (x, v) at s along the way."""
        return (float(np.interp(s, self.along, self.way[:, 0])), float(np.interp(s, self.along, self.way[:, 1])))

    def fingers(self, x, v):
        """His fingers' direction with the cloth at (x, v): along the glass, away from his shoulder as he stands."""
        p, n = glass_at(x, v)
        d = p - self.shoulder
        return unit(d - n * float(np.dot(d, n)))

    def frame(self, u, t=0.0):
        """His body u of the way round (0..1, the same at both ends)."""
        s = (u % 1.0) * self.length
        theta = 2.0 * math.pi * self.circles * u
        x, v = self.centre(s)
        # (the circle on the glass: across and up it, the glass's length up its slope)
        lo, hi = np.array(GT.screen_lo), np.array(GT.screen_hi)
        slope = float(np.linalg.norm(hi[1:] - lo[1:]))
        xc, vc = x + CIRCLE_R * math.cos(theta), v + CIRCLE_R * math.sin(theta) / slope
        n = glass_at(xc, vc)[1]
        f = axis_angle(n, ROCK * math.sin(theta)) @ self.fingers(x, v)
        f = unit(f - n * float(np.dot(f, n)))
        grip, target, n = cloth_grip(xc, vc, f)
        b = self.base.copy()
        # (his shoulder drives the circles: his chest rocked with them)
        b.twist += 0.03 * math.sin(theta)
        b.side_lean += 0.02 * math.cos(theta)
        b.hand['r'] = hand_on(grip, f, -n)
        b.hand_from['r'] = None
        b.look = target
        b.nod += 0.10
        acts.breathe(b, t, loop=self.duration, amount=1.2)
        cloth_onto(self.solver, b, target)
        return b

    def captured(self, start):
        """His wipes from the window washing's capture (mocap_work.wipe_frames: his body swaying with them), as long as
        the circles' way (Rubbing.duration), played on and back (the loop closes): the capture's hand way laid on the
        glass, its across over the rows' reach (far_x to near_x), its up over the rows, the cloth flat on the glass,
        his left hand on the pillar. None without the capture."""
        if mocap_walk.library(self.solver) is None:
            return None
        frames = mocap_work.wipe_frames(self.solver, start, self.duration * 0.5)
        ways = np.array([b.wipe for b in frames])
        lo, span = ways.min(axis=0), np.maximum(ways.max(axis=0) - ways.min(axis=0), 1e-6)
        rows = sorted(ROWS)
        for b in frames:
            a = (np.asarray(b.wipe) - lo) / span
            v = rows[0] + (rows[-1] - rows[0]) * float(a[1])
            far = float(np.interp(v, rows, [self.far[r] for r in rows]))
            x = near_x(v) + (far - near_x(v)) * float(a[0])
            f = self.fingers(x, v)
            grip, target, n = cloth_grip(x, v, f)
            b.hand['r'] = hand_on(grip, f, -n)
            b.hand['l'] = on_pillar()
            b.hand_from['r'] = b.hand_from['l'] = None
            b.grip['l'] = CLOTH_GRIP
            holding(b)
            b.look = target
            cloth_onto(self.solver, b, target)
        return frames + [b.copy() for b in reversed(frames[:-1])]


def off_body(solver, b):
    """His right hand raised where the cloth or his forearm would be inside the car's body or under its glass (car.py
    body_depth: onto the glass or off it, never through the car), by as much and GLASS_CLEAR more. Returns how much."""
    rig = solver.rig
    cloth, hand, elbow = (rig.index[n] for n in ('cloth', 'hand_r', 'lowerarm_r'))
    if b.hand['r'] is None:
        return 0.0
    y0 = float(b.hand['r'].pos[1])
    for _ in range(CLOTH_ROUNDS):
        P = rig.solve(solver.pose(b))[1]
        pts = [P[cloth], (P[cloth] + P[hand]) * 0.5, P[hand], (P[hand] + P[elbow]) * 0.5]
        deep = float(np.max(GT.body_depth(np.array(pts))))
        if deep <= 0.0:
            break
        h = copy.copy(b.hand['r'])
        h.pos = h.pos + UP * (deep + GLASS_CLEAR)
        b.hand['r'] = h
    return float(b.hand['r'].pos[1]) - y0


def off_body_clip(solver, frames):
    """off_body over a clip's frames, each raise eased in and out over OFF_BODY_EASE frames on either side (the most
    any frame near needs, by a cosine of the frames between): the cloth lifted over the car's side as he brings it to
    the glass, never jumping out of it."""
    need = [off_body(solver, b) for b in frames]
    for i, b in enumerate(frames):
        lo, hi = max(0, i - OFF_BODY_EASE), min(len(frames), i + OFF_BODY_EASE + 1)
        more = max(need[j] * 0.5 * (1.0 + math.cos(math.pi * abs(i - j) / (OFF_BODY_EASE + 1))) for j in range(lo, hi))
        if more > need[i] and b.hand['r'] is not None:
            h = copy.copy(b.hand['r'])
            h.pos = h.pos + UP * (more - need[i])
            b.hand['r'] = h


def hands_over(b, u):
    """His hands carried in an arc up between his sides and the glass (u 0..1 of the move)."""
    for s in 'lr':
        if b.hand[s] is not None:
            lim = copy.copy(b.hand[s])
            lim.pos = lim.pos + UP * HANDS_ARC * math.sin(math.pi * u)
            b.hand[s] = lim
    return holding(b)


def lifted(b):
    """b with the cloth and his left hand lifted LIFT_OFF off the glass."""
    b = b.copy()
    for s in 'lr':
        lim = copy.copy(b.hand[s])
        lim.pos = lim.pos + plane_normal(0.5) * LIFT_OFF
        b.hand[s] = lim
    return b


def make(solver, style, role='screen'):
    st = Story(solver, role, style, stand_at(solver, style, HOME, math.pi / 2))
    st.clip('Garage', 'garage', lambda B: idle(B, loop_len(style, 6.0), style, [np.array([-2.0, 1.2, 0.0])]),
            loop=True)

    def out(B):
        # (along the box's front to his post, before the far side's wheel men come out to theirs behind him)
        B.walk(OUT_WAY + [POST], style.run_speed, style.gait, end_yaw=facing(POST, GT.hub('FL')), fn=holding)
    st.clip('Out', 'out', out)
    st.clip('Ready', 'ready', lambda B: idle(B, loop_len(style, 5.0), style,
                                             [lane_back(), GT.screen_point(0.0, 0.5)[0]]), loop=True)
    rub = Rubbing(solver, style)

    wipes = []

    def go(B):
        idle(B, GO_AFTER_S, style, [GT.hub('FL'), lane_back()])
        B.walk(ACROSS_WAY + DOWN + [WORK], style.hurry_speed, style.gait, end_yaw=rub.base.yaw, fn=holding)
        rub.stand_as(B.cur)
        # (his wipes captured where he stands, the cloth onto the glass where they begin)
        wipes.extend(rub.captured(B.cur) or [])
        B.to(0.7, wipes[0] if wipes else rub.frame(0.0), fn=hands_over)
    st.clip('Go', 'go', go)
    if wipes:
        st.clip('Fill', 'clean', lambda B: B.act(*mocap_walk.as_act(wipes)), loop=True)
    else:
        st.clip('Fill', 'clean', lambda B: B.act(rub.duration, lambda u, t, s: rub.frame(u, t)), loop=True)

    def unplug(B):
        # the cloth and his left hand lifted off the glass, then he steps back with his hands down by his sides
        B.to(0.35, lifted(wipes[0] if wipes else rub.frame(0.0)))
        B.to(0.5, stand_at(solver, style, WORK + np.array([0.25, 0.0, 0.05]), rub.base.yaw), fn=hands_over)
        B.mark('off')
        B.walk(DOWN[::-1] + ACROSS_WAY[::-1] + [POST], style.hurry_speed, style.gait,
               end_yaw=facing(POST, GT.hub('FL')), fn=holding)
    st.clip('Unplug', 'step_back', unplug)
    st.clip('Done', 'done', lambda B: idle(B, loop_len(style, 5.0), style,
                                           [GT.hub('FL'), np.array([1.4, 1.6, 0.6]), lane_back()]), loop=True)

    def back(B):
        idle(B, BACK_AFTER_S, style, [lane_back()], extra=holding)
        B.walk([HOME], style.walk_speed, style.gait, end_yaw=math.pi / 2, fn=holding)
    st.clip('Back', 'back', back)
    st.clip('End', 'end', lambda B: idle(B, loop_len(style, 5.0), style, [np.array([-2.0, 1.2, 0.0])]), loop=True)
    # (the cloth and his arm never through the car, the moves onto the glass and off it too)
    for c in st.order:
        if c.name.endswith(('_go', '_clean', '_step_back')):
            off_body_clip(solver, c.frames)
    st.keys = ['Kind=Screen', 'Anchor=Screen', 'Glass=cloth,hand_l', 'Lite=0', 'StopGo=0',
               'OffAt=%.3f' % st.marks['off'][1] if 'off' in st.marks else 'OffAt=0.5']
    st.meshes = ['prop_cloth', 'prop_spray']
    return st
