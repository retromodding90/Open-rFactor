# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""Secondary motion over a clip's frames: what a body does by itself because it has mass. The trunk is a damped spring
pulled by the pelvis's acceleration: it lags as the man starts (leaning back a moment against the push, then into
the run), overshoots as he stops (forward, then back upright), sways out of a sharp turn; the head lags the trunk a
little more and settles after it. Faded in and out over the clip's ends so that a step's first and last poses are its
own (the port blends one step into the next there).
"""
import math

import numpy as np

from mathx import rot_y, window
from mocap_retarget import smoothed
from motion import FPS

STRIDE_S = 1.6  # s: the pelvis's way smoothed over about this (its sway from one step to the next, left and right,
                # is the gait's own: the spring answers the man's starts, stops and turns, never each step)


def _pelvis(b):
    return b.ground + rot_y(b.yaw) @ b.hips


def apply(frames, loop=False, stiff=9.0, damp=0.55, gain=0.045, head=0.6):
    """The frames with their trunk's spring added in place (stiff: rad/s of the spring, damp its ratio, gain the lean
    a metre per second squared asks, head: the head's share of the lag)."""
    n = len(frames)
    if n < 4 or loop:
        return frames
    dt = 1.0 / FPS
    pos = smoothed(np.array([_pelvis(b) for b in frames]), STRIDE_S)
    vel = np.gradient(pos, dt, axis=0)
    acc = np.gradient(vel, dt, axis=0)
    x = np.zeros(2)
    v = np.zeros(2)
    T = (n - 1) * dt
    for i, b in enumerate(frames):
        yaw = b.yaw
        fwd = np.array([math.sin(yaw), 0.0, math.cos(yaw)])
        left = np.array([math.cos(yaw), 0.0, -math.sin(yaw)])
        a = np.array([float(np.dot(acc[i], fwd)), float(np.dot(acc[i], left))])
        target = -a * gain
        target = np.clip(target, -0.12, 0.12)
        f = -stiff * stiff * (x - target) - 2.0 * damp * stiff * v
        v = v + f * dt
        x = x + v * dt
        t = i * dt
        fade = window(t, 0.0, min(0.35, T * 0.3)) * (1.0 - window(t, T - min(0.35, T * 0.3), T))
        # the spring's own swing: the lean the push asks is the gait's (gait.py), only the lag and the overshoot here
        swing = (x - target) * fade
        b.lean += float(swing[0])
        b.side_lean += float(-swing[1]) * 0.6
        b.nod += float(-swing[0]) * head
    return frames
