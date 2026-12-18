# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""The damage crew's work on the car through the rest of a long repair (the port's MendIn, Mend and MendUp:
crew_jobs.c mend_add; docs/PORTING.md, "The GT set's windscreen, air jack and damage crews"): a new piece's two men
on the piece they fitted, the old piece's man on his end's dents.

He goes down at the piece once (MendIn: a step in, down at his side of its face, his hands on it), works there in
gestures that each start and end where he works (Mend: the port plays them whole in his own named order, never one
twice in a row), and comes up once at the end (MendUp: a last press on its top, a look over it, back to where he
stood). His gestures: his palms pressing it home at two places along its face, a hand run along its upper edge, its
face tapped home, a look along its join with his weight shifting, a shuffle along it to work further out, a pause;
the old piece's man also drives a fastener home again with his drill, taken from its holster and put back. Before
(the author, 11 December 2026): each round of it stood up and went down again, the same gesture over and over.

The old piece's man on his end's dents (kneel: his work long, alone at the car's end) goes down on his right knee as
CMU's trial 23_03 does (mocap_work.kneel_frames) and up again from it the same way; his gestures from there, and now
and then a change of stance as a man working low long does: back onto his heel, his back stretched (mend_knee), up off
his knee onto the balls of his feet for a tap, the capture's way down played back and forth (mend_squat). Before (the
coordinator's review of 12 December 2026): he stayed half crouched, his thighs level, as on a chair no one sees, for
40 s; then his stances made by hand (his other knee, a squat) had his knee jump from the ground to his foot.
"""
import math

import numpy as np

import acts
import mocap_work
from body import Limb, hand_on
from gt_common import GLOVE_OFF, forward_of, shift_body, standing
from gt_drill import draw_drill, drill_to, steady_hand, stow_drill
from mathx import ease, left_of, lerp, unit
from mocap_walk import as_act
from postures import crouch

UP = np.array([0.0, 1.0, 0.0])
# his place: a step in from where he stepped back (a new piece's man), then down at its face (his crouch's depth by
# his variant, no lower than his shoulders MEND_SHOULDER_UP above where his hands press: a rear wing's face is at a
# standing man's chest, he bends at it)
MEND_STEP_IN = 0.30
MEND_DEPTH = (0.45, 0.65)
MEND_SHOULDER_UP = 0.2
MEND_FASTENER_CLEAR = 0.2   # m: his hands this far from a fastener across the piece at least (a new piece's man)
MEND_PLACES_APART = 0.1     # m: and his two places on its face this far apart at least
SHOULDER_Y = 1.45   # m: a standing man's shoulders above the ground
CROUCH_DROP = 0.52  # m: a full crouch's hips lower than standing (postures.crouch: depth 1)
HANDS_APART = 0.14  # m: his outer hand beside his inner one on the face
DRILL_SPAN = 0.15   # m: the old piece's man's two places on its face this far to each side of him
SHUFFLE_M = 0.18    # m: his shuffle along the piece, to work further along it
SHUFFLE_OUT = 0.6   # his shuffle outwards when he is nearer the piece's middle than this share of its half width
END_IN = 0.12       # m: his hands on its face at least this far in from its end
EDGE_IN = 0.05      # m: his hands on its upper edge or its top this far in from its face (in his reach)
EDGE_END_IN = 0.10  # m: his hand along the upper edge goes this near its end
TAP_PUSH = 0.016    # m: a tap's push into the face
PRESS_PUSH = 0.012  # m: a press's push into the face
PRESS_LEAN = 0.07   # radians: his body leant into each press
WIPE_M = 0.09       # m: his hand's wipe along the face, each way
SLIDE_M = 0.15      # m: his hands' slide along the join as he looks along it
KNEEL_SETTLE = 6    # frames of the captured kneel after his knee is down, played before his hands go to the face
KNEEL_HOLD = 0.5    # s: the captured kneel's still moment (its rise follows: mend_up)
STANCE_S = 0.7      # s: back onto his heel or up off it (sit_back)
# His gestures' pace (their times this much of the first ones'): a real repair man works quickly, the stop's clock
# running (the coordinator's review of 14 December 2026); the port plays more of them in a mend's time, never a longer
# one (the game's repair time).
PACE = 0.75
CROUCH_UP = 12      # frames of the captured kneel's way down played back from his knee's touch: crouched on the balls
#                     of his feet, his knee off the ground (squat_tap)
SIT_BACK = (0.07, 0.08, 0.25)  # his hips down (m) and back (m) onto his heel, his trunk raised (radians: sit_back)
KNEEL_REACH = 0.42  # m: kneeling, his shoulders this far back from the face he works at (his arms a little bent to it)


class MendSite:
    """Where a man works on the piece on the car: his place down at its face, his hands there. s0: where he comes from
    (MendIn) and goes back to (MendUp, unless up: standing where he worked, the old piece's man's walk home from
    there); sg: his side of the piece (+1 its +X half); variant: his own height on its face and crouch; drill: the old
    piece's man's drill in his hands at a point (gt_body.drill_at; no drill beside him: his places as they were), None
    a new piece's man."""

    def __init__(self, end, solver, style, s0, sg, variant, step_in, drill=None, up=None, kneels=False):
        self.end, self.solver, self.style, self.sg, self.drill = end, solver, style, sg, drill
        self.pos, self.rot = end.fit_pose()
        hw, hh, hd = end.half
        self.hw, self.hh = hw, hh
        self.near_z = hd if end.face < 0 else -hd
        self.out_z = 1.0 if self.near_z > 0 else -1.0
        self.into = self.rot[:, 2] * end.face
        self.at = s0.ground + forward_of(end.yaw_fit) * step_in
        # (the face's upper half: a low nose's lower edge is out of a crouching man's reach)
        self.y_face = hh * (0.55 - 0.25 * variant)
        self.y_low = hh * (0.15 - 0.25 * variant)
        hands_y = float((self.pos + self.rot @ np.array([0.0, self.y_face, self.near_z]))[1])
        self.depth = min(MEND_DEPTH[variant], max(0.0, (SHOULDER_Y - hands_y - MEND_SHOULDER_UP) / CROUCH_DROP))
        # (a new piece's man: his inner place MEND_FASTENER_CLEAR beside the fasteners, out of the drill's way; the old
        # piece's man, alone at his end: his places on each side of him, where he undid its fasteners)
        self.x = float(np.dot(self.at - self.pos, self.rot[:, 0]))
        if drill is None:
            inner = min(max(hw * 0.3, max(abs(float(f[0])) for f in end.fasteners) + MEND_FASTENER_CLEAR),
                        hw - 0.26 - MEND_PLACES_APART)
            self.outer_x, self.inner_x = sg * (hw - 0.26), sg * inner
        else:
            self.outer_x = self.on_piece(self.x + sg * DRILL_SPAN)
            self.inner_x = self.on_piece(self.x - sg * DRILL_SPAN)
        self.mid_x = 0.5 * (self.outer_x + self.inner_x)
        # (his shuffle outwards; from near its end, none: his press low where he kneels. Before (the coordinator's
        # review of 14 December 2026) he shuffled towards the middle there, into the old piece's man at its
        # fasteners)
        self.shuffle = sg if abs(self.x) < SHUFFLE_OUT * hw else 0.0
        self.s_in = 'l' if float(np.dot(self.pos - self.at, left_of(end.yaw_fit))) > 0 else 'r'
        self.s_out = 'r' if self.s_in == 'l' else 'l'
        self.start = s0
        self.up = up if up is not None else s0
        # (kneeling: the captured kneel from where he stands, s0; his knee down KNEEL_SETTLE frames on: his place)
        self.kneel = None
        if kneels:
            frames, k_down, k_up = mocap_work.kneel_frames(solver, s0, hold=KNEEL_HOLD)
            self.kneel = (frames, k_down, k_up, solver.resolve(frames[min(k_down + KNEEL_SETTLE, k_up)]))
            self.at = self.kneel[3].ground.copy()
        self.base = self.on_face(self.down(), self.mid_x)

    def on_piece(self, x):
        """x across kept on the piece's face, END_IN from its ends."""
        return float(np.clip(x, -self.hw + END_IN, self.hw - END_IN))

    def point(self, x, y, z=None):
        """A point of the piece (its frame: x across, y up, z its depth; z by default its face he works at)."""
        return self.pos + self.rot @ np.array([x, y, self.near_z if z is None else z])

    def down(self, shift=0.0):
        """Down at the face, shift metres along it (its x); looking at his side of it. Crouched, or kneeling (the
        captured kneel's: his right knee down)."""
        at = self.at + self.rot[:, 0] * shift
        if self.kneel is not None:
            b = shift_body(self.kneel[3].copy(), at - self.kneel[3].ground)
        else:
            b = crouch(self.solver, at, self.end.yaw_fit, depth=self.depth)
        b.props['piece'] = (self.pos, self.rot)
        b.look = self.point(self.sg * self.hw * 0.6, 0.0)
        return b

    def on_face(self, b, x, push=0.0, y=None):
        """His palms on the face at x across (the outer one beside the inner one), pushed in by push."""
        y = self.y_face if y is None else y
        p = self.point(x, y, self.near_z + self.out_z * GLOVE_OFF) + self.into * push
        b.hand[self.s_in] = hand_on(p, unit(UP + self.into * 0.2), self.into)
        b.hand[self.s_out] = hand_on(p + self.rot[:, 0] * self.sg * HANDS_APART + UP * 0.03,
                                     unit(UP + self.into * 0.2), self.into)
        b.grip['l'] = b.grip['r'] = 0.15
        return b

    def on_edge(self, b, x):
        """His outer hand flat on the upper edge at x across, its fingers along it outwards; the inner one on its
        face."""
        b = self.on_face(b, self.mid_x)
        p = self.point(x, self.hh + GLOVE_OFF, self.near_z - self.out_z * EDGE_IN)
        b.hand[self.s_out] = hand_on(p, self.rot[:, 0] * self.sg, -UP)
        b.look = p
        return b


def kneel_ground(end, solver, style, at, yaw):
    """Where the old piece's man walks to before he kneels at his end's face (end: its dents, gt_body End.dents): at
    moved along his facing (yaw) so that, down on his knee as captured (mocap_work.kneel_frames, KNEEL_SETTLE frames
    on), his shoulders are KNEEL_REACH back from the face. Before (the coordinator's review of 12 December 2026): he
    knelt where he undoes a rear wing standing, his head over the car's tail, his hands crammed on the face 9 cm ahead
    of his shoulders, into his chest, his neck and his helmet."""
    fwd = forward_of(yaw)
    frames, k_down, k_up = mocap_work.kneel_frames(solver, standing(solver, style, at, yaw), hold=KNEEL_HOLD)
    _, P = solver.rig.solve(solver.pose(solver.resolve(frames[min(k_down + KNEEL_SETTLE, k_up)])))
    ix = solver.rig.index
    shoulders = 0.5 * (P[ix['upperarm_l']] + P[ix['upperarm_r']])
    pos, rot = end.fit_pose()
    face = pos + rot @ np.array([0.0, 0.0, -end.half[2] if end.face >= 0 else end.half[2]])
    return at + fwd * (float(np.dot(face - shoulders, fwd)) - KNEEL_REACH)


# ---- down once, up once

def mend_in(B, S):
    """From where he stood, a step in and down at the face, his palms on it (kneeling: down on his knee as captured,
    then his palms to it)."""
    if S.kneel is not None:
        frames, k_down, k_up, _ = S.kneel
        B.act(*as_act(frames[:min(k_down + KNEEL_SETTLE, k_up) + 1]))
        B.to(0.6, S.base)
        return
    B.to(1.1, S.base)


def mend_up(B, S):
    """Up at the end of the work: his palms on its top by its face pressed a last time from where he works, up with a
    look over it to the other side, back to where he stood (or standing where he worked)."""
    top_b = S.down()
    top = S.point(S.mid_x, S.hh + 0.005, S.near_z - S.out_z * EDGE_IN)
    top_b.hand[S.s_in] = hand_on(top + UP * GLOVE_OFF, S.into, -UP)
    top_b.hand[S.s_out] = hand_on(top + S.rot[:, 0] * S.sg * HANDS_APART + UP * GLOVE_OFF, S.into, -UP)
    top_b.grip['l'] = top_b.grip['r'] = 0.15
    top_b.look = top
    B.to(0.8, top_b)
    B.act(0.8, lambda u, t, s: _press_top(s.copy(), S.s_in, S.s_out, 0.010 * math.sin(2.0 * math.pi * u)))
    if S.kneel is not None:
        # (up from his knee as captured, back where he stood)
        frames, k_down, k_up, _ = S.kneel
        B.to(0.6, frames[k_up])
        B.act(*as_act(frames[k_up + 1:]))
        return
    up_b = standing(S.solver, S.style, S.at, S.end.yaw_fit)
    up_b.props['piece'] = (S.pos, S.rot)
    up_b.look = S.point(-S.sg * S.hw, 0.0)
    B.to(1.0, up_b)
    B.to(0.9, S.up.copy())


def _press_top(b, s_in, s_out, d):
    """His palms on the piece's top pushed down by d."""
    for s in (s_in, s_out):
        h = b.hand[s]
        b.hand[s] = Limb(h.pos - UP * d, h.pole, h.orient, h.mid)
    return b


# ---- his gestures down at it (each from his place there back to it)

def paced(seconds):
    """A gesture's time at his pace (PACE)."""
    return seconds * PACE


def press_two(B, S, first_outer=True):
    """His palms pressing it home at two places along its face, his hand along its join from one to the other."""
    xs = [S.outer_x, S.inner_x] if first_outer else [S.inner_x, S.outer_x]
    B.to(paced(0.7), S.on_face(S.base.copy(), xs[0]))
    for i, x in enumerate(xs):
        if i:
            sx = xs[i - 1]
            B.act(paced(1.3), lambda u, t, s, sx=sx, x=x: S.on_face(s.copy(), lerp(sx, x, ease(u))))
        B.act(paced(1.1), lambda u, t, s, x=x: _press(S, s.copy(), x, math.sin(2.0 * math.pi * u)))
    B.to(paced(0.7), S.base.copy())


def _press(S, b, x, k):
    """His palms on the face at x pushed in by k of a press (negative: eased off), his body leant into it."""
    S.on_face(b, x, push=PRESS_PUSH * k)
    b.lean += PRESS_LEAN * max(0.0, k)
    return b


def along_edge(B, S):
    """His outer hand run along the piece's upper edge to its end and back, his eyes on it, the other on the face."""
    far = S.sg * (S.hw - EDGE_END_IN)
    B.to(paced(0.6), S.on_edge(S.base.copy(), S.mid_x))
    B.act(paced(1.4), lambda u, t, s: S.on_edge(s.copy(), lerp(S.mid_x, far, ease(u))))
    B.act(paced(1.2), lambda u, t, s: S.on_edge(s.copy(), lerp(far, S.mid_x, ease(u))))
    B.to(paced(0.5), S.base.copy())


def tap_home(B, S):
    """The face tapped home with his palms: three short taps, a firm push."""
    def tap(u, t, s):
        k = 3.0 * u
        pulse = math.sin(math.pi * min(1.0, k - math.floor(k))) ** 4 if k < 3.0 else 0.0
        return S.on_face(s.copy(), S.mid_x, push=TAP_PUSH * pulse)
    B.act(paced(1.5), tap)
    B.act(paced(0.9), lambda u, t, s: S.on_face(s.copy(), S.mid_x, push=0.012 * math.sin(math.pi * u)))


def look_along(B, S):
    """A look along its join to his mate's side and out to its end, sitting back a little, his weight from one foot
    to the other; his palms slide along it towards his mate's side and back, feeling the join."""
    dur = paced(3.0)
    pts = [S.point(-S.sg * S.hw * 0.8, -S.hh * 0.6), S.point(S.sg * S.hw, 0.0), S.base.look]

    def fn(b, t):
        u = t / dur
        S.on_face(b, S.on_piece(S.mid_x - S.sg * SLIDE_M * math.sin(math.pi * u)))
        acts.sway(b, t, loop=dur, amount=0.7, period=dur)
        acts.glance(b, t, pts, dur, hold=0.55)
        b.lean -= 0.08 * math.sin(math.pi * u)
        return b
    B.hold(dur, fn)


def shuffle_out(B, S):
    """A shuffle along the piece (outwards, or back towards its middle from near its end), his palms pressing low on
    its face there, and back."""
    shift = S.shuffle * SHUFFLE_M
    x = S.on_piece(S.x + shift - S.sg * HANDS_APART * 0.5)
    out = S.on_face(S.down(shift=shift), x, y=S.y_low)
    out.look = S.point(x, S.y_low)
    B.to(paced(1.0), out)
    B.act(paced(1.2), lambda u, t, s: S.on_face(s.copy(), x, push=0.012 * math.sin(2.0 * math.pi * u), y=S.y_low))
    B.to(paced(1.0), S.base.copy())


def pause(B, S):
    """A pause: a deep breath, his outer hand wiping the face beside the inner one there and back twice, a glance at
    his mate's side and back."""
    dur = paced(2.4)
    pts = [S.base.look, S.point(-S.sg * S.hw, S.hh), S.base.look]

    def fn(b, t):
        u = t / dur
        acts.breathe(b, t, loop=dur, amount=1.6)
        acts.glance(b, t, pts, dur, hold=0.6)
        h = b.hand[S.s_out]
        wipe = S.rot[:, 0] * S.sg * WIPE_M * math.sin(4.0 * math.pi * u) * math.sin(math.pi * u)
        b.hand[S.s_out] = Limb(h.pos + wipe, h.pole, h.orient, h.mid)
        return b
    B.hold(dur, fn)


def _kneel_way(S, ks):
    """The captured kneel's frames ks (S.kneel: its way down onto his knee, played either way), his palms on the
    face at its middle: his legs and hips as captured (never blended between stances made by hand: their knees jumped
    from the ground to a foot), his place where his knee went down."""
    frames = S.kneel[0]
    out = []
    for k in ks:
        b = frames[k].copy()
        b.props['piece'] = (S.pos, S.rot)
        b.look = S.base.look
        out.append(S.on_face(b, S.mid_x))
    return out


def sit_back(B, S):
    """Back onto his heel for a while, his trunk up off the work and his back stretched, a press as he leans in again:
    a man kneeling long eases his back (his knee and feet where they are: his hips and trunk move)."""
    back = S.base.copy()
    back.hips = back.hips + np.array([0.0, -SIT_BACK[0], -SIT_BACK[1]])
    back.lean -= SIT_BACK[2]
    back.look = S.point(0.0, S.hh, S.near_z)
    S.on_face(back, S.mid_x)
    B.to(paced(STANCE_S), back)
    B.hold(paced(1.6), lambda b, t: acts.breathe(b, t, loop=paced(1.6), amount=1.4) or b)
    B.to(paced(STANCE_S), S.base.copy())
    B.act(paced(1.2), lambda u, t, s: _press(S, s.copy(), S.mid_x, math.sin(2.0 * math.pi * u)))


def squat_tap(B, S):
    """Up off his knee onto the balls of his feet (the captured kneel's way down played back: his knee lifted),
    crouched there, his palms tapping the face home, and down onto his knee again as captured."""
    _f, k_down, _k_up, _s = S.kneel
    settled = min(k_down + KNEEL_SETTLE, S.kneel[2])
    way = _kneel_way(S, range(settled, max(0, k_down - CROUCH_UP) - 1, -1))
    B.to(paced(0.4), way[0])
    B.act(*as_act(way))

    def tap(u, t, s):
        k = 3.0 * u
        pulse = math.sin(math.pi * min(1.0, k - math.floor(k))) ** 4 if k < 3.0 else 0.0
        return S.on_face(s.copy(), S.mid_x, push=TAP_PUSH * pulse)
    B.act(paced(1.5), tap)
    B.hold(paced(1.0), lambda b, t: acts.sway(b, t, loop=paced(1.0), amount=0.5, period=paced(1.0)) or b)
    B.act(*as_act(way[::-1]))
    B.to(paced(0.4), S.base.copy())


def drill_one(B, S):
    """The old piece's man: his drill out of its holster, the fastener on his side driven home again, his left hand
    on the piece beside it, back in it."""
    end = S.end
    f = min(end.fasteners, key=lambda p: abs(float(p[0]) - S.mid_x))
    draw_drill(B, S.solver)
    t1 = S.down()
    steady = steady_hand(S.solver, t1, end.lo, end.hi, f, end.drill_dir)
    S.drill(t1, f, end.drill_dir, out=0.05, steady=steady)
    drill_to(B, S.solver, t1, 0.4)
    s0 = B.cur

    def run(u, t, s):
        return S.drill(s0.copy(), f, end.drill_dir, buzz=acts.buzz(t), out=0.05 * (1.0 - ease(min(1, u * 4))),
                       steady=steady)
    B.act(0.7, run)
    stow_drill(B, S.solver, S.base.copy(), 0.4, 0.2)


# the gestures (crew.ini Mend=: at most STEP_CLIPS, crew_internal.h), by their clips' names
NEW_GESTURES = [('mend_press', press_two), ('mend_edge', along_edge), ('mend_tap', tap_home),
                ('mend_look', look_along), ('mend_shuffle', shuffle_out), ('mend_pause', pause)]
# (the old piece's man kneeling at his dents: his changes of stance instead of a shuffle on his knee and a pause,
# STEP_CLIPS at most)
KNEEL_GESTURES = [('mend_press', press_two), ('mend_tap', tap_home), ('mend_look', look_along),
                  ('mend_drill', drill_one), ('mend_knee', sit_back), ('mend_squat', squat_tap)]
