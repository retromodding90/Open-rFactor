# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""The GT set made whole: the rig, every role's story, the clips solved and written with the meshes and maps into
crew.glb (PC) and crew_low.glb (PS Vita), crew.ini and CREDITS.txt.
"""
import copy
import math
import multiprocessing
import os
import time

import numpy as np
from PIL import Image

import importlib

import mocap_walk
import prop_meshes as pm
from anatomy import Anatomy
from body import GRIP_ALONG, GRIP_PALM, PALM_CENTRE, BodySolver
from car import GT, JACK_LIFT
from contact import Hands, fingers_out
from holds import Arms, hold_frames, hold_lines, keep_in_hands, on_way, steady_frames, step_to
from export import Model, channels_of, frame_times
from gt_body import DENTS_TAIL
from gt_drill import belt_again
from hands import HandShape, hold_measures, report as hands_report, wrap_fingers
from limits import Guard, best_clavicles, best_swings
from mathx import axis_angle, ease, slerp
from mechanic import read_parts
from motion import EASE_PEAK, FPS
from props import CONTACTS, TRIGGERS, contact, fixed_nodes, free_nodes
from ranges import Ranges, hand_depths, subtree, within_ranges, wrong_frames
from rig import Pose, Rig
from smooth_steps import Steps, ease_steps
from style import Style

# the roles in the order the port staggers them out of the garage (crew.c STAGGER apart), each its module
ROLES = (('board', 'gt_board'), ('fuel', 'gt_fuel'), ('gun_near', 'gt_wheels'), ('tyres_near', 'gt_wheels'),
         ('gun_far', 'gt_wheels'), ('tyres_far', 'gt_wheels'), ('screen', 'gt_screen'), ('jack', 'gt_jack'),
         ('nose_old', 'gt_body'), ('nose_a', 'gt_body'), ('nose_b', 'gt_body'), ('tail_old', 'gt_body'),
         ('tail_a', 'gt_body'), ('tail_b', 'gt_body'), ('corner_near', 'gt_body'), ('corner_far', 'gt_body'))
BODY_MESHES = ('suit', 'helmet', 'gloves', 'shoes', 'skin')
FINGERS = ('index', 'middle', 'ring', 'pinky', 'thumb')
LOW_GRIP = 0.45  # the PS Vita's model: its fingers fixed this far closed (body.py BodySolver._fingers)
REACH_SMOOTH = 4  # frames each way: the reach assist's smoothing in a clip
REACH_MENDS = 2   # the solver's changes to the smoothed values spread onto their neighbours at most so many times
REACH_MEND_MIN = 0.1  # and only a frame's change of a value by this much or more (radians; metres for the hips)
# the joints whose turn on their parent bone is kept under SPIKE_DEG a frame (despike): a hand's, the neck's and the
# head's, a foot's and its toes'
DESPIKE = ('hand_l', 'hand_r', 'neck_01', 'head', 'foot_l', 'foot_r', 'ball_l', 'ball_r')
SPIKE_DEG = 20.0  # degrees a frame (600 a second)
# the limbs whose swing (the elbow or the knee about the line from the shoulder or the hip to the hand or the foot) is
# kept under SPIKE_DEG a frame (swing_despike): top, middle and end bones, the side's suffix added
LIMBS = (('upperarm_', 'lowerarm_', 'hand_'), ('thigh_', 'calf_', 'foot_'))
SWING_SEEN_M = 0.03  # m: an elbow or a knee this far off its limb's line at least (nearer, its swing is not seen)
SWING_JUMP_DEG = 45.0  # degrees: a swing this fast in a frame is a jump (spread at SPIKE_DEG a frame)
# a frame whose hips are this far off the median of the POP_SPAN frames round them is a pop (body_despike: one frame or
# a few the solver put elsewhere, as a knee on the ground taken out of its reach while he stands up)
POP_M = 0.03
POP_SPAN = 5
POP_PASSES = 3   # the pass again (an eased run can leave its edges off the new median)
# and a few frames the hips jump up or down into and back out of (POP_JUMP_M in a frame each way, at most POP_RUN
# frames apart: wider than the median sees; a man's hips never rise or drop that fast)
POP_JUMP_M = 0.04
POP_RUN = 6
# and a few frames the hips, still, hop aside into and back out of, still again (POP_HOP_M or more in a frame each way,
# at most POP_RUN frames apart, STILL_HOP_M at most in the frames on either side: a man at his work never moves his
# hips 2 cm in a 30th of a second and back; before 14 December 2026 the solver did, in the kneeling men's presses)
POP_HOP_M = 0.015
STILL_HOP_M = 0.005


def make_rig(inputs):
    rig = Rig(os.path.join(inputs, 'mech_pc.glb'), free_nodes())
    solver = BodySolver(rig)
    # the man stood on his shoes' soles (their mesh reaches a little below the skeleton's ground at rest): his ankles
    # and his hips that much higher
    parts = read_parts(os.path.join(inputs, 'mech_pc.glb'), rig, inputs)
    sole = min(float(np.min(p.pos[:, 1])) for p in parts if p.name == 'shoes')
    solver.foot_drop -= sole
    solver.ball_drop -= sole
    solver.rest_pelvis = solver.rest_pelvis - np.array([0.0, sole, 0.0])
    for name, parent, t, r, free in fixed_nodes(solver):
        rig.add_node(name, parent, t, r, free)
    # the glove's shape: each finger stops where it touches what its hand holds
    solver.hands = HandShape(rig, solver.hand_rest, next(p for p in parts if p.name == 'gloves'), PALM_CENTRE)
    # (the car on its wheels or up on its jacks: kept out of both)
    solver.keep_out = lambda pts: np.minimum(GT.body_depth(pts), GT.body_depth(pts, JACK_LIFT))
    # every joint within the human ranges and the limbs clear of one another (limits.py)
    solver.guard = Guard(rig, Anatomy(rig, inputs))
    return rig, solver


def stories(solver, only=None):
    out = []
    for name, module in ROLES:
        if only and name not in only:
            continue
        t0 = time.time()
        st = importlib.import_module(module).make(solver, Style(name), name)
        st.seconds = time.time() - t0
        out.append(st)
    return out


def _smoothed(values):
    """values (one row a frame) smoothed over REACH_SMOOTH frames each way (fewer near the clip's ends, its first and
    last kept: the clips meet as they did)."""
    out = values.copy()
    n = len(values)
    for k in range(1, n - 1):
        r = min(REACH_SMOOTH, k, n - 1 - k)
        w = np.array([r + 1 - abs(j) for j in range(-r, r + 1)], dtype=np.float64)
        out[k] = w @ values[k - r:k + r + 1] / w.sum()
    return out


def smooth_reach(solver, frames):
    """The reach assist's seven values of each frame (BodySolver.pose), what it adds to the body's own smoothed, so
    that a frame's solution never jumps from the next one's; then, REACH_MENDS times, where the solver still changed
    them by REACH_MEND_MIN or more (a frame the smoothed values took into the car, taken back to its own), that change
    smoothed onto its neighbours in turn (a frame alone so changed moved his hips by a hand's breadth from theirs, a
    pop; the solver's small mends of a hand's reach stay as they were, and so does a clip without such a frame)."""
    own = np.array([[b.lean, b.side_lean, b.twist, 0, 0, 0, 0] for b in frames], dtype=np.float64)
    out = own + _smoothed(np.array([solver.pose(b, trunk_only=True) for b in frames]) - own)
    for _ in range(REACH_MENDS):
        change = np.array([solver.pose(b, trunk=t, trunk_only=True) for b, t in zip(frames, out)]) - out
        change[np.abs(change).max(axis=1) < REACH_MEND_MIN] = 0.0
        if not change.any():
            break
        out = out + _smoothed(change)
    return out


def chosen_swings(solver, frames, trunks):
    """Each frame's elbows' and knees' swings (limits.Guard.swing's keys), chosen along the clip from every frame's
    candidates (limits.best_swings: no jump from one side of a limb to the other): the knees first, then the
    clavicles (limits.best_clavicles) and the elbows on the legs as they are chosen (an arm keeps clear of where its
    legs really are)."""
    out = [{} for _ in frames]
    for kind in ('leg', 'clav', 'arm'):
        records = _swing_records(solver, frames, trunks, out)
        for key in sorted({key for r in records for key in r if key[0] == kind}):
            for run in _runs([key in r for r in records]):
                chosen = best_clavicles if kind == 'clav' else best_swings
                for j, phi in zip(run, chosen([records[j][key] for j in run])):
                    out[j][key] = phi
    return out


def _swing_records(solver, frames, trunks, chosen):
    """Each frame's limbs' candidates (limits.Guard.record), the swings already chosen used."""
    g = solver.guard
    records = []
    for k, body in enumerate(frames):
        g.record, g.use = {}, chosen[k]
        solver.pose(body, trunk=trunks[k])
        records.append(g.record)
    g.record, g.use = None, None
    return records


def _runs(present):
    """The runs of consecutive frames where present[k] holds: a list of ranges."""
    out, k = [], 0
    while k < len(present):
        if not present[k]:
            k += 1
            continue
        e = k
        while e < len(present) and present[e]:
            e += 1
        out.append(range(k, e))
        k = e
    return out


def clip_poses(solver, clip):
    """Each frame's rig Pose of a clip, its hooks applied."""
    trunks = smooth_reach(solver, clip.frames)
    swings = chosen_swings(solver, clip.frames, trunks) if solver.guard is not None else None
    if solver.guard is not None:
        solver.guard.track = {}
    for k, body in enumerate(clip.frames):
        if swings is not None:
            solver.guard.use = swings[k]
        pose = solver.pose(body, trunk=trunks[k])
        if swings is not None:
            solver.guard.use = None
        for hook in clip.post:
            pose = hook(k, body, pose, solver) or pose
        yield pose
    if solver.guard is not None:
        solver.guard.track = None


def solve_clip(rig, solver, clip):
    """Each frame's local channels (rig.local) of a clip."""
    return [rig.local(rig.solve(pose)) for pose in clip_poses(solver, clip)]


_WORKER = {}


def _solve_start(inputs, only, mocap):
    # (a process of its own: the walks from the same motion capture as the main process's, or its clips would be
    # gait.py's, other frames than the main process's stories say)
    mocap_walk.use(mocap)
    rig, solver = make_rig(inputs)
    _WORKER['rig'], _WORKER['solver'] = rig, solver
    sts = stories(solver, only)
    _WORKER['clips'] = [clip for st in sts for clip in st.order]
    _WORKER['story'] = {clip.name: st for st in sts for clip in st.order}


def _solve_one(k):
    rig, solver, clip = _WORKER['rig'], _WORKER['solver'], _WORKER['clips'][k]
    sol = [rig.solve(pose) for pose in clip_poses(solver, clip)]
    R, P = body_despike(rig, np.array([s[0] for s in sol]), np.array([s[1] for s in sol]))
    R, P = despike(rig, R, P)
    # (the last pass: every joint within its range, the limbs out of one another)
    R, P = within_ranges(rig, solver.guard.an, R, P, _WORKER.setdefault('ranges', Ranges(rig, solver.guard.an)))
    # (an elbow or a knee that this pass or the solver turned round its limb's line in a frame: eased over a few, never
    # into the body or out of a joint's range)
    R, P = swing_despike(rig, R, P, solver.guard.an)
    # (the old piece's man's drill back in its holster from his hips as these passes left them: gt_drill.py)
    R, P = belt_again(rig, clip, R, P)
    # (every hand back on what it holds: holds.py)
    st = _WORKER['story'][clip.name]
    R, P = keep_in_hands(_WORKER.setdefault('arms', Arms(rig, solver)), st, clip, R, P)
    # (each hand's fingers closed on what it holds, never through it: hands.py)
    holds = hold_frames(st, clip)

    def shape_of(thing, s):
        return contact(thing, s, st.piece_half)
    R, P = wrap_fingers(solver.hands, rig, R, P, clip.frames, holds, shape_of)
    # (and a hand's fingers on the wheel it holds or touches, never into it)
    R, P = fingers_out(rig, R, P, [b.props.get('wheel') for b in clip.frames], _WORKER.setdefault('hands', Hands(rig)))
    # (a jerk these passes left, an arm swung onto what it holds where its hold starts and stopped dead there: the
    # turns of its chain smoothed round it, never a joint out of its range or a limb into the body: smooth_steps.py)
    R, P, jerks, left = ease_steps(_WORKER.setdefault('steps', Steps(rig.parent, rig.names)), R, P,
                                   lambda Rw, Pw: wrong_frames(solver.guard.an, Rw, Pw),
                                   lambda Rw, Pw: hand_depths(solver.guard.an, Rw, Pw),
                                   [{s for s, _g in b.held.values()} | set(sf) for b, sf in
                                    zip(clip.frames, steady_frames(clip))])
    # (a hand still on its way onto what it holds, or away from it, at a hold's ends: not holding it there; the hands'
    # report of the rest)
    way = on_way(_WORKER['arms'], st, clip, R, P)
    held = [{s: v for s, v in h.items() if (f, s) not in way} for f, h in enumerate(holds)]
    # (the tools': a piece's and a wheel's hands lie on surfaces those shapes do not follow)
    return clip.name, R, P, way, [(st.role,) + m for m in hold_measures(
        solver.hands, rig, R, P, held, lambda thing, s: CONTACTS.get((thing, s)), TRIGGERS)], (jerks, left)


def _turn_deg(a, b):
    """The angle (degrees) between two rotation matrices."""
    return math.degrees(math.acos(min(1.0, max(-1.0, (float(np.trace(a.T @ b)) - 1.0) * 0.5))))


def body_despike(rig, R, P):
    """A solved clip's world rotations R and places P with its pops taken out: each run of frames whose hips are POP_M
    off the median of the POP_SPAN frames round them given the whole body eased between the frames on each side
    (every bone's world rotation and place, and what is fixed to them); the clip's first and last frames kept. The
    props' free nodes are left as the story places them (rig.free): never the solver's pops, and the wheel node goes
    from one wheel to the next in a frame, where a crew.ini Carry span starts (eased, its old wheel's start was
    another place)."""
    n = len(R)
    if n < POP_SPAN:
        return R, P
    for _ in range(POP_PASSES):
        R, P, eased = _ease_pops(rig, R, P)
        if not eased:
            break
    return R, P


def _ease_pops(rig, R, P):
    """body_despike's pass: R, P with the pops eased, and whether there was one."""
    n = len(R)
    hips = P[:, rig.index['pelvis']]
    half = POP_SPAN // 2
    mid = np.array([np.median(hips[max(0, f - half):f + half + 1], axis=0) for f in range(n)])
    bad = np.linalg.norm(hips - mid, axis=1) > POP_M
    dy = np.diff(hips[:, 1])
    for f in np.nonzero(np.abs(dy) > POP_JUMP_M)[0]:
        back = [g for g in range(f + 1, min(f + 1 + POP_RUN, len(dy))) if dy[g] * dy[f] < 0
                and abs(dy[g]) > POP_JUMP_M * 0.5]
        if back:
            bad[f + 1:back[0] + 1] = True
    for f, g in _hops(hips):
        bad[f + 1:g + 1] = True
    bad[0] = bad[-1] = False
    body = [j for j in range(R.shape[1]) if j < rig.bones or rig.names[j] not in rig.free]
    legs = [[(rig.index[b + s], subtree(rig, rig.index[b + s])) for b in ('thigh_', 'calf_', 'foot_')] for s in 'lr']
    R, P = R.copy(), P.copy()
    f = 1
    while f < n - 1:
        if not bad[f]:
            f += 1
            continue
        a, b = f - 1, f
        while bad[b]:
            b += 1
        _ease_between(rig, R, P, a, b, body, legs)
        f = b
    return R, P, bool(bad.any())


def _hops(hips):
    """The hips' hops aside and back (POP_HOP_M), from still to still: (f, g) each, the hop between frames f and
    f + 1, its way back between frames g and g + 1."""
    d = np.diff(hips[:, [0, 2]], axis=0)
    step = np.linalg.norm(d, axis=1)
    out = []
    for f in np.nonzero(step > POP_HOP_M)[0]:
        if f > 0 and step[f - 1] > STILL_HOP_M:
            continue
        back = [g for g in range(f + 1, min(f + 1 + POP_RUN, len(d))) if float(np.dot(d[g], d[f])) < 0.0
                and step[g] > POP_HOP_M * 0.5 and (g + 1 >= len(d) or step[g + 1] <= STILL_HOP_M)]
        if back:
            out.append((f, back[0]))
    return out


def _ease_between(rig, R, P, a, b, body, legs):
    """Frames a + 1 to b - 1 of R, P (changed in place) eased from frame a to frame b: each body node's turn on its
    parent eased, the free bones (Root, the hips) in a line, every other node where its parent's turn puts it; then each
    leg's ankle (legs: holds.step_to's) brought onto the line from its place at a to its place at b, its foot's world
    turn eased. (Before 14 December 2026 each node's world turn and place were eased apart: the rotations, all the port
    plays below the hips, put a nose man's stepping foot 12 cm lower than his place said, into the ground, dragged along
    it; eased on their parents alone, his toes still scraped the ground and a planted foot would slide.)"""
    for m in range(a + 1, b):
        u = (m - a) / (b - a)
        for j in body:
            p = rig.parent[j]
            if p < 0:
                R[m, j] = slerp(R[a, j], R[b, j], u)
            else:
                R[m, j] = R[m, p] @ slerp(R[a, p].T @ R[a, j], R[b, p].T @ R[b, j], u)
            if p < 0 or rig.names[j] in rig.free:
                P[m, j] = P[a, j] + (P[b, j] - P[a, j]) * u
            else:
                P[m, j] = P[m, p] + R[m, p] @ rig.rest_t[j]
        for leg in legs:
            fo = leg[2][0]
            step_to(R[m], P[m], leg, P[a, fo] + (P[b, fo] - P[a, fo]) * u, slerp(R[a, fo], R[b, fo], u))


def despike(rig, R, P):
    """A solved clip's world rotations R and places P with each DESPIKE joint's turn on its parent kept under SPIKE_DEG
    a frame: a faster turn (a hand's orientation coming back within the wrist's ranges the other way round, a look
    given anew) spread over the frames around it, eased from the pose before to the pose after (its subtree, the
    fingers and what the hand holds, turned with it); the clip's first and last frames kept."""
    n = len(R)
    if n < 3:
        return R, P
    R, P = R.copy(), P.copy()
    kids = {}
    for c, p in enumerate(rig.parent):
        kids.setdefault(p, []).append(c)
    for name in DESPIKE:
        j, p = rig.index[name], rig.parent[rig.index[name]]
        L = np.swapaxes(R[:, p], 1, 2) @ R[:, j]
        steps = [_turn_deg(L[f], L[f + 1]) for f in range(n - 1)]
        new, f = L.copy(), 0
        while f < n - 1:
            if steps[f] <= SPIKE_DEG:
                f += 1
                continue
            a, b = f, f + 1
            while (b - a) * SPIKE_DEG < EASE_PEAK * _turn_deg(L[a], L[b]) and (a > 0 or b < n - 1):
                a, b = max(0, a - 1), min(n - 1, b + 1)
            for m in range(a + 1, b):
                new[m] = slerp(L[a], L[b], ease((m - a) / (b - a)))
            f = b
        if np.allclose(new, L):
            continue
        sub, todo = [], list(kids.get(j, []))
        while todo:
            c = todo.pop()
            sub.append(c)
            todo.extend(kids.get(c, []))
        for m in range(n):
            was = R[m, j].copy()
            R[m, j] = R[m, p] @ new[m]
            turn = R[m, j] @ was.T
            for c in sub:
                R[m, c] = turn @ R[m, c]
                P[m, c] = P[m, j] + turn @ (P[m, c] - P[m, j])
    return R, P


def _swing_steps(P, t, m, e):
    """A limb's swing frame by frame: the middle joint's offset from the line top -> end (its length) and its signed
    turn about that line from each frame to the next (radians; the last frame 0)."""
    ax = P[:, e] - P[:, t]
    ax = ax / np.maximum(1e-9, np.linalg.norm(ax, axis=1))[:, None]
    off = P[:, m] - P[:, t]
    off = off - ax * np.sum(off * ax, axis=1)[:, None]
    r = np.linalg.norm(off, axis=1)
    u = off / np.maximum(1e-9, r)[:, None]
    a, b = u[:-1], u[1:] - ax[1:] * np.sum(u[1:] * ax[1:], axis=1)[:, None]
    steps = np.arctan2(np.sum(ax[1:] * np.cross(a, b), axis=1), np.sum(a * b, axis=1))
    return r, np.append(steps, 0.0)


def _eased_swing(R, P, a, b, theta, t, e, between, turn_by):
    """R, P's frames a..b (copies) with a limb's swing (top t, end e, the nodes between them turned) eased from its
    turn at a to a's plus turn_by at b."""
    Rw, Pw = R[a:b + 1].copy(), P[a:b + 1].copy()
    for k in range(a + 1, b):
        turn = theta[a] + turn_by * ease((k - a) / (b - a)) - theta[k]
        axis = Pw[k - a, e] - Pw[k - a, t]
        axis = axis / max(1e-9, float(np.linalg.norm(axis)))
        Q = axis_angle(axis, turn)
        Rw[k - a, between] = Q @ Rw[k - a, between]
        Pw[k - a, between] = Pw[k - a, t] + (Pw[k - a, between] - Pw[k - a, t]) @ Q.T
    return Rw, Pw


def swing_despike(rig, R, P, anat):
    """A solved clip's world rotations R and places P with each limb's swing (LIMBS: the elbow or the knee turned
    about the line from the limb's top to its end, the hand or the foot kept as they are) kept under SPIKE_DEG a frame
    where it is seen (SWING_SEEN_M): a faster swing spread over the frames around it, eased (as despike), the way round
    that puts no frame out of a joint's range or a limb into the body (anat: ranges.wrong_frames) that was not; neither
    way can: the jump kept (the solver's own choice of the limb's side)."""
    n = len(R)
    if n < 3:
        return R, P
    R, P = R.copy(), P.copy()
    kids = {}
    for c, p in enumerate(rig.parent):
        kids.setdefault(p, []).append(c)

    def below(j):
        out, todo = {j}, list(kids.get(j, []))
        while todo:
            c = todo.pop()
            out.add(c)
            todo.extend(kids.get(c, []))
        return out
    for top, mid, end in LIMBS:
        for s in 'lr':
            t, m, e = rig.index[top + s], rig.index[mid + s], rig.index[end + s]
            between = sorted(below(t) - below(e))
            r, steps = _swing_steps(P, t, m, e)
            theta = np.concatenate([[0.0], np.cumsum(steps[:-1])])
            spike, jump = math.radians(SPIKE_DEG), math.radians(SWING_JUMP_DEG)
            f = 0
            while f < n - 1:
                if abs(steps[f]) <= jump or min(r[f], r[f + 1]) < SWING_SEEN_M:
                    f += 1
                    continue
                a, b = f, f + 1
                while (b - a) * spike < EASE_PEAK * abs(theta[b] - theta[a]) and (a > 0 or b < n - 1):
                    a, b = max(0, a - 1), min(n - 1, b + 1)
                was = len(wrong_frames(anat, R[a:b + 1], P[a:b + 1]))
                d = theta[b] - theta[a]
                best = None
                for by in (d, d - math.copysign(2.0 * math.pi, d)):
                    Rw, Pw = _eased_swing(R, P, a, b, theta, t, e, between, by)
                    bad = len(wrong_frames(anat, Rw, Pw))
                    if bad <= was and (best is None or bad < best[0]):
                        best = (bad, Rw, Pw)
                if best is not None:
                    R[a:b + 1], P[a:b + 1] = best[1], best[2]
                f = b
    return R, P


def solve_all(inputs, sts, only=None):
    """Every clip of the stories solved on the processor's cores (each process making the same stories, from the
    same motion capture: mocap_walk.used; a clip's solution its own alone): {clip name: (R, P)}, each frame's nodes'
    world rotations and places (rig.solve). A clip solved with other frames than sts's stops it (the stories differ
    from one process to another). Each clip's Clip.on_way set (holds.on_way). The hands' report printed (hands.py).
    """
    clips = [clip for st in sts for clip in st.order]
    # (the longest first: every core busy to the end)
    order = sorted(range(len(clips)), key=lambda k: -len(clips[k].frames))
    workers = max(1, min(len(clips), (os.cpu_count() or 2) - 2))
    # (one thread of the linear algebra's library a process: its own threads would fight the processes for the cores)
    for name in ('OPENBLAS_NUM_THREADS', 'OMP_NUM_THREADS', 'MKL_NUM_THREADS'):
        os.environ[name] = '1'
    solved, ways, hands, jerks = {}, {}, [], np.zeros(2, dtype=int)
    with multiprocessing.Pool(workers, _solve_start, (inputs, only, mocap_walk.used())) as pool:
        for name, R, P, way, measures, both in pool.imap_unordered(_solve_one, order):
            solved[name], ways[name] = (R, P), way
            hands += measures
            jerks += both
    print('the clips\' frames with a jerk (smooth_steps.py): %d before smoothing, %d after' % tuple(jerks))
    # (each hand on what it holds: its palm's middle where it holds it, a handle across the palm, the glove out of it,
    # the fingers closed on a handle: hands.py)
    print('the hands on what they hold:')
    for line in hands_report(hands):
        print('  ' + line)
    for clip in clips:
        clip.on_way = ways[clip.name]
        if len(solved[clip.name][0]) != len(clip.frames):
            raise RuntimeError('%s: %d frames solved, the story has %d (the processes\' stories differ)'
                               % (clip.name, len(solved[clip.name][0]), len(clip.frames)))
    return solved


def role_nodes(rig, st):
    """The nodes a role's clips animate: the body's bones, the props' nodes of its meshes, its own (Story.nodes: the
    wheel it carries, the piece)."""
    nodes = set(range(rig.bones))
    for m in st.meshes:
        for n in pm.MESH_NODES.get(m, ()):
            nodes.add(rig.index[n])
    for n in st.nodes:
        nodes.add(rig.index[n])
    return sorted(nodes)


class Maps:
    """The colour maps: the mechanic's parts', the props' atlas, the gun's (with its team mask)."""

    def __init__(self, inputs):
        self.inputs = inputs
        self.props = pm.atlas()

    def rgb(self, path, side):
        img = Image.open(path).convert('RGB')
        if img.size != (side, side):
            img = img.resize((side, side), Image.LANCZOS)
        return np.asarray(img)


def write_model(path, rig, solver, sts, solved, inputs, low):
    """crew.glb (low 0) or crew_low.glb (low 1)."""
    model = Model(rig, coarse=bool(low))
    maps = Maps(inputs)
    # (the PS Vita's maps a quarter of the PC's side, the suit's half: its men a few hundred pixels high at most)
    side = (lambda s: max(256, s // 4)) if low else (lambda s: s)
    mats = {}
    for part, size in (('suit', 2048), ('helmet', 1024), ('gloves', 1024), ('shoes', 1024), ('skin', 1024)):
        p = os.path.join(inputs, {'suit': 'coveralls', 'helmet': 'helmet', 'gloves': 'gloves', 'shoes': 'shoes',
                                  'skin': 'skin'}[part] + '_diffuse.png')
        mats[part] = model.material('mat_' + part, maps.rgb(p, side(size)), rough=0.85)
    mats['props'] = model.material('mat_props', np.asarray(maps.props.resize(
        (pm.ATLAS // (2 if low else 1),) * 2, Image.LANCZOS)), rough=0.5)
    gun_mask = Image.open(os.path.join(inputs, 'gun_mask.png')).convert('RGB')
    mats['gun'] = model.material('mat_gun', maps.rgb(os.path.join(inputs, 'gun_map.png'), side(1024)),
                                 mask=gun_mask, rough=0.4)
    for part in read_parts(os.path.join(inputs, 'mech_low.glb' if low else 'mech_pc.glb'), rig, inputs):
        names = [rig.names[i] for i in range(rig.bones)]
        if low:
            part = fingers_in_hands(rig, solver, part)
        model.mesh(part.name, part.pos, part.nrm, part.uv, part.joints, part.weights, part.tris, mats[part.name], names)
    for mesh in pm.all_meshes(1 if low else 0, inputs):
        pos, nrm, uv, jnt, wgt, tris = mesh.arrays()
        bind = np.eye(4)
        first = rig.index[mesh.nodes[0]]
        bind[:3, :3] = rig.rest_rot[first]
        bind[:3, 3] = rig.rest_pos[first]
        if mesh.frame_nodes:
            # each vertex in its own node's frame (a rigid prop of several nodes: the gun and its socket)
            p2, n2 = pos.copy(), nrm.copy()
            for k, nd in enumerate(mesh.nodes):
                sel = jnt[:, 0] == k
                i = rig.index[nd]
                p2[sel] = pos[sel] @ rig.rest_rot[i].T + rig.rest_pos[i]
                n2[sel] = nrm[sel] @ rig.rest_rot[i].T
            pos, nrm, bind = p2, n2, None
        model.mesh(mesh.name, pos, nrm, uv, jnt, wgt, tris, mats['gun' if mesh.name == 'prop_gun' else 'props'],
                   mesh.nodes, bind_world=bind)
    for st in sts:
        nodes = [i for i in role_nodes(rig, st) if not (low and rig.names[i].startswith(FINGERS))]
        for clip in st.order:
            frames = solved[clip.name]
            model.clip(clip.name, frame_times(len(frames)), channels_of(rig, frames, nodes), clip.duration)
    model.write(path)


def fingers_in_hands(rig, solver, part):
    """The PS Vita's light model: a part's fingers fixed half closed in its mesh (LOW_GRIP) and skinned to their hand,
    so that its clips need no finger bones (each of them a channel per clip)."""
    pose = Pose()
    for s in 'lr':
        pose.rot['hand_' + s] = rig.rest_rot[rig.index['hand_' + s]]
        solver._fingers(pose, s, LOW_GRIP)
    rot, pos = rig.solve(pose)
    hand = np.arange(rig.bones)
    for i in range(rig.bones):
        if rig.names[i].startswith(FINGERS):
            hand[i] = rig.index['hand_' + rig.names[i][-1]]
    p = np.zeros_like(part.pos)
    nrm = np.zeros_like(part.nrm)
    for k in range(part.joints.shape[1]):
        for j in np.unique(part.joints[:, k]):
            sel = part.joints[:, k] == j
            m = np.eye(4)
            m[:3, :3], m[:3, 3] = rot[j], pos[j]
            m = m @ rig.inverse_bind[j]   # the identity for a bone at rest
            w = part.weights[sel, k][:, None]
            p[sel] += w * (part.pos[sel] @ m[:3, :3].T + m[:3, 3])
            nrm[sel] += w * (part.nrm[sel] @ m[:3, :3].T)
    nrm /= np.maximum(np.linalg.norm(nrm, axis=1, keepdims=True), 1e-9)
    joints, weights = hand[part.joints], part.weights.copy()
    # a vertex's influences on the same hand merged into one
    for k in range(1, joints.shape[1]):
        for m in range(k):
            same = (joints[:, k] == joints[:, m]) & (weights[:, k] > 0)
            weights[same, m] += weights[same, k]
            weights[same, k] = 0.0
            joints[same, k] = 0
    out = copy.copy(part)
    out.pos, out.nrm, out.joints, out.weights = p, nrm, joints, weights
    return out


# A man is ahead of the clips' car (crew.ini Ahead=: the port places him by the real car's front, crew_frame.c
# ahead_place) where his feet are AHEAD_Z past its front, in front of it (within AHEAD_X of its middle) or well ahead
# (AHEAD_FAR_Z); the room the men crossing in front of it take (FrontRoom=) their farthest feet past it and BODY_M.
# The port blends that place in over the second before a span and out over the second after it (AHEAD_BLEND_S): a span
# that ends before the step's end ends AHEAD_END_LEAD earlier than his feet leave, its blend out over by half a second
# after (the new wheel the far carrier stands by its front hub right after rounding the nose keeps its place by him).
AHEAD_Z = 0.10
AHEAD_X = 1.60
AHEAD_FAR_Z = 0.80
BODY_M = 0.30
AHEAD_END_LEAD = 0.5
# (a wheel man's walks of a long repair only, crew_steps.c wheel_home: out of the room, a short box's board man stands
# no farther back for them; before (12 December 2026) the far men's way home round the nose put him 0.75 m back at
# Brianza_JR, into the near gun man's way out)
LONG_REPAIR_STEPS = ('Home', 'Rest', 'Fetch')


def _ahead(body):
    x, z = float(body.ground[0]), float(body.ground[2])
    return z >= AHEAD_Z and (abs(x) <= AHEAD_X or z >= AHEAD_FAR_Z)


def ahead_spans(st):
    """His steps' spans ahead of the clips' car (Ahead=Step:from:to in the step's own seconds, to -1: to its end) and
    the farthest his feet go past its front in front of it (0: never there; a long repair's walks left out)."""
    spans, room = [], 0.0
    for step in STEP_ORDER:
        if step not in st.steps:
            continue
        frames = [f for c in st.steps[step] for f in c.frames[:-1]] + [st.steps[step][-1].frames[-1]]
        on = [k for k, f in enumerate(frames) if _ahead(f)]
        if not on:
            continue
        a, b = on[0] / FPS, (max(on[0] / FPS, on[-1] / FPS - AHEAD_END_LEAD) if on[-1] < len(frames) - 1 else -1.0)
        spans.append('%s:%.3f:%.3f' % (step, a, b))
        if step not in LONG_REPAIR_STEPS:
            room = max([room] + [float(frames[k].ground[2]) + BODY_M for k in on
                                 if abs(float(frames[k].ground[0])) <= AHEAD_X])
    return spans, room


def fist_lines(rig, solver):
    """[Set] FistL=, FistR=: each hand's fist's middle in its bone's frame (where it holds what it holds: the port's
    hands-on-things check, crew_hold.c)."""
    out = []
    for s in 'lr':
        i = rig.index['hand_' + s]
        f0, n0, _ = solver.hand_rest[s]
        p = rig.rest_rot[i].T @ (f0 * GRIP_ALONG + n0 * GRIP_PALM)
        out.append('Fist%s=%.4f,%.4f,%.4f' % (s.upper(), p[0], p[1], p[2]))
    return out


def ini_text(sts, solver, trolley=True):
    ahead, front_room = {}, 0.0
    for st in sts:
        if any(k in ('Kind=Lollipop', 'Kind=Body') for k in st.keys):
            continue
        spans, room = ahead_spans(st)
        if spans:
            ahead[st.role] = 'Ahead=' + ','.join(spans)
        # (the corner men's way round the car's front is their own, out of the others' room)
        if 'Kind=Corner' not in st.keys:
            front_room = max(front_room, room)
    out = ['; Open-rFactor pit crew set, format 1 (docs/PORTING.md, "Animated pit crew").',
           '; Made by tools/pitcrew/make_set.py: every clip, the skeleton\'s use, the props and their maps are the',
           '; generator\'s own, on the MakeHuman mechanic (CREDITS.txt). Licences: pitcrew/LICENSE.md.',
           '; Frame of every point: glTF (right-handed, Y up, metres), the stall at the origin, the car\'s front +Z, '
           'its left +X.',
           '[Set]', 'Name=GT', 'Format=1', 'Model=crew.glb', 'ModelLow=crew_low.glb',
           '; the cars this set is for (~Pit Crew Car Kind: Open the open-wheelers, Closed the others)', 'Kind=Closed',
           '; the GT stop\'s order: the car stays on its wheels while it is fuelled and its windscreen cleaned; the',
           '; jacks and the tyres once the nozzle is out (with ~Pit Crew Sets The Minimum Stop)', 'TyresAfterFuel=1',
           '; the clips are made at the gestures\' own speed: played at that pace (no ~Pit Crew Closed-Wheel Pace)',
           'Pace=1',
           '; the side of the car the clips\' garage is on (Right: -X); the port mirrors the crew for a garage on the '
           'other side', 'Garage=Right']
    for w in ('FL', 'FR', 'RL', 'RR'):
        h = GT.hub(w)
        out.append('Hub%s=%.3f,%.3f,%.3f' % (w, h[0], h[1], h[2]))
    f = GT.filler
    c, n, ax, up, width, length = GT.screen_frame()
    out += ['; the reference car\'s fuel filler (the nozzle at the plug): Anchor=Filler puts it on the real car\'s',
            'Filler=%.3f,%.3f,%.3f' % tuple(f),
            '; its windscreen: middle on the glass, normal (out), width at mid height, length up the glass, its',
            '; middle\'s bulge across, out of its side edges (Anchor=Screen; Glass= points laid on the real glass)',
            'Screen=%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f' % (c[0], c[1], c[2], n[0], n[1], n[2], width, length,
                                                              GT.screen_bulge),
            '; its air jack\'s coupling and its back (Anchor=Jack: the coupling that far inside the real car\'s back)',
            'Jack=%.3f,%.3f,%.3f' % tuple(GT.jack), 'Back=%.3f' % GT.tail_z,
            '; the room the men crossing ahead of its front take there (FrontRoom: a shorter box puts the board man',
            '; back beside the real nose; Ahead= of a role: the spans of his steps placed by the real car front)',
            'FrontRoom=%.3f' % front_room,
            '; the pieces its damage crew replaces: the middle of each end\'s (Piece=Front its nose, Piece=Rear its',
            '; rear wing); the port moves those men by the real car\'s own pieces\' middle',
            'PieceFront=%.3f,%.3f,%.3f' % tuple(0.5 * (GT.front_piece[0] + GT.front_piece[1])),
            'PieceRear=%.3f,%.3f,%.3f' % tuple(0.5 * (GT.rear_wing[0] + GT.rear_wing[1])),
            '; where the rear\'s old piece\'s man mends its dents with no piece to replace: the middle of the car\'s',
            '; tail under the wing (the port moves him to the real car\'s dents there)',
            'DentsRear=%.3f,%.3f,%.3f' % tuple(0.5 * (np.array(DENTS_TAIL[0]) + np.array(DENTS_TAIL[1]))),
            '; the clips\' wheel (its node at its centre, its axle the node\'s x): radius, half width',
            'Tyre=%.3f,%.3f' % (GT.tyre_r, GT.tyre_hw),
            '; the skeleton (arms: upper arm, forearm, hand; legs: thigh, shin, foot, the fuel man lowered to a',
            "; real filler lower than the clips' with his feet where they stand)", 'ArmL=upperarm_l,lowerarm_l,hand_l',
            'ArmR=upperarm_r,lowerarm_r,hand_r', 'LegL=thigh_l,calf_l,foot_l', 'LegR=thigh_r,calf_r,foot_r',
            'Spine=spine_02', 'Hips=pelvis',
            "; the joints the port's life turns over the clips (crew_life.c): the sway, the chest, the shoulders, the",
            '; neck, the head', 'Life=spine_01,spine_03,clavicle_l,clavicle_r,neck_01,head',
            '; the meshes the port dresses in each car\'s colours (~Pit Crew Team Colours)', 'TeamSuit=suit',
            'TeamHelmet=helmet', 'TeamTool=prop_gun',
            '; each hand\'s fist (its middle in the hand\'s frame): where a hand holds what a role\'s HoldL= and',
            '; HoldR= name (each a node, then its clips\' spans clip@from-to: crew_hold.c keeps it in that hand)']
    out += fist_lines(solver.rig, solver)
    for st in sts:
        out += ['', '[Role]', 'Name=%s' % st.role]
        for line in st.keys:
            if line.startswith('Trolley') and not trolley:
                continue
            out.append(line)
        if st.role in ahead:
            out.append(ahead[st.role])
        out += hold_lines(st)
        out.append('Meshes=' + ','.join(list(BODY_MESHES) + st.meshes))
        for step in STEP_ORDER:
            if step in st.steps:
                out.append('%s=%s' % (step, ','.join(c.name for c in st.steps[step])))
    return '\r\n'.join(out) + '\r\n'


STEP_ORDER = ('Garage', 'Out', 'Ready', 'Close', 'Guide', 'Steady', 'Work', 'Hold', 'Screw', 'Signal', 'Move',
              'Work2', 'Hold2', 'Screw2', 'Signal2', 'Mount', 'After', 'Pickup', 'Putaway', 'Steady2', 'Mount2',
              'Go', 'DentsGo', 'Plug', 'Fill', 'Unplug', 'MendIn', 'Mend', 'MendUp', 'Home', 'Rest', 'Fetch',
              'Match', 'Done', 'Release',
              'Await', 'Departed', 'Back', 'End', 'Cancel')
