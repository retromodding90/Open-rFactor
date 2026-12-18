# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""The fuel man (crew.ini Kind=Fuel, Anchor=Filler), visor down: out of the garage he takes the nozzle off the fuel
rig's hook (or the fuel trolley's place in a build with the trolley), waits a step from the car with it in both hands,
steps in and plugs it into the filler, fills with a hand always on the nozzle, pulls it out (UnplugAt: the jacks may
go up from then), carries it back to the rig and hangs it on its hook, then waits there and walks home.
"""
import math

import numpy as np

from body import hand_holding
from car import GT
from gt_common import Story, idle, lane_back, loop_len, standing
from mathx import ease, forward, lerp, rot_y, slerp, unit
from postures import facing
from props import (FUEL_HOSE_LEN, HOSE_POINTS, NOZZLE_LEFT, NOZZLE_LEN, NOZZLE_RIGHT, RIG_BOOM, RIG_HOOK, chain,
                   hose_names)

UP = np.array([0.0, 1.0, 0.0])
RIG_AT = np.array([-3.85, 0.0, -2.05])
RIG_YAW = math.pi / 2                 # its hook and boom towards the car (+X)
# his place in the garage: he keeps his anchor's place there too (his hose's other end is the garage's: crew_frame.c
# home_weight), so the real car's filler takes him along with it (0.67 m towards the front at Brianza): 1 m and more
# behind the near gun man's new wheel standing at his left (gt_wheels.py), 0.75 m from the near carrier's place
HOME = np.array([-6.3, 0.0, -3.15])
# a few steps from the car, before the service and through a stop without fuel: beside his rig, out of the near gun
# man's way up from the rear wheel to his place and his carrier's to the front one (0.9 m and more)
WAIT = np.array([-3.9, 0.0, -2.75])
AT_RIG = np.array([-4.15, 0.0, -1.75])
# his way out of the garage to the rig: straight out first, behind the near gun man's new wheel standing at his left
# there (0.9 m and more from its tread, whatever the filler's move)
OUT_WAY = [np.array([-5.4, 0.0, -3.05])]
# where he stands at the filler: out from it and a little ahead of it, reaching back to it (the near carrier stands
# its new rear wheel by its hub behind him meanwhile, gt_wheels.py REAR_BY_BACK, and walks on to the front wheel,
# round him: NEAR_OUT_WAY; his walk's captured steps: 7 cm farther ahead took a step more, 0.66 s, the stop with it)
STAND_OFF = np.array([-0.62, 0.0, 0.38])
TO_CARRY_S = 0.4      # s: the nozzle brought to his carrying hands before he walks with it
PLUG_IN = 0.07                        # m: the nozzle's tip in the filler
# The hose's weight in his hands (the coordinator's review of 14 December 2026: the real refuellers hold the nozzle
# close in both hands, their back set against the hose's pull, never held out empty): carried HOSE_AHEAD in front of
# him, his chest HOSE_BACK back; waiting, he hefts it once a loop (HEFT_M up, his left hand round it), over HEFT_S from
# HEFT_AT of the loop.
HOSE_AHEAD = 0.36     # m
HOSE_BACK = 0.04      # radians
HEFT_M = 0.05
HEFT_S = 0.9
HEFT_AT = 0.3


def rig_point(local):
    return RIG_AT + rot_y(RIG_YAW) @ np.asarray(local, dtype=np.float64)


BOOM_END = rig_point(RIG_BOOM)
HOOK = rig_point(RIG_HOOK)


def nozzle_rot(back_dir, up=UP):
    """The nozzle's frame: its x from the tip back along back_dir, its y (the handle's side) up."""
    x = unit(back_dir)
    y = unit(up - x * float(np.dot(up, x)))
    return np.column_stack([x, y, np.cross(x, y)])


HOOK_POSE = (HOOK, nozzle_rot(UP, rot_y(RIG_YAW) @ np.array([0.0, 0.0, 1.0])))
PLUGGED = (GT.filler + GT.filler_in * PLUG_IN, nozzle_rot(-GT.filler_in))


def nozzle_in_hands(b, ahead=HOSE_AHEAD, high=1.0, aim=None):
    """The nozzle held in front of him at waist height in both hands, its tip towards aim (default ahead, a little
    down)."""
    fwd = rot_y(b.yaw) @ np.array([0.0, 0.0, 1.0])
    left = rot_y(b.yaw) @ np.array([1.0, 0.0, 0.0])
    tip = b.ground + fwd * ahead + UP * (high + b.hips[1] * 0.7) + left * 0.06
    d = unit(fwd - UP * 0.25) if aim is None else unit(aim - tip)
    return tip, nozzle_rot(-d)


def to_carry(B, p0, r0, dur=TO_CARRY_S):
    """The nozzle brought from (p0, r0) to where he carries it in his hands, where he stands (before he walks off with
    it: the walk's turns on the spot and its steps then carry it as it is)."""
    def bring(bb, u):
        tip, rot = nozzle_in_hands(bb)
        k = ease(u)
        return hold_nozzle(bb, lerp(p0, tip, k), slerp(r0, rot, k))
    B.act(dur, lambda u, t, s: bring(s.copy(), u))


def carry_nozzle(bb, u, s, p):
    """A walk's fn: the nozzle carried in his hands, his back set against the hose's weight."""
    bb.lean -= HOSE_BACK
    return hold_nozzle(bb, *nozzle_in_hands(bb))


def heft(t, loop):
    """How far through his heft of the nozzle he is t s into a wait of loop s (0 to 1 and back)."""
    u = (t - HEFT_AT * loop) / HEFT_S
    return math.sin(math.pi * u) ** 2 if 0.0 < u < 1.0 else 0.0


def hold_nozzle(b, pos, rot, left=True):
    b.props['hose_00'] = (pos, rot)
    b.hand['r'] = hand_holding(pos, rot, NOZZLE_RIGHT)
    b.grip['r'] = 0.85
    if left:
        b.hand['l'] = hand_holding(pos, rot, NOZZLE_LEFT)
        b.grip['l'] = 0.6
    return b


def hose_hook(k, body, pose, solver):
    """The hose's points from the nozzle's back to the boom's end (props.py chain): every frame."""
    pos, rot = body.props['hose_00']
    back = pos + rot[:, 0] * NOZZLE_LEN
    pts = chain(back, rot[:, 0], BOOM_END, -UP, FUEL_HOSE_LEN, HOSE_POINTS - 1, floor=0.03)
    for name, (p, r) in zip(hose_names()[1:], pts):
        pose.pos[name] = p
        pose.rot[name] = r
    return pose


def place_rig(b):
    b.props['fuel_rig'] = (RIG_AT.copy(), rot_y(RIG_YAW))
    return b


def make(solver, style, role='fuel'):
    b = standing(solver, style, HOME, math.pi / 2)
    place_rig(b)
    b.props['hose_00'] = HOOK_POSE
    st = Story(solver, role, style, b)

    def clip(step, suffix, fn, loop=False):
        c = st.clip(step, suffix, fn, loop)
        c.post.append(hose_hook)
        return c

    looks = [np.array([-3.5, 1.4, 1.5]), np.array([-1.0, 1.0, -3.4]), np.array([-4.0, 1.2, -4.0])]
    clip('Garage', 'garage', lambda B: idle(B, loop_len(style, 6.0), style, looks), loop=True)

    # out: to the rig, the nozzle lifted off its hook, then to his wait a step from the car
    def out(B):
        B.walk(OUT_WAY + [AT_RIG], style.walk_speed, style.gait, end_yaw=facing(AT_RIG, HOOK))
        s0 = B.cur
        t1 = s0.copy()
        t1.lean += 0.12
        hold_nozzle(t1, *HOOK_POSE)
        B.to(0.7, t1)
        lifted = (HOOK + UP * 0.12, HOOK_POSE[1])

        def lift(bb, u):
            return hold_nozzle(bb, lerp(HOOK, lifted[0], ease(u)), HOOK_POSE[1])
        B.act(0.4, lambda u, t, s: lift(s.copy(), u))
        to_carry(B, *lifted)
        B.walk([WAIT], style.walk_speed, style.gait, end_yaw=facing(WAIT, GT.filler), fn=carry_nozzle)
    clip('Out', 'out', out)

    ready_s = loop_len(style, 5.5)

    def keep(bb, t):
        # (the nozzle hefted once, his left hand round it again; his look down the lane the car comes from)
        k = heft(t, ready_s)
        bb.lean -= HOSE_BACK
        hold_nozzle(bb, *nozzle_in_hands(bb, high=1.0 + HEFT_M * k))
        bb.grip['l'] = 0.6 + 0.3 * k
        return bb
    lane = lane_back()
    clip('Ready', 'ready', lambda B: idle(B, ready_s, style, [lane, lane + np.array([0.4, 0.0, 9.0]), GT.filler, lane],
                                          extra=keep), loop=True)

    # go: a few steps in, the nozzle raised to the filler, its tip a hand from it
    stand_at = GT.filler + STAND_OFF
    stand_at[1] = 0.0

    def go(B):
        t1 = standing(solver, style, stand_at, facing(stand_at, GT.filler), stagger=0.16)
        t1.lean += 0.10
        near = (PLUGGED[0] - GT.filler_in * 0.16, PLUGGED[1])
        hold_nozzle(t1, *near)
        t1.look = GT.filler
        # (a few steps to the car, the nozzle carried as it was, then raised to the filler)
        B.walk([stand_at - forward(t1.yaw) * 0.25], style.walk_speed, style.gait, end_yaw=t1.yaw,
               fn=lambda bb, u, s, p: hold_nozzle(bb, *nozzle_in_hands(bb)))
        p0, r0 = B.cur.props['hose_00']

        def raise_(bb, u):
            k = ease(u)
            return hold_nozzle(bb, lerp(p0, near[0], k), slerp(r0, near[1], k))
        B.to(0.8, t1, fn=raise_)
    clip('Go', 'go', go)

    # plug: aimed, pushed in with his weight, a small push more as it locks
    def plug(B):
        s0 = B.cur
        p0, r0 = s0.props['hose_00']

        def push(bb, u):
            k = ease(min(1.0, u / 0.8))
            over = 0.012 * math.sin(math.pi * min(1.0, max(0.0, (u - 0.6) / 0.4)))
            p = lerp(p0, PLUGGED[0], k) + GT.filler_in * over
            bb.lean = s0.lean + 0.06 * k
            bb.hips = s0.hips + rot_y(s0.yaw) @ np.array([0.0, 0.0, 0.03 * k])
            return hold_nozzle(bb, p, slerp(r0, PLUGGED[1], k))
        B.act(0.8, lambda u, t, s: push(s.copy(), u))
    clip('Plug', 'plug', plug)
    plugged = st.cur

    # fill: still, a hand always on the nozzle; his left moving to the hose to take its weight, and back
    for k, dur in enumerate((loop_len(style, 6.0), loop_len(style, 7.0))):
        def fill(B, k=k, dur=dur):
            def extra(bb, t):
                hold_nozzle(bb, *PLUGGED, left=True)
                if k == 1:
                    u = math.sin(math.pi * t / dur) ** 2
                    hose = PLUGGED[0] + PLUGGED[1][:, 0] * (NOZZLE_LEN + 0.12) + UP * 0.02
                    from body import hand_on
                    on_hose = hand_on(hose, -PLUGGED[1][:, 2], -UP)
                    from motion import blend_limb
                    bb.hand['l'] = blend_limb(bb.hand['l'], on_hose, u)
                return bb
            pts = [GT.filler, np.array([1.4, 1.6, 0.6]), GT.filler, np.array([-1.3, 0.6, -5.4])]
            idle(B, dur, style, pts, amount=0.6, extra=extra)
        st.cur = plugged
        clip('Fill', 'fill%d' % (k + 1), fill, loop=True)
    st.cur = plugged

    # unplug: pulled out (the moment: UnplugAt), carried back to the rig and hung on its hook
    def unplug(B):
        s0 = B.cur
        out_p = PLUGGED[0] - GT.filler_in * 0.25

        def pull(bb, u):
            k = ease(u)
            bb.lean = s0.lean - 0.05 * k
            return hold_nozzle(bb, lerp(PLUGGED[0], out_p, k), PLUGGED[1])
        B.act(0.35, lambda u, t, s: pull(s.copy(), u))
        B.mark('unplug')
        to_carry(B, out_p, PLUGGED[1])
        # (back to his rig behind it, as he waited, briskly: out of the near carrier's way from the front wheel to the
        # rear one before he comes, 0.9 m and more from him)
        B.walk([(-2.9, 0.0, -2.85), WAIT, (-4.45, 0.0, -2.2), AT_RIG], style.hurry_speed, style.gait,
               end_yaw=facing(AT_RIG, HOOK), fn=carry_nozzle)
        s1 = B.cur
        t1 = s1.copy()
        hold_nozzle(t1, HOOK + UP * 0.12, HOOK_POSE[1])
        t1.lean += 0.1
        B.to(0.6, t1)

        def hang(bb, u):
            return hold_nozzle(bb, lerp(HOOK + UP * 0.12, HOOK, ease(u)), HOOK_POSE[1])
        B.act(0.3, lambda u, t, s: hang(s.copy(), u))
        # his hands off the nozzle where he stands, then he turns away (never his arms left on the hook as he turns)
        t_off = B.cur.copy()
        t_off.hand['l'] = t_off.hand['r'] = None
        t_off.grip['l'] = t_off.grip['r'] = 0.15
        B.to(0.35, t_off)
        t2 = standing(solver, style, B.cur.ground, B.cur.yaw - 0.9)
        t2.props['hose_00'] = HOOK_POSE
        place_rig(t2)
        B.to(0.8, t2)
    clip('Unplug', 'unplug', unplug)
    st.keys.append('UnplugAt=%.3f' % st.marks['unplug'][1])
    clip('Done', 'done', lambda B: idle(B, loop_len(style, 6.0), style,
                                        [np.array([-1.4, 0.5, -1.1]), np.array([-1.4, 0.5, -3.8]),
                                         np.array([1.4, 1.6, 0.6])]), loop=True)
    clip('Back', 'back', lambda B: B.walk([HOME], style.walk_speed, style.gait, end_yaw=math.pi / 2))
    clip('End', 'end', lambda B: idle(B, loop_len(style, 5.0), style, looks), loop=True)
    props = ['prop_fuelrig', 'prop_fuelhose', 'prop_nozzle']
    st.meshes = props + ['prop_visor']
    st.keys = ['Kind=Fuel', 'Hose=hose_00,%s' % hose_names()[-1], 'Rope=%s,%s' % (hose_names()[1], hose_names()[-1]),
               'Anchor=Filler', 'Lite=0', 'StopGo=0', 'HomeEarly=1',
               'Props=' + ','.join(props), 'PropsSteps=Out,Ready,Go,Plug,Fill,Unplug,Done,Back,Cancel'] + st.keys
    return st


