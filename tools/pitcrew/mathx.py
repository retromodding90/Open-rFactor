# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""Small 3D maths for the pit crew generator: vectors, 3x3 rotations and quaternions (x, y, z, w as glTF keeps them),
and the spans where a mask of frames holds.

Rotations are 3x3 numpy matrices acting on column vectors; quat_of(R) and rot_of(q) convert between the two.
"""
import math

import numpy as np


def unit(v):
    v = np.asarray(v, dtype=np.float64)
    n = np.linalg.norm(v)
    return v / n if n > 1e-12 else v * 0.0


def axis_angle(axis, angle):
    """The rotation of angle radians about axis (right hand)."""
    x, y, z = unit(axis)
    c, s = math.cos(angle), math.sin(angle)
    t = 1.0 - c
    return np.array([[t * x * x + c, t * x * y - s * z, t * x * z + s * y],
                     [t * x * y + s * z, t * y * y + c, t * y * z - s * x],
                     [t * x * z - s * y, t * y * z + s * x, t * z * z + c]])


def rot_x(a):
    return axis_angle((1, 0, 0), a)


def rot_y(a):
    return axis_angle((0, 1, 0), a)


def rot_z(a):
    return axis_angle((0, 0, 1), a)


def between(a, b):
    """The smallest rotation taking direction a onto direction b."""
    a, b = unit(a), unit(b)
    v = np.cross(a, b)
    c = float(np.dot(a, b))
    if np.linalg.norm(v) < 1e-9:
        if c > 0:
            return np.eye(3)
        side = unit(np.cross(a, (1, 0, 0) if abs(a[0]) < 0.9 else (0, 1, 0)))
        return axis_angle(side, math.pi)
    k = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
    return np.eye(3) + k + k @ k * (1.0 / (1.0 + c))


def frame(direction, up):
    """An orthonormal frame (columns: direction, side, up') with its first axis along direction and its third as near
    up as it can be."""
    d = unit(direction)
    side = unit(np.cross(up, d))
    if np.linalg.norm(side) < 1e-9:
        side = unit(np.cross((0, 0, 1) if abs(d[2]) < 0.9 else (1, 0, 0), d))
    return np.column_stack([d, side, np.cross(d, side)])


def quat_of(r):
    """The unit quaternion (x, y, z, w) of a rotation matrix."""
    m = r
    trace = m[0, 0] + m[1, 1] + m[2, 2]
    if trace > 0:
        s = math.sqrt(trace + 1.0) * 2
        q = [(m[2, 1] - m[1, 2]) / s, (m[0, 2] - m[2, 0]) / s, (m[1, 0] - m[0, 1]) / s, 0.25 * s]
    elif m[0, 0] > m[1, 1] and m[0, 0] > m[2, 2]:
        s = math.sqrt(1.0 + m[0, 0] - m[1, 1] - m[2, 2]) * 2
        q = [0.25 * s, (m[0, 1] + m[1, 0]) / s, (m[0, 2] + m[2, 0]) / s, (m[2, 1] - m[1, 2]) / s]
    elif m[1, 1] > m[2, 2]:
        s = math.sqrt(1.0 + m[1, 1] - m[0, 0] - m[2, 2]) * 2
        q = [(m[0, 1] + m[1, 0]) / s, 0.25 * s, (m[1, 2] + m[2, 1]) / s, (m[0, 2] - m[2, 0]) / s]
    else:
        s = math.sqrt(1.0 + m[2, 2] - m[0, 0] - m[1, 1]) * 2
        q = [(m[0, 2] + m[2, 0]) / s, (m[1, 2] + m[2, 1]) / s, 0.25 * s, (m[1, 0] - m[0, 1]) / s]
    q = np.array(q)
    return q / np.linalg.norm(q)


def rot_of(q):
    """The rotation matrix of a quaternion (x, y, z, w)."""
    x, y, z, w = unit(q)
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def slerp(a, b, t):
    """The rotation a fraction t of the way from rotation matrix a to rotation matrix b."""
    qa, qb = quat_of(a), quat_of(b)
    if np.dot(qa, qb) < 0:
        qb = -qb
    d = min(1.0, float(np.dot(qa, qb)))
    if d > 0.9995:
        q = qa + (qb - qa) * t
    else:
        ang = math.acos(d)
        q = (math.sin((1 - t) * ang) * qa + math.sin(t * ang) * qb) / math.sin(ang)
    return rot_of(q)


def lerp(a, b, t):
    return np.asarray(a, dtype=np.float64) * (1.0 - t) + np.asarray(b, dtype=np.float64) * t


def smooth(t):
    """Ease in and out over 0..1 (smoothstep)."""
    t = min(1.0, max(0.0, t))
    return t * t * (3.0 - 2.0 * t)


def yaw_of(direction):
    """The rotation about +Y that turns the rig's front (+Z) towards a horizontal direction."""
    d = unit((direction[0], 0.0, direction[2]))
    return rot_y(math.atan2(d[0], d[2]))


def wrap_angle(a):
    """The angle a (radians) brought within [-pi, pi)."""
    return (a + math.pi) % (2 * math.pi) - math.pi


def angle_lerp(a, b, u):
    """The angle a fraction u of the way from a to b, the shorter way round (radians)."""
    return a + wrap_angle(b - a) * u


def ease(u):
    """Minimum-jerk easing over 0..1 (no jolt at either end)."""
    u = min(1.0, max(0.0, u))
    return u * u * u * (10.0 + u * (-15.0 + 6.0 * u))


def window(u, a, b):
    """u's progress through the window a..b, eased (0 before, 1 after)."""
    if b <= a:
        return 1.0 if u >= b else 0.0
    return ease((u - a) / (b - a))


def forward(yaw):
    """The horizontal direction a man faces at yaw (radians about +Y from +Z)."""
    return np.array([math.sin(yaw), 0.0, math.cos(yaw)])


def left_of(yaw):
    """His left at yaw."""
    return np.array([math.cos(yaw), 0.0, -math.sin(yaw)])


def yaw_towards(d):
    """The yaw of a horizontal direction."""
    return math.atan2(d[0], d[2])


def runs(mask):
    """The spans [a, b) where mask holds."""
    out, a = [], None
    for i, m in enumerate(mask):
        if m and a is None:
            a = i
        elif not m and a is not None:
            out.append((a, i))
            a = None
    if a is not None:
        out.append((a, len(mask)))
    return out
