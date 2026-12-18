# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""The pit crew's work from motion capture, where his feet stay: what the stories call (the walks: mocap_walk.py).

    bend_frames(solver, start, low=0.3, kind='squat', fn=None, look=None, hold=0.0, dur=None)
        From standing (start), he bends down until his hands are about low m above the ground, and stands up again,
        his feet where they stood (rolled onto their balls as a deep squat lifts the heels): kind 'squat' (knees bent,
        back fairly straight: a wheel or a heavy part from the ground) or 'stoop' (knees and back half and half: a
        tool or a light part). A higher low makes the same motion shallower. Returns (frames, k): the Bodies after
        start (one a frame at FPS) and the frame his hands are lowest, where he takes or leaves what he picks up or
        sets down. fn(body, k, k_low) puts his hands on what he handles each frame (k: the frame, k_low: the lowest
        one); look: the point he looks at (by default where his hands go down, then ahead as he rises); hold: s he
        stays down (a crouch at work: the capture's low moment drawn out; k_low its middle).
    kneel_frames(solver, start, hold=1.5, fn=None, look=None, rate=KNEEL_RATE, step_rate=KNEEL_STEP[1])
        A step ahead with his left foot, down on his right knee (CMU 23_03, its way down played rate times as fast,
        its first step step_rate times), hold s there, and up again (pushing on his front foot, his rear foot
        stepping under him as he rises), back where he stood and standing up straight. Returns
        (frames, k_down, k_up): his knee on the ground from k_down to k_up. fn(body, k, k_down, k_up) puts his hands
        to work; look as above (by default ahead, then down at the work before his knee).
    wipe_frames(solver, start, dur, fn=None, upper=None)
        Standing at a window, his right hand wiping it in circles and sweeps for dur s, his body swaying with it
        (CMU's window washing). body.wipe: the wiping hand's way from its middle, (across, up) m in his own frame, for
        fn(body, k) to lay on the glass (a windscreen's slope: fn moves the hand; upper: lean etc. added, as
        walk_frames' upper, to reach over a bonnet). His left hand as captured: fn rests it on the car (flat on the
        bonnet or a wing, leaning on it) as it lays the right one on the glass.
    idle_frames(solver, start, dur, fn=None, look=None)
        Standing and waiting for dur s: his weight shifting, his hands and head alive (100STYLE's idle: 20 s,
        played to and fro for longer).
    signal_frames(solver, start, kind='wave', fn=None)
        The board man's signals (CMU 80_50): 'wave' (his right arm up and waving: come, go) or 'point' (his arm
        pointing out and beckoning), his arms back down at the end.

Each returns its frames after start (one a frame at FPS), his feet planted where he stands, his own pose blended
into the capture's over the first third of a second (mocap_walk.dressed: what he holds and how, as it was). The same
bend picks up and sets down: what his hands hold before k stays in them (setting down) or what lies there is
taken at k (picking up), as fn places it. Play the frames with motion.Builder.act(*mocap_walk.as_act(frames)).
"""
import math

import numpy as np

import mocap_compose as mc
import mocap_plant
import mocap_retarget as rt
import mocap_walk as mw
from mathx import ease, forward, rot_y, window
from motion import FPS, blend_body, look_between

# the captured bends (trial, first frame, end frame at FPS): standing, down, a moment low, up and standing
BENDS = {'squat': ('69_75', 60, 135),    # a deep squat, the right hand to the floor, up straight again
         'stoop': ('69_68', 60, 115)}    # half a squat, the back bent, the right hand to the floor
DEPTH_LEAST = 0.25      # a bend never shallower than this share of the capture's
DEEPEST, SOFT = 0.45, 0.04  # m: his pelvis no lower than this above the ground (the knees within their bend), eased
                            # into over SOFT
EYES = 1.45             # m: the height of the point he looks at once he stands
HOLD_AROUND = 4         # frames each side of a bend's lowest drawn out to hold it
UPRIGHT = 8             # frames: a bend's last ones blended back into his standing pose
SETTLE = 12             # frames: a signal's last ones likewise (the captured arms stay up)
KNEEL = ('23_03', 3, 165)   # a step, down on the right knee, kneeling, up, the foot back beside the other
KNEEL_STILL = (55, 117)     # of it: the knee down and still (drawn out to hold)
KNEEL_RATE = 1.5            # its way down (1.7 s captured) played this much faster
KNEEL_STEP = (4, 0.4)       # its first frames (the end of the left foot's step ahead: the capture begins in it) and
#                             the rate they are played at, the foot lifted from where he stands
KNEE_DOWN = 0.13        # m: a captured knee lower than this is on the ground (mid: the solver kneels on it)
RISE_AHEAD = 10         # frames: getting up from his knee, his rear foot's step under him and his body's way over
RISE_EASE = 6           # his front foot played this much earlier (eased in over these: _stepping_up)
KNEE_Y = 0.095          # m: a knee on the ground's joint height (postures.kneel's)
KNEE_GUIDE = 0.30       # m: a captured knee this low by its touch (KNEE_GUIDE_N frames) given to the solver
KNEE_GUIDE_N = 12
WIPE = ('14_10', 10, 1060)  # window washing: the right hand in circles and sweeps, as long as asked
IDLE = ('Neutral_ID', 222, 810)  # standing, waiting (20 s: his weight and hands shifting a little; played to and
#                                  fro for longer)
SIGNALS = {'wave': ('80_50', 40, 110), 'point': ('80_50', 105, 180)}


def bend_frames(solver, start, low=0.3, kind='squat', fn=None, look=None, hold=0.0, dur=None):
    """He bends down to low and stands up again where he stands (the module's comment); dur: the whole bend played in
    about that many seconds (faster or slower than captured, evenly)."""
    lib = mw.library(solver)
    start = solver.resolve(start)
    take = lib.take(BENDS[kind])
    if dur is not None:
        m = len(take)
        take = _at_times(take, list(np.linspace(0.0, m - 1.0, max(8, int(round(dur * FPS)) + 1))))
    low_at = int(np.argmin([min(f.hand['l'].pos[1], f.hand['r'].pos[1]) for f in take.frames]))
    if hold > 0.0:
        take = _held(take, max(0, low_at - HOLD_AROUND), min(len(take) - 1, low_at + HOLD_AROUND),
                     int(round((hold + 2 * HOLD_AROUND / FPS) * FPS)))
    strip = mc.strip_of(take)
    n = len(strip)
    world = mc.placed(strip, start.ground, start.yaw, turn_scale=0.0, end=start.ground)
    # his feet stand where they stood all along: one stance each, on its ball when the capture's heel lifts
    contacts = {s: (strip.contacts[s][0], np.ones(n, dtype=bool)) for s in 'lr'}
    mocap_plant.plant(world, contacts, solver, first=start.foot)
    lowest = [min(b.hand['l'].pos[1], b.hand['r'].pos[1]) for b in world]
    k_low = int(np.argmin(lowest))
    top = min(start.hand['l'].pos[1], start.hand['r'].pos[1])
    depth = min(1.0, max(DEPTH_LEAST, (top - low) / max(0.05, top - lowest[k_low])))
    hands = 0.5 * (world[k_low].hand['l'].pos + world[k_low].hand['r'].pos)
    spot = np.array([hands[0], low, hands[2]])
    ahead = start.ground + forward(start.yaw) * 3.0 + np.array([0.0, EYES, 0.0])
    out = []
    for k in range(1, n):
        b = blend_body(start, world[k], depth)
        b = blend_body(b, start, window(k, n - 1 - UPRIGHT, n - 1))   # (he ends standing up straight as he began)
        b.ground, b.yaw, b.foot = world[k].ground, world[k].yaw, world[k].foot
        b.hips[1] = _above(b.hips[1], DEEPEST - solver.rest_pelvis[1])
        b.look = np.asarray(look, dtype=np.float64) if look is not None else \
            look_between(b.ground, spot, ahead, _rising(k, k_low, n))
        b = mw.dressed(b, start, k, None, None, True)
        b._plain = b.copy()
        if fn is not None:
            b = fn(b, k - 1, k_low - 1) or b
        out.append(b)
    return out, k_low - 1


def kneel_frames(solver, start, hold=1.5, fn=None, look=None, rate=None, step_rate=None):
    """Down on his right knee, hold s there, and up again (the module's comment)."""
    lib = mw.library(solver)
    start = solver.resolve(start)
    src = lib.take(KNEEL)
    knees = _knees(lib, solver, KNEEL, src)
    a, b = KNEEL_STILL
    step = KNEEL_STEP[0]
    rate = KNEEL_RATE if rate is None else rate
    step_rate = KNEEL_STEP[1] if step_rate is None else step_rate
    times = [t for t in _times(len(src), a, b, max(4, int(round(hold * FPS))), rate) if t >= step]
    times = list(np.arange(0.0, step, step_rate)) + times
    take = _at_times(src, times)
    for s in 'lr':                         # (his feet both where he stands first: the step from there)
        take.contacts[s][0][0] = take.contacts[s][1][0] = True
    knees = _at_points(knees, times)
    on = [k for k in range(len(take)) if knees[k][1] < KNEE_DOWN]
    k_down, k_up = (on[0], on[-1]) if on else (len(take) // 2, len(take) // 2)
    world, k_frames = _standing(solver, start, _stepping_up(src, take, times, k_up))
    # (his knee where the capture has it from KNEE_GUIDE above the ground down and up again: the solver puts his hips
    # on it from there, not all at once as it touches; before, a knee jumped 166 mm in a frame there)
    for k in range(len(world)):
        if k in on or (k_down - KNEE_GUIDE_N <= k <= k_up + KNEE_GUIDE_N and knees[k][1] < KNEE_GUIDE):
            p = world[k].ground + rot_y(world[k].yaw) @ knees[k]
            world[k].foot['r'].mid = np.array([p[0], max(KNEE_Y, p[1]), p[2]])
    work = start.ground + forward(start.yaw) * 0.7 + np.array([0.0, 0.5, 0.0])
    ahead = start.ground + forward(start.yaw) * 3.0 + np.array([0.0, EYES, 0.0])
    out = []
    n = len(world)
    for k in k_frames:
        b = blend_body(world[k], start, window(k, n - 1 - UPRIGHT, n - 1))   # (up straight at the end)
        b.ground, b.yaw, b.foot = world[k].ground, world[k].yaw, world[k].foot
        down = window(k, k_down - 15, k_down) * (1.0 - window(k, k_up, k_up + 15))
        b.look = np.asarray(look, dtype=np.float64) if look is not None else look_between(b.ground, ahead, work, down)
        b = mw.dressed(b, start, k, None, None, True)
        b._plain = b.copy()
        if fn is not None:
            b = fn(b, k - 1, k_down - 1, k_up - 1) or b
        out.append(b)
    return out, k_down - 1, k_up - 1


def _stepping_up(src, take, times, k_up):
    """The take (src played at times) getting up from his knee as a mechanic does: pushing on his front foot, his
    rear (right) foot brought under him in one step as he rises. The capture rises first and steps after, its rear
    leg stretched far behind: from his knee leaving the ground (k_up) its rear foot, his place on the ground and his
    hips' place over it are played RISE_AHEAD frames early (eased in over RISE_EASE); his height, trunk, arms and
    head as captured."""
    last = len(src) - 1
    early = _at_times(src, [min(last, t + RISE_AHEAD * ease((k - k_up) / RISE_EASE)) if k > k_up else t
                            for k, t in enumerate(times)])
    for k in range(k_up + 1, len(take)):
        b = take.frames[k] = take.frames[k].copy()        # (src's own frames never changed)
        e = early.frames[k].copy()
        b.foot['r'] = e.foot['r']
        b.hips = np.array([e.hips[0], b.hips[1], e.hips[2]])
        take.ground[k], take.yaw[k] = early.ground[k], early.yaw[k]
        for i in (0, 1):
            take.contacts['r'][i][k] = early.contacts['r'][i][k]
    return take


def wipe_frames(solver, start, dur, fn=None, upper=None):
    """Wiping a window with his right hand for dur s (the module's comment)."""
    lib = mw.library(solver)
    start = solver.resolve(start)
    trial, a, _b = WIPE
    take = lib.take((trial, a, a + int(round(dur * FPS)) + 1))
    world, k_frames = _standing(solver, start, take)
    mid = np.mean([take.frames[k].hand['r'].pos for k in range(len(take))], axis=0)
    out = []
    for k in k_frames:
        b = mw.dressed(world[k], start, k, upper, None, True)
        d = take.frames[k].hand['r'].pos - mid
        b.wipe = np.array([d[0], d[1]])
        b._plain = b.copy()
        if fn is not None:
            b = fn(b, k - 1) or b
        out.append(b)
    return out


def idle_frames(solver, start, dur, fn=None, look=None):
    """Standing and waiting for dur s (the module's comment)."""
    take = mw.library(solver).take(IDLE)
    m, n = len(take), int(round(dur * FPS)) + 1
    there = [k % (2 * m - 2) for k in range(n)]
    return _played(solver, start, _at_times(take, [k if k < m else 2 * m - 2 - k for k in there]), fn, look)


def signal_frames(solver, start, kind='wave', fn=None):
    """The board man's signals (the module's comment)."""
    return _played(solver, start, SIGNALS[kind], fn, None, settle=SETTLE)


def _played(solver, start, spec, fn, look, settle=0):
    """A standing capture (spec: (trial, first frame, end frame), or a take) played where he stands: its frames
    dressed as his, fn(body, k) on each; settle: its last frames blended back into his own standing pose."""
    start = solver.resolve(start)
    take = spec if isinstance(spec, rt.Take) else mw.library(solver).take(spec)
    world, k_frames = _standing(solver, start, take)
    n = len(world)
    out = []
    for k in k_frames:
        b = world[k]
        if settle:
            b = blend_body(b, start, window(k, n - 1 - settle, n - 1))
            b.ground, b.yaw, b.foot = world[k].ground, world[k].yaw, world[k].foot
        b = mw.dressed(b, start, k, None, look, True)
        b._plain = b.copy()
        if fn is not None:
            b = fn(b, k - 1) or b
        out.append(b)
    return out


def _standing(solver, start, take):
    """A take placed where he stands, facing as he does (its drift bent back to his place), his feet planted where
    the capture sets them (the first stance where he stands). Returns (world frames, the frames to play)."""
    strip = mc.strip_of(take)
    world = mc.placed(strip, start.ground, start.yaw, turn_scale=0.0, end=start.ground)
    mocap_plant.plant(world, strip.contacts, solver, first=start.foot)
    world = rt.under_pelvis(world, solver)
    return world, range(1, len(world))


def _knees(lib, solver, spec, take):
    """The capture's right knee in each local frame of take (the take of spec)."""
    trial, a, _b = spec
    src = lib.source(trial)
    mp = rt.Mapper(src, solver)
    j = src.j(src.spec['side']['r']['knee'])
    out = []
    for k in range(len(take)):
        p = mp.place(src.P[a + k, j])
        out.append(rot_y(take.yaw[k]).T @ (p - take.ground[k]))
    return out


def _held(take, a, b, n):
    """The take with its frames a..b drawn out (or shortened) to n frames, eased in and out of the slower time."""
    return _at_times(take, _times(len(take), a, b, n))


def _at_times(take, times):
    """The take played at times (its own frames, fractional: blended between two)."""
    frames, ground, yaw = [], [], []
    con = {s: ([], []) for s in take.contacts}
    for t in times:
        i = min(int(t), len(take) - 2)
        u = t - i
        frames.append(blend_body(take.frames[i], take.frames[i + 1], u) if 0.0 < u < 1.0 else
                      take.frames[i + (1 if u >= 1.0 else 0)])
        ground.append(take.ground[i] * (1 - u) + take.ground[i + 1] * u)
        yaw.append(take.yaw[i] * (1 - u) + take.yaw[i + 1] * u)
        j = i + (1 if u >= 0.5 else 0)
        for s in con:
            con[s][0].append(take.contacts[s][0][j])
            con[s][1].append(take.contacts[s][1][j])
    con = {s: (np.array(h), np.array(c)) for s, (h, c) in con.items()}
    return rt.Take(take.name, frames, np.array(ground), np.array(yaw), con, take.source)


def _at_points(points, times):
    """Points per frame at times, as _at_times plays their take."""
    out = []
    for t in times:
        i = min(int(t), len(points) - 2)
        u = t - i
        out.append(points[i] * (1 - u) + points[i + 1] * u)
    return out


def _times(m, a, b, n, rate=1.0):
    """The capture's times (in its frames) of a drawn out take: its own up to a (rate times as fast), a..b over n
    frames (eased), its own after b."""
    mid = [a + (b - a) * (0.5 - 0.5 * math.cos(math.pi * i / max(1, n - 1))) for i in range(n)]
    return list(np.arange(0.0, a, rate)) + mid + list(range(b + 1, m))


def _above(y, floor):
    """y kept above floor: unchanged down to SOFT above it, then easing onto it (never a corner in his motion)."""
    if y >= floor + SOFT:
        return y
    return floor + SOFT * math.exp((y - floor - SOFT) / SOFT)


def _rising(k, k_low, n):
    """How far his eyes have come up from what he picks up: from a third of a second after the lowest frame, eased up
    over the rest of the rise."""
    a = k_low + int(FPS / 3)
    if k <= a:
        return 0.0
    u = (k - a) / max(1, n - 1 - a)
    return 0.5 - 0.5 * math.cos(math.pi * min(1.0, u))
