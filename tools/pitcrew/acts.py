# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""Small motions laid over a posture: breathing, weight shifts, glances, the gun's buzz, the hand signals. Each is a
function of time that changes a Body in place; the periodic ones repeat exactly over a loop's length (their
frequencies whole numbers of cycles over it), so a looping step never jumps.
"""
import math

import numpy as np

from body import Limb
from mathx import unit

UP = np.array([0.0, 1.0, 0.0])
BUZZ_M = 0.002  # m: the wheel gun's tremble in his hands


def cycles(period, loop):
    """A frequency near 1/period that fits a whole number of cycles in loop seconds (None: no loop)."""
    if not loop:
        return 1.0 / period
    k = max(1, int(round(loop / period)))
    return k / loop


def breathe(b, t, loop=None, amount=1.0):
    f = cycles(3.6, loop)
    a = math.sin(2 * math.pi * f * t)
    b.lean += 0.012 * a * amount
    b.nod -= 0.01 * a * amount
    return b


def sway(b, t, loop=None, amount=1.0, period=6.0, phase=0.0):
    """His weight from one foot to the other (his hips sideways and rolled)."""
    f = cycles(period, loop)
    a = math.sin(2 * math.pi * f * t + phase)
    b.hips = b.hips + np.array([0.025 * a * amount, -0.004 * abs(a) * amount, 0.0])
    b.hips_roll += -0.03 * a * amount
    b.side_lean += 0.02 * a * amount
    return b


def glance(b, t, points, loop, hold=0.6):
    """His look going from one point to the next of points (one stretch each, held a while), back to the first."""
    n = len(points)
    if n == 0:
        return b
    span = loop / n
    k = int(t // span) % n
    u = (t - k * span) / span
    a, c = np.asarray(points[k]), np.asarray(points[(k + 1) % n])
    w = 0.0 if u < hold else 0.5 - 0.5 * math.cos(math.pi * (u - hold) / (1 - hold))
    b.look = a * (1 - w) + c * w
    return b


def bounce(b, t, loop=None, amount=1.0, period=0.9):
    """Ready on his toes: a small spring in the knees."""
    f = cycles(period, loop)
    b.hips = b.hips + np.array([0.0, -0.02 * amount * (0.5 - 0.5 * math.cos(2 * math.pi * f * t)), 0.0])
    return b


def buzz(t, amount=1.0):
    """The wheel gun's shake while it runs (a small fast tremble, metres): its hammer's blows are faster than the
    clips' frames, so the tremble is given at frequencies the frames carry (below half their rate), 2 mm."""
    return np.array([math.sin(t * 2 * math.pi * 13.0), math.sin(t * 2 * math.pi * 14.2 + 1.0),
                     math.sin(t * 2 * math.pi * 11.6 + 2.0)]) * BUZZ_M * amount


def raised_hand(b, s, shoulder_pt, kind, u, yaw_fwd, left_dir):
    """A hand signal of hand s rising over u (0 down .. 1 up): 'fist' (a fist straight up), 'open' (an open hand up,
    palm forward), 'thumb' (a thumb up at shoulder height), 'point' (an arm pointing forward and up)."""
    side = 1.0 if s == 'l' else -1.0
    if kind == 'fist':
        pos = shoulder_pt + UP * 0.48 + left_dir * side * 0.06 + yaw_fwd * 0.05
        orient = (UP, -left_dir * side)
        grip = 1.0
    elif kind == 'open':
        pos = shoulder_pt + UP * 0.45 + left_dir * side * 0.12 + yaw_fwd * 0.12
        orient = (UP, yaw_fwd)
        grip = 0.05
    elif kind == 'thumb':
        pos = shoulder_pt + UP * 0.05 + yaw_fwd * 0.42 + left_dir * side * 0.05
        orient = (yaw_fwd, -left_dir * side)
        grip = 1.0
    else:
        pos = shoulder_pt + UP * 0.28 + yaw_fwd * 0.45 + left_dir * side * 0.1
        orient = (unit(yaw_fwd + UP * 0.5), -UP)
        grip = 0.75
    cur = b.hand[s]
    lim = Limb(pos, pole=shoulder_pt + left_dir * side * 0.6 - yaw_fwd * 0.3, orient=orient)
    if cur is not None and u < 1.0:
        from motion import blend_limb
        lim = blend_limb(cur, lim, u)
    b.hand[s] = lim
    b.grip[s] = b.grip[s] * (1 - u) + grip * u
    # (a hand raised to a signal, on its way up or down: his eyes stay on his work, never on it: gaze.py)
    b.signal = s if u > 0.0 else None
    return b
