# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""The air-jack man (crew.ini Kind=Jack): out of the garage with the lance, its hose trailing back to the air line on
the garage's wall, he waits on the garage's side by the stall's back while the car comes in (out of its way in); once
it stands he steps to its near rear corner and holds the lance ready, aimed at the car's air valve from behind its
near side (a box's room behind the car may be too short for a man: he never stands beyond its back edge); as the fuel
man's nozzle comes out he pushes the lance into the valve (the car rises: the game's jacks, crew_jobs.c times his push
to their first rise), lets go of it (it stays in the valve and rises with the car: crew_jobs.c lance_on_car) and steps
aside on the garage's side, clear of the men at the car's back; he comes back for their last drop and pulls it out
(the car comes down), steps aside again and walks home with the lance once the car has gone.
"""
import math

import numpy as np

from body import hand_holding
from car import GT, JACK_LIFT
from gt_common import Story, idle, lane_back, loop_len, standing
from mathx import ease, rot_y, unit
from postures import facing
from props import AIR_HOSE_LEN, AIR_POINTS, LANCE_BACK, LANCE_LEFT, LANCE_RIGHT, LANCE_TIP, air_names, chain

UP = np.array([0.0, 1.0, 0.0])
# (his place in the garage: 0.7 m from the rear wing's near new man's line out and home and from the near rear gun
# man's)
HOME = np.array([-5.8, 0.0, -5.25])
WALL_AIR = np.array([-6.55, 0.9, -5.2])    # the air line's coupling on the garage's wall
# where he waits until the lift needs him: beside the car's near rear corner, out of the rear wing's men's ways to the
# car and home and of the places they wait at (they cross behind him; 0.35 m farther back than before (the
# coordinator's review of 14 December 2026): from there to the valve he passed 4.6 cm into the near rear wheel the
# carrier had stood by an open-wheeler's corner)
POST = np.array([-2.1, 0.0, -5.35])
# where he plugs the lance: from the side, behind the car's near rear corner (0.4 m from it), facing its valve, the
# lance in at LANCE_SLANT from the car's line (a box's room behind a long car may be short: he stands 0.4 m behind it)
BEHIND = np.array([GT.jack[0] - 0.75, 0.0, GT.tail_z - 0.40])
LANCE_SLANT = math.atan2(0.75, 0.40)
# his way from his post to the valve
TO_VALVE = []
# out of the way while the car is up and once it is down: behind the near rear wheel, clear of the near side's men
# and of the rear wing's ways (0.6 m farther back than before (the coordinator's review of 14 December 2026): an
# open-wheeler, its jack point farther back from its rear hubs than the clips' car's, brought him 0.3 m nearer them,
# the near carrier's left hand into his chest as he put the new rear wheel on)
ASIDE = np.array([-1.6, 0.0, -5.6])


def lance_rot(fwd, roll=0.0):
    """The lance pointing along fwd, its T handle level."""
    z = unit(fwd)
    x = unit(np.cross(UP, z))
    y = np.cross(z, x)
    return np.column_stack([x, y, z])


def hold_lance(b, pos, rot, two=True):
    b.props['lance'] = (np.asarray(pos, dtype=np.float64), rot)
    b.hand['r'] = hand_holding(pos, rot, LANCE_RIGHT)
    b.grip['r'] = 0.9
    if two:
        b.hand['l'] = hand_holding(pos, rot, LANCE_LEFT)
        b.grip['l'] = 0.85
    else:
        b.hand['l'] = None
    return b


def lance_down(b):
    """The lance carried in his right hand, hanging along his leg, its tip ahead and down."""
    fwd = rot_y(b.yaw) @ np.array([0.0, -0.55, 1.0])
    right = rot_y(b.yaw) @ np.array([-1.0, 0.0, 0.0])
    pos = b.ground + right * 0.24 + UP * 0.80 + rot_y(b.yaw) @ np.array([0.0, 0.0, 0.05])
    return hold_lance(b, pos, lance_rot(fwd), two=False)


def lance_at_valve(b, out, lifted=False):
    """The lance's tip `out` metres short of the valve (0: in), held in both hands."""
    valve = GT.jack + UP * (JACK_LIFT if lifted else 0.0)
    fwd = unit(np.array([math.sin(LANCE_SLANT), -0.08, math.cos(LANCE_SLANT)]))
    tip = valve - fwd * out
    pos = tip - fwd * LANCE_TIP
    return hold_lance(b, pos, lance_rot(fwd))


def lance_left(b):
    """The lance left in the valve of the car up on its jacks, his hands off it."""
    lance_at_valve(b, 0.0, lifted=True)
    b.hand['l'] = b.hand['r'] = None
    return b


def air_hook(k, body, pose, solver):
    """The air hose from the lance's back to the wall's coupling (props.py chain): every frame."""
    pos, rot = body.props['lance']
    back = pos - rot[:, 2] * LANCE_BACK
    pts = chain(back, -rot[:, 2], WALL_AIR, np.array([1.0, -0.3, 0.0]), AIR_HOSE_LEN, AIR_POINTS, floor=0.02)
    for name, (p, r) in zip(air_names(), pts):
        pose.pos[name] = p
        pose.rot[name] = r
    return pose


def behind(solver, style):
    b = standing(solver, style, BEHIND, facing(BEHIND, GT.jack), stagger=0.22)
    b.lean += 0.38
    b.hips = b.hips + np.array([0.0, -0.10, 0.0])
    return b


def make(solver, style, role='jack'):
    st = Story(solver, role, style, lance_down(standing(solver, style, HOME, math.pi / 2)))

    def clip(step, suffix, fn, loop=False):
        c = st.clip(step, suffix, fn, loop)
        c.post.append(air_hook)
        return c

    def carrying(bb, u=None, s=None, p=None):
        return lance_down(bb)

    clip('Garage', 'garage', lambda B: idle(B, loop_len(style, 6.0), style, [np.array([-2.0, 1.2, -3.0])],
                                            extra=lambda bb, t: lance_down(bb)), loop=True)
    clip('Out', 'out', lambda B: B.walk([np.array([-3.6, 0.0, -5.0]), POST], style.run_speed, style.gait,
                                        end_yaw=facing(POST, lane_back()), fn=carrying))
    clip('Ready', 'ready', lambda B: idle(B, loop_len(style, 5.0), style, [lane_back(), GT.jack],
                                          extra=lambda bb, t: lance_down(bb)), loop=True)
    aim = lance_at_valve(behind(solver, style), 0.16)

    def go(B):
        B.walk(TO_VALVE + [BEHIND], style.hurry_speed, style.gait, end_yaw=aim.yaw, fn=carrying)
        B.to(0.55, aim)
    clip('Go', 'go', go)
    clip('Steady', 'aim', lambda B: idle(B, loop_len(style, 3.0), style, [GT.jack, np.array([-0.9, 1.0, -3.4])],
                                         amount=0.5, extra=lambda bb, t: lance_at_valve(bb, 0.16)), loop=True)

    def plug(B):
        s0 = B.cur

        def push(u, t, s):
            b = s0.copy()
            k = ease(u)
            lance_at_valve(b, 0.16 * (1.0 - k))
            b.hips = s0.hips + rot_y(s0.yaw) @ np.array([0.0, 0.0, 0.06 * k])
            b.lean = s0.lean + 0.06 * k
            return b
        B.act(0.40, push)
        B.mark('in')
        s1 = B.cur

        def rise(u, t, s):
            # the car coming up on its jacks: his hands go with the lance
            b = s1.copy()
            lance_at_valve(b, 0.0, lifted=False)
            b.props['lance'] = (b.props['lance'][0] + UP * JACK_LIFT * ease(u), b.props['lance'][1])
            hold_lance(b, *b.props['lance'])
            return b
        B.act(0.6, rise)
        # his hands off it, a step back and aside
        t2 = lance_left(standing(solver, style, B.cur.ground - rot_y(B.cur.yaw) @ np.array([0.0, 0.0, 0.3]),
                                 B.cur.yaw))
        B.to(0.5, t2)
        B.walk([ASIDE], style.hurry_speed, style.gait, end_yaw=facing(ASIDE, GT.jack),
               fn=lambda bb, u, s, p: lance_left(bb))
    clip('Plug', 'plug', plug)
    clip('Fill', 'hold', lambda B: idle(B, loop_len(style, 4.0), style,
                                        [GT.hub('RR'), GT.jack, np.array([0.0, 1.3, 1.0])], amount=0.8,
                                        extra=lambda bb, t: lance_left(bb)), loop=True)
    held = lance_at_valve(behind(solver, style), 0.0, lifted=True)

    def unplug(B):
        # back behind the car, his hands on the lance
        B.walk([BEHIND], style.hurry_speed, style.gait, end_yaw=held.yaw,
               fn=lambda bb, u, s, p: lance_left(bb))
        B.to(0.5, held)
        s0 = B.cur

        def pull(u, t, s):
            b = s0.copy()
            k = ease(u)
            lance_at_valve(b, 0.22 * k, lifted=True)
            b.lean = s0.lean - 0.12 * k
            b.hips = s0.hips + rot_y(s0.yaw) @ np.array([0.0, 0.0, -0.05 * k])
            return b
        B.act(0.35, pull)
        B.mark('out')
        t1 = lance_down(standing(solver, style, ASIDE, facing(ASIDE, GT.jack)))
        B.walk([ASIDE], style.walk_speed, style.gait, end_yaw=t1.yaw, fn=carrying)
    clip('Unplug', 'unplug', unplug)
    clip('Done', 'done', lambda B: idle(B, loop_len(style, 5.0), style, [GT.hub('RR'), np.array([1.4, 1.6, 0.6])],
                                        extra=lambda bb, t: lance_down(bb)), loop=True)
    # (the car gone, or early on a long stop: home along the box's back, first a step back, so that he turns away from
    # the car's side and its near carrier waiting there, his lance's tip with him)
    clip('Back', 'back', lambda B: B.walk([np.array([-1.7, 0.0, -5.35]), np.array([-3.6, 0.0, -5.1]), HOME],
                                          style.walk_speed, style.gait, end_yaw=math.pi / 2, fn=carrying))
    clip('End', 'end', lambda B: idle(B, loop_len(style, 5.0), style, [np.array([-2.0, 1.2, -3.0])],
                                      extra=lambda bb, t: lance_down(bb)), loop=True)
    # (HomeEarly: his way home along the box's back stays clear of the car: home before the release of a long stop)
    st.keys = ['Kind=Jack', 'Anchor=Jack', 'Lite=0', 'StopGo=0', 'HomeEarly=1', 'PlugAt=%.3f' % st.marks['in'][1],
               'UnplugAt=%.3f' % st.marks['out'][1], 'Lance=lance',
               'Rope=%s,%s' % (air_names()[0], air_names()[-1])]
    st.meshes = ['prop_lance', 'prop_airhose']
    return st
