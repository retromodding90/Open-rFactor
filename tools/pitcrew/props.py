# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""The things the men handle: their nodes in the skeleton, their own frames, where the hands hold them, and their
poses (a wheel on its hub or in the hands, the gun on the nut, a hose's points).

Each thing's own frame (prop_meshes.py builds its mesh in it):
  - gun: the wheel gun (assets: the Sketchfab "Impact Wrench"), its origin at its handle's middle, +Z its socket's
    axis, +Y up; gun_tip its socket's front face (on the nut), gun_socket the socket turning on its axis;
  - board: the GT pit board, its origin at the right hand's grip on its pole, +Y up the pole, its face +Z;
  - wheel: the car's wheel (drawn by the port: the car's own), its node at its centre, its axle the node's x;
  - lance: the air-jack lance, its origin at the right hand's grip on its T handle, +Z along its pipe to its tip
    (lance_tip, into the car's air valve), +Y up;
  - hose_00..hose_15: the fuel hose, hose_00 the nozzle (its origin at the nozzle's tip, +X along its body back to the
    hose), each next point along the hose to its fixed end on the fuel rig;
  - air_00..air_09: the air-jack's hose from the lance's back to the garage;
  - piece: a piece of the car carried by the damage crew (the port draws the car's own new piece there: its origin at
    the piece's middle, its axes the car's when it is on the car: +X the car's left, +Z its front);
  - cloth (right hand: a rag folded into a pad flat under the palm, its node at the middle of the pad's outer face,
    what the port lays on the real windscreen: crew.ini Glass=), spray (on the belt), wrench (right hand), visor (on
    the head): fixed to their bone.
The grips: where a hand holds a thing, as the hand's grip frame (body.py: x the fingers, y the palm's normal out of the
palm) in the thing's frame.
"""
import math

import numpy as np

from body import GRIP_ALONG, GRIP_PALM, PALM_CENTRE
from car import GT
from mathx import axis_angle, unit

UP = np.array([0.0, 1.0, 0.0])
FIST_AHEAD = 0.012   # m: a handle's axis ahead of the palm's middle along the fingers, in the closed fist's hollow (its
# fingers round it, the palm still on it: measured on the glove with hands.py)
GUN_TIP = (0.0006, 0.155, 0.2536)
GUN_SOCKET = (0.0006, 0.155, 0.205)
HOSE_POINTS = 16
AIR_POINTS = 24   # the air hose's points (a soft hose in the game, crew_rope.c: round enough)
LANCE_TIP = 0.62    # m: the lance's tip ahead of the grip
LANCE_BACK = 0.10   # m: its air hose's end behind the grip
NOZZLE_LEN = 0.34   # m: the fuel nozzle's body behind its tip
# the folded cloth under the right palm, the hand's fingers about straight on it (CLOTH_GRIP, body.py's grip): its
# outer face's middle CLOTH_FACE out of the grip frame's origin (the palm's skin there; the fingers' roots and the
# thumb reach 3.3 cm at that grip) and CLOTH_AHEAD along the fingers; the pad CLOTH_THICK thick, CLOTH_LONG along the
# fingers and CLOTH_WIDE across the palm (a rag folded three times)
CLOTH_GRIP = -0.10
CLOTH_FACE = 0.036
CLOTH_AHEAD = 0.015
CLOTH_THICK = 0.030
CLOTH_LONG, CLOTH_WIDE = 0.20, 0.13
WRENCH_TIP = 0.42   # m: the wrench's socket along its bar (+Z) from the grip
FUEL_HOSE_LEN = 3.6  # m: the fuel hose from the nozzle's back to the fuel rig's boom
AIR_HOSE_LEN = 7.5   # m: the air-jack's hose from the lance to the garage's air line
RIG_HOOK = (0.0, 1.08, 0.36)  # the fuel rig's hook (the nozzle's tip resting on it), in the rig's frame
RIG_BOOM = (0.0, 2.45, 1.10)  # the boom's end the hose hangs from


def grip(f, n, at):
    """A grip frame in a thing's frame: fingers along f, the palm's normal n, the fist's middle at 'at'."""
    f = unit(f)
    n = unit(np.asarray(n, dtype=np.float64) - f * float(np.dot(n, f)))
    return np.column_stack([f, n, np.cross(f, n)]), np.asarray(at, dtype=np.float64)


def round_grip(f, n, axis_at, r, side):
    """The grip frame of hand side closed round a handle (fingers along f, the palm's normal n): the palm's middle
    (body.py PALM_CENTRE) on the handle, whose axis passes at axis_at, r out of the palm (the handle's half thickness
    towards the palm) and FIST_AHEAD ahead of the palm's middle, in the fist's hollow. Its fist's middle where hand_on
    puts it: the grip frame's origin."""
    rot, _ = grip(f, n, (0.0, 0.0, 0.0))
    return rot, palm_fist(rot, np.asarray(axis_at, dtype=np.float64) - rot[:, 1] * r - rot[:, 0] * FIST_AHEAD, side)


def flat_grip(f, n, point, side):
    """The grip frame of hand side lying on a face (fingers along f, the palm's normal n into the face): the palm's
    middle on point, its fist's middle where hand_on puts it."""
    rot, _ = grip(f, n, (0.0, 0.0, 0.0))
    return rot, palm_fist(rot, np.asarray(point, dtype=np.float64), side)


def palm_fist(rot, palm, side):
    """Where a grip frame's origin (the fist's middle: hand_on) is when the palm's middle is at palm (rot: the grip
    frame's axes, the across towards the right hand's index its third)."""
    return palm + rot @ _palm_to_fist(side)


def fist_palm(rot, fist, side):
    """Where the palm's middle is for a grip frame (rot) whose origin, the fist's middle, is at fist."""
    return fist - rot @ _palm_to_fist(side)


def _palm_to_fist(side):
    """From the palm's middle to the fist's middle in the grip frame of hand side."""
    a, b, c = PALM_CENTRE
    return np.array([GRIP_ALONG - a, GRIP_PALM - b, -c if side == 'r' else c])


def box_half_towards(half, n, rot=None):
    """A box's half thickness towards a direction n across its long axis (its half sizes along its own axes, rot
    them in the thing's frame)."""
    axes = np.eye(3) if rot is None else np.asarray(rot, dtype=np.float64)
    k = int(np.argmax(half))
    return sum(abs(float(np.dot(n, axes[:, j]))) * half[j] for j in range(3) if j != k)


# the shapes the hands hold the things by (hands.py: each in its thing's frame; a box: its centre, half sizes and
# axes; a pole: its ends and radius), measured on their meshes (prop_meshes.py; the gun's: its model)
GUN_RAKE = unit((0.0, 0.97, 0.25))   # the gun's handle leans back (its bottom behind its top)
GUN_HANDLE = ('box', (0.0, 0.015, 0.0), (0.0205, 0.065, 0.024),
              np.column_stack([(1.0, 0.0, 0.0), GUN_RAKE, np.cross((1.0, 0.0, 0.0), GUN_RAKE)]))
GUN_TRIGGER = ('box', (0.0, 0.05, 0.042), (0.008, 0.012, 0.018))
GUN_MOTOR = ('box', (0.0, 0.145, 0.015), (0.056, 0.066, 0.107))
GUN_LEFT_KNUCKLES = 0.03   # m: his left palm's middle this far under the motor's top (its knuckles over its edge)
# the drill (prop_meshes.py draws these): its body high enough above its battery for a gloved hand's four fingers
# round its handle between them, its trigger at the handle's top front, under the body
DRILL_BODY = ('box', (0.0, 0.087, 0.06), (0.03, 0.035, 0.085))
DRILL_BATTERY = ('box', (0.0, -0.075, 0.01), (0.035, 0.022, 0.05))
DRILL_HANDLE = ('box', (0.0, -0.0005, 0.0), (0.02, 0.0525, 0.018))   # between the battery and the body
DRILL_TRIGGER = ('box', (0.0, 0.040, 0.0225), (0.005, 0.009, 0.0045))
DRILL_BIT = (0.0, 0.087, 0.19)   # the drill's bit's end (its chuck's axis ahead of its body)
DRILL_HAND_LOW = 0.004   # m: the right hand's palm this far below the handle's middle (its index on the trigger)
LANCE_T = ('pole', (-0.07, 0.0, 0.0), (0.07, 0.0, 0.0), 0.016)
LANCE_PIPE = ('pole', (0.0, 0.0, -LANCE_BACK), (0.0, 0.0, LANCE_TIP - 0.07), 0.014)
NOZZLE_HANDLE = ('box', (0.20, 0.075, 0.0), (0.08, 0.012, 0.014))
NOZZLE_UNDER = ('box', (0.10, -0.06, 0.0), (0.035, 0.014, 0.014))
NOZZLE_BODY = ('pole', (0.0, 0.0, 0.0), (NOZZLE_LEN, 0.0, 0.0), 0.04)
BOARD_POLE = ('pole', (0.0, -0.25, 0.0), (0.0, 1.48, 0.0), 0.016)
BOARD_PANEL = ('box', (0.0, 1.66, 0.0), (0.30, 0.21, 0.008))

# what each hand holds each tool by (hands.py: its kind, then its shape, the first part where the hand is)
CONTACTS = {
    ('gun', 'r'): ('handle', [GUN_HANDLE, GUN_TRIGGER, GUN_MOTOR]),
    ('gun', 'l'): ('face', [GUN_MOTOR, GUN_HANDLE]),
    ('drill', 'r'): ('handle', [DRILL_HANDLE, DRILL_TRIGGER, DRILL_BODY, DRILL_BATTERY]),
    ('lance', 'r'): ('handle', [LANCE_T, LANCE_PIPE]),
    ('lance', 'l'): ('pole', [LANCE_PIPE, LANCE_T]),
    ('hose_00', 'r'): ('handle', [NOZZLE_HANDLE, NOZZLE_BODY]),
    ('hose_00', 'l'): ('handle', [NOZZLE_UNDER, NOZZLE_BODY]),
    ('board', 'r'): ('pole', [BOARD_POLE, BOARD_PANEL]),
    ('board', 'l'): ('pole', [BOARD_POLE, BOARD_PANEL]),
}
# the things with a trigger under the index: (thing, hand): its part's number in CONTACTS's shape
TRIGGERS = {('gun', 'r'): 1, ('drill', 'r'): 1}


def contact(thing, s, piece_half=None):
    """What hand s holds a thing by (CONTACTS; a piece: its box, half its sizes piece_half; a wheel: its tyre), None
    for a thing held by no shape."""
    if thing == 'piece':
        return None if piece_half is None else ('face', [('box', (0.0, 0.0, 0.0), tuple(piece_half))])
    if thing == 'wheel':
        return 'tyre', [('tyre', GT.tyre_r, GT.tyre_hw)]
    return CONTACTS.get((thing, s))


# the right hand round the gun's handle (palm on its right side, fingers round its front, the index on its trigger,
# thumb up), the left hand flat on the gun's motor, fingers forward
GUN_RIGHT = round_grip(np.cross((1.0, 0.0, 0.0), GUN_RAKE), (1.0, 0.0, 0.0), GUN_HANDLE[1],
                       box_half_towards(GUN_HANDLE[2], (1.0, 0.0, 0.0), GUN_HANDLE[3]), 'r')
# (his left palm on the motor's left side, his fingers up over its top: the gun in both his hands; before (the
# coordinator's review of 14 December 2026) flat on its top, his fingers past the socket into the air)
GUN_LEFT_SIDE = flat_grip(unit((0.0, 1.0, 0.25)), (-1.0, 0.0, 0.0),
                          (GUN_MOTOR[2][0], GUN_MOTOR[1][1] + GUN_MOTOR[2][1] - GUN_LEFT_KNUCKLES, 0.03), 'l')
GUN_LEFT_SIDE_GRIP = 0.35   # his fingers curled over the motor's top edge
# the drill: the right hand round its handle as the gun's (the index on its trigger); his left steadies the piece
# beside it (gt_drill.py steady_hand)
DRILL_RIGHT = round_grip((0.0, 0.0, 1.0), (1.0, 0.0, 0.0), np.array(DRILL_HANDLE[1]) - (0.0, DRILL_HAND_LOW, 0.0),
                         DRILL_HANDLE[2][0], 'r')
# the lance: the right hand round its T handle (across), the left round its pipe, from above
LANCE_RIGHT = round_grip((0.0, -1.0, 0.0), (0.0, 0.0, -1.0), (0.0, 0.0, 0.0), LANCE_T[3], 'r')
LANCE_LEFT = round_grip((-1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 0.32), LANCE_PIPE[3], 'l')
# the nozzle: the right hand round its top handle from his right (its fingers towards his left), the left under its
# body from his left (its fingers towards his right): each wrist on its own side, never his arms crossed
NOZZLE_RIGHT = round_grip((0.0, 0.0, 1.0), (0.0, -1.0, 0.0), NOZZLE_HANDLE[1], NOZZLE_HANDLE[2][1], 'r')
NOZZLE_LEFT = round_grip((0.0, 0.0, -1.0), (0.0, 1.0, 0.0), NOZZLE_UNDER[1], NOZZLE_UNDER[2][1], 'l')
# the piece carried: a hand under each end, the palm up (in the piece's frame, at an end x = +-hw)
PIECE_UNDER_L = grip((-1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 0.0))
PIECE_UNDER_R = grip((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 0.0))

# the things fixed in a hand, as their frame in the hand's grip frame (rotation: its axes as columns, position): the
# cloth flat under the palm (its frame the grip frame's: +Y out of the palm, through the pad to its outer face), the
# wrench's bar out of the thumb's side
CLOTH_IN_GRIP = (np.eye(3), np.array([CLOTH_AHEAD, CLOTH_FACE, 0.0]))
WRENCH_IN_GRIP = (np.column_stack([(1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0)]), np.zeros(3))


def hose_names():
    return ['hose_%02d' % k for k in range(HOSE_POINTS)]


def air_names():
    return ['air_%02d' % k for k in range(AIR_POINTS)]


def free_nodes():
    """The free nodes (name, parent, translation, rotation, free): every pose places them."""
    out = [('gun', 'Root', (0, 0, 0), None, True), ('gun_tip', 'gun', GUN_TIP, None, False),
           ('gun_socket', 'gun', GUN_SOCKET, None, False),
           ('board', 'Root', (0, 0, 0), None, True), ('wheel', 'Root', (0, 0, 0), None, True),
           ('lance', 'Root', (0, 0, 0), None, True), ('lance_tip', 'lance', (0, 0, LANCE_TIP), None, False),
           ('piece', 'Root', (0, 0, 0), None, True), ('fuel_rig', 'Root', (0, 0, 0), None, True),
           ('drill', 'Root', (0, 0, 0), None, True)]
    # the hoses' chains, straight along +X at rest (their meshes' bind pose: prop_meshes.py tube)
    parent, seg = 'Root', FUEL_HOSE_LEN / (HOSE_POINTS - 2)
    for k, name in enumerate(hose_names()):
        out.append((name, parent, (0, 0, 0) if k == 0 else (NOZZLE_LEN if k == 1 else seg, 0, 0), None, True))
        parent = name
    parent, seg = 'Root', AIR_HOSE_LEN / (AIR_POINTS - 1)
    for k, name in enumerate(air_names()):
        out.append((name, parent, (0, 0, 0) if k == 0 else (seg, 0, 0), None, True))
        parent = name
    return out


def fixed_nodes(solver):
    """The things fixed to a bone (name, parent, translation, rotation, free), their places from the rest pose's grip
    frames (the hands') and the bones' own frames (the belt, the head)."""
    rig = solver.rig
    out = []
    for name, side, (r_in, p_in) in (('cloth', 'r', CLOTH_IN_GRIP), ('wrench', 'r', WRENCH_IN_GRIP)):
        i = rig.index['hand_' + side]
        f0, n0, _lat = solver.hand_rest[side]
        g_r = np.column_stack([f0, n0, np.cross(f0, n0)])
        g_o = rig.rest_pos[i] + f0 * 0.085 + n0 * 0.03
        w_r = g_r @ r_in
        w_p = g_o + g_r @ p_in
        h_r = rig.rest_rot[i]
        out.append((name, 'hand_' + side, h_r.T @ (w_p - rig.rest_pos[i]), h_r.T @ w_r, False))
    # the spray bottle on the belt at the right hip, upright; the visor before the face
    for name, bone, world_off in (('spray', 'pelvis', (-0.17, 0.0, 0.02)), ('visor', 'head', (0.0, 0.06, 0.115))):
        i = rig.index[bone]
        w_p = rig.rest_pos[i] + np.asarray(world_off, dtype=np.float64)
        h_r = rig.rest_rot[i]
        out.append((name, bone, h_r.T @ (w_p - rig.rest_pos[i]), h_r.T, False))
    return out


def wheel_rot(w, rim, spin=0.0, up=None):
    """The wheel node's rotation for wheel w with its rim facing 'rim', turned by spin about its axle. On its hub (rim
    outwards, spin 0) the rotation is the identity: its x is +X whatever the side (the right wheels' rims face -X)."""
    s = 1.0 if w[1] == 'L' else -1.0
    x = unit(np.asarray(rim, dtype=np.float64)) * s
    ref = UP if up is None else np.asarray(up, dtype=np.float64)
    if abs(float(np.dot(ref, x))) > 0.95:
        ref = np.array([0.0, 0.0, 1.0]) if abs(x[2]) < 0.9 else np.array([1.0, 0.0, 0.0])
    y = unit(ref - x * float(np.dot(ref, x)))
    z = np.cross(x, y)
    return np.column_stack([x, y, z]) @ axis_angle((1, 0, 0), spin)


def gun_at_nut(nut, axis_in, roll=0.0):
    """The gun placed with its socket's face on the nut, its socket's axis along axis_in (into the hub), its handle
    hanging (rolled by roll about the axis): (position, rotation)."""
    z = unit(axis_in)
    y = unit(UP - z * float(np.dot(UP, z)))
    y = axis_angle(z, roll) @ y
    x = np.cross(y, z)
    r = np.column_stack([x, y, z])
    return nut - r @ np.array(GUN_TIP), r


def yaw_rot(yaw):
    c, s = math.cos(yaw), math.sin(yaw)
    return np.array([[c, 0.0, s], [0.0, 1.0, 0.0], [-s, 0.0, c]])


def chain(start_pos, start_dir, end_pos, end_dir, length, n, floor=0.02):
    """A hose's points from start (leaving along start_dir) to end (arriving along -end_dir... leaving the end along
    end_dir), a cubic sagging until its length is the hose's (or it lies on the ground), equally spaced, kept above the
    floor: n (position, rotation) pairs, each node's x along the hose towards the end."""
    a = np.asarray(start_pos, dtype=np.float64)
    b = np.asarray(end_pos, dtype=np.float64)
    ta = unit(start_dir)
    tb = -unit(end_dir)
    span = float(np.linalg.norm(b - a))
    best = None
    for sag in np.linspace(0.0, 3.0, 61):
        k = 0.35 * span + 0.2
        p1 = a + ta * k - UP * sag * 0.5
        p2 = b - tb * k - UP * sag * 0.5
        pts = _bezier(a, p1, p2, b, 72)
        pts[:, 1] = np.maximum(pts[:, 1], floor)
        best = pts
        if float(np.sum(np.linalg.norm(np.diff(pts, axis=0), axis=1))) >= length:
            break
    pts = _resample(best, n)
    out = []
    for k in range(n):
        d = unit(pts[min(k + 1, n - 1)] - pts[max(k - 1, 0)])
        y = unit(UP - d * float(np.dot(UP, d)))
        if np.linalg.norm(y) < 1e-6:
            y = np.array([0.0, 0.0, 1.0])
        out.append((pts[k], np.column_stack([d, y, np.cross(d, y)])))
    return out


def _bezier(a, b, c, d, n):
    t = np.linspace(0.0, 1.0, n)[:, None]
    return ((1 - t) ** 3) * a + 3 * ((1 - t) ** 2) * t * b + 3 * (1 - t) * t * t * c + t ** 3 * d


def _resample(pts, n):
    seg = np.linalg.norm(np.diff(pts, axis=0), axis=1)
    cum = np.concatenate([[0.0], np.cumsum(seg)])
    want = np.linspace(0.0, cum[-1], n)
    out = []
    for s in want:
        i = min(int(np.searchsorted(cum, s, side='right')) - 1, len(pts) - 2)
        u = (s - cum[i]) / max(seg[i], 1e-12)
        out.append(pts[i] * (1 - u) + pts[i + 1] * u)
    return np.array(out)
