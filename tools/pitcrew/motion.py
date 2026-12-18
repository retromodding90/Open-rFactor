# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""Clips built from timed pieces of a man's motion, sampled at FPS frames a second.

A clip is a list of Body instants (body.py), one per frame. Builder appends pieces to it, each from where the last one
left the man (a clip never jumps):
  - hold(dur, fn): the man as he is, fn(body, t) changing each frame (breathing, a glance, a gesture);
  - act(dur, fn): any motion, fn(u, t, start) giving each frame's Body from the piece's start;
  - to(dur, target): from where he is to another Body, a foot that moves stepping (lifted, one after the other);
  - walk(points, speed, ...): his gait along a smooth path (gait.py: walking or running by the speed, feet planted,
    heel strike and toe off, starting and stopping over a few shorter steps, leaning into the turns, the head leading).
Builder.mark(label) keeps a moment (a wheel taken up, the nozzle in the filler): the roles turn those moments into
crew.ini's Carry spans and the checks. Every Body a piece leaves is made explicit (BodySolver.resolve): its hands and
feet as targets, so that the next piece can blend from them.
"""
import copy
import math

import numpy as np

from body import Limb
from mathx import angle_lerp, axis_angle, ease, forward, lerp, rot_y, slerp, unit, window, wrap_angle

FPS = 30
LOW_HIPS = -0.10   # m: his hips this much lower than standing: a squat (he stands up before he walks)
LOW_TILT = 0.30    # radians: his hips tilted this much forward: bent down
STAND_UP_S = 0.7   # s: standing up from a knee or a squat
PIVOT_FROM = math.radians(70)  # a walk that starts or ends this far turned from its way: he turns on the spot first
                               # (then); a way that bends this sharply: he stops at the bend and turns there
BEND_SHORT = math.radians(55)  # and one that bends this sharply within a step or two (a leg of it shorter than
BEND_SHORT_M = 1.2             # this, m): the bend taken over one step, his feet laid across one another
PIVOT_STEP = math.radians(60)  # the most he turns in one step on the spot (his hips' and knees' rotation: anatomy.py)
PIVOT_STEP_S = 0.32  # s: one step on the spot, both feet
PIVOT_LOADED = 1.5   # a turn on the spot with a wheel or a piece in his hands: that much slower (its weight swung)
PIVOT_LEAD = 0.12    # of the whole turn: how far ahead of his facing his eyes and chest turn (they lead it)
PIVOT_HIPS = 0.5     # his hips' share of the way from his facing back to his feet's (they follow the feet)
LOADS = ('wheel', 'piece')   # the things carried whose weight slows his turns
# his facing's turn at most (radians a second): along a walk (a sharper bend of the way taken a little behind it) or
# from one pose to another (to: its time made longer), lower with a load in his hands (its weight swung round with him)
TURN_RATE = math.radians(330)
TURN_RATE_LOADED = math.radians(220)
EASE_PEAK = 1.875    # an eased move's (ease) fastest, against its mean speed
LOAD_HAND_M = 0.6    # m: a hand this near a wheel's or a piece's middle is on it (carrying)
HEAD_Y = 1.55        # m: about where his eyes are above the ground (a look turned about them)
PIVOT_NEAR = 0.25  # m: the first point of a walk at least this far: the way he sets off
STEP_WAY = 1.0     # m: a way this short off his facing (PIVOT_FROM) is stepped, sideways or backwards (mocap_walk)
HAND_JUMP_M = 0.10  # m: a hand's target moving more than this from one frame to the next has jumped
HAND_EASE_N = 8     # frames over which such a hand is brought to its new target
HAND_TURN_JUMP = math.radians(30)  # a hand's target turning more than this from one frame to the next has jumped
HAND_TURN_RATE = math.radians(12)  # and is turned to its new orientation at most about this much a frame
FOOT_TURN_STEPS = math.radians(25)  # a foot turned more than this from one stance to the next steps (never twisted)
FEET_APART = 0.17   # m: a stepping foot kept this far from the other one's ankle (its way taken round it)
TOES_LIFT = 0.08    # m: more lift for a foot getting off its toes (stepping_feet)
UP = np.array([0.0, 1.0, 0.0])


def carrying(body):
    """Whether he has a wheel or a piece in his hands: held, or placed with a hand on it (LOAD_HAND_M)."""
    for k in LOADS:
        if k in body.held:
            return True
        p = body.props.get(k)
        if p is not None and any(body.hand[s] is not None and
                                 float(np.linalg.norm(body.hand[s].pos - p[0])) < LOAD_HAND_M for s in 'lr'):
            return True
    return False


def frame_of(orient):
    """A hand's or foot's orientation (its forward and its normal) as a rotation matrix (forward, normal, their
    cross), None when the two are parallel."""
    f = unit(orient[0])
    n = np.asarray(orient[1], dtype=np.float64) - f * float(np.dot(orient[1], f))
    if float(np.linalg.norm(n)) < 1e-6 or float(np.linalg.norm(f)) < 1e-6:
        return None
    n = unit(n)
    return np.column_stack([f, n, np.cross(f, n)])


def orient_between(a, b, u):
    """The orientation u of the way from a to b, turned the shorter way (quaternions: never through a flip)."""
    fa, fb = frame_of(a), frame_of(b)
    if fa is None or fb is None:
        f = unit(lerp(a[0], b[0], u))
        n = lerp(a[1], b[1], u)
        return (f, unit(n - f * float(np.dot(n, f))))
    m = slerp(fa, fb, u)
    return (m[:, 0].copy(), m[:, 1].copy())


def turn_dir(a, b, u):
    """The unit direction u of the way from unit direction a to b, turned about their common perpendicular (about the
    vertical when they are opposite)."""
    d = min(1.0, max(-1.0, float(np.dot(a, b))))
    ang = math.acos(d)
    if ang < 1e-4:
        return unit(lerp(a, b, u))
    axis = np.cross(a, b)
    if float(np.linalg.norm(axis)) < 1e-6:
        axis = UP
    return axis_angle(axis, ang * u) @ a


def look_between(ground, la, lb, u):
    """A point looked at u of the way from la to lb: his eyes' direction turned from one to the other (from about
    where they are above ground), never the point slid between them (which can sweep through his head)."""
    eye = np.asarray(ground, dtype=np.float64) + UP * HEAD_Y
    da, db = np.asarray(la, dtype=np.float64) - eye, np.asarray(lb, dtype=np.float64) - eye
    ra, rb = float(np.linalg.norm(da)), float(np.linalg.norm(db))
    if ra < 0.2 or rb < 0.2:
        return lerp(la, lb, u)
    return eye + turn_dir(da / ra, db / rb, u) * (ra + (rb - ra) * u)


def blend_limb(a, b, u):
    """Two explicit hand or foot targets blended (their orientations turned the shorter way: orient_between)."""
    pos = lerp(a.pos, b.pos, u)
    if a.pole is not None and b.pole is not None:
        pole = lerp(a.pole, b.pole, u)
    else:
        pole = a.pole if b.pole is None else b.pole
    if a.orient is not None and b.orient is not None:
        orient = orient_between(a.orient, b.orient, u)
    else:
        orient = a.orient if u < 0.5 else b.orient
    # a knee going down onto the ground or coming up from it: the shin turned from one to the other, its length kept,
    # so that the knee never dips into the ground
    mid = None
    ma = a.mid if a.mid is not None else a.knee
    mb = b.mid if b.mid is not None else b.knee
    if u >= 1.0:
        mid = b.mid
    elif u <= 0.0:
        # (not yet on its way: its own, none for a foot on its sole, so that its knee bends as the solver chooses
        # while his body goes down before its step)
        mid = a.mid
    elif (a.mid is not None or b.mid is not None) and ma is not None and mb is not None:
        sa, sb = ma - a.pos, mb - b.pos
        length = float(np.linalg.norm(sa)) * (1 - u) + float(np.linalg.norm(sb)) * u
        mid = pos + unit(lerp(sa, sb, u)) * length
    return Limb(pos, pole, orient, mid)


def look_ahead(body):
    return body.ground + forward(body.yaw + body.hips_turn + body.twist) * 4.0 + np.array([0.0, 1.5, 0.0])


def blend_body(a, b, u):
    """Body a a fraction u of the way to body b (both explicit), feet included (no stepping)."""
    o = copy.deepcopy(a)
    o.ground = lerp(a.ground, b.ground, u)
    o.yaw = angle_lerp(a.yaw, b.yaw, u)
    o.hips = lerp(a.hips, b.hips, u)
    for k in ('hips_tilt', 'hips_turn', 'hips_roll', 'lean', 'side_lean', 'twist', 'nod'):
        setattr(o, k, getattr(a, k) * (1 - u) + getattr(b, k) * u)
    la = a.look if a.look is not None else look_ahead(a)
    lb = b.look if b.look is not None else look_ahead(b)
    o.look = look_between(o.ground, la, lb, u)
    for s in 'lr':
        o.hand[s] = blend_limb(a.hand[s], b.hand[s], u)
        o.foot[s] = blend_limb(a.foot[s], b.foot[s], u)
        o.grip[s] = a.grip[s] * (1 - u) + b.grip[s] * u
    o.props = {}
    for name in set(a.props) | set(b.props):
        pa, pb = a.props.get(name), b.props.get(name)
        if pa is None or pb is None:
            o.props[name] = pb if pa is None else pa
            continue
        o.props[name] = (lerp(pa[0], pb[0], u), slerp(pa[1], pb[1], u))
    o.held = dict(b.held if u >= 0.5 else a.held)
    # (a thing put down, held in a and placed in b, in its hand until it is placed: before (the coordinator's review of
    # 14 December 2026) placed from half the way on, ahead of the hand bringing it, as a gun onto its nut)
    for name, h in a.held.items():
        if name not in b.held and name in b.props and u < 1.0:
            o.held[name] = h
    return o


def _sharp_bend(ground, pts):
    """The index in pts of the first point where the way from ground bends by more than PIVOT_FROM, or BEND_SHORT
    with a leg shorter than BEND_SHORT_M (its legs on both sides PIVOT_NEAR long at least; the last point is where he
    stops, no bend), None if it never does."""
    xs = [np.asarray(ground, dtype=np.float64)[[0, 2]]] + [p[[0, -1]] for p in pts]
    for k in range(1, len(xs) - 1):
        a, b = xs[k] - xs[k - 1], xs[k + 1] - xs[k]
        short = min(math.hypot(*a), math.hypot(*b))
        if short < PIVOT_NEAR:
            continue
        turn = abs(wrap_angle(math.atan2(b[0], b[1]) - math.atan2(a[0], a[1])))
        if turn > PIVOT_FROM or (turn > BEND_SHORT and short < BEND_SHORT_M):
            return k - 1
    return None


class Clip:
    """A clip: its name, its frames (Body), whether its step loops, its marked moments, and the hooks run on each
    solved frame (post(k, body, pose, solved) -> pose: a hose's points from its nozzle, a socket spinning)."""

    def __init__(self, name, frames, loop, events, post=None):
        self.name = name
        self.frames = frames
        self.loop = loop
        self.events = events
        self.post = post or []
        # (holds.on_way, once solved: the (frame, hand) pairs of a hand on its way onto what it holds or away from it)
        self.on_way = set()

    @property
    def duration(self):
        return (len(self.frames) - 1) / FPS


class Builder:
    """Pieces of motion appended to one clip, each from where the last one left the man."""

    def __init__(self, solver, start, name, loop=False):
        self.solver = solver
        self.name = name
        self.loop = loop
        self.cur = solver.resolve(start)
        # (within a walk with a fn: the man as the gait leaves him before fn changes him, so that fn is applied once)
        self._plain = None
        self.frames = [self.cur]
        self.events = {}
        self.post = []

    @property
    def t(self):
        return (len(self.frames) - 1) / FPS

    def mark(self, label):
        self.events[label] = round(self.t, 4)

    def _end(self, last):
        self.cur = self.solver.resolve(last)
        self.frames[-1] = self.cur
        self._plain = None

    def first_as(self, body):
        """The clip's first frame made body (a loop's: as it ends); where he is too while it is the only one."""
        self.frames[0] = self.solver.resolve(body)
        if len(self.frames) == 1:
            self._end(self.frames[0])

    def hold(self, dur, fn=None):
        """The man as he is for dur seconds, fn(body, t) changing each frame."""
        n = max(1, int(round(dur * FPS)))
        base = self.cur
        for i in range(1, n + 1):
            b = copy.deepcopy(base)
            if fn:
                b = fn(b, i / FPS) or b
            self.frames.append(b)
        self._end(self.frames[-1])

    def within(self, dur):
        """The clip so far played in dur seconds if it takes longer (the stop's time: its gestures fit it, never the
        other way), each frame blended between the two it falls between, its marks moved with them."""
        n = int(round(dur * FPS)) + 1
        if len(self.frames) <= n or self.post:
            return
        at = np.linspace(0.0, len(self.frames) - 1.0, n)
        last = len(self.frames) - 1
        scale = (n - 1.0) / last
        self.frames = [self.frames[0]] + [blend_body(self.frames[int(i)], self.frames[min(last, int(i) + 1)],
                                                     i - int(i)) for i in at[1:]]
        self.events = {k: round(v * scale, 4) for k, v in self.events.items()}
        self._end(self.frames[-1])

    def act(self, dur, fn):
        """Any motion: fn(u, t, start) gives each frame's Body (u 0..1 through the piece)."""
        n = max(1, int(round(dur * FPS)))
        start = self.cur
        for i in range(1, n + 1):
            self.frames.append(fn(i / n, i / FPS, start))
        self._end(self.frames[-1])

    def to(self, dur, target, lift=0.07, fn=None, order=None, shape=ease, start=None):
        """From where he is (or start) to target in dur seconds (longer for a big turn: TURN_RATE); a foot that moves
        more than 3 cm or turns more than FOOT_TURN_STEPS steps (lifted, one foot after the other, order: the first foot
        to move, its way round the other foot); fn(body, u) changes each frame after the blend."""
        start = self.cur if start is None else start
        target = self.solver.resolve(target)
        # (a big turn of his facing given a short time: the time made longer, never a spin)
        rate = TURN_RATE_LOADED if carrying(start) or carrying(target) else TURN_RATE
        dur = max(dur, EASE_PEAK * abs(wrap_angle(target.yaw - start.yaw)) / rate)
        moved = [s for s in 'lr' if np.linalg.norm(target.foot[s].pos - start.foot[s].pos) > 0.03
                 or _foot_turn(start.foot[s], target.foot[s]) > FOOT_TURN_STEPS]
        if order:
            moved = [s for s in order if s in moved]
        elif len(moved) == 2:
            # (the foot that steps away from the other one first: a side step never puts a foot where the other one
            # still stands)
            moved.sort(key=lambda s: -float(np.dot(target.foot[s].pos - start.foot[s].pos,
                                                   start.foot[s].pos - start.foot['r' if s == 'l' else 'l'].pos)))
        windows = {}
        if len(moved) == 1:
            windows[moved[0]] = (0.1, 0.8)
        elif len(moved) == 2:
            # (one foot after the other: never both off the ground)
            windows[moved[0]] = (0.0, 0.48)
            windows[moved[1]] = (0.52, 1.0)
        n = max(1, int(round(dur * FPS)))
        for i in range(1, n + 1):
            u = i / n
            b = blend_body(start, target, shape(u))
            if windows:
                # his body goes along with his feet: between them, as far as their steps have gone; going down (a
                # crouch, a knee) only as far as they have come under him (never a lunge over a foot left behind)
                k = sum(window(u, *windows[s]) for s in windows) / len(windows)
                b.ground = lerp(start.ground, target.ground, k)
                if target.hips[1] < start.hips[1]:
                    down = min(shape(u), k)
                    b.hips = lerp(start.hips, target.hips, np.array([shape(u), down, shape(u)]))
                    for name in ('hips_tilt', 'lean'):
                        setattr(b, name, getattr(start, name) + (getattr(target, name) - getattr(start, name)) * down)
            stepping_feet(b, start, target, u, windows, lift)
            if fn:
                b = fn(b, u) or b
            self.frames.append(b)
        self._end(self.frames[-1])

    def walk(self, points, speed, gait=None, **kw):
        """His gait along a path from where he stands through points (mocap_walk.walk_frames, the captured walks,
        else gait.py's: keywords there); from a knee on the ground or a squat, he first stands up where he is (his
        hands let go of what they were on); a short way to his side or behind him is stepped (step)."""
        from mocap_walk import walk_frames
        c = self.cur
        kneeling = any(c.foot[s] is not None and c.foot[s].mid is not None for s in 'lr')
        if kneeling or c.hips[1] < LOW_HIPS or c.hips_tilt > LOW_TILT:
            from postures import stand
            up = stand(self.solver, c.ground, c.yaw)
            up.props = dict(c.props)
            up.held = dict(c.held)
            up.look = c.look
            self.to(STAND_UP_S, up, order='rl' if kneeling and c.foot['r'].mid is not None else 'lr')
        pts = [np.asarray(p, dtype=np.float64) for p in points]
        if self._stepped(pts, kw.get('end_yaw'), kw.get('fn')):
            return
        k = _sharp_bend(self.cur.ground, pts)
        if k is not None:
            # (walked through, a bend that sharp lays his feet across one another: he walks to it, turns on the spot
            # there, his legs never crossed, and goes on)
            self.walk(points[:k + 1], speed, gait, **{n: v for n, v in kw.items() if n != 'end_yaw'})
            self.walk(points[k + 1:], speed, gait, **kw)
            return
        fn = kw.get('fn')
        plain = self._plain
        ahead = [p for p in pts if math.hypot(*(p[[0, -1]] - self.cur.ground[[0, 2]])) > PIVOT_NEAR]
        import mocap_walk
        if speed >= mocap_walk.HURRY and mocap_walk.library(self.solver) is not None:
            # (a hurried transfer: its turns made as he steps off and pulls up, never on the spot)
            ahead = []
        if ahead:
            way = math.atan2(ahead[0][0] - self.cur.ground[0], ahead[0][-1] - self.cur.ground[2])
            if abs(wrap_angle(way - self.cur.yaw)) > PIVOT_FROM:
                self._plain = plain
                self.pivot(way, fn)
                plain = self._plain
        end_yaw = kw.get('end_yaw')
        turn_after = None
        if end_yaw is not None and len(ahead) > 0:
            last = pts[-1]
            before = [self.cur.ground[[0, 2]]] + [p[[0, -1]] for p in pts[:-1]]
            from_p = next((b for b in reversed(before) if math.hypot(*(last[[0, -1]] - b)) > PIVOT_NEAR), None)
            if from_p is not None:
                arrive = math.atan2(last[0] - from_p[0], last[-1] - from_p[1])
                if abs(wrap_angle(end_yaw - arrive)) > PIVOT_FROM:
                    kw = dict(kw, end_yaw=arrive)
                    turn_after = end_yaw
        # (with a fn: from the man as the last walk or turn left him before its fn, the fn applied once)
        start = plain if fn is not None and plain is not None else self.cur
        plain_end = []
        frames = walk_frames(self.solver, start, points, speed, gait, plain_end=plain_end, **kw)
        self.frames.extend(frames)
        self._end(self.frames[-1])
        if fn is not None:
            self._plain = self.solver.resolve(plain_end[0])
        if turn_after is not None:
            self.pivot(turn_after, fn)

    def _stepped(self, pts, end_yaw, fn):
        """A way of one point, shorter than STEP_WAY and to his side or behind him: stepped there facing as he is
        (mocap_walk.step_frames: side steps, steps backwards), turned to end_yaw after. False: not such a way, or no
        captures (gait.py's walks)."""
        import mocap_walk
        if len(pts) != 1 or mocap_walk.library(self.solver) is None:
            return False
        was = self.solver.resolve(self._plain if fn is not None and self._plain is not None else self.cur)
        d = pts[0][[0, -1]] - was.ground[[0, 2]]
        if not PIVOT_NEAR <= math.hypot(*d) <= STEP_WAY:
            return False
        if abs(wrap_angle(math.atan2(d[0], d[1]) - was.yaw)) <= PIVOT_FROM:
            return False
        self._append_plain(mocap_walk.step_frames(self.solver, was, pts[0], end_yaw, fn=fn), fn)
        return True

    def _append_plain(self, frames, fn):
        """Captured frames appended as they are (mocap_walk: each frame's _plain, the man before fn put his hands)."""
        if not frames:
            return
        self.frames.extend(frames)
        self._end(self.frames[-1])
        if fn is not None:
            self._plain = self.solver.resolve(getattr(frames[-1], '_plain', frames[-1]))

    def pivot(self, yaw, fn=None):
        """He turns on the spot to face yaw: a captured turn (mocap_walk.turn_frames); without the captures, in one
        turn: his facing speeds up, turns at an even rate and slows down
        (turn_profile: it never stops between his steps), slower with a wheel or a piece in his hands (PIVOT_LOADED);
        his feet step under him, at most PIVOT_STEP each, the foot on the turn's side first (an open step: his legs
        never cross); his eyes and chest lead the turn (PIVOT_LEAD), his hips follow his feet (PIVOT_HIPS); his hands
        and what they hold turn with him (fn: a walk's fn(body, u, s, phase), what he carries, applied once to every
        frame from the man as the turn leaves him)."""
        import mocap_walk
        was = self.solver.resolve(self._plain if fn is not None and self._plain is not None else self.cur)
        if mocap_walk.library(self.solver) is not None:
            self._append_plain(mocap_walk.turn_frames(self.solver, was, yaw, fn=fn), fn)
            return
        turn = wrap_angle(yaw - was.yaw)
        n = max(1, int(math.ceil(abs(turn) / PIVOT_STEP - 1e-6)))
        order = 'lr' if turn > 0 else 'rl'
        slow = PIVOT_LOADED if carrying(was) else 1.0
        # where he stands after each step: his feet carried round with him
        stands = [was]
        for k in range(1, n + 1):
            st = was.copy()
            st.yaw = was.yaw + turn * k / n
            for s in 'lr':
                st.foot[s] = carried_along(was.foot[s], was, st)
            stands.append(st)
        windows = {order[0]: (0.0, 0.48), order[1]: (0.52, 1.0)}
        frames = max(2, int(round(n * PIVOT_STEP_S * slow * FPS)))
        shape = turn_profile(n)
        for i in range(1, frames + 1):
            u = i / frames
            k = min(n - 1, int(u * n))
            uu = u * n - k
            b = was.copy()
            b.yaw = was.yaw + turn * shape(u)
            stepping_feet(b, stands[k], stands[k + 1], uu, windows, 0.05)
            feet = was.yaw + turn * (k + 0.5 * sum(window(uu, *w) for w in windows.values())) / n
            lead = turn * (shape(min(1.0, u + PIVOT_LEAD)) - shape(u))
            b.hips_turn = was.hips_turn + PIVOT_HIPS * (feet - b.yaw)
            b.twist = was.twist - PIVOT_HIPS * (feet - b.yaw) + 0.5 * lead
            for s in 'lr':
                if was.hand[s] is not None:
                    b.hand[s] = carried_along(was.hand[s], was, b)
            if was.look is not None:
                b.look = b.ground + rot_y(b.yaw + lead - was.yaw) @ (np.asarray(was.look) - was.ground)
            if fn is not None:
                b = fn(b, u, 0.0, 0.0) or b
            self.frames.append(b)
        self._end(self.frames[-1])
        if fn is not None:
            last = stands[n].copy()
            for s in 'lr':
                if was.hand[s] is not None:
                    last.hand[s] = carried_along(was.hand[s], was, last)
            if was.look is not None:
                last.look = last.ground + rot_y(turn) @ (np.asarray(was.look) - was.ground)
            self._plain = self.solver.resolve(last)

    def clip(self):
        even_stalls(self.frames)
        smooth_hands(self.solver, self.frames)
        return Clip(self.name, self.frames, self.loop, dict(self.events), list(self.post))


STALL_STILL_M = 0.002  # m: his ground moving less than this over a frame, between two frames moving
STALL_MOVING_M = 0.02  # m (or more each): a frame where his walk stalls
STALL_SPAN = 3         # frames either side of a stall its walk is spread evenly over


def even_stalls(frames):
    """A walk's stalled frame (his ground still for one frame between two that move: two pieces of motion joined with
    the same pose twice) spread out: the frames STALL_SPAN either side of it posed again at even steps along his way
    (changed in place). Before (14 December 2026): the pieces of a walk met on a repeated frame, his whole body stopping
    dead for a frame at a walk's speed (a stutter each time)."""
    g = [np.asarray(b.ground, dtype=np.float64) for b in frames]
    step = lambda f: float(np.linalg.norm(g[f] - g[f - 1]))
    for f in range(2, len(frames) - 1):
        if not (step(f) < STALL_STILL_M and step(f + 1) > STALL_MOVING_M and step(f - 1) > STALL_MOVING_M):
            continue
        a, b = max(0, f - STALL_SPAN), min(len(frames) - 1, f + STALL_SPAN)
        if any(frames[k].hand[s] is None or frames[k].foot[s] is None for k in range(a, b + 1) for s in 'lr'):
            continue
        src = [copy.deepcopy(frames[k]) for k in range(a, b + 1)]
        way = np.concatenate([[0.0], np.cumsum([np.linalg.norm(g[k] - g[k - 1]) for k in range(a + 1, b + 1)])])
        for k in range(a + 1, b):
            s = way[-1] * (k - a) / (b - a)
            j = min(len(way) - 2, int(np.searchsorted(way, s, side='right')) - 1)
            u = (s - way[j]) / max(1e-9, way[j + 1] - way[j])
            frames[k] = blend_body(src[j], src[j + 1], min(1.0, max(0.0, u)))
        g[a:b + 1] = [np.asarray(frames[k].ground, dtype=np.float64) for k in range(a, b + 1)]


def stepping_feet(b, start, target, u, windows, lift):
    """Body b's feet u of the way from start's to target's: a foot with a window (its share of u: windows[s]) steps,
    lifted by lift in the middle and taken round the other foot; the others stay where start has them."""
    for s in 'lr':
        if s not in windows:
            b.foot[s] = copy.deepcopy(start.foot[s])
            continue
        w = window(u, *windows[s])
        lim = blend_limb(start.foot[s], target.foot[s], w)
        raw = (u - windows[s][0]) / (windows[s][1] - windows[s][0])
        if 0.0 < raw < 1.0:
            lift_s = lift
            if on_toes(start.foot[s]) or on_toes(target.foot[s]):
                # (a foot getting off its toes or onto them, a knee off the ground or down: turned flat in the first
                # half of its step, or onto its toes in the last, and lifted higher: its toes never swept through the
                # ground)
                w_o = min(1.0, 2.0 * w) if on_toes(start.foot[s]) else max(0.0, 2.0 * w - 1.0)
                lim.orient = blend_limb(start.foot[s], target.foot[s], w_o).orient
                lift_s += TOES_LIFT
            lim.pos = lim.pos + UP * lift_s * math.sin(math.pi * raw)
            o = 'r' if s == 'l' else 'l'
            # (the other foot where it stands meanwhile: moved already if its step came first)
            stood = target if o in windows and windows[o][1] <= windows[s][0] else start
            lim.pos = round_foot(lim.pos, start.foot[s].pos, target.foot[s].pos, stood.foot[o].pos, w, FEET_APART,
                                 foot_outward(forward(stood.yaw), s))
        b.foot[s] = lim


def turn_profile(steps):
    """A turn of so many steps on the spot: the share of it done at u (0..1), its rate rising over the first part
    (0.7 of a step's time, a third of the turn at most), even, then falling over the last as much (eased: no jolt)."""
    r = min(0.35, 0.7 / steps)
    grid = np.linspace(0.0, 1.0, 201)
    rate = np.array([min(ease(x / r), ease((1.0 - x) / r)) for x in grid])
    done = np.concatenate([[0.0], np.cumsum((rate[1:] + rate[:-1]) * 0.5)])
    done /= done[-1]
    return lambda u: float(np.interp(u, grid, done))


def on_toes(foot):
    """Whether a foot's target points down more than 30 degrees (on its toes behind a knee on the ground)."""
    return foot.orient is not None and float(foot.orient[0][1]) < -0.5


def _foot_turn(a, b):
    """How far a foot's target turns about the vertical from a to b (radians; 0 without both orientations)."""
    if a.orient is None or b.orient is None:
        return 0.0
    fa, fb = a.orient[0], b.orient[0]
    if math.hypot(fa[0], fa[2]) < 0.3 or math.hypot(fb[0], fb[2]) < 0.3:
        return 0.0   # (a foot pointing down: on its toes, a knee on the ground)
    return abs(wrap_angle(math.atan2(fb[0], fb[2]) - math.atan2(fa[0], fa[2])))


def foot_outward(ahead, s):
    """Foot s's own side across the other foot, for a man facing ahead (a direction): his left for the left foot,
    his right for the right one; None when ahead is upright."""
    f = np.asarray(ahead, dtype=np.float64)
    left = np.array([f[2], 0.0, -f[0]])
    if float(np.linalg.norm(left)) < 0.3:
        return None
    return left * (1.0 if s == 'l' else -1.0)


def round_foot(pos, p0, p1, other, u, apart, outward=None):
    """A swinging foot's place pos (on its way from p0 to p1, u of it) taken round the other foot's ankle other when
    that way passes nearer than apart, or on the wrong side of it: out to the side (outward, the swinging foot's own
    side across the other foot, when given: never a step across his other leg), most in the middle of the swing."""
    a, b, q = p0[[0, 2]], p1[[0, 2]], other[[0, 2]]
    ab = b - a
    t = min(max(float(np.dot(q - a, ab)) / max(float(np.dot(ab, ab)), 1e-9), 0.0), 1.0)
    near = a + ab * t
    away = near - q
    d = float(np.linalg.norm(away))
    if outward is not None:
        o = np.asarray(outward, dtype=np.float64)[[0, 2]]
        o = o / max(float(np.linalg.norm(o)), 1e-9)
        side = float(np.dot(away, o))
        if side >= 0.0 and d >= apart:
            return pos
        # (on its own side of the other foot, at least apart from it)
        if side < 0.0:
            away = away - o * (2.0 * side)
        if float(np.linalg.norm(away)) < 1e-6:
            away = o
        goal = q + away / float(np.linalg.norm(away)) * max(apart, d)
    else:
        if d >= apart:
            return pos
        if d < 1e-6:
            away = np.array([-ab[1], ab[0]])
        goal = q + away / max(float(np.linalg.norm(away)), 1e-9) * apart
    push = (goal - near) * math.sin(math.pi * min(max(u, 0.0), 1.0))
    return pos + np.array([push[0], 0.0, push[1]])


def carried(limb, was, now):
    """A hand's target moved with the man from one instant to another (his place and facing): where it was on him."""
    turn = rot_y(now.yaw) @ rot_y(was.yaw).T
    pos = now.ground + turn @ (limb.pos - was.ground)
    pole = None if limb.pole is None else now.ground + turn @ (limb.pole - was.ground)
    orient = None if limb.orient is None else tuple(turn @ v for v in limb.orient)
    return Limb(pos, pole, orient)


def orient_turn(a, b):
    """How far (radians) limb target b's orientation is turned from a's (0 without both)."""
    if a is None or b is None or a.orient is None or b.orient is None:
        return 0.0
    fa, fb = frame_of(a.orient), frame_of(b.orient)
    if fa is None or fb is None:
        return 0.0
    return math.acos(min(1.0, max(-1.0, (float(np.trace(fa.T @ fb)) - 1.0) * 0.5)))


def smooth_hands(solver, frames):
    """A hand whose target jumps from one frame to the next (a target given anew, a hand taken off something or put on
    it: a move or a turn far bigger than the frames' around it) brought there over HAND_EASE_N frames instead (more
    for a big turn: HAND_TURN_RATE), from where it was, eased."""
    def step(t, f):
        return float(np.linalg.norm(t[f].pos - t[f - 1].pos)) if 0 < f < len(t) and t[f] and t[f - 1] else 0.0

    def turn(t, f):
        return orient_turn(t[f - 1], t[f]) if 0 < f < len(t) else 0.0

    for s in 'lr':
        orig = [fr.hand[s] for fr in frames]
        for f in range(1, len(frames)):
            a0, b0 = orig[f - 1], orig[f]
            if a0 is None and b0 is None:
                continue
            if b0 is None:
                # let go: the hanging arm pulled towards where the hand was, less and less
                a = frames[f - 1].hand[s]
                n = HAND_EASE_N
                for k in range(min(n, len(frames) - f)):
                    fr = frames[f + k]
                    if fr.hand[s] is not None:
                        break
                    w = 1.0 - ease((k + 1) / (n + 1))
                    if fr.hand_from[s] is None or fr.hand_from[s][1] < w:
                        fr.hand_from[s] = (carried(a, frames[f - 1], fr), w)
                continue
            # (the jump seen between the given targets; the hand brought from where it is shown)
            a = frames[f - 1].hand[s] if a0 is not None else solver.resolve(frames[f - 1]).hand[s]
            d = float(np.linalg.norm(b0.pos - (a0.pos if a0 is not None else a.pos)))
            moved = d > HAND_JUMP_M and d > 2.0 * max(step(orig, f - 1), step(orig, f + 1))
            tw = orient_turn(a0 if a0 is not None else a, b0)
            turned = tw > HAND_TURN_JUMP and tw > 2.0 * max(turn(orig, f - 1), turn(orig, f + 1))
            if not moved and not turned:
                continue
            n = max(HAND_EASE_N, int(math.ceil(tw / HAND_TURN_RATE))) if turned else HAND_EASE_N
            for k in range(min(n, len(frames) - f)):
                if frames[f + k].hand[s] is None:
                    break
                fr = frames[f + k]
                fr.hand[s] = blend_limb(carried(a, frames[f - 1], fr), fr.hand[s], ease((k + 1) / (n + 1)))


def carried_along(limb, frm, to):
    """A hand or foot target given with a man as he stood in frm, moved with him to where he stands in to (his ground
    point and facing)."""
    turn = rot_y(to.yaw - frm.yaw)
    pos = to.ground + turn @ (limb.pos - frm.ground)
    orient = None if limb.orient is None else (turn @ limb.orient[0], turn @ limb.orient[1])
    pole = None if limb.pole is None else to.ground + turn @ (limb.pole - frm.ground)
    return Limb(pos, pole, orient)


def place_held(solver, body, name):
    """The same instant with a held thing turned into a placed one (its world pose now) and the hand that held it
    holding it there: the thing can then be moved with the hand following it."""
    from body import hand_holding
    if name not in body.held:
        return body
    s, (r_in, p_in) = body.held[name]
    pose = solver.pose(body)
    solved = solver.rig.solve(pose)
    i = solver.rig.index[name]
    pos, rot = solved[1][i].copy(), solved[0][i].copy()
    b = body.copy()
    del b.held[name]
    b.props[name] = (pos, rot)
    b.hand[s] = hand_holding(pos, rot, (r_in.T, -r_in.T @ p_in))
    return b


def take_placed(body, name, s, grip_in_prop):
    """The same instant with a placed thing now held by hand s (its hand at the grip): it then follows the hand."""
    from body import held_from_grip
    b = body.copy()
    b.props.pop(name, None)
    b.held[name] = (s, held_from_grip(grip_in_prop))
    return b


class Path:
    """A smooth ground path through 2D points (x, z): a Catmull-Rom curve sampled densely, measured along."""

    def __init__(self, pts):
        pts = [np.asarray(p, dtype=np.float64) for p in pts]
        clean = [pts[0]]
        for p in pts[1:]:
            if np.linalg.norm(p - clean[-1]) > 1e-4:
                clean.append(p)
        if len(clean) == 1:
            clean.append(clean[0] + np.array([0.0, 1e-3]))
        P = [clean[0] * 2 - clean[1]] + clean + [clean[-1] * 2 - clean[-2]]
        dense = []
        for i in range(1, len(P) - 2):
            p0, p1, p2, p3 = P[i - 1], P[i], P[i + 1], P[i + 2]
            m = max(4, int(np.linalg.norm(p2 - p1) / 0.02))
            for k in range(m):
                t = k / m
                dense.append(0.5 * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t * t +
                                    (-p0 + 3 * p1 - 3 * p2 + p3) * t * t * t))
        dense.append(clean[-1])
        self.pts = np.array(dense)
        seg = np.linalg.norm(np.diff(self.pts, axis=0), axis=1)
        self.cum = np.concatenate([[0.0], np.cumsum(seg)])
        self.length = float(self.cum[-1])

    def point(self, s):
        s = min(max(s, 0.0), self.length)
        i = int(np.searchsorted(self.cum, s, side='right')) - 1
        i = min(max(i, 0), len(self.pts) - 2)
        d = self.cum[i + 1] - self.cum[i]
        u = (s - self.cum[i]) / d if d > 1e-12 else 0.0
        return self.pts[i] * (1 - u) + self.pts[i + 1] * u

    def yaw_at(self, s):
        a = self.point(max(0.0, s - 0.05))
        b = self.point(min(self.length, s + 0.05))
        d = b - a
        if np.linalg.norm(d) < 1e-9:
            d = self.pts[-1] - self.pts[-2]
        return math.atan2(d[0], d[1])
