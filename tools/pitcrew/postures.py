# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""Whole-body postures as Body instants: standing, crouching (both feet flat, knees apart), kneeling on one knee, each
placed at a ground point and a facing. Hands are left free (hanging) unless a posture places them; the roles add the
hands' work.

A man's own frame: x his left, y up, z forward (body.py). at(body, v) is a point of his frame in the stall's.
"""
import math

import numpy as np

from body import Body, Limb
from mathx import rot_y

UP = np.array([0.0, 1.0, 0.0])


CROUCH_TILT = 0.25           # radians: a deep crouch's pelvis tipped forward
CROUCH_TILT_TO_BACK = 0.30   # radians: the rest of his chest's lean, by his back


def at(ground, yaw, v):
    """A point given in a man's own frame (x his left, y up, z forward) in the stall's frame."""
    return np.asarray(ground, dtype=np.float64) + rot_y(yaw) @ np.asarray(v, dtype=np.float64)


def dir_at(yaw, v):
    return rot_y(yaw) @ np.asarray(v, dtype=np.float64)


def _foot(ground, yaw, x, z, toe_out, drop):
    side = 1.0 if x > 0 else -1.0
    f = dir_at(yaw + side * toe_out, (0.0, 0.0, 1.0))
    return Limb(at(ground, yaw, (x, drop, z)), orient=(f, UP))


def stand(solver, ground, yaw, width=0.12, toe_out=0.14, stagger=0.0, weight=0.0):
    """Standing, feet width apart (stagger: the left foot that much ahead), his weight shifted to his left by weight
    (metres of hip sway)."""
    b = Body()
    b.ground = np.array([ground[0], 0.0, ground[2]])
    b.yaw = yaw
    d = solver.foot_drop
    b.foot['l'] = _foot(b.ground, yaw, width, -0.02 + stagger * 0.5, toe_out, d)
    b.foot['r'] = _foot(b.ground, yaw, -width, -0.02 - stagger * 0.5, toe_out, d)
    b.hips = np.array([weight, -0.01, 0.0])
    b.hips_roll = -weight * 1.2
    return b


def crouch(solver, ground, yaw, depth=1.0, width=0.2, toe_out=0.35, stagger=0.0, lean=0.35):
    """Crouching on both flat feet, knees apart, his chest leaning forward: depth 1 a deep crouch (his hips about knee
    high), 0.5 half way."""
    b = stand(solver, ground, yaw, width=width, toe_out=toe_out, stagger=stagger)
    b.hips = np.array([0.0, -0.52 * depth, -0.12 * depth])
    # (his chest forward mostly by his back: the pelvis tipped forward little, his hips within their flexion: a deep
    # crouch's thighs are already past level)
    b.hips_tilt = CROUCH_TILT * depth
    b.lean = (lean + CROUCH_TILT_TO_BACK) * depth
    for s, x in (('l', 1.0), ('r', -1.0)):
        b.foot[s].pole = at(b.ground, yaw, (x * 0.6, 0.6, 1.0))
    return b


def kneel(solver, ground, yaw, knee='r', width=0.13, front=0.38, lean=0.25, toes_tucked=True, front_side=0.15,
          front_toe_out=0.15):
    """On one knee (knee: the leg whose knee is down), the other foot flat in front (front metres ahead, front_side out
    to its side, its toes turned out by front_toe_out radians, its knee over them), his chest upright or leaning a
    little."""
    b = Body()
    b.ground = np.array([ground[0], 0.0, ground[2]])
    b.yaw = yaw
    d = solver.foot_drop
    sk = 1.0 if knee == 'l' else -1.0
    so = -sk
    knee_y = 0.095  # the knee joint above the ground with the kneecap (the suit) on it
    knee_p = at(b.ground, yaw, (sk * width, knee_y, -0.08))
    # the shin along the ground behind the knee, the foot on its ball (toes tucked) or flat on its top
    if toes_tucked:
        ankle_y = 0.11
        f_toe = dir_at(yaw, (0.0, -0.72, -0.69))
        f_up = dir_at(yaw, (0.0, -0.69, 0.72))
    else:
        ankle_y = 0.07
        f_toe = dir_at(yaw, (0.0, -0.25, -0.97))
        f_up = dir_at(yaw, (0.0, -0.97, 0.25))
    back = math.sqrt(max(0.0, solver.calf ** 2 - (ankle_y - knee_y) ** 2))
    ankle = at(b.ground, yaw, (sk * width, ankle_y, -0.08 - back))
    b.foot[knee] = Limb(ankle, mid=knee_p, orient=(f_toe, f_up), pole=at(b.ground, yaw, (sk * width, 0.3, 1.0)))
    other = 'l' if knee == 'r' else 'r'
    b.foot[other] = Limb(at(b.ground, yaw, (so * front_side, d, front)),
                         orient=(dir_at(yaw + so * front_toe_out, (0.0, 0.0, 1.0)), UP),
                         pole=at(b.ground, yaw, (so * (front_side + 1.5 * math.tan(front_toe_out)), 0.8, 1.5)))
    b.hips = np.array([0.0, 0.0, -0.06])
    b.hips_tilt = 0.08
    b.lean = lean
    return b


def facing(from_pt, to_pt):
    d = np.asarray(to_pt, dtype=np.float64) - np.asarray(from_pt, dtype=np.float64)
    return math.atan2(d[0], d[2])
