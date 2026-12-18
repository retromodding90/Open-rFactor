# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""The pit crew's walks, turns and steps from motion capture: what the stories call.

    use(folder)
        The motion capture folder (its 100style/ and cmu_asfamc/ folders: the sets' CREDITS.txt name each trial),
        read at the first need; None: the walks are gait.py's again.
    walk_frames(solver, start, points, speed, gait=None, end_yaw=None, upper=None, fn=None, look=None, arms=True,
                plain_end=None)
        gait.walk_frames' own arguments and frames (the man's Bodies after start, one a frame at FPS): from where he
        stands (start) along the points at about speed m/s (a slow walk under 1.1, a walk to 1.7, a brisk walk to 2.5,
        a short run above), stopping facing end_yaw. A real start, real steps and a real stop of the captures, their
        steps laid on the way and his feet planted where they land (mocap_plant.py). The way more than TURN_FIRST off
        his facing: he first turns in place (turn_frames); end_yaw likewise at the end. He looks along his way (look:
        at that point instead). From HURRY m/s, a hurried transfer (a gun man from one wheel to the next): a jog's
        start (from a ready stance, his arms swinging at once) and stop, his turns made as he sets off and as he
        pulls up, no turn in place: his first step with the foot on the side he turns to, the other turning on its
        ball, each foot set down turned as far as his leg can follow his body and turning on its ball beyond (never
        twisted flat on the ground); 2.7 m with a quarter or a half turn at each end: 2.1 s.
    turn_frames(solver, start, yaw, fn=None)
        He turns in place by steps to face yaw (a captured turn of 90 or 180 degrees, its turn scaled to the one
        asked: 45, 90, 135, 180..., briskly: TURN_TIME), his head leading, his feet ending under him as he stands.
    step_frames(solver, start, to, end_yaw=None, fn=None)
        A step or a few to a point close by: side steps (step and close) to his left or right, steps backwards, or a
        short walk ahead, as the point lies from his facing.
    as_act(frames)
        Precomputed frames for motion.Builder.act: B.act(*as_act(frames)) appends them as they are.

fn(body, u, s, phase), upper, look, arms and plain_end mean what they mean in gait.walk_frames: fn puts his hands on
what he carries every frame (u: 0..1 through the piece, s: m along the way, phase: 0..1 between two landings). What
he holds and how (props, held, grip) stays as it was at start in every frame, as in gait.py, unless fn changes it;
a hand that holds nothing, swinging with the capture's arm and no fn to place it, eases to a relaxed hand
(GRIP_RELAXED: its fingers a little curled, together). Before (the coordinator's review of 12 December 2026): it
kept the grip of his last gesture, a claw after a tool or an open hand, fingers spread, after a palm laid flat.
"""
import math

import numpy as np

import mocap_compose as mc
import mocap_plant
import mocap_read
import mocap_retarget as rt
from body import Limb, hips_rotation, trunk_rotation
from mathx import axis_angle, ease, forward, window, wrap_angle
from motion import FPS, HEAD_Y, Path, blend_body, blend_limb, carried_along, look_between
from postures import stand

TURN_FIRST = math.radians(35)  # his way this far off his facing: he turns in place first (and at the end likewise)
SHORT = 0.35                   # m: a way shorter than this is a step or two (step_frames), not a walk
HURRY = 1.6                    # m/s: from this speed a walk is a hurried transfer: its turns made as he steps off
OPEN_STEP = math.radians(20)  # a hurried transfer turning more: his first step with the foot on the side he turns to
TRANSFER_IN = (0.3, 0.3)       # s: ... his facing onto his way over the first and the second a quarter turn
TRANSFER_OUT = (0.45, 0.25)    # s: ... and onto the work likewise, as he pulls up
STOP_SETTLE = 0.2              # s: ... standing after the stop's last step
UPPER_IN = 0.35                # s: from his pose as the walk takes him to the capture's
GRIP_RELAXED = 0.45            # an empty swinging hand's grip (body.py: a finger's joints some 23, 35, 23 degrees)
BACK_SPEED = 0.7               # m/s: his steps backwards (as captured)
STEP_RATE = 1.5                # side steps and steps backwards played this much faster than captured
TURN_TIME = (0.45, 0.35)       # s: a turn in place lasts the first and the second a quarter turn (a mechanic at work,
TURN_RATE_MAX = 2.6            # not a lab walk: the captured turn played up to this much faster, its still ends cut)
TURN_STILL = math.radians(2)   # a captured turn's ends turning less than this from where it starts and ends: cut
RATE_MIN, RATE_MAX = 0.78, 1.3  # a captured step played no slower and no faster than this
RAMP_UP, RAMP_DOWN = 0.8, 0.35  # m/s: his speed's change from one step to the next, starting and stopping
ENDS_SPEED, ENDS_RATE_MAX = 1.1, 1.3  # a walk's start and stop played v / ENDS_SPEED as fast, up to this (more
                                      # looks played fast forward)
EYES = 1.45                    # m: the height of the points he looks at (gait.py's)
CHEST_SWAY_KEEP = 0.35         # of the captured chest's roll from step to step kept (the captures rock the shoulders
                               # and the head up to 6 degrees each way at each step: a mechanic's stay within 2 or 3)
STEADY_S = 1.5                 # s: the chest's slower roll (leaning into a turn) kept as captured
LOOK_AHEAD = 1.4               # m: walking, he looks this far ahead along his way, and half a second's more

# the captured pieces (trial, first frame, end frame at FPS)
START = ('69_03', 14, 108)     # from standing still, then walking at 1 m/s (of the captured starts, the least dip)
STOP = ('Neutral_FW', 2895, 2962)  # walking at about 0.9 m/s: a left step, a right one, a last left one, standing
CRUISE = [('69_01', 45, 118), ('07_06', 0, 105), ('07_12', 0, 62), ('08_06', 0, 74), ('35_20', 0, 41)]
TURNS = [('69_16', 35, 105), ('69_16', 100, 167), ('69_17', 119, 175),      # 90 degrees to his left
         ('69_19', 11, 81), ('69_19', 76, 142), ('69_19', 139, 205)]       # 90 degrees to his right
TURN_HALF = ('69_17', 11, 120)  # 180 degrees to his left
SIDE = ('69_42', 4, 125)       # step and close to his left, four times
BACK = ('69_34', 18, 112)      # backwards from standing, five steps
BACK_STOP = ('69_39', 740, 800)  # walking backwards: a right step, a last left one, standing
# each way of walking: its start, its stop, its steps
RUN_START = ('Neutral_FR', 152, 200)   # a hurried transfer: from standing still into a jog at 1.5 m/s in 0.8 s
READY_DROP = 0.025                     # m: its hips no lower than a ready stance's (_ready)
READY_TILT, READY_LEAN = math.radians(7), math.radians(9)  # a jog's hips and chest no more tilted (_upright)
READY_ARMS, READY_SWING, READY_STRIDE = 15, 0.45, 0.35  # his arms from hanging: frames, radians at a stride of m
JOG_HANDS_OUT = 0.21                   # m: a jog's hands out to their sides at least (_upright)
RUN_STOP = ('Neutral_FR', 2108, 2150)  # from a jog to standing in 0.8 s (from 2122 its arms rise to a T, not his:
RUN_STOP_ARMS = 2122                   # his own hang down instead),
RUN = [('Neutral_FR', 240, 282)] + CRUISE[2:]  # jogs at about 2 m/s, the brisk walks
KINDS = {'ahead': (START, STOP, CRUISE), 'back': (BACK, BACK_STOP, [BACK]), 'hurry': (RUN_START, RUN_STOP, RUN)}


_LIB = {'folder': None, 'lib': None}


def use(folder):
    """The motion capture folder the walks are made of (None: gait.py's walks)."""
    _LIB['folder'] = folder
    _LIB['lib'] = None


def used():
    """The motion capture folder in use (use; None: gait.py's walks)."""
    return _LIB['folder']


def library(solver):
    if _LIB['folder'] is None:
        return None
    if _LIB['lib'] is None or _LIB['lib'].solver is not solver:
        _LIB['lib'] = Library(_LIB['folder'], solver)
    return _LIB['lib']


class Piece:
    """A strip and the frames where a foot comes down in it: [(frame, 'l' or 'r')]."""

    def __init__(self, strip):
        self.strip = strip
        self.strikes = sorted([(k, s) for s in 'lr' for k in strip.strikes(s)])
        self.prog = np.concatenate([[0.0], np.cumsum(np.linalg.norm(strip.step[1:], axis=1))])

    def speed(self, a, b):
        return float(self.prog[b] - self.prog[a]) * FPS / max(1, b - a)


class Library:
    """The captures read once (mocap_read), retargeted on the solver's mechanic (mocap_retarget), cut in pieces."""

    def __init__(self, folder, solver):
        self.folder = folder
        self.solver = solver
        self._src = {}
        self._pieces = {}
        self.cycles = {}
        for kind, (_a, _b, specs) in KINDS.items():
            self.cycles[kind] = [c for c in (self._cycle(x) for x in specs) if c is not None]

    def source(self, trial):
        if trial not in self._src:
            self._src[trial] = read_trial(self.folder, trial)
        return self._src[trial]

    def piece(self, spec, mirror=False):
        key = (spec, mirror)
        if key not in self._pieces:
            trial, a, b = spec
            src = self.source(trial)
            take = rt.take_of(src, self.solver, a, min(b, src.frames), name=trial, relaxed=True)
            strip = mc.strip_of(rt.recentred(take, self.solver))
            self._pieces[key] = Piece(mc.mirrored(strip) if mirror else strip)
        return self._pieces[key]

    def take(self, spec):
        """A capture's frames as they are (mocap_retarget.take_of: the work's own arms and hips, not a walker's)."""
        key = ('take', spec)
        if key not in self._pieces:
            trial, a, b = spec
            src = self.source(trial)
            self._pieces[key] = rt.take_of(src, self.solver, a, min(b, src.frames), name=trial)
        return self._pieces[key]

    def _cycle(self, spec):
        """A cruise piece: its strikes, the speed of its steps (between its first and last strike)."""
        p = self.piece(spec)
        ks = [k for k, _s in p.strikes if k >= mc.JOIN_FRAMES + 1 and k < len(p.strip) - mc.JOIN_FRAMES - 1]
        if len(ks) < 3:
            return None
        return dict(spec=spec, speed=p.speed(ks[0], ks[-1]), piece=p)

    def cycle_for(self, v, kind='ahead'):
        """The cruise piece nearest to speed v (as a ratio)."""
        return min(self.cycles[kind], key=lambda c: abs(math.log(v / c['speed'])))


def read_trial(folder, trial):
    """A trial by its name: 'Neutral_FW' (100STYLE) or '69_01' (CMU, its subject's ASF)."""
    if trial.startswith('Neutral_'):
        return rt.Source(mocap_read.read_bvh('%s/100style/100STYLE/Neutral/%s.bvh' % (folder, trial)), '100style')
    subject = trial.split('_')[0]
    return rt.Source(mocap_read.read_asf_amc('%s/cmu_asfamc/%s.asf' % (folder, subject),
                                             '%s/cmu_asfamc/%s.amc' % (folder, trial)), 'cmu')


# ---- the steps of a walk, chosen for its length and speed

def _step_of(piece, foot):
    """A step of a cruise piece that starts as foot comes down and ends as the other one does: (a, b) frames."""
    ks = piece.strikes
    for i in range(len(ks) - 1):
        k, s = ks[i]
        if s == foot and ks[i + 1][1] != foot and k >= mc.JOIN_FRAMES + 1 and \
                ks[i + 1][0] < len(piece.strip) - mc.JOIN_FRAMES - 1:
            return k, ks[i + 1][0]
    return None


def _plan(lib, S, v, kind):
    """The walk's pieces for a way of S m at v m/s: the start's exit strike, the cruise steps' speeds, the stop's entry
    strike (mirrored or not), and their length; the plan whose length is nearest S (as a ratio)."""
    start_spec, stop_spec, _c = KINDS[kind]
    start, stop = lib.piece(start_spec), lib.piece(stop_spec)
    m = mc.JOIN_FRAMES + 1
    exits = [(k, s) for k, s in start.strikes if k + m < len(start.strip)][:3]
    entries = [(k, s) for k, s in stop.strikes if m <= k < stop.strikes[-1][0]]
    best = None
    rate = ends_rate(v)
    for ka, fa in exits[:2]:
        da = float(start.prog[ka])
        va = start.speed(max(0, ka - 10), ka) * rate
        for kb, fb in entries:
            db = float(stop.prog[-1] - stop.prog[kb])
            vb = stop.speed(max(0, kb - 10), kb) * rate
            for n in range(0, 60):
                speeds = [max(0.6, min(v, va + RAMP_UP * (i + 1), vb + RAMP_DOWN * (n - i))) for i in range(n)]
                d = da + db + sum(_step_length(lib, x, kind) for x in speeds)
                f_end = fa if n % 2 == 0 else ('r' if fa == 'l' else 'l')
                score = abs(math.log(S / d))
                if best is None or score < best[0]:
                    best = (score, ka, fa, speeds, kb, fb != f_end, d)
                if d > S * 1.3:
                    break
    return best


def ends_rate(v):
    """How much faster than captured a walk's start and stop are played for v m/s (a mechanic in a hurry sets off
    and pulls up quicker)."""
    return min(ENDS_RATE_MAX, max(1.0, v / ENDS_SPEED))


def _step_length(lib, v, kind):
    """A cruise step's length at v m/s."""
    c = lib.cycle_for(v, kind)
    p = c['piece']
    a, b = _step_of(p, 'l')
    return float(p.prog[b] - p.prog[a]) * _stride(v, c, _rate(v, c))


def _rate(v, c):
    """How much faster than captured a cruise piece is played for v m/s."""
    return min(RATE_MAX, max(RATE_MIN, v / c['speed']))


def _stride(v, c, rate):
    """A cruise step's length scale at v: what the cadence's change (rate) leaves to the stride."""
    return v / (c['speed'] * rate)


def walk_strip(lib, S, v, kind='ahead', hurried=False):
    """The walk's strip for a way of S m at v m/s (local frames, its own track): a captured start, steps, a stop;
    kind: 'ahead' or 'back' (KINDS); hurried: the stop's standing after its last step cut to STOP_SETTLE."""
    start_spec, stop_spec, _c = KINDS[kind]
    _score, ka, fa, speeds, kb, mirror_stop, _d = _plan(lib, S, v, kind)
    rate_e = ends_rate(v)
    m = mc.JOIN_FRAMES + 1
    start = lib.piece(start_spec).strip.cut(0, min(len(lib.piece(start_spec).strip), ka + m))
    if start_spec == RUN_START:
        start = _ready(lib.solver, start)
    out = mc.retimed(start, rate_e)
    at, foot = int(round(ka / rate_e)), fa
    for x in speeds:
        c = lib.cycle_for(x, kind)
        p = c['piece']
        a, b = _step_of(p, foot)
        rate = _rate(x, c)
        cut = p.strip.cut(a - m, b + m)
        st = mc.retimed(cut, rate, _stride(x, c, rate))
        k_in = int(round(m / rate))
        k_out = int(round((b - a + m) / rate))
        out = mc.joined(out, st, at, k_in)
        at = at + (k_out - k_in)
        foot = 'r' if foot == 'l' else 'l'
    piece = lib.piece(stop_spec, mirror_stop)
    end = min(len(piece.strip), piece.strikes[-1][0] + int(STOP_SETTLE * FPS)) if hurried else None
    cut = piece.strip.cut(kb - m, end)
    if stop_spec == RUN_STOP:
        cut = _arms_down(lib.solver, cut, RUN_STOP_ARMS - RUN_STOP[1] - (kb - m))
    stop = mc.retimed(cut, rate_e)
    out = mc.joined(out, stop, at, int(round(m / rate_e)))
    return _upright(lib.solver, out) if kind == 'hurry' else out


def _upright(solver, strip):
    """A jog carried as a pit man hurries: his trunk leaning into his way, never hunched over (the actor's hips tilted
    and chest bent further than READY_TILT and READY_LEAN: his head would hang at the floor); his hands raised back
    with his trunk about his hips (his arms as the actor holds them on his chest, not pressed into his belly), and
    each at least JOG_HANDS_OUT out to its side (the actor's meet before his belly)."""
    frames = []
    for f in strip.frames:
        b = f.copy()
        b.hips_tilt = _soft_min(f.hips_tilt, READY_TILT, math.radians(3))
        b.lean = _soft_min(f.lean, READY_LEAN, math.radians(3))
        back = (f.hips_tilt - b.hips_tilt) + (f.lean - b.lean)
        if back > 1e-4:
            hips = np.asarray(solver.rest_pelvis, dtype=np.float64) + b.hips     # (his own frame: strip frames)
            turn = axis_angle(np.array([1.0, 0.0, 0.0]), -back)
            b.hand = {s: None if h is None else _turned_limb(h, hips, turn) for s, h in f.hand.items()}
        for s, side in (('l', 1.0), ('r', -1.0)):
            h = b.hand[s]
            if h is not None:
                h = b.hand[s] = Limb(h.pos.copy(), h.pole, h.orient, h.mid)
                h.pos[0] = side * -_soft_min(-side * h.pos[0], -JOG_HANDS_OUT, 0.03)
        frames.append(b)
    return mc.Strip(frames, strip.step, strip.turn, strip.contacts, strip.name)


def _turned_limb(lim, about, turn):
    """A hand target turned by the rotation turn about the point about (its place, pole and orientation)."""
    out = Limb(about + turn @ (lim.pos - about), orient=None if lim.orient is None else
               tuple(turn @ np.asarray(v, dtype=np.float64) for v in lim.orient), mid=lim.mid)
    out.pole = None if lim.pole is None else about + turn @ (lim.pole - about)
    return out


def first_step(strip):
    """The foot a strip steps off with (its first to come down)."""
    return min('lr', key=lambda s: (strip.strikes(s) or [len(strip)])[0])


def _ready(solver, strip):
    """A jog's start as a pit man sets off, from a ready stance: his hips never lower than READY_DROP (the actor's
    wind-up: a crouch; his trunk: _upright), his arms swinging from hanging, opposite
    to his legs (READY_SWING), into the capture's jogging ones over READY_ARMS frames (the actor's come down from his
    T and held before his belly)."""
    frames = []
    for k, f in enumerate(strip.frames):
        b = f.copy()
        b.hips = np.array([b.hips[0], -_soft_min(-b.hips[1], READY_DROP, 0.01), b.hips[2]])
        w = ease(k / READY_ARMS)
        if w < 1.0:
            legs = float(np.clip((f.foot['l'].pos[2] - f.foot['r'].pos[2]) / READY_STRIDE, -1.0, 1.0))
            hang = b.copy()
            hang.hand = {'l': None, 'r': None}
            hang.arm_swing = {'l': -READY_SWING * legs, 'r': READY_SWING * legs}
            hang = solver.resolve(hang).hand
            b.hand = {s: _towards(hang[s], f.hand[s], w) for s in 'lr'}
        frames.append(b)
    return mc.Strip(frames, strip.step, strip.turn, strip.contacts, strip.name)


def _towards(a, b, w):
    """Hand target a blended into b, with b's elbow pole and orientation choices all along (b without them: the
    solver's own, then, from the first frame: never a jump of the elbow as the blend ends)."""
    lim = blend_limb(a, b, w)
    if b.pole is None:
        lim.pole = None
    if b.orient is None:
        lim.orient = None
    return lim


def _soft_min(x, cap, width):
    """x no more than cap: unchanged up to width below it, then easing onto it (no corner in his motion)."""
    if x <= cap - width:
        return x
    return cap - width * math.exp(-(x - cap + width) / width)


def _arms_down(solver, strip, k0, n=8):
    """The strip with its arms from frame k0 on as they were at k0 (in his own frame), lowered to hang as he stands
    over n frames."""
    if k0 >= len(strip):
        return strip
    rest = solver.resolve(stand(solver, np.zeros(3), 0.0)).hand
    frames = list(strip.frames[:max(0, k0)])
    held = strip.frames[max(0, k0)].hand
    for k in range(max(0, k0), len(strip)):
        b = strip.frames[k].copy()
        w = ease((k - k0) / n)
        b.hand = {s: blend_limb(held[s], rest[s], w) for s in 'lr'}
        frames.append(b)
    return mc.Strip(frames, strip.step, strip.turn, strip.contacts, strip.name)


# ---- the interface

def walk_frames(solver, start, points, speed, gait=None, end_yaw=None, upper=None, fn=None, look=None, arms=True,
                plain_end=None):
    """gait.walk_frames from the captures (the module's comment)."""
    lib = library(solver)
    if lib is None:
        import gait as procedural
        return procedural.walk_frames(solver, start, points, speed, gait, end_yaw, upper, fn, look, arms, plain_end)
    start = solver.resolve(start)
    pts = [np.asarray(start.ground, dtype=np.float64)[[0, 2]]]
    for p in points:
        p = np.asarray(p, dtype=np.float64)
        pts.append(p[[0, 2]] if len(p) == 3 else p)
    path = Path(pts)
    S = max(path.length, 1e-3)
    frames = []
    way0 = path.yaw_at(min(S, 0.3))
    hurried = speed >= HURRY and S >= SHORT
    if not hurried and abs(wrap_angle(way0 - start.yaw)) > TURN_FIRST:
        frames += turn_frames(solver, start, way0, fn=fn)
        if frames:
            start = _plain_last(solver, frames, start, fn)
    arrive = path.yaw_at(S)
    yaw1 = arrive if end_yaw is None else end_yaw
    turn_after = not hurried and abs(wrap_angle(yaw1 - arrive)) > TURN_FIRST
    if turn_after:
        yaw1 = arrive
    if S < SHORT:
        frames += step_frames(solver, start, pts[-1], fn=fn)
    else:
        frames += _walk_world(solver, lib, start, path, S, speed, yaw1, upper, fn, look, arms, hurried)
    if turn_after:
        last = _plain_last(solver, frames, start, fn)
        frames += turn_frames(solver, last, end_yaw, fn=fn)
    if plain_end is not None:
        plain_end.append(_plain_last(solver, frames, start, None))
    return frames


def _plain_last(solver, frames, start, fn):
    """The last frame as the man stands, before fn put his hands (fn given): the next piece's start."""
    last = frames[-1]
    return solver.resolve(getattr(last, '_plain', last))


def _walk_world(solver, lib, start, path, S, speed, yaw1, upper, fn, look, arms, hurried=False):
    """The walk's frames along path (start: the man before it, explicit); hurried: a transfer (TRANSFER_IN, _OUT)."""
    strip = walk_strip(lib, S, speed, 'hurry' if hurried else 'ahead', hurried)
    if hurried:
        turn = wrap_angle(path.yaw_at(min(S, 0.3)) - start.yaw)
        if abs(turn) > OPEN_STEP and first_step(strip) != ('l' if turn > 0 else 'r'):
            strip = mc.mirrored(strip)      # (his first step on the side he turns to: no legs crossing)
        a0 = abs(turn) / (math.pi / 2)
        a1 = abs(wrap_angle(yaw1 - path.yaw_at(S))) / (math.pi / 2)
        world = mc.on_path(strip, path, start.yaw, yaw1, turn_in=TRANSFER_IN[0] + TRANSFER_IN[1] * a0,
                           out_time=(TRANSFER_OUT[0] + TRANSFER_OUT[1] * a1, STOP_SETTLE * 0.5))
    else:
        world = mc.on_path(strip, path, start.yaw, yaw1)
    landings = sorted(k for s in 'lr' for k in strip.strikes(s))
    world = _from_his_feet(world, start, landings[0] if landings else len(world) - 1)
    contacts = {s: (strip.contacts[s][0], strip.contacts[s][1]) for s in 'lr'}
    end = path.point(S)
    last = stand(solver, np.array([end[0], 0.0, end[1]]), yaw1).foot if hurried else None
    mocap_plant.plant(world, contacts, solver, first=start.foot, last=last, pivot=hurried)
    world = _steady_chest(rt.under_pelvis(world, solver))
    prog = strip.forward_at()
    k_s = S / max(float(prog[-1]), 1e-6)
    n = len(world)
    out = []
    end = path.point(S)
    last = np.array([end[0], EYES, end[1]]) + forward(yaw1) * 2.0
    for k in range(1, n):
        s = min(S, float(prog[k]) * k_s)
        ahead = path.point(min(S, s + LOOK_AHEAD + 0.5 * speed))
        world[k].look = turned_look(world[k].ground, np.array([ahead[0], EYES, ahead[1]]), last,
                                    window(s, max(0.0, S - 1.2), S), wrap_angle(yaw1 - path.yaw_at(S)))
        b = dressed(world[k], start, k, upper, look, arms, relax=arms and fn is None)
        b._plain = b.copy()
        if fn is not None:
            i = int(np.searchsorted(landings, k, side='right'))
            k0 = landings[i - 1] if i > 0 else 0
            k1 = landings[i] if i < len(landings) else n - 1
            phase = (k - k0) / max(1, k1 - k0)
            b = fn(b, k / (n - 1), s, phase) or b
        out.append(b)
    return out


def _chest_roll(b, side):
    """The rise of a Body's chest's side axis (radians) with this side lean: its roll to the level, his hips turned,
    tilted and rolled under it."""
    C = hips_rotation(b) @ trunk_rotation(b.lean, side, b.twist)
    return math.asin(max(-1.0, min(1.0, float(C[1, 0]))))


def _steady_chest(world):
    """The captured frames with the chest's roll to the level damped from step to step: its part faster than STEADY_S
    kept to CHEST_SWAY_KEEP, by the side lean (a few Newton steps: the roll comes of the hips' turn, tilt and roll
    too), the hips as captured (his shoulders and his head nearly level as he walks, a lean into a turn kept)."""
    if len(world) < 3:
        return world
    roll = np.array([_chest_roll(b, b.side_lean) for b in world])
    slow = rt.smoothed(roll, STEADY_S)
    for b, r, s in zip(world, roll, slow):
        want = s + CHEST_SWAY_KEEP * (r - s)
        for _ in range(4):
            got = _chest_roll(b, b.side_lean)
            slope = (_chest_roll(b, b.side_lean + 1e-3) - got) / 1e-3
            if abs(slope) < 0.2 or abs(want - got) < 1e-4:
                break
            b.side_lean += (want - got) / slope
    return world


def _from_his_feet(world, start, k1):
    """The walk's first step set off from where his feet stand: the capture's body moved by its feet's miss at the
    start, the move eased out by its first landing (k1; a capture's start leaning ahead of its smoothed ground point
    would otherwise stand him ahead of his feet, his knees bent under him)."""
    mid = lambda b: 0.5 * (b.foot['l'].pos + b.foot['r'].pos)
    miss = (mid(start) - mid(world[0])) * np.array([1.0, 0.0, 1.0])
    out = []
    for k, b in enumerate(world):
        u = 1.0 - ease(min(1.0, k / max(1, k1)))
        out.append(b if u <= 0.0 else rt.moved_from(b, b.ground, b.yaw, b.ground + miss * u, b.yaw))
    return out


def dressed(b, start, k, upper, look, arms, relax=False):
    """A captured frame with the man's own: his pose before the piece blended out over UPPER_IN s (his feet and facing
    the capture's, his pelvis and ground point from his own), the load's trunk (upper), the point he looks at, his arms
    held as they were (arms False), what he holds (props, held, grip) as it was; relax: a hand holding nothing eased
    to GRIP_RELAXED over UPPER_IN s."""
    t = k / FPS
    w = window(t, 0.0, UPPER_IN)
    if upper is not None:
        for name in ('lean', 'side_lean', 'twist', 'nod'):
            setattr(b, name, getattr(b, name) + getattr(upper, name))
    if look is not None:
        b.look = np.asarray(look, dtype=np.float64)
    if not arms:
        for s in 'lr':
            b.hand[s] = carried_along(start.hand[s], start, b)
    if w < 1.0:
        o = blend_body(start, b, w)
        o.yaw, o.foot = b.yaw, b.foot
        o.look = turned_look(b.ground, start.look if start.look is not None else b.look, b.look, w,
                             wrap_angle(b.yaw - start.yaw))
        b = o
    # (what he holds and how, and what lies around, as they were: gait.py's; fn changes them)
    b.props, b.held, b.grip = dict(start.props), dict(start.held), dict(start.grip)
    if relax:
        holding = {h[0] for h in start.held.values()}
        for s in 'lr':
            if s not in holding:
                b.grip[s] += (GRIP_RELAXED - b.grip[s]) * w
    return b


def turned_look(ground, la, lb, u, sense=0.0):
    """A point looked at u of the way from la to lb: his eyes turned about the upright through them (the way his body
    turns, sense's sign, when the two are about opposite) and raised or lowered between theirs; never through the
    floor (motion.look_between turns the shortest way, which for two opposite points can be down)."""
    eye = np.asarray(ground, dtype=np.float64) + np.array([0.0, HEAD_Y, 0.0])
    da, db = np.asarray(la, dtype=np.float64) - eye, np.asarray(lb, dtype=np.float64) - eye
    ha, hb = math.hypot(da[0], da[2]), math.hypot(db[0], db[2])
    if min(ha, hb) < 0.05:
        return look_between(ground, la, lb, u)
    ya, yb = math.atan2(da[0], da[2]), math.atan2(db[0], db[2])
    d = wrap_angle(yb - ya)
    if abs(d) > math.radians(150) and sense * d < 0:
        d -= math.copysign(2 * math.pi, d)
    y, h = ya + d * u, ha + (hb - ha) * u
    return eye + np.array([math.sin(y) * h, da[1] + (db[1] - da[1]) * u, math.cos(y) * h])


def turn_frames(solver, start, yaw, fn=None):
    """He turns in place to face yaw (the module's comment)."""
    lib = library(solver)
    start = solver.resolve(start)
    turn = wrap_angle(yaw - start.yaw)
    if abs(turn) < math.radians(4):
        return []
    if abs(turn) > math.radians(135):
        piece = lib.piece(TURN_HALF, mirror=turn < 0)
    else:
        options = [t for t in TURNS if (int(t[0].split('_')[1]) <= 17) == (turn > 0)]
        piece = lib.piece(options[0])
    strip = _turning(piece.strip)
    time = TURN_TIME[0] + TURN_TIME[1] * abs(turn) / (math.pi / 2)
    strip = mc.retimed(strip, min(TURN_RATE_MAX, max(1.0, len(strip) / FPS / time)))
    _pos, yw = strip.track()
    scale = turn / (yw[-1] - yw[0])
    world = mc.placed(strip, start.ground, start.yaw, turn_scale=scale, end=start.ground)
    mocap_plant.plant(world, strip.contacts, solver, first=start.foot, last=stand(solver, start.ground, yaw).foot,
                      turning=True)
    world = _steady_chest(rt.under_pelvis(world, solver))
    out = []
    n = len(world)
    for k in range(1, n):
        b = dressed(_level(world[k]), start, k, None, None, True, relax=fn is None)
        b._plain = b.copy()
        if fn is not None:
            b = fn(b, k / (n - 1), 0.0, 0.0) or b
        out.append(b)
    return out


def step_frames(solver, start, to, end_yaw=None, fn=None):
    """A few steps to a point close by (the module's comment)."""
    lib = library(solver)
    start = solver.resolve(start)
    to = np.asarray(to, dtype=np.float64)
    to = np.array([to[0], 0.0, to[-1]])
    d = to - start.ground
    ahead = float(d[0] * math.sin(start.yaw) + d[2] * math.cos(start.yaw))
    left = float(d[0] * math.cos(start.yaw) - d[2] * math.sin(start.yaw))
    dist = float(math.hypot(ahead, left))
    if abs(left) >= abs(ahead):
        strip = _cut_to(lib.piece(SIDE, mirror=left < 0), dist)
    elif ahead < 0:
        strip = walk_strip(lib, dist, BACK_SPEED, 'back')
    elif dist >= SHORT:
        return walk_frames(solver, start, [to], 1.2, end_yaw=end_yaw, fn=fn)
    else:
        # (a step ahead shorter than any captured start's: gait.py's own, never walk_frames again)
        import gait as procedural
        return procedural.walk_frames(solver, start, [to], 1.2, end_yaw=end_yaw, fn=fn)
    strip = mc.retimed(strip, STEP_RATE)
    world = mc.placed(strip, start.ground, start.yaw, turn_scale=0.0, end=to)
    mocap_plant.plant(world, strip.contacts, solver, first=start.foot, last=stand(solver, to, start.yaw).foot)
    world = _steady_chest(rt.under_pelvis(world, solver))
    out = []
    n = len(world)
    for k in range(1, n):
        b = dressed(_level(world[k]), start, k, None, None, True, relax=fn is None)
        b._plain = b.copy()
        if fn is not None:
            b = fn(b, k / (n - 1), 0.0, 0.0) or b
        out.append(b)
    if end_yaw is not None and abs(wrap_angle(end_yaw - out[-1].yaw)) > math.radians(4):
        out += turn_frames(solver, _plain_last(solver, out, start, None), end_yaw, fn=fn)
    return out


def _cut_to(piece, dist):
    """The piece cut where its travel reaches dist, at the end of a step (both feet flat on the ground: the middle
    of such a time)."""
    pos, _y = piece.strip.track()
    travel = np.linalg.norm(pos[:, [0, 2]], axis=1)
    con = piece.strip.contacts
    both = con['l'][0] & con['l'][1] & con['r'][0] & con['r'][1]
    stands = [(a + b) // 2 for a, b in mocap_plant.runs(both) if a > 0]
    # (a step and its close: only the times his feet are together again)
    apart = {k: float(np.linalg.norm(piece.strip.frames[k].foot['l'].pos - piece.strip.frames[k].foot['r'].pos))
             for k in stands}
    stands = [k for k in stands if apart[k] < min(apart.values()) + 0.1] if stands else stands
    best = min(stands, key=lambda k: abs(travel[k] - dist)) if stands else len(piece.strip) - 1
    return piece.strip.cut(0, best + 1)


def _turning(strip):
    """A captured turn without its still ends (a few frames kept on each side for its first and last steps)."""
    _pos, yw = strip.track()
    moved = np.abs(yw - yw[0]) > TURN_STILL
    left = np.abs(yw[-1] - yw) > TURN_STILL
    a = max(0, int(np.argmax(moved)) - 4)
    b = min(len(strip), len(strip) - int(np.argmax(left[::-1])) + 4)
    return strip.cut(a, b)


def _level(b):
    """A frame looking where the capture's head turns, its eyes level (EYES high, 3 m away)."""
    d = np.asarray(b.look, dtype=np.float64) - b.ground
    b.look = b.ground + forward(math.atan2(d[0], d[2])) * 3.0 + np.array([0.0, EYES, 0.0])
    return b


def as_act(frames):
    """(dur, fn) for motion.Builder.act: the frames appended as they are."""
    n = len(frames)
    return n / FPS, lambda u, t, start: frames[min(n - 1, max(0, int(round(u * n)) - 1))]
