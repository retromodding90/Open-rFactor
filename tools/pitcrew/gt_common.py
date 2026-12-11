# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""What the GT set's roles share: a role's story (its clips made one after the other, each from where the last left
the man, filed under the port's steps), the things the men handle (a wheel, the gun, a tool) and the moments the port
reads from the clips (crew.ini Carry=, Appear=, ReleaseAt=, UnplugAt=: clip@time).
"""
import copy
import math

import numpy as np

import acts
import mocap_walk
import mocap_work
import secondary
from body import hand_flat, held_from_grip
from car import GT
from mathx import axis_angle, ease, unit
from motion import FPS, Builder
from postures import dir_at, stand
from props import GUN_LEFT_TOP, GUN_RIGHT, gun_at_nut

UP = np.array([0.0, 1.0, 0.0])
WHEELS = ('FL', 'FR', 'RL', 'RR')
KNEE_HAND_UP = 0.075   # m: a hand resting on a man's knee, its middle above the knee's joint


class Story:
    """One role's clips, step by step. Each clip starts where the last one ended (a looping clip ends where it began,
    and the next starts from there: the port blends a step into the next from wherever the loop was)."""

    def __init__(self, solver, role, style, start):
        self.solver = solver
        self.role = role
        self.style = style
        self.cur = solver.resolve(start)
        self.steps = {}     # port step -> [Clip]
        self.order = []     # the clips in the order made
        self.keys = []      # crew.ini lines of the role beyond its steps
        self.marks = {}     # label -> (clip name, time): moments the role's lines name
        self.meshes = []    # the props' meshes he shows (crew.ini Meshes= after the body's)
        self.nodes = []     # other nodes his clips move (his WheelNode, the piece)

    def clip(self, step, suffix, make, loop=False, settle=True):
        """A clip of step: make(B) appends its motion to a Builder B. Returns the clip."""
        name = 'gt_%s_%s' % (self.role, suffix)
        B = Builder(self.solver, self.cur, name, loop)
        make(B)
        wheels_off_ground(B.frames)
        c = B.clip()
        if settle and not loop:
            secondary.apply(c.frames)
        for label, t in B.events.items():
            self.marks[label] = (name, t)
        self.steps.setdefault(step, []).append(c)
        self.order.append(c)
        if not loop:
            self.cur = B.cur
        return c

    def at(self, label):
        """A marked moment as crew.ini writes it: clip@time."""
        name, t = self.marks[label]
        return '%s@%.3f' % (name, t)

    def end_of(self, clip):
        return '%s@%.3f' % (clip.name, clip.duration)


# ---- waiting: the same few seconds again, never quite still

UPRIGHT_HIPS_M = 0.04   # m: a man's hips within this of his standing height (and his lean within UPRIGHT_LEAN):
UPRIGHT_LEAN = 0.08     # radians: he stands upright, his wait captured (mocap_work.idle_frames)


def upright(solver, style, b):
    """He stands upright (neither kneeling, crouched nor bent over: a captured wait fits him)."""
    if any(b.foot[s] is not None and b.foot[s].mid is not None for s in 'lr'):
        return False
    ref = standing(solver, style, b.ground, b.yaw)
    return abs(float(b.hips[1] - ref.hips[1])) <= UPRIGHT_HIPS_M and abs(b.lean - ref.lean) <= UPRIGHT_LEAN


def idle(B, dur, style, look_points=None, amount=1.0, extra=None):
    """A loop of dur seconds standing (or kneeling) where he is: breathing, his weight shifting, his look going round
    look_points (his own rhythm: style). Standing upright, with the walks' motion capture: its wait, played on and back
    (its end his start again: a seamless loop)."""
    pts = look_points or []

    def fn(b, t):
        acts.breathe(b, t, loop=dur, amount=amount)
        acts.sway(b, t, loop=dur, amount=style.sway * 0.6 * amount, period=dur / max(1, round(dur / 5.0)))
        if pts:
            acts.glance(b, t, pts, dur, hold=0.65)
        if extra:
            extra(b, t)
        return b
    if mocap_walk.library(B.solver) is None or not upright(B.solver, style, B.cur):
        B.hold(dur, fn)
        return

    def captured(b, k):
        if pts:
            acts.glance(b, k / FPS, pts, dur, hold=0.65)
        if extra:
            extra(b, k / FPS)
        return b
    half = mocap_work.idle_frames(B.solver, B.cur, dur * 0.5, fn=captured)
    B.act(*mocap_walk.as_act(half + [f.copy() for f in reversed(half[:-1])]))


def loop_len(style, base):
    """A loop's length near base seconds, his own (breaths fit it whole)."""
    return round(base * (0.9 + 0.2 * (style.breath - 3.0) / 1.4), 1)


# ---- a wheel in a man's hands

def tread_hand(centre, rot, ang, side_sign, out=1.0):
    """A hand on a wheel's tread at clock angle ang (radians in the wheel's plane from its y towards its z), the palm on
    the tyre, the fingers wrapped over it along the axle (out: +1 towards the rim's face, -1 away)."""
    radial = rot[:, 1] * math.cos(ang) + rot[:, 2] * math.sin(ang)
    point = centre + radial * GT.tyre_r
    f = unit(rot[:, 0] * out * 0.6 - radial * 0.2)
    return hand_flat(point, f, -radial)


def wheel_flat(ground_pt, yaw=0.0, over=1.0):
    """A wheel lying flat on the ground, centre above ground_pt by half its width: from its hub's frame turned over
    about +Z (over 1: its axle's +X up; -1: down, a wheel of the car's +X side tipped over outwards)."""
    p = np.array([ground_pt[0], GT.tyre_hw, ground_pt[2]])
    return p, axis_angle((0, 1, 0), yaw) @ axis_angle((0, 0, 1), over * math.pi / 2)


def wheel_upright(ground_pt, axle_dir, spin=0.0):
    """A wheel standing on its tread, its axle along axle_dir (level)."""
    x = unit(np.array([axle_dir[0], 0.0, axle_dir[2]]))
    y = UP
    z = np.cross(x, y)
    rot = np.column_stack([x, y, z]) @ axis_angle((1, 0, 0), spin)
    return np.array([ground_pt[0], GT.tyre_r, ground_pt[2]]), rot


def wheel_held(b, ahead=0.40, high=1.10, axle=None):
    """A wheel carried upright in front of the belly (axle along his facing, or axle), and his two hands on it at
    nine and three o'clock: (pos, rot) and the two hand targets."""
    fwd = dir_at(b.yaw, (0.0, 0.0, 1.0))
    left = dir_at(b.yaw, (1.0, 0.0, 0.0))
    centre = b.ground + UP * (high + b.hips[1] * 0.8) + fwd * ahead
    ax = fwd if axle is None else axle
    rot = np.column_stack([ax, UP, np.cross(ax, UP)])
    hands = {}
    for s, sgn in (('l', 1.0), ('r', -1.0)):
        radial = left * sgn
        point = centre + radial * GT.tyre_r + UP * 0.05
        f = unit(fwd * 0.75 + UP * 0.35 - radial * 0.1)
        hands[s] = hand_flat(point, f, -radial)
    return (centre, rot), hands


def wheels_off_ground(frames):
    """A wheel a man handles never into the ground: lifted (as tilted as it is) to stand on it at worst, the hands on
    it lifted with it."""
    for b in frames:
        if 'wheel' not in b.props:
            continue
        pos, rot = b.props['wheel']
        ay = abs(float(rot[1, 0]))   # its axle's height component
        low = GT.tyre_r * math.sqrt(max(0.0, 1.0 - ay * ay)) + GT.tyre_hw * ay
        lift = low - float(pos[1])
        if lift <= 0.0:
            continue
        b.props['wheel'] = (pos + UP * lift, rot)
        for s in 'lr':
            h = b.hand[s]
            if h is not None and float(np.linalg.norm(h.pos - pos)) < GT.tyre_r + 0.15:
                h = copy.copy(h)   # (a target may be shared with other frames)
                h.pos = h.pos + UP * lift
                if h.pole is not None:
                    h.pole = h.pole + UP * lift
                b.hand[s] = h


# ---- the wheel gun

def gun_in_right(b):
    b.held['gun'] = ('r', held_from_grip(GUN_RIGHT))
    b.grip['r'] = 0.85
    return b


def gun_on_nut(b, nut, axis_in, roll=0.0, buzz=None, left=True):
    """The gun placed with its socket on the nut, his right hand on its handle, his left on its top."""
    pos, rot = gun_at_nut(nut, axis_in, roll)
    if buzz is not None and np.any(buzz):
        pos = pos + buzz
    b.held.pop('gun', None)
    b.props['gun'] = (pos, rot)
    from body import hand_holding
    b.hand['r'] = hand_holding(pos, rot, GUN_RIGHT)
    if left:
        b.hand['l'] = hand_holding(pos, rot, GUN_LEFT_TOP)
        b.grip['l'] = 0.75
    b.grip['r'] = 0.9
    return b


def socket_spin(clip, t0, t1, turns, sign=1.0):
    """A post hook: the gun's socket turning from t0 to t1 (the nut run off or on), its speed up and down."""
    def hook(k, body, pose, solver):
        t = k / FPS
        if t <= t0:
            a = 0.0
        else:
            u = min(1.0, (t - t0) / max(t1 - t0, 1e-3))
            a = sign * turns * 2 * math.pi * ease(u)
        if 'gun' in pose.rot:
            pose.rot['gun_socket'] = pose.rot['gun'] @ axis_angle((0, 0, 1), a)
        return pose
    clip.post.append(hook)


# ---- places

def garage_spot(x_off, z):
    return np.array([GT.garage_x + x_off, 0.0, z])


def standing(solver, style, ground, yaw, **kw):
    b = stand(solver, ground, yaw, width=style.width, toe_out=style.toe_out, **kw)
    b.lean += style.height_lean
    b.nod += style.head_tilt
    return b


def far_look(x, z, y=1.2):
    return np.array([x, y, z])


def lane_back():
    """Down the lane where the car comes from (behind the stall)."""
    return np.array([1.0, 1.1, -28.0])


def lane_ahead():
    return np.array([1.0, 1.1, 30.0])


def head_of(b):
    return b.ground + UP * 1.62
