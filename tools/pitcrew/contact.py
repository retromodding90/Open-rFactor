# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""A hand on a wheel: its fingers on the rubber, never into it. After the solve, a finger whose joints or tip would be
inside the wheel a man handles (a cylinder of the tyre's size, its tread's shoulders rounded) is straightened towards
its rest as far as it needs, eased over the frames round it (a hand flat on a tyre, its fingers along it, gripping
its shoulder where they can). The wheel is the clip's own wheel node: the one in his hands or by him."""
import math

import numpy as np

from car import GT
from mathx import axis_angle, slerp

FINGERS = ('thumb', 'index', 'middle', 'ring', 'pinky')
FINGER_R = 0.010   # m: a gloved finger's half thickness
# m: each finger's tip beyond its last joint, less FINGER_R (measured on the mechanic's gloves)
TIP_M = {'thumb': 0.027, 'index': 0.021, 'middle': 0.023, 'ring': 0.024, 'pinky': 0.018}
NEAR = 0.15        # m: a hand nearer the wheel than this has its fingers checked
EDGE = 0.035       # m: the radius of the tread's rounded shoulders
TOUCH = 0.002      # m: a finger this far into the rubber touches it
SEARCH = 7         # halvings of the search for how far a finger is straightened
EASE_FRAMES = 4    # frames: a straightening eased in and out over this many on either side
LIFT_MAX = 0.9     # radians: a straight finger still in the wheel turned out about its knuckle this much at most


def wheel_depth(pts, pos, rot):
    """How deep points are inside a wheel at pos (its axle rot's first column): > 0 inside, < 0 outside."""
    loc = (np.asarray(pts) - pos) @ rot
    ax = np.abs(loc[:, 0])
    rad = np.hypot(loc[:, 1], loc[:, 2])
    flat = np.minimum(GT.tyre_hw - ax, GT.tyre_r - rad)
    corner = (ax > GT.tyre_hw - EDGE) & (rad > GT.tyre_r - EDGE)
    round_ = EDGE - np.hypot(ax - (GT.tyre_hw - EDGE), rad - (GT.tyre_r - EDGE))
    return np.where(corner, round_, flat)


class Hands:
    """The rig's finger chains (three joints each, from the knuckle out) and their bones' lengths."""

    def __init__(self, rig):
        self.rig = rig
        self.chains = {s: [[rig.index['%s_%02d_%s' % (f, k, s)] for k in (1, 2, 3)] for f in FINGERS] for s in 'lr'}
        self.hand = {s: rig.index['hand_' + s] for s in 'lr'}
        self.tip = {s: [TIP_M[f] for f in FINGERS] for s in 'lr'}

    def points(self, rot, pos, chain, tip):
        """A finger's points (rot, pos: its joints' world rotations and places by node): its joints, the middles
        between them, its tip."""
        a, b, c = (pos[i] for i in chain)
        end = c + rot[chain[2]] @ np.array([0.0, tip, 0.0])
        return np.array([a, (a + b) * 0.5, b, (b + c) * 0.5, c, (c + end) * 0.5, end])

    def bent(self, R, P, chain, t, lift=None):
        """The finger's joints' world rotations and places (by node) with its bend undone t of the way (towards its
        rest): each joint's turn on its parent eased towards its rest one; lift (axis, angle): the whole finger then
        turned about its knuckle (out of what it lies on)."""
        rig = self.rig
        rot, pos = {}, {}
        for i in chain:
            p = rig.parent[i]
            pr, pp = rot.get(p, R[p]), pos.get(p, P[p])
            local = slerp(R[p].T @ R[i], rig.rest_r[i], t)
            rot[i] = pr @ local
            if i == chain[0] and lift is not None and lift[1] > 0.0:
                rot[i] = axis_angle(lift[0], lift[1]) @ rot[i]
            pos[i] = pp + pr @ rig.rest_t[i]
        return rot, pos

    def depth(self, rot, pos, chain, tip, wheel):
        return float(np.max(wheel_depth(self.points(rot, pos, chain, tip), *wheel))) + FINGER_R

    def deepest(self, rot, pos, chain, tip, wheel):
        pts = self.points(rot, pos, chain, tip)
        return pts[int(np.argmax(wheel_depth(pts, *wheel)))]


def outward(p, wheel):
    """The way out of a wheel at point p (its depth's falling slope)."""
    h = 1e-3
    g = np.array([wheel_depth(np.array([p + e * h, p - e * h]), *wheel) @ np.array([1.0, -1.0])
                  for e in np.eye(3)])
    n = float(np.linalg.norm(g))
    return -g / n if n > 1e-9 else np.array([0.0, 1.0, 0.0])


def _straighten(hands, R, P, s, k, wheel):
    """How finger k of hand s is brought out of the wheel: (t, lift). t how far it is straightened (0 none, up to 1:
    its rest); lift (axis, angle) its turn about its knuckle out of the wheel when straight is not enough (None)."""
    chain, tip = hands.chains[s][k], hands.tip[s][k]

    def inside(t, lift=None):
        return hands.depth(*hands.bent(R, P, chain, t, lift), chain, tip, wheel) > TOUCH
    if not inside(0.0):
        return 0.0, None
    if not inside(1.0):
        lo, hi = 0.0, 1.0
        for _ in range(SEARCH):
            mid = (lo + hi) * 0.5
            lo, hi = (mid, hi) if inside(mid) else (lo, mid)
        return hi, None
    # (straight and still in it: turned about its knuckle, its tip towards the way out)
    rot, pos = hands.bent(R, P, chain, 1.0)
    along = rot[chain[0]] @ np.array([0.0, 1.0, 0.0])
    axis = np.cross(along, outward(hands.deepest(rot, pos, chain, tip, wheel), wheel))
    if float(np.linalg.norm(axis)) < 1e-6:
        return 1.0, None
    axis = axis / float(np.linalg.norm(axis))
    if inside(1.0, (axis, LIFT_MAX)):
        return 1.0, (axis, LIFT_MAX)
    lo, hi = 0.0, LIFT_MAX
    for _ in range(SEARCH):
        mid = (lo + hi) * 0.5
        lo, hi = (mid, hi) if inside(1.0, (axis, mid)) else (lo, mid)
    return 1.0, (axis, hi)


def fingers_out(rig, R, P, wheels, hands=None):
    """A solved clip's world rotations R and places P (frames, nodes) with each finger out of the wheel of its frame
    (wheels: (pos, rot) or None a frame), straightened (and turned out) as far as it needs, eased over EASE_FRAMES on
    either side."""
    hands = hands or Hands(rig)
    n = len(R)
    need = np.zeros((n, 2, len(FINGERS)))
    lift = np.zeros((n, 2, len(FINGERS)))
    axes = {}
    for f, wheel in enumerate(wheels):
        if wheel is None:
            continue
        for j, s in enumerate('lr'):
            if float(wheel_depth(P[f][hands.hand[s]][None], *wheel)[0]) < -NEAR:
                continue
            for k in range(len(FINGERS)):
                t, up = _straighten(hands, R[f], P[f], s, k, wheel)
                need[f, j, k] = t
                if up is not None:
                    axes[f, j, k], lift[f, j, k] = up
    if not need.any():
        return R, P
    R, P = R.copy(), P.copy()
    for f in range(n):
        lo, hi = max(0, f - EASE_FRAMES), min(n, f + EASE_FRAMES + 1)
        for j, s in enumerate('lr'):
            for k in range(len(FINGERS)):
                w = [0.5 * (1.0 + math.cos(math.pi * abs(f - g) / (EASE_FRAMES + 1))) for g in range(lo, hi)]
                t = max(need[g, j, k] * w[g - lo] for g in range(lo, hi))
                if t <= 0.0:
                    continue
                g_up = max(range(lo, hi), key=lambda g: lift[g, j, k] * w[g - lo])
                up = (axes[g_up, j, k], lift[g_up, j, k] * w[g_up - lo]) if lift[g_up, j, k] > 0.0 else None
                r, p = hands.bent(R[f], P[f], hands.chains[s][k], t, up)
                for i in r:
                    R[f][i], P[f][i] = r[i], p[i]
    return R, P
