# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""A captured motion's feet planted on the ground: while a foot bears the man (its heel or its ball on the ground, as
the capture says: mocap_retarget.feet_contacts) it stays where it landed, flat, facing one way; it only rolls about its
heel as its toes come down (the heel strike) and about the ball of the foot as the heel comes up (the toe off), the
point it rolls about staying put. Between two stances the foot follows the capture, the shift its last stance and its
next one needed spread over the swing, and lifted where the capture would let its sole brush the ground.

This is what makes a capture moved onto another way, or played by another body, keep its feet still on the ground.
"""
import math

import numpy as np

from body import Limb
from mathx import axis_angle, ease, forward, runs, wrap_angle

UP = np.array([0.0, 1.0, 0.0])
HEEL_BACK = 0.065      # m: the heel's sole behind the ankle (gait.py's heel)
FLAT_PITCH = math.radians(4.0)   # a foot on both its heel and its ball turned less than this is flat
SWING_CLEAR = 0.04     # m: a swinging foot's sole at least this high in the middle of its swing
LIFT_MIN = 0.026       # m: and this high through its swing (a foot is on the ground or clearly off it: a sole
                       # skimming the floor would slide on it), eased from LIFT_LEAST at its ends (SET_DOWN)
TIP = 0.05             # m: the shoe's tip beyond the ball of the foot
FEET_APART = 0.17      # m: a foot's ankle at least this far to its side of the other one standing
LIFT_LEAST = 0.021     # m: a swinging foot never lower than this (check.py's ground is 2 cm)
SET_DOWN = 3           # frames: a swing's least lift reached from the ground, and back to it, over this
LIFT_FRAMES = 4        # frames: a step taken again in a turn on the spot
MIN_STANCE = 4         # frames: in a turn on the spot, a shorter stance is none (the foot steps over it)
RESTEP = math.radians(25)   # a foot turned on the ground more than this in a turn on the spot steps again
PIVOT_FOLLOW = 0.7          # a hurried set off: the first stance's foot turned on its ball this share of his turn,
PIVOT_HEEL = math.radians(15)   # its heel up this much (the sole's back well off the ground) once the foot has
PIVOT_RISE = math.radians(6)    # turned this much
TOE_TURNED = math.radians(30)   # in a turn on the spot, a foot set down no further turned from his facing
STANCE_TURN = math.radians(22)  # a hurried transfer: a foot standing no further turned from his body (_reachable)
CROSS = 0.02                    # m: and lifted once past his middle by this much (_uncrossed)


class FootShape:
    """The mechanic's foot: the ankle's height standing, the ball of the foot from the ankle (forward, down)."""

    def __init__(self, solver):
        rig = solver.rig
        rp = lambda n: rig.rest_pos[rig.index[n]]
        ball = rp('ball_l') - rp('foot_l')
        self.drop = solver.foot_drop
        self.ball_fwd = float(math.hypot(ball[0], ball[2]))
        self.ball_dy = float(ball[1])
        self.toe_out = {s: math.atan2(solver.foot_rest[s][0], solver.foot_rest[s][2]) for s in 'lr'}

    def rolled(self, ankle, yaw, pitch):
        """The foot planted with its ankle at ankle (flat), facing yaw, rolled by pitch: + its toes up about its heel,
        - its heel up about the ball of the foot (the toes flat on the ground). Returns its Limb (ankle, turn)."""
        f, lat = forward(yaw), np.array([math.cos(yaw), 0.0, -math.sin(yaw)])
        if pitch >= 0:
            pivot = ankle - f * HEEL_BACK - UP * self.drop
        else:
            pivot = ankle + f * self.ball_fwd + UP * self.ball_dy
        R = axis_angle(lat, -pitch)
        return Limb(pivot + R @ (ankle - pivot), orient=(R @ f, R @ UP))

    def lowest(self, lim):
        """The lowest of the sole's heel and ball (under the ball of the foot; the toes beyond it lie flat) for a foot
        target, m above the ground."""
        f, up = lim.orient
        heel = lim.pos - f * HEEL_BACK - up * self.drop
        ball = lim.pos + f * self.ball_fwd - up * self.drop
        return min(float(heel[1]), float(ball[1]), float(ball[1] + f[1] * TIP))


def pitch_yaw(lim):
    """A foot target's slope (toes up +) and facing."""
    f = lim.orient[0]
    return math.atan2(f[1], math.hypot(f[0], f[2])), math.atan2(f[0], f[2])


def plant(frames, contacts, solver, first=None, last=None, turning=False, pivot=False):
    """The frames' feet planted in place (frames: world Bodies with explicit foot targets; contacts: {'l': (heel,
    ball)} boolean arrays per frame); first, last ({'l': Limb}): where the feet stand in the first stance (where the
    man stood before) and the last one (where he must end), instead of where the capture puts them; turning (a turn
    on the spot): a foot stands only flat, MIN_STANCE frames at least, and steps again when the capture has turned it
    more than RESTEP on the ground (a foot planted never pivots: it is lifted and set down turned); pivot (a hurried
    set off, turning as he steps): the feet's first stance turns on the ball of the foot as he does (PIVOT_FOLLOW),
    the next ones are set down turned within his leg's reach (_reachable) and turn on the ball beyond it."""
    shape = FootShape(solver)
    spans, fix, flags = {}, {}, {}
    for s in 'lr':
        heel, ball = (np.asarray(x, dtype=bool) for x in contacts[s])
        if turning:
            spans[s] = _restepped(frames, s, [(a, b) for a, b in runs(heel & ball) if b - a >= MIN_STANCE])
            spans[s] = _to_the_end(spans[s], runs(heel | ball), len(frames))
            spans[s] = _settled(frames, s, spans[s], None if last is None else last[s])
        else:
            spans[s] = runs(heel | ball)
        if pivot:
            spans[s] = [(a, b) if a == 0 or b == len(frames) else (a, _uncrossed(frames, s, a, b))
                        for a, b in spans[s]]
        flags[s] = (heel, ball)
        fix[s] = [None] * len(frames)        # (position shift, facing shift) of each frame's foot
    planted = {'l': {}, 'r': {}}             # frame -> the standing foot's ankle
    for a, b, s in sorted((a, b, s) for s in 'lr' for a, b in spans[s]):
        at = first[s] if first is not None and a == 0 else None
        if last is not None and b == len(frames):
            at = last[s]
        heel, ball = flags[s]
        reach = _reachable(frames, s, a, b, shape) if pivot and at is None else None
        flat = _stance(frames, s, a, b, heel, ball, shape, fix[s], at, planted, reach)
        if pivot and a == 0:
            follow = [wrap_angle(frames[k].yaw - frames[0].yaw) * PIVOT_FOLLOW for k in range(b)]
            _pivoted(frames, s, 0, b, shape, fix[s], follow)
        elif reach is not None:
            out = shape.toe_out[s]
            ahead = [wrap_angle(frames[k].yaw + out - flat[1]) for k in range(a, b)]
            turns = [math.copysign(max(0.0, abs(e) - STANCE_TURN), e) for e in ahead]
            _pivoted(frames, s, a, b, shape, fix[s], turns, flat)
    for s in 'lr':
        _swings(frames, s, spans[s], fix[s], shape, planted)
    return frames


def _uncrossed(frames, s, a, b):
    """A hurried transfer's stance a..b of foot s ended (the foot lifted) once his body, turning and going on over
    it, has it past his middle on the other side (CROSS): his leg would cross under him."""
    side = 1.0 if s == 'l' else -1.0
    p = frames[a].foot[s].pos
    for k in range(a + MIN_STANCE, b):
        left = np.array([math.cos(frames[k].yaw), 0.0, -math.sin(frames[k].yaw)])
        if side * float(np.dot(p - frames[k].ground, left)) < -CROSS:
            return k
    return b


def _reachable(frames, s, a, b, shape):
    """A hurried transfer's stance a..b of foot s (his body turning fast over it): its facing standing as his body
    faces as it comes down (his toes as at rest) and his body's turn till it lifts. The foot is set down within
    STANCE_TURN of his body at both ends (his leg cannot turn further: the mechanic's hip and ankle ranges), turned
    towards where he goes; a body turning further over it turns it on the ball of the foot (_pivoted), never
    twisted flat on the ground."""
    return frames[a].yaw + shape.toe_out[s], wrap_angle(frames[b - 1].yaw - frames[a].yaw)


def _pivoted(frames, s, a, b, shape, fix, turns, planted=None):
    """A stance a..b turned on the ball of the foot by turns (per frame from a; a first stance: PIVOT_FOLLOW of the
    man's turn so far), its heel up PIVOT_HEEL from its first PIVOT_RISE of turn (never dragged round on the ground):
    the ball stays where it stood. planted: (ankle, facing) where it stands flat (else its first frame's)."""
    lim0 = frames[a].foot[s] if planted is None else None
    yaw0 = pitch_yaw(lim0)[1] if planted is None else planted[1]
    ankle0 = lim0.pos if planted is None else planted[0]
    ball = ankle0 + forward(yaw0) * shape.ball_fwd
    for k in range(a + 1, b):
        turned = turns[k - a]
        if abs(turned) < 1e-3:
            continue
        yaw = yaw0 + turned
        ankle = ball - forward(yaw) * shape.ball_fwd
        pitch = min(pitch_yaw(frames[k].foot[s])[0], -PIVOT_HEEL * ease(abs(turned) / PIVOT_RISE))
        old = frames[k].foot[s]
        lim = shape.rolled(np.array([ankle[0], shape.drop, ankle[2]]), yaw, pitch)
        lim.pole = None if old.pole is None else old.pole + (lim.pos - old.pos)
        dpos, _dyaw = fix[k]
        fix[k] = (dpos + (lim.pos - old.pos), wrap_angle(_dyaw + turned))
        frames[k].foot[s] = lim


def _settled(frames, s, spans, end):
    """A turn's stances begun once the man faces within TOE_TURNED of the foot set down (end: the last one's place,
    or None): a capture's foot set down already turned to where he ends would twist his hip past its range."""
    out = []
    for a, b in spans:
        yaw = pitch_yaw(end if end is not None and b == len(frames) else frames[a].foot[s])[1]
        k = a
        while k < b - 2 and abs(wrap_angle(yaw - frames[k].yaw)) > TOE_TURNED:
            k += 1
        out.append((k, b))
    return out


def _to_the_end(spans, contact, n):
    """A turn's stances ending as the capture's foot does, on the ground (contact: its runs on its heel or ball): its
    last stance lasting to the end (still on the ground since: its last pivot stood), or its last step set down."""
    if not spans or not contact or contact[-1][1] != n:
        return spans
    if contact[-1][0] <= spans[-1][1]:
        return spans[:-1] + [(spans[-1][0], n)]
    return spans + [(contact[-1][0], n)]


def _restepped(frames, s, spans):
    """Stances split where the capture turns the foot or the man more than RESTEP from how they stood (LIFT_FRAMES of
    stepping between the two halves: his hips never twist past their range over a foot left behind)."""
    out = []
    for a, b in spans:
        k0 = a
        k = a
        while k < b:
            turned = max(abs(wrap_angle(pitch_yaw(frames[k].foot[s])[1] - pitch_yaw(frames[k0].foot[s])[1])),
                         abs(wrap_angle(frames[k].yaw - frames[k0].yaw)))
            if turned > RESTEP and k - k0 >= MIN_STANCE:
                k = min(k, b - MIN_STANCE - LIFT_FRAMES)   # (the second half long enough to stand on)
                if k - k0 < MIN_STANCE:
                    break          # (too short a stance to step in: it stands whole)
                out.append((k0, k))
                k0 = k + LIFT_FRAMES
                k = k0
                continue
            k += 1
        out.append((k0, b))
    return out


def _apart(frames, s, m, ankle, planted):
    """A stance's ankle kept on its own side of the other foot standing then (FEET_APART across his facing at frame
    m: a foot set down in a turn never crosses the other one)."""
    o = 'r' if s == 'l' else 'l'
    other = planted[o].get(m)
    if other is None:
        return ankle
    side = np.array([math.cos(frames[m].yaw), 0.0, -math.sin(frames[m].yaw)]) * (1.0 if s == 'l' else -1.0)
    gap = float(np.dot(ankle - other, side))
    if gap >= FEET_APART:
        return ankle
    return ankle + side * (FEET_APART - gap)


def _stance(frames, s, a, b, heel, ball, shape, fix, at=None, planted=None, reach=None):
    """One stance a..b of foot s: planted where its flattest frame has it (or at: a foot target), on its own side of
    the other foot, facing one way (reach: a hurried stance's (his facing as it comes down, his turn till it lifts):
    within STANCE_TURN of his body, _reachable), rolled about its heel or its ball. Returns (ankle, facing) where it
    stands flat."""
    both = [k for k in range(a, b) if heel[k] and ball[k]]
    pool = both or list(range(a, b))
    m = min(pool, key=lambda k: abs(pitch_yaw(frames[k].foot[s])[0]) + 0.01 * abs(k - pool[len(pool) // 2]))
    ref = frames[m].foot[s] if at is None else at
    ankle0 = np.array([ref.pos[0], shape.drop, ref.pos[2]])
    if at is None and planted is not None:
        o = 'r' if s == 'l' else 'l'
        both_down = next((k for k in range(a, b) if k in planted[o]), m)   # (as it lands, the other one stands)
        ankle0 = _apart(frames, s, both_down, ankle0, planted)
    yaw0 = pitch_yaw(ref)[1]
    if reach is not None:
        land, turn = reach
        lo, hi = (turn - STANCE_TURN, STANCE_TURN) if turn >= 0 else (-STANCE_TURN, turn + STANCE_TURN)
        rel = min(max(wrap_angle(yaw0 - land), lo), hi) if lo <= hi else (hi if turn >= 0 else lo)
        yaw0 = land + rel
    for k in range(a, b):
        raw = frames[k].foot[s]
        pitch, yaw = pitch_yaw(raw)
        if heel[k] and ball[k]:
            pitch = math.copysign(max(0.0, abs(pitch) - FLAT_PITCH), pitch)   # (flat, its slope's noise taken out)
        elif heel[k] and not ball[k]:
            pitch = max(pitch, 0.0)
        elif ball[k] and not heel[k]:
            pitch = min(pitch, 0.0)
        else:
            pitch = 0.0
        lim = shape.rolled(ankle0, yaw0, pitch)
        lim.pole = None if raw.pole is None else raw.pole + (lim.pos - raw.pos)
        fix[k] = (lim.pos - raw.pos, wrap_angle(yaw0 - yaw))
        frames[k].foot[s] = lim
        if planted is not None:
            planted[s][k] = ankle0
    return ankle0, yaw0


def _swings(frames, s, spans, fix, shape, planted):
    """The frames between stances: the capture's foot shifted by its stances' shifts (eased from the last to the
    next), turned likewise, kept on its side of the other foot standing (FEET_APART), and lifted to clear the ground
    in the middle of the swing."""
    n = len(frames)
    edges = [(a, b) for a, b in spans]
    for i in range(len(edges) + 1):
        lo = edges[i - 1][1] if i > 0 else 0            # first free frame
        hi = edges[i][0] if i < len(edges) else n       # first frame of the next stance
        if lo >= hi:
            continue
        before = fix[lo - 1] if lo > 0 else None
        after = fix[hi] if hi < n else None
        if before is None and after is None:
            continue
        before = before or after
        after = after or before
        for k in range(lo, hi):
            u = (k - lo + 1) / (hi - lo + 1)
            w = ease(u)
            d = before[0] * (1 - w) + after[0] * w
            turn = before[1] * (1 - w) + after[1] * w
            raw = frames[k].foot[s]
            lim = _turned(raw, d, turn)
            lim.pos = _apart(frames, s, k, lim.pos, planted)
            if 0 < i < len(edges):
                ends = min(1.0, (k - lo + 1) / SET_DOWN, (hi - k) / SET_DOWN)   # (lifted off and set down gently)
                clear = max(LIFT_LEAST, (LIFT_MIN + (SWING_CLEAR - LIFT_MIN) * math.sin(math.pi * u)) * ends)
                need = clear - shape.lowest(lim)
                if need > 0:
                    lim.pos = lim.pos + UP * need
            frames[k].foot[s] = lim


def _turned(raw, shift, turn):
    """A foot target shifted and turned about the vertical through its ankle."""
    R = axis_angle(UP, turn)
    orient = None if raw.orient is None else (R @ raw.orient[0], R @ raw.orient[1])
    pos = raw.pos + shift
    pole = None if raw.pole is None else pos + R @ (raw.pole - raw.pos)
    return Limb(pos, pole=pole, orient=orient, mid=raw.mid)
