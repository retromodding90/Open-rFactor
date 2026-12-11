# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""A man's gait along a path: walking or running by the speed asked, his feet planted where they land.

The pelvis goes along the path with its speed rising from rest and falling back to it (start and stop over a few
shorter steps). Each footprint is laid along the path, its length growing with the speed there; a foot swings from its
last print to its next one while the pelvis covers a stretch of the path (Gait.land: it lands that many step lengths
ahead of the pelvis; Gait.lift: it leaves that many behind). Walking, a foot is on the ground about 60 % of the time and
both are down at each landing; running, 35 % and both are off between two landings (the flight). On the ground a foot
rolls about its heel after it lands (the heel strike: its toes come down) and about its ball before it leaves (the toe
off: its heel comes up); the point it rolls about stays where it is, so a foot never slides while it bears the man.

The pelvis bobs (walking: highest over the planted foot; running: lowest over it, highest in the flight) and sways
towards the foot it stands on; the hips turn with the leg that swings forward and the chest against them, the arms
swinging opposite to the legs (running: bent at the elbow). The chest leans forward with the speed and into a turn;
the head looks ahead along the path, so that it turns into a bend before the body does.
"""
import copy
import math

import numpy as np

from body import Limb
from mathx import angle_lerp, axis_angle, forward, left_of, lerp, unit, window, wrap_angle
from motion import (FPS, TURN_RATE, TURN_RATE_LOADED, Path, blend_body, blend_limb, carried_along, carrying,
                    foot_outward, look_between, round_foot)

UP = np.array([0.0, 1.0, 0.0])
RUN_SPEED = 2.4  # m/s: from this speed on he runs
HURRY_MAX = 2.3  # m/s: the briskest walk, asked a run on a way too short for it
BRISK_WALK = 1.9  # m/s: the speed his Gait.stride is the step of
SWING_CLEAR = 0.025  # m: a swinging foot's toes and heel above the ground from its toe off till it is over its print
CLEAR_RISE = 0.12    # of a swing: its toes clear by SWING_CLEAR (the foot leaves the ground at once, no shuffling)
FEET_APART = 0.17    # m: the ankles at least this far apart, one print from the other foot's and a swinging foot
FEET_SIDE = 0.12   # m: a print at least this far out of the other foot's neighbouring prints, on its own side
                     # passing the other (the shins' capsules clear: anatomy.py)
KEEP_APART_NEAR = 0.6  # m: another print further than this is no neighbour to keep apart from
KEEP_APART_MAX = 0.15  # m: a print moved out by this much at most
LAND_AT = 0.88       # of a swing: the foot over its next print, the rest of it coming down
LAND_HOVER = 0.015   # m: a swinging foot's ankle at least this high till then (lower for the last, short steps)
FLAT_LIFT = 0.08     # of a swing from a flat foot: lifted before it moves along
TOE_TIP = 0.05       # m: the shoe's tip beyond the ball of the foot
CARRY_STRIDE = 0.85  # of his steps' length with a load in his hands
CARRY_LIFT = 0.7     # of his feet's lift with a load in his hands


class Gait:
    """A man's own way of walking and running (style.py gives each man his)."""

    def __init__(self, **kw):
        self.stride = 0.83      # m a step at his brisk walk (BRISK_WALK)
        self.run_stride = 1.15  # m a step at his run
        self.width = 0.10       # m: each foot from the path's line
        self.lift = 0.10        # m: a walking foot's highest
        self.run_lift = 0.22
        self.swing = 0.32       # radians: a walking arm's swing
        self.bob = 0.022        # m: the pelvis's bob walking
        self.run_bob = 0.045
        self.lean = 0.05        # radians: the chest forward walking
        self.run_lean = 0.20
        self.lead = 'l'         # the foot he starts with
        self.toe_out = 0.10     # radians: each foot turned out
        self.heel = 0.22        # radians: the toes up as the heel strikes (walking)
        self.toe_off = 0.55     # radians: the heel up as the toes leave (walking)
        self.arm_bend = 1.45    # radians: a running arm's elbow
        for k, v in kw.items():
            if not hasattr(self, k):
                raise KeyError(k)
            setattr(self, k, v)


def _speed_profile(S, v, ta, td):
    """The pelvis's distance along a path of length S over time: up to speed v in ta s, steady, down to rest in td s.
    Returns (T, s_of)."""
    cruise = max(0.0, S - 0.5 * v * (ta + td))
    if cruise == 0.0:
        v = S / (0.5 * (ta + td))
    T = ta + td + cruise / v

    def s_of(t):
        if t <= ta:
            return 0.5 * v * t * t / ta
        if t <= T - td:
            return 0.5 * v * ta + v * (t - ta)
        r = max(0.0, T - t)
        return S - 0.5 * v * r * r / td

    def v_at(s):
        if s < 0.5 * v * ta:
            return math.sqrt(max(0.0, 2.0 * s * v / ta))
        if s > S - 0.5 * v * td:
            return math.sqrt(max(0.0, 2.0 * (S - s) * v / td))
        return v

    return T, s_of, v_at, v


def _prints(S, full, v_at, vmax, lead):
    """Footprints along the path: (distance, side, step length), shorter while the speed is low, the last one at the
    end and the other foot beside it."""
    s, out, side = 0.0, [], lead
    while True:
        frac = max(0.0, min(1.0, v_at(min(S, s + 0.3 * full)) / max(vmax, 1e-6)))
        L = full * (0.45 + 0.55 * frac ** 0.8)
        if s + L >= S - 0.25 * L:
            break
        s += L
        out.append([s, side, L])
        side = 'r' if side == 'l' else 'l'
    # stretched or squeezed so that the last full step lands at the end
    if out:
        k = S / (out[-1][0] + max(0.3, S - out[-1][0]))
        for p in out:
            p[0] *= k
            p[2] *= k
    last_l = S - (out[-1][0] if out else 0.0)
    out.append([S, side, max(last_l, 0.05)])
    side = 'r' if side == 'l' else 'l'
    out.append([S, side, max(last_l, 0.05)])
    return out


def _keep_apart(prints, feet_at, start):
    """Each print moved out to its own side (its foot's outward) until it is FEET_SIDE out of the other foot's prints
    before and after it that are near it, and FEET_APART from them (a sharp turn lays them across one another), by
    KEEP_APART_MAX at most; the last two (the stance he ends in, turned to his last facing) against each other only."""
    last = len(prints) - 2
    for i, (_s, sd, _L) in enumerate(prints):
        pos, yaw = feet_at[i]
        was = pos
        out = left_of(yaw) * (1.0 if sd == 'l' else -1.0)
        near = (i - 1, i + 1) if i < last else (last, last + 1)
        others = [feet_at[j][0] for j in near if 0 <= j < len(prints) and j != i and prints[j][1] != sd]
        if i == 0 or all(p[1] == sd for p in prints[:i]):
            others.append(np.asarray(start.foot['r' if sd == 'l' else 'l'].pos, dtype=np.float64))
        for q in others:
            v = (pos - q)[[0, 2]]
            if float(np.linalg.norm(v)) > KEEP_APART_NEAR:
                continue
            o = out[[0, 2]]
            # on its own side of the other foot (never a step across it), then the least k >= 0 with
            # |v + k o| = FEET_APART
            side = float(np.dot(v, o)) / max(float(np.dot(o, o)), 1e-9)
            if side < FEET_SIDE:
                pos = pos + out * (FEET_SIDE - side)
                v = (pos - q)[[0, 2]]
            b, c = float(np.dot(v, o)), float(np.dot(v, v)) - FEET_APART ** 2
            if c < 0:
                k = -b + math.sqrt(max(0.0, b * b - c))
                pos = pos + out * k
        moved = pos - was
        if float(np.linalg.norm(moved)) > KEEP_APART_MAX:
            pos = was + moved * (KEEP_APART_MAX / float(np.linalg.norm(moved)))
        feet_at[i] = (pos, yaw)


def _windows(prints, run, S):
    """Each print's swing as the pelvis's distance (a: the foot leaves its last place, b: it lands here)."""
    # (walking: a foot lands as far ahead of his pelvis as the other one leaves behind it, its hip within its
    # extension: anatomy.py)
    land, lift = (0.22, 0.40) if run else (0.45, 0.60)
    last_land = {}
    out = []
    for i, (sk, sd, L) in enumerate(prints):
        if i >= len(prints) - 2:
            # the last two: the end's feet, landing as the pelvis comes to rest
            b = S - (0.18 if i == len(prints) - 2 else 0.02) * L
        else:
            b = sk - land * L
        prev = last_land.get(sd)
        a = (prev[0] + lift * prev[1]) if prev else 0.0
        if i > 0 and not run:
            a = max(a, out[i - 1][1] + 0.05 * L)  # walking: the other foot down first
        if i == 0:
            a = 0.0
        a = min(a, b - 0.25 * L)
        a = max(a, 0.0)
        out.append((a, max(b, a + 0.05)))
        last_land[sd] = (sk, L)
    return out


SWING_PEAK = 0.25   # of a walk's swing: its foot highest (early: the knee bent most as the foot leaves behind him)
SWING_SHARP = 4.0   # how fast a walking foot comes down from there: a third of its lift left by the swing's middle
RUN_SWING_PEAK = 0.44  # of a run's: the heel kicked up under him nearer the middle of its swing


def swing_height(u, run=False):
    """A swinging foot's lift over its straight way at u of its swing (1 at its highest). Walking: highest early,
    its knee bent behind him, then down low and forward as the knee straightens (walking's measured foot paths: the
    ankle highest in the first third of the swing, the toes closest to the ground in its middle, 1.3 cm over it;
    _Feet._lift keeps it a little higher till it is over its next print). Running: the heel kicked up under him,
    highest nearer the swing's middle."""
    if u <= 0.0 or u >= 1.0:
        return 0.0
    if run:
        b = (1.0 - RUN_SWING_PEAK) / RUN_SWING_PEAK   # (u (1-u)^b peaks at RUN_SWING_PEAK)
        return u * (1.0 - u) ** b / (RUN_SWING_PEAK * (1.0 - RUN_SWING_PEAK) ** b)
    x = u / SWING_PEAK
    return x ** SWING_SHARP * math.exp(SWING_SHARP * (1.0 - x))


class _Feet:
    """Where a foot is at a pelvis distance: on its print (rolled about its heel or ball) or swinging to the next."""

    def __init__(self, solver, start, prints, wins, feet_at, gait, run):
        self.solver = solver
        self.start = start
        self.prints = prints
        self.wins = wins
        self.feet_at = feet_at
        self.run = run
        self.heel = gait.heel * (0.35 if run else 1.0)
        self.toe_off = gait.toe_off * (1.25 if run else 1.0)
        self.lift = gait.run_lift if run else gait.lift
        self.peak = RUN_SWING_PEAK if run else SWING_PEAK   # (the swing's highest)
        # the foot's points from its ankle, flat on the ground: heel and ball (rig.py rest)
        r = solver.rig
        rest = lambda n: r.rest_pos[r.index[n]]
        ball = rest('ball_l') - rest('foot_l')
        self.ball_fwd = float(math.hypot(ball[0], ball[2]))
        self.ball_dy = float(ball[1])   # the ball's joint below the ankle (the toes bend there, flat on the ground)
        self.heel_back = 0.065
        self.drop = solver.foot_drop

    def _rolled(self, pos, yaw, pitch):
        """A planted foot (its ankle at pos, flat, facing yaw) rolled by pitch: + its toes up about its heel, - its
        heel up about the joint of its ball (its toes staying flat where they stand)."""
        f, lat = forward(yaw), left_of(yaw)
        if pitch >= 0:
            pivot = pos - f * self.heel_back - UP * self.drop
        else:
            pivot = pos + f * self.ball_fwd + UP * self.ball_dy
        R = axis_angle(lat, -pitch)
        p = pivot + R @ (pos - pivot)
        return Limb(p, orient=(R @ f, R @ UP))

    def at(self, sd, s, around=True):
        """Foot sd's Limb at pelvis distance s (around: a swing taken round the other foot)."""
        prev = self.start.foot[sd]
        # (standing flat where he starts: its heel comes up before its first step as before any other, never a
        # heel strike there)
        flat = prev.orient is not None and float(prev.orient[1][1]) > 0.999 and prev.mid is None
        # (a print's pose: where, facing, the distance it was landed at, landed flat: the walk's last two)
        prev_pose = (prev.pos, math.atan2(prev.orient[0][0], prev.orient[0][2]) if flat else None, -1.0, True)
        idx = [i for i, p in enumerate(self.prints) if p[1] == sd]
        for n, i in enumerate(idx):
            a, b = self.wins[i]
            pos, yaw = self.feet_at[i]
            if s <= a:
                return self._stance(prev, prev_pose, s, a, n == 0)
            if s < b:
                lim = self._swing(prev, prev_pose, pos, yaw, (s - a) / (b - a), i >= len(self.prints) - 2)
                if not around:
                    return lim
                other = self.at('r' if sd == 'l' else 'l', s, False)
                return self._round(lim, prev.pos, pos, other, (s - a) / (b - a), sd)
            nxt = idx[n + 1] if n + 1 < len(idx) else None
            prev = Limb(pos, orient=(forward(yaw), UP))
            prev_pose = (pos, yaw, b, i >= len(self.prints) - 2)
            if nxt is None:
                return self._stance(prev, prev_pose, s, None, False)
        return self._stance(prev, prev_pose, s, None, n == 0 if idx else True)

    def _round(self, lim, p0, p1, other, u, sd):
        """A swinging foot (sd) taken round the other foot (other: its Limb) on its own side when its way from p0 to p1
        passes nearer than FEET_APART or across it."""
        lim.pos = round_foot(lim.pos, p0, p1, other.pos, u, FEET_APART,
                             None if other.orient is None else foot_outward(other.orient[0], sd))
        return lim

    def _stance(self, limb, pose, s, leave, first):
        pos, yaw, landed, flat = pose
        if yaw is None:
            return limb
        pitch = 0.0
        L = 0.7
        down = (0.08 if self.run else 0.22) * L
        if s < landed + down and not flat:
            # the heel strike: the toes coming down (a runner's foot flat at once; the last two steps land flat)
            pitch = self.heel * (1.0 - window(s, landed, landed + down))
        if leave is not None and s > leave - 0.35 * L:
            # the toe off: the heel coming up (from where he stands at the most)
            pitch = -self.toe_off * window(s, max(0.0, leave - 0.35 * L), leave)
        return self._rolled(pos, yaw, pitch)

    def _lift(self, u, last):
        """A swinging foot's ankle over its straight way at u of its swing: swing_height's, and once past its highest
        never under LAND_HOVER till it is over its next print (LAND_AT), then down onto it with no speed left: the heel
        lands as it stops going forward, it does not skim along the ground."""
        k = 0.6 if last else 1.0
        up = self.lift * k * swing_height(u, self.run)
        if u > self.peak:
            up = max(up, LAND_HOVER * k * (1.0 - window(u, LAND_AT, 1.0)))
        return up

    def _swing(self, prev, prev_pose, pos, yaw, u, last):
        """A foot between two prints: its ankle along a line lifted by an arc, the foot level again by 0.4 of the swing
        (the ankle bent up after the toe off) and its toes up for the heel strike from 0.6, its toes and heel clear of
        the ground (_clear)."""
        p0 = prev.pos
        y0 = prev_pose[1]
        if y0 is None:
            # (a foot that stood flat lifts a little before it goes: no sliding as it leaves)
            lim = blend_limb(prev, self._rolled(pos, yaw, 0.0 if last else self.heel), window(u, FLAT_LIFT, LAND_AT))
            lim.pos = lim.pos + UP * self._lift(u, last)
            if lim.orient is not None:
                lim.pos = self._clear(lim.pos, lim.orient[0], lim.orient[1], u)
            return lim
        a = self._rolled(p0, y0, -self.toe_off)
        b = self._rolled(pos, yaw, 0.0 if last else self.heel)
        # (over the print by LAND_AT of the swing, then down onto it: no sliding along the ground as it lands)
        w = window(u, 0.0, LAND_AT)
        ankle = lerp(a.pos, b.pos, w) + UP * self._lift(u, last)
        pitch = -self.toe_off * (1.0 - window(u, 0.0, 0.4)) + (0.0 if last else self.heel) * window(u, 0.6, 1.0)
        y = angle_lerp(y0, yaw, w)
        f, lat = forward(y), left_of(y)
        R = axis_angle(lat, -pitch)
        return Limb(self._clear(ankle, R @ f, R @ UP, u), orient=(R @ f, R @ UP))

    def _clear(self, ankle, f, up, u):
        """A swinging foot's ankle (its foot facing f, its sole's normal up) raised so that its toes and heel clear the
        ground by SWING_CLEAR from early in its swing (CLEAR_RISE) till it is over its next print (LAND_AT): walking's
        measured feet leave the ground at once and come down onto their print, the toes passing 1 to 3 cm over the
        ground in the middle of the swing; they never skim along it."""
        toe = ankle + f * (self.ball_fwd + TOE_TIP) - up * self.drop
        heel = ankle - f * self.heel_back - up * self.drop
        clear = SWING_CLEAR * window(u, 0.0, CLEAR_RISE) * (1.0 - window(u, LAND_AT, 1.0))
        need = clear - min(toe[1], heel[1])
        return ankle + UP * need if need > 0 else ankle


def walk_frames(solver, start, points, speed, gait=None, end_yaw=None, upper=None, fn=None, look=None, arms=True,
                plain_end=None):
    """The frames of a man's gait from where he stands (start, explicit) through points (x, z, or 3D on the ground) to
    the last one, at speed m/s (running from RUN_SPEED), turning to end_yaw at the end (default: the path's way).
    upper: a Body whose trunk and head values he takes on the way (a load carried); fn(body, u, s, phase) changes each
    frame (his hands on what he carries); look: a point he looks at instead of the way ahead; arms: his arms swing;
    plain_end: a list that gets the last frame as the gait leaves it, before fn."""
    g = gait or Gait()
    loaded = carrying(start)
    if loaded:
        # (a load in his hands before him: shorter steps, his knees lifted less, never into what he carries)
        g = copy.copy(g)
        g.stride *= CARRY_STRIDE
        g.run_stride *= CARRY_STRIDE
        g.lift *= CARRY_LIFT
        g.run_lift *= CARRY_LIFT
    pts = [np.asarray(start.ground, dtype=np.float64)[[0, 2]]]
    for p in points:
        p = np.asarray(p, dtype=np.float64)
        pts.append(p[[0, 2]] if len(p) == 3 else p)
    path = Path(pts)
    S = max(path.length, 1e-3)
    end_yaw = path.yaw_at(S) if end_yaw is None else end_yaw
    ta = 0.35 + 0.22 * speed
    td = 0.35 + 0.25 * speed
    T, s_of, v_at, vmax = _speed_profile(S, speed, ta, td)
    # he runs only if the way is long enough for him to reach a run's speed; else a brisk walk
    run = vmax >= RUN_SPEED
    if speed >= RUN_SPEED and not run:
        speed = min(speed, HURRY_MAX)
        ta = 0.35 + 0.22 * speed
        td = 0.35 + 0.25 * speed
        T, s_of, v_at, vmax = _speed_profile(S, speed, ta, td)
    if run:
        full = min(g.run_stride, g.run_stride * (0.6 + 0.4 * speed / 3.6))
    else:
        # (a walker's step grows as the square root of his speed: 0.6 m at 1 m/s, 0.72 at 1.4, his stride at a brisk
        # walk's BRISK_WALK; measured gait's cadence of 100 to 120 steps a minute at 1 to 1.5 m/s)
        full = min(g.stride, g.stride * math.sqrt(speed / BRISK_WALK))
    prints = _prints(S, full, v_at, vmax, g.lead)
    wins = _windows(prints, run, S)
    n = max(1, int(round(T * FPS)))
    ts = [i * T / n for i in range(n + 1)]
    ss = [s_of(t) for t in ts]
    yaws = _Yaws(path, S, start.yaw, end_yaw).track(ts, ss, T, S, TURN_RATE_LOADED if loaded else TURN_RATE)
    feet_at = {}
    for i, (sk, sd, _L) in enumerate(prints):
        last = i >= len(prints) - 2
        y = end_yaw if last else path.yaw_at(min(S, sk))
        c = path.point(sk)
        off = left_of(y) * (g.width if sd == 'l' else -g.width)
        toe = g.toe_out * (1 if sd == 'l' else -1)
        stand = y if last else _stance_yaw(prints, wins, i, ss, yaws, y)
        feet_at[i] = (np.array([c[0], 0.0, c[1]]) + off + UP * solver.foot_drop, stand + toe)
    _keep_apart(prints, feet_at, start)
    feet = _Feet(solver, start, prints, wins, feet_at, g, run)
    upper = solver.resolve(upper) if upper is not None else start
    frames = []
    landings = sorted(w[1] for w in wins)
    for i in range(1, n + 1):
        frames.append(_frame(solver, start, upper, path, feet, g, run, ss[i], ts[i], T, S, ts[i] / T, end_yaw,
                             landings, v_at, look, arms, fn, yaws[i]))
    if plain_end is not None:
        plain_end.append(_frame(solver, start, upper, path, feet, g, run, ss[n], ts[n], T, S, 1.0, end_yaw, landings,
                                v_at, look, arms, None, yaws[n]))
    return frames


def _stance_yaw(prints, wins, i, ss, yaws, way):
    """Where print i's foot points: his facing's mean over the time it stands there (from its landing to its next lift
    off: ss, yaws, his facing at each frame), not the way's where it lies (way): on a sharp bend of his way his body
    turns as far past it as short of it over the step, within his hip's turn (a planted foot is never twisted round on
    the ground)."""
    sd = prints[i][1]
    land = wins[i][1]
    nxt = next((j for j in range(i + 1, len(prints)) if prints[j][1] == sd), None)
    lift = wins[nxt][0] if nxt is not None else ss[-1]
    on = [yaws[k] for k, s in enumerate(ss) if land <= s <= lift]
    if not on:
        return way
    return way + float(np.mean([wrap_angle(y - way) for y in on]))


class _Yaws:
    """His facing along the way, unwrapped (no jump of a whole turn anywhere): the way's own direction a little ahead
    of him, the one he starts from and the one he ends at, each turned to the shorter way once for all."""

    def __init__(self, path, S, start_yaw, end_yaw):
        self.s = np.linspace(0.0, S, 240)
        self.way = np.unwrap([path.yaw_at(min(S, x + 0.3)) for x in self.s])
        self.start = self.way[0] - wrap_angle(self.way[0] - start_yaw)
        self.end = self.way[-1] + wrap_angle(end_yaw - self.way[-1])

    def at(self, s):
        return float(np.interp(s, self.s, self.way))

    def track(self, ts, ss, T, S, rate):
        """His facing at each frame (times ts, places ss along the way): from the one he starts from to the way's as he
        sets off, the way's, then the one he ends at over the last steps; its turning kept under rate (radians a
        second: a sharp bend of the way taken by his facing a little behind it) and eased (turn_eased)."""
        raw = []
        for t, s in zip(ts, ss):
            y = lerp(self.start, self.at(s), window(t, 0.0, min(0.5, T * 0.4)))
            raw.append(lerp(y, self.end, window(s, max(0.0, S - 0.9), S)))
        return turn_eased(raw, (ts[1] - ts[0]) if len(ts) > 1 else 1.0 / FPS, rate)


def turn_eased(raw, dt, rate, ease_n=4):
    """A facing track (radians, one a frame dt apart) kept under rate radians a second, by passes forward and back
    (its first and last values kept), then averaged over ease_n frames each way (fewer near its ends): its turning
    never starts or stops at once."""
    z = np.array(raw, dtype=np.float64)
    m = rate * dt
    for _ in range(2):
        for i in range(1, len(z)):
            z[i] = z[i - 1] + min(m, max(-m, z[i] - z[i - 1]))
        z[-1] = raw[-1]
        for i in range(len(z) - 2, -1, -1):
            z[i] = z[i + 1] + min(m, max(-m, z[i] - z[i + 1]))
        z[0] = raw[0]
    out = z.copy()
    for k in range(1, len(z) - 1):
        r = min(ease_n, k, len(z) - 1 - k)
        w = np.array([r + 1 - abs(j) for j in range(-r, r + 1)], dtype=np.float64)
        out[k] = w @ z[k - r:k + r + 1] / w.sum()
    return out


def _frame(solver, start, upper, path, feet, g, run, s, t, T, S, u, end_yaw, landings, v_at, look, arms, fn, yaw):
    c = path.point(s)
    b = blend_body(start, upper, window(t, 0.0, min(0.4, T * 0.3)))
    b.ground = np.array([c[0], 0.0, c[1]])
    b.yaw = yaw
    for sd in 'lr':
        b.foot[sd] = feet.at(sd, s)
    v = v_at(s)
    fade = window(t, 0.0, 0.3) * (1.0 - window(t, T - 0.3, T))
    # the step's phase: from the last landing to the next
    k = int(np.searchsorted(landings, s, side='right'))
    s0 = landings[k - 1] if k > 0 else 0.0
    s1 = landings[k] if k < len(landings) else S
    p = (s - s0) / max(s1 - s0, 1e-6)
    # which foot is forward (+1 the left), from the feet themselves along the way
    fwd = forward(yaw)
    lf = float(np.dot(b.foot['l'].pos - b.foot['r'].pos, fwd)) / max(0.3, (g.run_stride if run else g.stride))
    lf = max(-1.0, min(1.0, lf)) * fade
    bob = g.run_bob if run else g.bob
    hb = -bob * math.cos(2 * math.pi * (p - (0.25 if run else 0.0))) * fade
    stance = 'l' if lf < 0 else 'r'
    sway = (0.012 if run else 0.022) * (1 if stance == 'l' else -1) * abs(math.sin(math.pi * p)) * fade
    b.hips = b.hips + np.array([sway, hb - (0.035 if run else 0.012) * fade, 0.0])
    b.hips_turn += -0.07 * lf
    b.twist += 0.10 * lf
    # the chest forward with the speed, into the turn
    curv = _curvature(path, s)
    b.lean += (g.run_lean if run else g.lean) * min(1.0, v / max(0.5, 3.4 if run else 1.8))
    b.side_lean += max(-0.16, min(0.16, 0.08 * v * v * curv))
    # his eyes: from where they were to the way ahead as he sets off, to ahead of him as he stops (turned to end_yaw),
    # or on look all along; turned from one to the other (look_between: never a jump of the head)
    if look is None:
        ahead = path.point(min(S, s + 1.4 + 0.5 * v))
        end = path.point(S)
        last = np.array([end[0], 1.45, end[1]]) + forward(end_yaw) * 2.0
        way = look_between(b.ground, np.array([ahead[0], 1.45, ahead[1]]), last, window(s, max(0.0, S - 1.2), S))
    else:
        way = np.asarray(look, dtype=np.float64)
    first = start.look if start.look is not None else way
    b.look = look_between(b.ground, first, way, window(t, 0.0, min(0.4, T * 0.4)))
    if arms:
        _arms(b, start, g, run, lf, t, T, fade)
    if fn:
        b = fn(b, u, s, p) or b
    return b


def _curvature(path, s):
    """The path's signed curvature at s (+: turning to the left)."""
    a = path.yaw_at(max(0.0, s - 0.15))
    c = path.yaw_at(min(path.length, s + 0.15))
    d = (c - a + math.pi) % (2 * math.pi) - math.pi
    return d / 0.3


RUN_ARM_SWING = math.radians(30)   # a running arm's upper arm swung this much forward and back from hanging
RUN_ELBOW = math.radians(90)       # its elbow's bend in the middle of the swing
RUN_ELBOW_MORE = math.radians(10)  # and this much more in front (less at the back)
RUN_UPPER, RUN_FORE = 0.25, 0.26   # m: about the mechanic's upper arm and forearm (shoulder to elbow, elbow to wrist)


def _arms(b, start, g, run, lf, t, T, fade):
    """The arms opposite to the legs: hanging and swinging walking, bent at the elbow running; from where they were at
    the start and back down at the end."""
    from_w = 1.0 - window(t, 0.0, min(0.45, T * 0.35))
    for sd in 'lr':
        sign = -1.0 if sd == 'l' else 1.0
        if run:
            side = 1.0 if sd == 'l' else -1.0
            fw, lt = forward(b.yaw), left_of(b.yaw)
            sh = b.ground + UP * (1.40 + b.hips[1]) + lt * side * 0.19 + fw * 0.06
            sw = sign * lf
            # (the upper arm swung RUN_ARM_SWING forward and back from hanging, the elbow bent about a right angle,
            # more in front: the hand by the hip at the back, at the chest in front)
            up_a = RUN_ARM_SWING * sw
            bend = up_a + RUN_ELBOW + RUN_ELBOW_MORE * sw
            along = RUN_UPPER * math.sin(up_a) + RUN_FORE * math.sin(bend)
            down = RUN_UPPER * math.cos(up_a) + RUN_FORE * math.cos(bend)
            pos = sh + fw * along - UP * down - lt * side * 0.06
            lim = Limb(pos, pole=sh + lt * side * 0.25 - fw * 0.5 - UP * 0.4, orient=(unit(fw + UP * 0.6), -lt * side))
            if start.hand[sd] is not None:
                b.hand[sd] = blend_limb(carried_along(start.hand[sd], start, b), lim, fade)
            else:
                # from his hanging arm (the solver's) to the running one and back
                b.hand[sd] = None
                b.hand_from[sd] = (lim, fade)
            b.grip[sd] = 0.55
        else:
            b.arm_swing[sd] = sign * g.swing * lf
            b.hand_from[sd] = (carried_along(start.hand[sd], start, b), from_w)
            b.hand[sd] = None
