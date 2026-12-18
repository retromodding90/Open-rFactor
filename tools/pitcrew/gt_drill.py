# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""The old piece's man's drill (gt_body.py make_old, gt_mend.py drill_one): in its holster at his right hip whenever
no hand holds it (drill_on_belt, a post hook: it hangs from his pelvis), drawn from there into his right hand before
he works (draw_drill: his hand to it, then it follows his hand, Body.held), at a fastener in his right hand round its
handle, his left flat on the piece beside the fastener (drill_at, steady_hand), put back there after (stow_drill:
his hand back to the holster with it, let go there). It is never left anywhere else: before (the author, 11 December
2026) it stayed in the air where it had worked while his hands went away, his right hand held it by its body, the
handle along his fingers, and his left on its back knotted under it with the right, their wrists twisted.

His hand goes with it no faster than a man's hand does (move_s: its way at DRILL_SPEED; drawn from the holster to a
fastener in 0.3 s, it crossed 27 cm in a frame and looked thrown, the coordinator's review of 12 December 2026), and
his right hand never swings through it in its holster (clear_of_holster: as he walks, his arm swung back no further
than his hip; it passed through the drill as he went). His hand's way with it to a fastener, between two and back to the
holster bows out ahead of him and to his right (drill_to, _bowed): straight there, it went through his thigh as he
crouched, the solver's limbs pushed it out round the thigh and it jumped 23 cm in a frame.
"""
import math

import numpy as np

from body import Limb, hand_flat, hand_holding, held_from_grip
from mathx import axis_angle, forward, left_of, rot_x, rot_y, unit
from props import DRILL_BIT, DRILL_RIGHT

UP = np.array([0.0, 1.0, 0.0])
# the drill's holster at his right hip, behind where his hand hangs (from the pelvis, in the rest pose's frame: his
# right -X, ahead +Z): the drill in it bit down, its handle forwards
HOLSTER_AT = (-0.225, -0.04, -0.10)
DRILL_GRIP = 0.9    # his right hand's fingers round its handle (stopped on it: hands.py)
STEADY_GRIP = 0.15  # his left hand flat on the piece
STEADY_UP = 0.15    # m: his left palm's middle above the fastener (on the face nearer to him)
STEADY_TOP_BELOW = 0.3  # m: on its top instead when that is this far below his shoulder
STEADY_TOP_IN = 0.08  # m: there, his palm's middle this far in from its edge nearer to him
STEADY_IN = 0.04    # m: his palm's middle this far in from the piece's edges
STEADY_CLEAR = 0.2  # m: his right hand on the drill at least this far from his left palm's middle...
STEADY_APART = 0.15  # m: ...else that palm this far to his left of the fastener, on the face
DRILL_SPEED = 1.1   # m/s: his right hand's average speed to the drill, with it or back to the holster (at its ease's
#                     middle about twice that: some 7 cm a frame)
DRAW_LEAST = 0.3    # s: a draw or a stow at least this long
HOLSTER_CLEAR_Z = 0.03  # m: his free right wrist ahead of his hips' middle at least by this as the drill hangs there
HOLSTER_SOFT = 0.06     # m: eased into over this (his swing slowed, not stopped flat)
HOLSTER_EASE = 8        # frames: no nearer than this to his hand's way to the holster or from it, the clamp eased out
DRILL_ARC = (0.18, 0.10)  # m: his drilling hand's way bowed out this far ahead of him and to his right at its middle


def holster(solver, pose):
    """The drill's place in its holster for a posed man: (position, rotation) in the world."""
    i = solver.rig.index['pelvis']
    pelvis_rest = solver.rig.rest_rot[i]
    pos = pose.pos['pelvis'] + pose.rot['pelvis'] @ (pelvis_rest.T @ np.array(HOLSTER_AT))
    return pos, pose.rot['pelvis'] @ pelvis_rest.T @ rot_x(math.pi / 2)


def drill_on_belt(k, body, pose, solver):
    """The drill in its holster when no hand holds it (a post hook)."""
    if 'drill' not in pose.pos:
        pose.pos['drill'], pose.rot['drill'] = holster(solver, pose)
    return pose


def belt_again(rig, clip, R, P):
    """The drill back in its holster after the solve's last passes (gt_set._solve_one: they move his hips, not what
    hangs from them): each frame of the clip it is in it (drill_on_belt: no hand holds it), from his hips as they end;
    R, P (frames, nodes) changed in place and returned."""
    if drill_on_belt not in clip.post or 'drill' not in rig.index:
        return R, P
    di, pi = rig.index['drill'], rig.index['pelvis']
    rest = rig.rest_rot[pi]
    for k, body in enumerate(clip.frames):
        if 'drill' in body.props:
            continue
        R[k, di] = R[k, pi] @ rest.T @ rot_x(math.pi / 2)
        P[k, di] = P[k, pi] + R[k, pi] @ (rest.T @ np.array(HOLSTER_AT))
    return R, P


def on_holster(solver, man):
    """Man (changed) with his right hand round the drill's handle in its holster."""
    pos, rot = holster(solver, solver.pose(man))
    man.hand['r'] = hand_holding(pos, rot, DRILL_RIGHT)
    man.grip['r'] = DRILL_GRIP
    return man


def move_s(solver, a, b, least=DRAW_LEAST):
    """How long his right hand takes from where body a has it to where body b has it: its way at DRILL_SPEED, least s
    at least."""
    i = solver.rig.index['hand_r']
    pa, pb = solver.rig.solve(solver.pose(a))[1][i], solver.rig.solve(solver.pose(b))[1][i]
    return max(least, float(np.linalg.norm(pb - pa)) / DRILL_SPEED)


def clear_of_holster(solver, B):
    """His free right hand ahead of the drill hanging in its holster in each of Builder B's frames (changed): a hand
    swinging back as he walks or turns no further than HOLSTER_CLEAR_Z ahead of his hips' middle (his own frame),
    eased over HOLSTER_SOFT; frames where a hand holds the drill as they are (his hands at work are ahead of him), and
    his hand's ways to the holster and from it (B.drill_reach: _reach), the clamp eased out over HOLSTER_EASE frames
    before and after them."""
    reach = getattr(B, 'drill_reach', [])
    for k, b in enumerate(B.frames):
        h = b.hand['r']
        if 'drill' in b.held or h is None:
            continue
        near = min([HOLSTER_EASE] + [max(k0 - k, k - k1 + 1, 0) for k0, k1 in reach])
        if near <= 0:
            continue
        hips = b.ground + rot_y(b.yaw) @ (solver.rest_pelvis + b.hips)
        z = float((rot_y(b.yaw).T @ (h.pos - hips))[2])
        if z >= HOLSTER_CLEAR_Z + HOLSTER_SOFT:
            continue
        # (a soft floor: z kept above HOLSTER_CLEAR_Z, joining the hand's own way smoothly HOLSTER_SOFT above it)
        u = (z - HOLSTER_CLEAR_Z) / HOLSTER_SOFT
        lift = (HOLSTER_CLEAR_Z + HOLSTER_SOFT * math.exp(u - 1.0) - z) * near / HOLSTER_EASE
        shift = rot_y(b.yaw) @ np.array([0.0, 0.0, lift])
        b.hand['r'] = Limb(h.pos + shift, None if h.pole is None else h.pole + shift, h.orient, h.mid)


def _bowed(b, u):
    """(Builder.to's fn) his right hand's way bowed out ahead of him and to his right, clear of his thigh."""
    h = b.hand['r']
    if h is None:
        return b
    off = (forward(b.yaw) * DRILL_ARC[0] - left_of(b.yaw) * DRILL_ARC[1]) * math.sin(math.pi * u)
    b.hand['r'] = Limb(h.pos + off, None if h.pole is None else h.pole + off, h.orient, h.mid)
    return b


def drill_to(B, solver, target, least):
    """His right hand with the drill to where body target has it (least s at least: move_s), its way bowed out."""
    B.to(move_s(solver, B.cur, target, least), target, fn=_bowed)


def _reach(B, dur, at):
    """B.to(dur, at), its frames his hand's way to the holster or from it (B.drill_reach: clear_of_holster leaves
    them)."""
    k0 = len(B.frames)
    B.to(dur, at)
    B.drill_reach = getattr(B, 'drill_reach', []) + [(k0, len(B.frames))]


def _now(B, body):
    """The clip's last frame made body (the same instant: a thing taken in hand or let go)."""
    B.frames[-1] = B.cur = body


def draw_drill(B, solver):
    """His right hand to the drill in its holster, then the drill in his hand (it follows his hand from then on)."""
    at = on_holster(solver, B.cur.copy())
    _reach(B, move_s(solver, B.cur, at), at)
    held = B.cur.copy()
    held.held['drill'] = ('r', held_from_grip(DRILL_RIGHT))
    _now(B, held)


def stow_drill(B, solver, then, dur, rest):
    """The drill in his hand back in its holster as he goes to body then (dur s at least: move_s), let go there, his
    hand then back where then has it (rest s at least)."""
    at = on_holster(solver, then.copy())
    at.held['drill'] = ('r', held_from_grip(DRILL_RIGHT))
    B.to(move_s(solver, B.cur, at, dur), at, fn=_bowed)
    free = B.cur.copy()
    free.held.pop('drill', None)
    _now(B, free)
    _reach(B, move_s(solver, B.cur, then, rest), then)


def drill_pose(point, direction, buzz=None, out=0.0):
    """The drill's place and turn with its bit at point (backed off `out` metres) pointing along direction, its
    handle hanging below it (buzz: its turn as it runs, acts.buzz)."""
    z = unit(direction)
    y = unit(UP - z * float(np.dot(UP, z))) if abs(float(np.dot(UP, z))) < 0.9 else unit(np.cross(z, (1.0, 0, 0)))
    x = np.cross(y, z)
    rot = np.column_stack([x, y, z])
    if buzz is not None:
        rot = rot @ axis_angle((0, 0, 1), float(buzz[0]) * 0.6)
    return point - z * out - rot @ np.array(DRILL_BIT), rot


def steady_hand(solver, man, lo, hi, fastener, direction):
    """His left hand flat on the piece (its box lo, hi in the set's frame, its faces across the car) by a fastener his
    right hand drills along direction, man his body there: on its face nearer to him STEADY_UP above the fastener, or
    on its top above it when that is low under his shoulder (a crouching man at a low nose: on its face his wrist was
    bent back past its range); STEADY_APART to his left on the face where his right hand holds the drill there (a rear
    wing's, the drill upright: the two hands knotted on its handle); its fingers along the surface the way his arm
    comes to it from his shoulder (the wrist bent least). Always to the fastener's side, at the nose's, it went into
    the thigh of the new piece's man crouching there."""
    free = man.copy()
    free.hand['l'] = None
    _, P = solver.rig.solve(solver.pose(free))
    shoulder = P[solver.rig.index['upperarm_l']]
    near = lo if abs(float(man.ground[2] - lo[2])) < abs(float(man.ground[2] - hi[2])) else hi
    out = -1.0 if near is lo else 1.0
    if float(shoulder[1] - hi[1]) > STEADY_TOP_BELOW:
        into = -UP
        p = np.array([fastener[0], hi[1], near[2] - out * STEADY_TOP_IN])
    else:
        into = np.array([0.0, 0.0, -out])
        p = np.asarray(fastener) + UP * STEADY_UP
        p[2] = near[2]
    fist = hand_holding(*drill_pose(np.asarray(fastener), direction, out=0.05), DRILL_RIGHT).pos
    if np.linalg.norm(p - fist) < STEADY_CLEAR:
        into = np.array([0.0, 0.0, -out])
        p = np.asarray(fastener) + left_of(man.yaw) * STEADY_APART
        p[2] = near[2]
    p = np.clip(p, lo + STEADY_IN * (1 - np.abs(into)), hi - STEADY_IN * (1 - np.abs(into)))
    arm = p - shoulder
    along = arm - into * float(np.dot(arm, into))
    return hand_flat(p, unit(along) if np.linalg.norm(along) > 0.05 else -into, into)


def drill_at(man, point, direction, buzz=None, out=0.0, steady=None):
    """The drill in his right hand round its handle, its bit at point (backed off `out` metres) pointing along
    direction; his left hand at steady (steady_hand: on the piece by it), or free."""
    pos, rot = drill_pose(point, direction, buzz, out)
    man.props.pop('drill', None)
    man.held['drill'] = ('r', held_from_grip(DRILL_RIGHT))
    man.hand['r'] = hand_holding(pos, rot, DRILL_RIGHT)
    man.grip['r'] = DRILL_GRIP
    man.hand['l'] = steady
    man.grip['l'] = STEADY_GRIP
    man.look = point
    return man
