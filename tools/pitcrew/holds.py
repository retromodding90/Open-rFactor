# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""What the men's hands hold, kept in them: the solved clips' last pass but the fingers', and the spans the port reads
(crew.ini HoldL=, HoldR=; docs/PORTING.md, "Animated pit crew", the seventh review).

A hand holds a thing in a frame of a story when its target is one of the thing's grips (props.py: the wheel gun's
handle and top, the air lance's T handle and pipe, the fuel nozzle's handle and body, the drill's handle and top),
within GRIP_NEAR and GRIP_TURN of it (a blend from one grip to another stays near them), when the thing follows the hand
(Body.held), or when the hand lies on it: its palm within ON_NEAR of a wheel's tyre or of a piece's box and turned to
it, its palm's middle within POLE_NEAR of the board's pole's surface, and its place there still (STILL_ON: a hand on
its way over a wheel's face to its tread passes by it, it does not hold it yet). In a clip at the car's own body (the
old piece's man at his end's dents: Clip.on_car, the reference car's face there as a box) a hand lying on it holds
"car": the port brings it onto the real car's nearest surface (crew_hold.c).

The solver and the passes after it moved a hand off what it holds (a pop eased over the body alone, a wrist brought
back within its range, an arm short of its target): up to 20 cm in the sixth review's clips, the gun floating in the
air beside the hand (the author, 11 December 2026). This pass brings them together again, each frame on its own:
  - a tool moves with the hand that leads it (the right one; the left when it holds it alone), its grip on the hand's;
    a tool fixed where it works (its working point within FIX_NEAR of its place on the car: the gun's socket at a
    nut, the drill's bit at a fastener, the nozzle at the filler, the lance's tip at the valve) stays there, turned
    about the axis it may turn about (the gun about its socket's) towards the hand's turn (ROLL_MAX at most), and the
    hand comes to it by its arm; from one to the other over FIX_RAMP frames;
  - the other hand on the tool, and a hand on a wheel, a piece or the board, comes to its place there by its arm;
  - a hand that steadies a tool without holding it (STEADY: the gun's left on its motor's side) comes to its place on
    the tool as the tool now lies, the tool not turned to it;
  - an arm's move is a two-bone reach of the fist's middle (the elbow bent in its own plane, then the shoulder turned
    to the goal), the hand's own turn kept (its wrist's ranges as the passes left them);
  - an arm too short for its goal (a man walking upright beside the wheel he rolls, his hand on its top): his chest
    turned towards it from his waist (LEAN_MAX at most), eased in and out over FIX_RAMP frames.
"""
import math

import numpy as np

from body import GRIP_ALONG, GRIP_PALM
from car import GT, JACK_LIFT
from contact import wheel_depth
from mathx import ease, slerp, unit
from motion import FPS
from props import (BOARD_POLE, DRILL_BIT, DRILL_RIGHT, GUN_LEFT_SIDE, GUN_RIGHT, GUN_TIP, LANCE_LEFT,
                   LANCE_RIGHT, LANCE_TIP, NOZZLE_LEFT, NOZZLE_RIGHT, air_names, fist_palm, hose_names)
from ranges import subtree

GRIP_NEAR = 0.02      # m: a hand's target this near a grip's fist (and within GRIP_TURN of its turn) holds the thing
GRIP_TURN = 25.0      # degrees
ON_NEAR = 0.035       # m: a palm this near a wheel's tyre or a piece's box, turned to it, lies on it
POLE_NEAR = 0.02      # m: a fist's middle this near the board's pole holds it
SPAN_GAP = 2          # frames: a hold let go this briefly (a blend between two holds) holds on
STILL_ON = 0.006      # m: a hand lying on a thing holds it while its place on it moves less than this a frame
FIX_NEAR = 0.08       # m: a tool's working point this near its place on the car: fixed there
FIX_RAMP = 4          # frames: a tool goes from the hand's to its fixed place over this many
ROLL_MAX = math.radians(40.0)   # the most a fixed tool turns about its axis towards the hand
ELBOW_MIN = math.radians(30.0)  # the elbow's inner angle at its most bent (an arm's reach never folds it further)
REACH_MIN = 0.002     # m: a fist this near its goal is left where it is
LEAN_MAX = math.radians(20.0)   # an arm too short for its goal: his chest turned towards it this much at most
LEAN_NEAR = 0.005                # m: and only when his fist would end farther than this from it
ON_WAY = 0.01                    # m: a fist this far from its place on a thing at a hold's ends is on its way

# each tool's grips by hand, the hand that leads it, its working point and the axis it may turn about there (its own
# frame)
TOOLS = {
    # (the gun led by his right hand alone: his left on its side steadies it, GUN_LEFT_SIDE, not held: taken for a
    # hold, the gun turned about the nut towards it, its handle 0.1 m out of his right hand)
    'gun': ({'r': GUN_RIGHT}, np.array(GUN_TIP), np.array([0.0, 0.0, 1.0])),
    'lance': ({'r': LANCE_RIGHT, 'l': LANCE_LEFT}, np.array([0.0, 0.0, LANCE_TIP]), np.array([0.0, 0.0, 1.0])),
    'hose_00': ({'r': NOZZLE_RIGHT, 'l': NOZZLE_LEFT}, np.zeros(3), np.array([1.0, 0.0, 0.0])),
    'drill': ({'r': DRILL_RIGHT}, np.array(DRILL_BIT), np.array([0.0, 0.0, 1.0])),
}
# the hands that steady a tool without holding it: their places on it (its frame), a hand's target there within
# GRIP_NEAR (before (the coordinator's review of 14 December 2026) the gun man's left, eased with his body's pop as the
# gun came off the nut, came 10 to 22 cm off the gun's side, open in the air)
STEADY = {'gun': {'l': GUN_LEFT_SIDE}}
STEADY_EASE = 6       # frames: a steadying hand eased onto its place and off it over these
# m: and never brought there from farther than this off the story's hand (the tool in his other hand turned another way
# than the story's, as that hand lags a quick move: before (the coordinator's review of 14 December 2026) the far gun
# man's left was pulled 19 cm onto his gun's side as he sat up from his last nut, 37 cm away the next frame)
STEADY_OFF_M = 0.08
# the chains a tool drags at its end (its hose): each point moved by its share of the tool's move, less and less along
CHAINS = {'hose_00': hose_names()[1:], 'lance': air_names()}


def _fixed_places():
    """Each tool's places on the car (the set's frame, the car on its wheels and up on its jacks)."""
    from gt_body import End
    up = np.array([0.0, JACK_LIFT, 0.0])
    nuts = [GT.nut(w, lifted) for w in ('FL', 'FR', 'RL', 'RR') for lifted in (False, True)]
    fasteners = [f + d for e in ('Front', 'Rear') for f in End(e).fasteners + End(e).dents().fasteners
                 for d in (np.zeros(3), up)]
    return {'gun': nuts, 'drill': fasteners, 'hose_00': [GT.filler], 'lance': [GT.jack, GT.jack + up]}


def _turn_deg(a, b):
    return math.degrees(math.acos(min(1.0, max(-1.0, (float(np.trace(a.T @ b)) - 1.0) * 0.5))))


def _target_frame(limb):
    """A hand target's grip frame: its fist's middle and its turn (fingers, palm's normal, their cross); None without
    an orientation."""
    if limb is None or limb.orient is None:
        return None
    f, n = unit(limb.orient[0]), unit(limb.orient[1])
    return limb.pos + f * GRIP_ALONG + n * GRIP_PALM, np.column_stack([f, n, np.cross(f, n)])


def _on_board(fist, turn, s, pos, rot):
    """A hand (its fist, its turn) round the board's pole: its palm's middle on the pole's surface (props.py
    round_grip)."""
    q = rot.T @ (fist_palm(turn, fist, s) - pos)
    return abs(math.hypot(q[0], q[2]) - BOARD_POLE[3]) <= POLE_NEAR


def _box_depth(p, pos, rot, half):
    """How deep a point is inside a box (> 0 inside, < 0 outside)."""
    q = np.abs(rot.T @ (p - pos)) - half
    return float(-np.linalg.norm(np.maximum(q, 0.0))) if np.any(q > 0) else float(-np.max(q))


def _lies_on(depth, fist, turn):
    """A hand (its fist, its turn) on a surface whose depth function is given: its palm near it and turned to it."""
    palm = fist + turn[:, 1] * GRIP_PALM
    dp = depth(palm)
    return abs(dp) <= ON_NEAR and dp > depth(fist)


def hold_frames(st, clip):
    """Each frame's holds: {hand: (thing, grip)}, grip (rotation, place in the thing's frame) for a tool's grip, None
    for a hand that lies on the thing (its target its place)."""
    half = st.piece_half
    on_car = getattr(clip, 'on_car', None)
    out = []
    for b in clip.frames:
        hs = {}
        for s in 'lr':
            for name, (hand, g_in) in b.held.items():
                if hand == s:
                    hs[s] = (name, (g_in[0].T, -g_in[0].T @ g_in[1]))
            tf = _target_frame(b.hand[s])
            if s in hs or tf is None:
                continue
            fist, turn = tf
            for name, (pos, rot) in b.props.items():
                grips = TOOLS[name][0] if name in TOOLS else {}
                g = grips.get(s)
                if g is not None and np.linalg.norm(pos + rot @ g[1] - fist) <= GRIP_NEAR and \
                        _turn_deg(rot @ g[0], turn) <= GRIP_TURN:
                    hs[s] = (name, g)
                elif name == 'wheel' and _lies_on(lambda p: float(wheel_depth(p[None], pos, rot)[0]), fist, turn):
                    hs[s] = (name, None)
                elif name == 'board' and _on_board(fist, turn, s, pos, rot):
                    hs[s] = (name, None)
                elif name == 'piece' and half is not None and on_car is None and \
                        _lies_on(lambda p: _box_depth(p, pos, rot, half), fist, turn):
                    hs[s] = (name, None)
                if s in hs:
                    break
            if s not in hs and on_car is not None and _lies_on(lambda p: _box_depth(p, *on_car), fist, turn):
                hs[s] = ('car', None)
        out.append(hs)
    _keep_still(st, clip, out)
    for f, s in clip.on_way:
        out[f].pop(s, None)
    return out


def _story_place(b, name):
    """Thing name's place in body b of a story: (pos, rot) where it lies, or where the hand that holds it has it; None
    when neither."""
    if name in b.props:
        return b.props[name]
    if name not in b.held:
        return None
    s, g_in = b.held[name]
    tf = _target_frame(b.hand[s])
    if tf is None:
        return None
    g_rot, g_place = g_in[0].T, -g_in[0].T @ g_in[1]
    rot = tf[1] @ g_rot.T
    return tf[0] - rot @ g_place, rot


def steady_frames(clip):
    """Each frame's hands that steady a tool (STEADY): {hand: (tool, its place on the tool, how fully, 0..1)}: fully
    where the story puts the free hand there, eased onto it and off it over the STEADY_EASE frames around while the
    tool is still in his other hand (before (the coordinator's review of 14 December 2026) a hand let go of it in a
    frame, 19 cm onto the story's hand as the story's gun lies a little off the one in his solved hand)."""
    on = []
    for b in clip.frames:
        hs = {}
        for name, by in STEADY.items():
            place = _story_place(b, name)
            for s, g in by.items():
                tf = _target_frame(b.hand[s])
                if place is None or tf is None or any(h == s for h, _ in b.held.values()):
                    continue
                pos, rot = place
                if np.linalg.norm(pos + rot @ g[1] - tf[0]) <= GRIP_NEAR:
                    hs[s] = (name, g[1])
        on.append(hs)
    out = []
    for f, b in enumerate(clip.frames):
        hs = {}
        for e in range(max(0, f - STEADY_EASE), min(len(on), f + STEADY_EASE + 1)):
            w = ease(1.0 - abs(f - e) / (STEADY_EASE + 1.0))
            for s, (name, place) in on[e].items():
                free = not any(h == s for h, _ in b.held.values())
                if free and _story_place(b, name) is not None and w > hs.get(s, (None, None, 0.0))[2]:
                    hs[s] = (name, place, w)
        out.append(hs)
    return out


def _on_place(b, s, name):
    """Where hand s's fist is on thing name in body b: in the thing's frame, and from its middle in the world's (a
    wheel he rolls turns under a hand that stays on its top)."""
    fist = _target_frame(b.hand[s])[0]
    pos, rot = b.props[name]
    return rot.T @ (fist - pos), fist - pos


def _keep_still(st, clip, out):
    """A hand lying on a thing (no grip) holds it only where its place on it stays (STILL_ON) from the frame before or
    the one after: a hand that moves onto it, round it or off it passes by."""
    places = [{s: _on_place(clip.frames[f], s, h[0]) for s, h in hs.items() if h[1] is None and h[0] in
               clip.frames[f].props} for f, hs in enumerate(out)]

    def still(f, g, s):
        if not 0 <= g < len(out) or s not in places[g] or out[g][s][0] != out[f][s][0]:
            return False
        (a0, b0), (a1, b1) = places[f][s], places[g][s]
        return min(float(np.linalg.norm(a1 - a0)), float(np.linalg.norm(b1 - b0))) <= STILL_ON
    drop = [(f, s) for f in range(len(out)) for s in places[f] if not (still(f, f - 1, s) or still(f, f + 1, s))]
    for f, s in drop:
        del out[f][s]


def hold_lines(st):
    """The role's crew.ini lines of what each hand holds (HoldL=, HoldR=): the thing's node, then each span of a clip
    that holds it, clip@from-to (seconds of the clip)."""
    spans = {}
    for clip in st.order:
        frames = hold_frames(st, clip)
        for s in 'lr':
            runs = []
            for f, hs in enumerate(frames):
                name = hs[s][0] if s in hs else None
                if name and runs and runs[-1][0] == name and f - runs[-1][2] <= SPAN_GAP + 1:
                    runs[-1][2] = f
                elif name:
                    runs.append([name, f, f])
            for name, a, b in runs:
                spans.setdefault((s, name), []).append('%s@%.3f-%.3f' % (clip.name, a / FPS, b / FPS))
    return ['Hold%s=%s,%s' % (s.upper(), name, ','.join(items)) for (s, name), items in sorted(spans.items())]


# ---- the pass

class Arms:
    """The rig's arms: each side's bones, their subtrees, each hand's fist from its bone."""

    def __init__(self, rig, solver):
        self.rig = rig
        self.bones = {s: [rig.index[n + s] for n in ('upperarm_', 'lowerarm_', 'hand_')] for s in 'lr'}
        self.below = {j: subtree(rig, j) for s in 'lr' for j in self.bones[s]}
        self.rest = {s: solver.hand_rest[s] for s in 'lr'}
        self.things = {name: subtree(rig, rig.index[name]) for name in TOOLS if name in rig.index}
        self.chains = {name: [rig.index[n] for n in CHAINS[name] if n in rig.index] for name in CHAINS}
        self.places = _fixed_places()
        self.waist = rig.index['spine_01']
        self.chest = subtree(rig, self.waist)

    def grip_frame(self, Rf, Pf, s):
        """Hand s's grip frame now: its fist's middle and its turn (fingers, palm's normal, their cross)."""
        h = self.bones[s][2]
        delta = Rf[h] @ self.rig.rest_rot[h].T
        f0, n0, _ = self.rest[s]
        f, n = delta @ f0, delta @ n0
        return Pf[h] + f * GRIP_ALONG + n * GRIP_PALM, np.column_stack([f, n, np.cross(f, n)])


def _turn_nodes(Rf, Pf, nodes, pivot, Q):
    Rf[nodes] = Q @ Rf[nodes]
    Pf[nodes] = pivot + (Pf[nodes] - pivot) @ Q.T


def _between(a, b):
    """The least turn taking direction a onto direction b."""
    a, b = unit(a), unit(b)
    axis = np.cross(a, b)
    s, c = float(np.linalg.norm(axis)), float(np.dot(a, b))
    if s < 1e-9:
        return np.eye(3)
    k = axis / s
    K = np.array([[0.0, -k[2], k[1]], [k[2], 0.0, -k[0]], [-k[1], k[0], 0.0]])
    ang = math.atan2(s, c)
    return np.eye(3) + math.sin(ang) * K + (1.0 - math.cos(ang)) * (K @ K)


def reach(arms, Rf, Pf, s, goal):
    """Hand s's fist's middle brought to goal by its arm alone (one frame, Rf and Pf changed): its elbow bent in its
    own plane to the goal's distance from the shoulder (ELBOW_MIN to straight), then the shoulder turned to it, the
    hand's turn kept. Returns how far the fist ends from the goal (an arm too short stops on the line to it)."""
    ua, la, ha = arms.bones[s]
    fist, _ = arms.grip_frame(Rf, Pf, s)
    if np.linalg.norm(goal - fist) <= REACH_MIN:
        return float(np.linalg.norm(goal - fist))
    hand_turn = Rf[ha].copy()
    off = fist - Pf[ha]
    wg = goal - off
    S, E, W = Pf[ua].copy(), Pf[la].copy(), Pf[ha].copy()
    a, b = float(np.linalg.norm(E - S)), float(np.linalg.norm(W - E))
    lo = math.sqrt(max(a * a + b * b - 2.0 * a * b * math.cos(ELBOW_MIN), 1e-9))
    d = min(max(float(np.linalg.norm(wg - S)), lo), (a + b) * 0.999)
    hinge = np.cross(E - S, W - E)
    if np.linalg.norm(hinge) < 1e-6:
        hinge = np.cross(E - S, np.array([0.0, -1.0, 0.0]))
    hinge = unit(hinge)
    inner_now = math.acos(min(1.0, max(-1.0, float(np.dot(unit(S - E), unit(W - E))))))
    inner_want = math.acos(min(1.0, max(-1.0, (a * a + b * b - d * d) / (2.0 * a * b))))
    best = None
    for sign in (1.0, -1.0):
        Q = _axis_turn(hinge, sign * (inner_want - inner_now))
        w2 = E + Q @ (W - E)
        err = abs(float(np.linalg.norm(w2 - S)) - d)
        if best is None or err < best[0]:
            best = (err, Q)
    _turn_nodes(Rf, Pf, arms.below[la], E, best[1])
    _turn_nodes(Rf, Pf, arms.below[ua], S, _between(Pf[ha] - S, wg - S))
    _turn_nodes(Rf, Pf, arms.below[ha], Pf[ha].copy(), hand_turn @ Rf[ha].T)
    fist, _ = arms.grip_frame(Rf, Pf, s)
    return float(np.linalg.norm(goal - fist))


def step_to(Rf, Pf, leg, goal, foot_turn):
    """A leg's ankle brought to goal in one frame (Rf and Pf changed), as reach brings a hand: leg (thigh, calf,
    foot nodes, each with the nodes under it), its knee bent in its own plane to the goal's distance from the hip, the
    thigh turned onto the goal, then the foot given foot_turn (its world turn)."""
    (th, below_th), (ca, below_ca), (fo, below_fo) = leg
    H, K, A = Pf[th].copy(), Pf[ca].copy(), Pf[fo].copy()
    a, b = float(np.linalg.norm(K - H)), float(np.linalg.norm(A - K))
    d = min(max(float(np.linalg.norm(goal - H)), abs(a - b) + 1e-3), (a + b) * 0.999)
    hinge = np.cross(K - H, A - K)
    if np.linalg.norm(hinge) < 1e-6:
        hinge = Rf[th][:, 0]
    inner_now = math.acos(min(1.0, max(-1.0, float(np.dot(unit(H - K), unit(A - K))))))
    inner_want = math.acos(min(1.0, max(-1.0, (a * a + b * b - d * d) / (2.0 * a * b))))
    Q = min((_axis_turn(hinge, sign * (inner_want - inner_now)) for sign in (1.0, -1.0)),
            key=lambda q: abs(float(np.linalg.norm(K + q @ (A - K) - H)) - d))
    _turn_nodes(Rf, Pf, below_ca, K, Q)
    _turn_nodes(Rf, Pf, below_th, H, _between(Pf[fo] - H, goal - H))
    _turn_nodes(Rf, Pf, below_fo, Pf[fo].copy(), foot_turn @ Rf[fo].T)


def _axis_turn(axis, ang):
    k = unit(axis)
    K = np.array([[0.0, -k[2], k[1]], [k[2], 0.0, -k[0]], [-k[1], k[0], 0.0]])
    return np.eye(3) + math.sin(ang) * K + (1.0 - math.cos(ang)) * (K @ K)


def _place_tool(arms, Rf, Pf, name, rot, pos):
    """Tool name's node placed at (rot, pos) with what hangs from it, its chain dragged along (less and less)."""
    j = arms.rig.index[name]
    move = pos - Pf[j]
    Q = rot @ Rf[j].T
    own = [n for n in arms.things[name] if n not in arms.chains.get(name, [])]
    _turn_nodes(Rf, Pf, own, Pf[j].copy(), Q)
    Pf[own] += move
    chain = arms.chains.get(name, [])
    for k, n in enumerate(chain):
        Pf[n] += move * (1.0 - (k + 1) / (len(chain) + 1.0))


def _fixed(arms, name, rot, pos):
    work = pos + rot @ TOOLS[name][1]
    return any(np.linalg.norm(work - p) <= FIX_NEAR for p in arms.places.get(name, []))


def _ramp(flags):
    """0..1 a frame: 1 where flagged, falling to 0 over FIX_RAMP frames on either side."""
    n = len(flags)
    out = np.zeros(n)
    for f in np.nonzero(flags)[0]:
        for g in range(max(0, f - FIX_RAMP), min(n, f + FIX_RAMP + 1)):
            out[g] = max(out[g], 1.0 - abs(g - f) / (FIX_RAMP + 1.0))
    return out


def _roll(rot, axis_local, hand_turn, grip_turn):
    """The tool's turn about its own axis (ROLL_MAX at most) that brings its grip's turn nearest the hand's."""
    axis = rot @ axis_local
    best = (_turn_deg(hand_turn, grip_turn), np.eye(3))
    for k in range(-8, 9):
        Q = _axis_turn(axis, ROLL_MAX * k / 8.0)
        d = _turn_deg(hand_turn, Q @ grip_turn)
        if d < best[0]:
            best = (d, Q)
    return best[1]


def _tool_frame(arms, Rf, Pf, name, lead, g, a):
    """Tool name with hand lead on its grip g: placed between where the hand has it (a = 0) and where the story fixed
    it (a = 1, turned about its axis towards the hand); the lead hand's goal returned."""
    j = arms.rig.index[name]
    rot, pos = Rf[j].copy(), Pf[j].copy()
    h_fist, h_turn = arms.grip_frame(Rf, Pf, lead)
    if a > 0.0:
        Q = _roll(rot, TOOLS[name][2], h_turn, rot @ g[0])
        work = pos + rot @ TOOLS[name][1]
        rot = Q @ rot
        pos = work - rot @ TOOLS[name][1]
    g_turn, g_fist = rot @ g[0], pos + rot @ g[1]
    turn = slerp(h_turn, g_turn, a)
    fist = h_fist + (g_fist - h_fist) * a
    t_rot = turn @ g[0].T
    _place_tool(arms, Rf, Pf, name, t_rot, fist - t_rot @ g[1])
    return fist


def _hands_on(arms, Rf, Pf, hs, body, fixed_f):
    """One frame's hands brought onto what they hold (Rf, Pf changed): each tool with the hand that leads it, the
    other hand on it, each hand lying on a thing. Returns the farthest a fist is left from its goal, its goal and its
    hand."""
    worst = (0.0, None, None)
    tools = {}
    for s, (name, g) in hs.items():
        if g is not None and name in TOOLS:
            tools.setdefault(name, {})[s] = g
    for name, by in tools.items():
        lead = 'r' if 'r' in by else 'l'
        goal = _tool_frame(arms, Rf, Pf, name, lead, by[lead], fixed_f.get(name, 0.0))
        worst = max(worst, (reach(arms, Rf, Pf, lead, goal), goal, lead), key=lambda w: w[0])
        j = arms.rig.index[name]
        for s, g in by.items():
            if s != lead:
                goal = Pf[j] + Rf[j] @ g[1]
                worst = max(worst, (reach(arms, Rf, Pf, s, goal), goal, s), key=lambda w: w[0])
    for s, (name, g) in hs.items():
        if g is None or name not in TOOLS:
            tf = _target_frame(body.hand[s])
            if tf is not None:
                worst = max(worst, (reach(arms, Rf, Pf, s, tf[0]), tf[0], s), key=lambda w: w[0])
    return worst


def _lean_need(arms, Rf, Pf, s, goal):
    """The turn of his chest from his waist (a rotation vector, LEAN_MAX at most) that brings hand s's shoulder near
    enough to goal for the arm to reach it: the least whole degree that does, else LEAN_MAX."""
    pivot = Pf[arms.waist].copy()
    axis = np.cross(Pf[arms.bones[s][0]] - pivot, goal - pivot)
    if float(np.linalg.norm(axis)) < 1e-9:
        return np.zeros(3)
    axis = unit(axis)
    for deg in range(1, int(round(math.degrees(LEAN_MAX))) + 1):
        R2, P2 = Rf.copy(), Pf.copy()
        _turn_nodes(R2, P2, arms.chest, pivot, _axis_turn(axis, math.radians(deg)))
        if reach(arms, R2, P2, s, goal) <= LEAN_NEAR:
            break
    return axis * math.radians(deg)


def _leans(arms, frames, clip, R, P, fixed):
    """Each frame's chest turn (rotation vectors) for the arms too short for what they hold, eased in and out over
    FIX_RAMP frames on either side."""
    need = np.zeros((len(frames), 3))
    for f, hs in enumerate(frames):
        if not hs:
            continue
        Rf, Pf = R[f].copy(), P[f].copy()
        miss, goal, s = _hands_on(arms, Rf, Pf, hs, clip.frames[f], {k: v[f] for k, v in fixed.items()})
        if miss > LEAN_NEAR:
            need[f] = _lean_need(arms, Rf, Pf, s, goal)
    out = np.zeros_like(need)
    for f in np.nonzero(np.linalg.norm(need, axis=1))[0]:
        for g in range(max(0, f - FIX_RAMP), min(len(need), f + FIX_RAMP + 1)):
            w = need[f] * (1.0 - abs(g - f) / (FIX_RAMP + 1.0))
            if np.linalg.norm(w) > np.linalg.norm(out[g]):
                out[g] = w
    return out


def keep_in_hands(arms, st, clip, R, P):
    """A solved clip's world rotations R and places P (frames, nodes) with every hand back on what it holds."""
    frames = hold_frames(st, clip)
    if not any(frames):
        return R, P
    steady = steady_frames(clip)
    R, P = R.copy(), P.copy()
    fixed = {}
    for name in TOOLS:
        if name not in arms.rig.index:
            continue
        j = arms.rig.index[name]
        flags = [name in b.props and _fixed(arms, name, R[f, j], P[f, j]) for f, b in enumerate(clip.frames)]
        fixed[name] = _ramp(np.array(flags, dtype=bool))
    leans = _leans(arms, frames, clip, R, P, fixed)
    for f, hs in enumerate(frames):
        ang = float(np.linalg.norm(leans[f]))
        if ang > 0.0:
            _turn_nodes(R[f], P[f], arms.chest, P[f, arms.waist].copy(), _axis_turn(leans[f], ang))
        if hs:
            _hands_on(arms, R[f], P[f], hs, clip.frames[f], {k: v[f] for k, v in fixed.items()})
        for s, (name, place, w) in steady[f].items():
            if s not in hs and name in arms.rig.index:
                j = arms.rig.index[name]
                goal = P[f, j] + R[f, j] @ place
                if np.linalg.norm(goal - _target_frame(clip.frames[f].hand[s])[0]) > STEADY_OFF_M:
                    continue
                fist = arms.grip_frame(R[f], P[f], s)[0]
                reach(arms, R[f], P[f], s, fist + (goal - fist) * w)
    return R, P


def hold_misses(arms, st, clip, R, P):
    """Each hand's hold in each frame of a solved clip: (thing, hand, frame, how far its fist is from where it holds
    the thing (m), its turn off the grip's (degrees; 0 on a wheel, a piece or the board))."""
    out = []
    for f, hs in enumerate(hold_frames(st, clip)):
        for s, (name, g) in hs.items():
            fist, turn = arms.grip_frame(R[f], P[f], s)
            if g is not None:
                j = arms.rig.index[name]
                out.append((name, s, f, float(np.linalg.norm(P[f, j] + R[f, j] @ g[1] - fist)),
                            _turn_deg(R[f, j] @ g[0], turn)))
            else:
                tf = _target_frame(clip.frames[f].hand[s])
                if tf is not None:
                    out.append((name, s, f, float(np.linalg.norm(tf[0] - fist)), 0.0))
    return out


def on_way(arms, st, clip, R, P):
    """The (frame, hand) pairs at either end of each hold of a solved clip where the fist is not on its thing yet, or
    any more (ON_WAY): the hand on its way there or away (Clip.on_way: its hold starts or ends where it is on it). A
    hand alone on a tool places it (on it by its own grip) and says nothing of whether it has come onto it."""
    frames = hold_frames(st, clip)
    miss = {(f, s): (name, d) for name, s, f, d, _ in hold_misses(arms, st, clip, R, P)}

    def alone(f, s):
        name, g = frames[f][s]
        other = frames[f].get('r' if s == 'l' else 'l')
        return g is not None and (other is None or other[0] != name)
    out = set()
    for s in 'lr':
        runs = []
        for f in sorted(f for f, h in miss if h == s):
            if runs and f == runs[-1][-1] + 1 and miss[(f, s)][0] == miss[(runs[-1][-1], s)][0]:
                runs[-1].append(f)
            else:
                runs.append([f])
        for run in runs:
            for ends in (run, run[::-1]):
                for f in ends:
                    if alone(f, s):
                        continue
                    if miss[(f, s)][1] <= ON_WAY:
                        break
                    out.add((f, s))
    return out
