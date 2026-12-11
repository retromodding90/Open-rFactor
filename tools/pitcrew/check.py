# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""Measures the GT set's clips against the generator's criteria, on the poses it writes (a check, never shipped).

    python -I tools/pitcrew/check.py --inputs <folder> [--only role,role] [--model <crew.glb folder>]

Prints, for every clip the generator makes (the same stories as make_set.py, solved the same way):
  - the feet: how far a planted foot slides (its heel, and its ball where the forefoot stands and turns, each while
    it is on the ground; the toes' tip turning round the ball as he pivots on it said apart), whether a walk's steps
    land on the heel and leave from the toe;
  - the turns: how fast his facing turns and its angular acceleration (empty-handed, carrying), every joint's speed
    and acceleration on its parent bone, a rotation flipped (check_motion.py);
  - the knees: none bent backwards (hyperextended);
  - the ground: the skinned meshes' lowest point (the low model's, every other frame);
  - the gait: walk or run by the speed (a run has a flight, a walk none), the steps to start and to stop, the trunk
    leaning into a turn with the head leading it, the arms swinging opposite to the legs, the run out to the car and
    the walk back;
  - the loads: the trunk and knees while a wheel or a piece is carried, the two men of a piece in step;
  - the hands: how far a hand ends from the target its clip gives it (wrist), the gun's buzz in the wrist and forearm
    and its socket's turns;
  - the car: how deep a man's body, gloves or cloth go into the reference car (car.py's outline); the windscreen
    man's cloth on the glass as he rubs it (how far its face is off the glass, never through it);
  - the wheels: how deep a man's body or gloves go into the wheel he handles (its tread's shoulders rounded);
  - the paths: the walks out and back of two men that cross, and how far apart in time (the port staggers the men);
  - each man's own style (his cadence and stride); the PS Vita's model's triangles.
The men's distance from one another during a stop is the port's journal's ("pitcrew: crew 0 nearest men").
"""
import argparse
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import check_anatomy  # noqa: E402
import check_motion  # noqa: E402
import gt_set  # noqa: E402
import mocap_walk  # noqa: E402
import prop_meshes as pm  # noqa: E402
from car import GT, JACK_LIFT  # noqa: E402
from contact import wheel_depth  # noqa: E402
from mechanic import read_parts  # noqa: E402
from gait import RUN_SPEED  # noqa: E402
from mathx import runs, wrap_angle  # noqa: E402
from motion import FPS  # noqa: E402
from check_motion import facing_of  # noqa: E402
from preview import Skins  # noqa: E402

CONTACT_Y = 0.02   # m: a heel or a toe (its sole) this low is on the ground
STANCE_MIN = 5     # frames: that long at least (a swinging foot's toes pass 1 to 2 cm over the ground in the middle
                   # of its swing, a frame or three: no landing)
STEP_FRAMES = 10   # frames: about a step's time (a third of a second)
SLIP_LIMIT = 0.03  # m: a planted heel's or toe's slip past this is listed
KNEE_DOWN_Y = 0.13  # m: a knee joint this low is on the ground (postures.py kneel: 0.088)
STAGGER = 0.35     # s: the port's men out of the garage this far apart (crew_internal.h STAGGER)
BODY = ('suit', 'helmet', 'shoes', 'skin')
NO_CAR = ('Garage', 'Out', 'Ready', 'Back', 'End')   # the steps without the car in the stall
WEIGHTS = {'wheel': 'a GT wheel and tyre, about 23 kg', 'piece': 'a nose or a rear wing, 8 to 15 kg'}


class Clipped:
    """A solved clip's arrays: each node's world rotation R[f, n] and place P[f, n], its Body frames."""

    def __init__(self, rig, role, clip, solved, step=''):
        self.role = role
        self.step = step
        self.clip = clip
        self.name = clip.name
        self.frames = clip.frames
        self.R = np.array([s[0] for s in solved])
        self.P = np.array([s[1] for s in solved])
        self.rig = rig

    def node(self, name):
        return self.P[:, self.rig.index[name]]

    def point(self, name, local):
        i = self.rig.index[name]
        return np.einsum('fij,j->fi', self.R[:, i], local) + self.P[:, i]

    def pelvis_speed(self):
        p = self.node('pelvis')[:, [0, 2]]
        if len(p) < 2:
            return np.zeros(1)
        return np.linalg.norm(np.diff(p, axis=0), axis=1) * FPS

    def travel_speed(self):
        """His speed over the ground, the hips' sway within a step taken out (averaged over a step's time)."""
        v = self.pelvis_speed()
        n = min(len(v), STEP_FRAMES)
        return np.convolve(v, np.ones(n) / n, mode='same')


def foot_points(rig, sole):
    """Each foot's heel, toe and ball on the shoe's sole (sole: its height at rest), each in its bone's frame (from
    the rest pose: the sole's back under the ankle, its front ahead of the ball, the ball under the toes' joint)."""
    out = {}
    for s in 'lr':
        f, b = rig.index['foot_' + s], rig.index['ball_' + s]
        heel = np.array([rig.rest_pos[f][0], sole, rig.rest_pos[f][2] - 0.05])
        toe = np.array([rig.rest_pos[b][0], sole, rig.rest_pos[b][2] + 0.05])
        ball = np.array([rig.rest_pos[b][0], sole, rig.rest_pos[b][2]])
        out[s] = (rig.rest_rot[f].T @ (heel - rig.rest_pos[f]), rig.rest_rot[b].T @ (toe - rig.rest_pos[b]),
                  rig.rest_rot[b].T @ (ball - rig.rest_pos[b]))
    return out


def is_gait(c):
    v = c.pelvis_speed()
    return len(v) > 10 and float(np.mean(v)) > 0.6


def feet(clips, fp):
    """Slip of a planted heel or forefoot (its ball: where it stands and turns as he pivots on it; the toes' tip
    sweeping round it then, said apart); heel strikes and toe offs of the walks."""
    slips, worst, over = [], (0.0, ''), {}
    sweep = (0.0, '')
    strikes = [0, 0]
    offs = [0, 0]
    for c in clips:
        for s in 'lr':
            heel = c.point('foot_' + s, fp[s][0])
            toe = c.point('ball_' + s, fp[s][1])
            ball = c.point('ball_' + s, fp[s][2])
            for low, pts in ((heel, heel), (toe, ball)):
                for a, b in runs(low[:, 1] < CONTACT_Y):
                    if b - a < STANCE_MIN:
                        continue
                    d = float(np.max(np.linalg.norm(pts[a:b, [0, 2]] - pts[a, [0, 2]], axis=1)))
                    slips.append(d)
                    if d > worst[0]:
                        worst = (d, '%s %s frames %d-%d' % (c.name, s, a, b))
                    if d > SLIP_LIMIT:
                        over[c.name] = max(over.get(c.name, 0.0), d)
                    if pts is ball:
                        tip = float(np.max(np.linalg.norm(toe[a:b, [0, 2]] - toe[a, [0, 2]], axis=1)))
                        if tip > sweep[0]:
                            sweep = (tip, '%s %s frames %d-%d' % (c.name, s, a, b))
            if not is_gait(c):
                continue
            low = np.minimum(heel[:, 1], toe[:, 1]) < CONTACT_Y
            for a, b in runs(low):
                if b - a < STANCE_MIN:
                    continue
                if a > 0:
                    strikes[0] += 1
                    strikes[1] += heel[a, 1] < toe[a, 1] - 0.003
                if b < len(low):
                    offs[0] += 1
                    offs[1] += toe[b - 1, 1] < heel[b - 1, 1] - 0.003
    slips = np.array(slips) if slips else np.zeros(1)
    print('feet: %d stances; slip max %.1f mm (%s), 95%% %.1f mm, mean %.1f mm' % (
        len(slips), worst[0] * 1000, worst[1], np.percentile(slips, 95) * 1000, np.mean(slips) * 1000))
    print('feet: %d stances past %.0f mm, in %s' % (
        int(np.sum(slips > SLIP_LIMIT)), SLIP_LIMIT * 1000,
        ', '.join('%s %.0f' % (n, d * 1000) for n, d in sorted(over.items(), key=lambda x: -x[1])) or 'none'))
    print("feet: the toes' tip round the ball as he stands on it (a pivot) %.1f mm at most (%s)" % (
        sweep[0] * 1000, sweep[1]))
    print('feet: walks and runs: heel strike %d of %d landings, toe off %d of %d lifts' % (
        strikes[1], strikes[0], offs[1], offs[0]))


def knees(clips):
    """A knee bent backwards: the shin turned from the thigh's line the wrong way about the knee's hinge (the thigh's
    own left-right axis)."""
    worst, frames, total = (0.0, ''), 0, 0
    for c in clips:
        for s in 'lr':
            hip, knee, ankle = c.node('thigh_' + s), c.node('calf_' + s), c.node('foot_' + s)
            i = c.rig.index['thigh_' + s]
            hinge = np.einsum('fij,j->fi', c.R[:, i], c.rig.rest_rot[i].T @ np.array([1.0, 0.0, 0.0]))
            a, b = hip - knee, ankle - knee
            cosang = np.sum(a * b, axis=1) / np.maximum(np.linalg.norm(a, axis=1) * np.linalg.norm(b, axis=1), 1e-9)
            bend = 180.0 - np.degrees(np.arccos(np.clip(cosang, -1, 1)))
            turn = np.cross(knee - hip, ankle - knee)
            turn /= np.maximum(np.linalg.norm(turn, axis=1, keepdims=True), 1e-9)
            back = (np.sum(turn * hinge, axis=1) < -0.5) & (bend > 0.5)
            total += len(bend)
            frames += int(np.sum(back))
            if np.any(back) and float(np.max(bend[back])) > worst[0]:
                worst = (float(np.max(bend[back])), c.name)
    print('knees: hyperextended (> 0.5 deg backwards) in %d of %d leg frames%s' % (
        frames, total, ', the most %.1f deg (%s)' % worst if frames else ''))


def skinned(skins, c, f, names):
    """The vertices of the meshes named at frame f of a clip."""
    tris = skins.posed((c.R[f], c.P[f]), names)
    return {n: t.reshape(-1, 3) for n, (t, _col) in zip([i[0] for i in skins.items if i[0] in names], tris)}


def into_wheel(v, wheel, deep, label):
    """How deep a man's skinned body and gloves (v: skinned's) go into the wheel he handles (contact.py's wheel:
    its tread's shoulders rounded), the deepest kept in deep[part] = (depth, where, frames past 10 mm)."""
    for part, names in (('body', BODY), ('gloves', ('gloves',))):
        if not any(n in v for n in names):
            continue
        d = float(np.max(wheel_depth(np.concatenate([v[n] for n in names if n in v]), *wheel)))
        worst, where, past = deep[part]
        deep[part] = (max(worst, d), label if d > worst else where, past + (d > 0.01))


def ground_and_car(clips, skins, roles):
    """The lowest skinned point of each clip (a man, his props, a wheel while his clip handles it); the deepest point
    of a man in the car while it is in the stall, his body and his gloves; and in the wheel he handles."""
    low, worst_low = [], (1.0, '')
    deep = {'body': (0.0, ''), 'gloves': (0.0, ''), 'cloth': (0.0, '')}
    wheel = {'body': (0.0, '', 0), 'gloves': (0.0, '', 0)}
    seen = 0
    for c in clips:
        st = roles[c.role]
        lo = 1.0
        for f in range(0, len(c.frames), 2):
            names = set(BODY) | {'gloves'} | set(st.meshes) | ({'wheel'} if 'wheel' in c.frames[f].props else set())
            v = skinned(skins, c, f, names)
            lo = min(lo, min(float(np.min(a[:, 1])) for a in v.values()))
            if 'wheel' in c.frames[f].props:
                into_wheel(v, c.frames[f].props['wheel'], wheel, '%s frame %d' % (c.name, f))
                seen += 1
            if c.step in NO_CAR:
                continue
            for part, names in (('body', BODY), ('gloves', ('gloves',)), ('cloth', ('prop_cloth',))):
                if not any(n in v for n in names):
                    continue
                pts = np.concatenate([v[n] for n in names if n in v])
                # (a clip does not know whether the car stands on its wheels or on its jacks: inside in both)
                d = float(np.max(np.minimum(GT.body_depth(pts), GT.body_depth(pts, JACK_LIFT))))
                if d > deep[part][0]:
                    deep[part] = (d, '%s frame %d' % (c.name, f))
        low.append(lo)
        if lo < worst_low[0]:
            worst_low = (lo, c.name)
    under = sum(1 for v in low if v < -0.01)
    print('ground: lowest skinned point %.1f mm (%s); %d of %d clips below -10 mm' % (
        worst_low[0] * 1000, worst_low[1], under, len(low)))
    print('car: deepest body point inside the reference car %.1f mm (%s); gloves %.1f mm (%s); cloth %.1f mm (%s)' % (
        deep['body'][0] * 1000, deep['body'][1], deep['gloves'][0] * 1000, deep['gloves'][1],
        deep['cloth'][0] * 1000, deep['cloth'][1]))
    print('wheels: deepest point of a man in the wheel he handles: body %.1f mm (%s), gloves %.1f mm (%s); frames past '
          '10 mm: %d and %d of %d' % (wheel['body'][0] * 1000, wheel['body'][1], wheel['gloves'][0] * 1000,
                                      wheel['gloves'][1], wheel['body'][2], wheel['gloves'][2], seen))


def on_glass(clips, roles):
    """The windscreen man's cloth while he rubs the glass (his Fill clip): its face's height over the reference glass
    (along the glass's normal), at most, at least and how often within 1 cm (roles: the stories, by role)."""
    n_y = float(GT.screen_point(0.0, 0.5)[1][1])
    for c in clips:
        if c.step != 'Fill' or 'prop_cloth' not in roles[c.role].meshes:
            continue
        p = c.node('cloth')
        h = (p[:, 1] - GT.glass_y(p[:, 0], p[:, 2])) * n_y
        print('glass: %s: the cloth\'s face over the glass %.1f to %.1f mm, within 1 cm in %.0f %% of %d frames' % (
            c.name, float(np.min(h)) * 1000, float(np.max(h)) * 1000, 100.0 * float(np.mean(np.abs(h) <= 0.01)),
            len(h)))


def hands(clips):
    """How far each wrist ends from the target its clip gives it."""
    errs, worst = [], (0.0, '')
    for c in clips:
        for s in 'lr':
            w = c.node('hand_' + s)
            for f, b in enumerate(c.frames):
                lb = b.hand[s]
                if lb is None:
                    continue
                e = float(np.linalg.norm(w[f] - lb.pos))
                errs.append(e)
                if e > worst[0]:
                    worst = (e, '%s %s frame %d' % (c.name, s, f))
    errs = np.array(errs) if errs else np.zeros(1)
    print('hands: %d hand targets; within 1 cm: %.1f %%; 95%% %.1f mm, max %.1f mm (%s)' % (
        len(errs), 100.0 * np.mean(errs <= 0.01), np.percentile(errs, 95) * 1000, worst[0] * 1000, worst[1]))


def landings(c, fp):
    """The frames a foot comes down (either foot), and the frames with both feet off the ground (a knee on the ground
    holds him up too)."""
    lows, knees = [], []
    for s in 'lr':
        y = np.minimum(c.point('foot_' + s, fp[s][0])[:, 1], c.point('ball_' + s, fp[s][1])[:, 1])
        lows.append(y < CONTACT_Y)
        knees.append(c.node('calf_' + s)[:, 1] < KNEE_DOWN_Y)
    down = sorted(a for low in lows for a, b in runs(low) if a > 0 and b - a >= STANCE_MIN)
    return down, ~(lows[0] | lows[1] | knees[0] | knees[1])


def trunk_axis(c):
    a = c.node('neck_01') - c.node('pelvis')
    return a / np.maximum(np.linalg.norm(a, axis=1, keepdims=True), 1e-9)


def gait(clips, fp):
    """Walk or run by the speed; the steps to start and to stop; the lean into the turns and the head leading them;
    the arms against the legs."""
    wrong, n, starts, stops = [], 0, [], []
    lean_ok = lean_n = head_ok = head_n = 0
    corr = []
    for c in clips:
        if not is_gait(c):
            continue
        n += 1
        v = c.pelvis_speed()
        down, flight = landings(c, fp)
        run = np.mean(flight) > 0.05
        top = float(np.max(c.travel_speed()))
        if run != (top >= RUN_SPEED):
            wrong.append('%s (%.1f m/s, flight %.0f %%)' % (c.name, top, 100 * np.mean(flight)))
        # each walk of the clip from rest to rest: the steps before its top speed and after it
        for a, b in runs(v > 0.15):
            if b - a < 15 or float(np.max(v[a:b])) < 0.8:
                continue
            top = a + np.flatnonzero(v[a:b] >= 0.9 * np.max(v[a:b]))
            starts.append(sum(1 for d in down if a <= d <= top[0]))
            stops.append(sum(1 for d in down if top[-1] < d <= b + 2))
        p = c.node('pelvis')
        vel = np.gradient(p[:, [0, 2]], 1.0 / FPS, axis=0)
        head = np.arctan2(vel[:, 0], vel[:, 1])
        w = np.gradient(np.unwrap(head), 1.0 / FPS)
        left = np.stack([np.cos(head), np.zeros_like(head), -np.sin(head)], axis=1)
        side = np.sum(trunk_axis(c) * left, axis=1)
        lead = wrap_angle(facing_of(c, 'head') - facing_of(c, 'pelvis'))
        turn = (np.abs(w) > 0.6) & (np.linalg.norm(vel, axis=1) > 0.8)
        lean_n += int(np.sum(turn))
        lean_ok += int(np.sum(turn & (np.sign(w) * side > 0)))
        head_n += int(np.sum(turn))
        head_ok += int(np.sum(turn & (np.sign(w) * lead > 0)))
        # the left arm swinging free while he walks (not running, his left hand on nothing)
        free = np.array([b.hand['l'] is None for b in c.frames])[1:] & (v > 0.8) & ~flight[1:]
        if np.sum(free) > 15:
            fwd = np.stack([np.sin(head), np.zeros_like(head), np.cos(head)], axis=1)[1:][free]
            hand = np.sum((c.node('hand_l')[1:][free] - p[1:][free]) * fwd, axis=1)
            foot = np.sum((c.node('foot_l')[1:][free] - p[1:][free]) * fwd, axis=1)
            if np.std(hand) > 1e-3 and np.std(foot) > 1e-3:
                corr.append(float(np.corrcoef(hand, foot)[0, 1]))
    print('gait: %d walking or running clips; walk/run not by the speed: %s' % (n, ', '.join(wrong) or 'none'))
    print('gait: steps to start %s, to stop %s' % (span(starts), span(stops)))
    print('gait: turns: trunk leaning into the turn %d of %d frames, head leading %d of %d' % (
        lean_ok, lean_n, head_ok, head_n))
    print('gait: free left arm against the left leg: correlation %s over %d clips (-1 opposite)' % (
        '%.2f mean, %.2f worst' % (np.mean(corr), np.max(corr)) if corr else '-', len(corr)))


def span(vals):
    return '%d to %d' % (min(vals), max(vals)) if vals else '-'


def speeds(by_step):
    """Each role's highest speed out of the garage as the car comes in, to the car once it is in (his first move
    then) and back to the garage; the roles that run out (RUN_SPEED and over)."""
    out, ran, back_run = [], [], []
    for role, steps in by_step.items():
        v = []
        for names in (('Out',), ('Close', 'Go', 'Guide'), ('Back',)):
            c = next((steps[s][0] for s in names if s in steps), None)
            v.append(float(np.max(c.travel_speed())) if c is not None and len(c.frames) > 1 else 0.0)
        out.append('%s %.1f/%.1f/%.1f' % (role, v[0], v[1], v[2]))
        if v[0] >= RUN_SPEED:
            ran.append(role)
        if v[2] >= RUN_SPEED:
            back_run.append(role)
    print('speeds (m/s, out as the car comes in / to the car once it is in / back to the garage): ' + ', '.join(out))
    print('speeds: %d of %d roles run out (%s); %d run back (%s)' % (len(ran), len(by_step), ', '.join(ran),
                                                                    len(back_run), ', '.join(back_run) or 'none'))


def loads(clips, fp, by_step):
    """The trunk and the knees under a load carried; the two men of a piece in step."""
    for thing in ('wheel', 'piece'):
        lean, knee = [], []
        for c in clips:
            if not is_gait(c):
                continue
            held = np.array([thing in b.held for b in c.frames])
            if not held.any():
                continue
            a = trunk_axis(c)[held]
            fwd = facing_of(c, 'pelvis')[held]
            f = np.stack([np.sin(fwd), np.zeros_like(fwd), np.cos(fwd)], axis=1)
            lean.extend(np.degrees(np.arcsin(np.clip(np.sum(a * f, axis=1), -1, 1))))
            for s in 'lr':
                h, k, an = c.node('thigh_' + s)[held], c.node('calf_' + s)[held], c.node('foot_' + s)[held]
                u, w = h - k, an - k
                cosang = np.sum(u * w, axis=1) / (np.linalg.norm(u, axis=1) * np.linalg.norm(w, axis=1))
                knee.extend(180.0 - np.degrees(np.arccos(np.clip(cosang, -1, 1))))
        if lean:
            print('loads: %s (%s) carried: trunk %.1f deg (forward +, %.1f to %.1f), knees bent %.1f deg mean' % (
                thing, WEIGHTS[thing], np.mean(lean), np.min(lean), np.max(lean), np.mean(knee)))
    for a, b in (('nose_a', 'nose_b'), ('tail_a', 'tail_b')):
        if a not in by_step or b not in by_step or 'Go' not in by_step[a]:
            continue
        da, _f = landings(by_step[a]['Go'][0], fp)
        db, _f = landings(by_step[b]['Go'][0], fp)
        gap = max((min(abs(x - y) for y in db) for x in da), default=0) / FPS if db else 0
        print('loads: %s and %s carrying their piece: %d and %d steps, the farthest apart %.2f s' % (
            a, b, len(da), len(db), gap))


def gun(by_step):
    """The gun's buzz in the wrist and the forearm while it runs (the frames' second difference, against the man's
    still idle), and its socket's turns on the nut."""
    for role in ('gun_near', 'gun_far'):
        steps = by_step.get(role)
        if not steps or 'Work' not in steps:
            continue
        c = steps['Work'][0]
        idle = steps.get('Steady', [c])[0]
        hf = []
        for cc in (c, idle):
            d2 = [np.linalg.norm(np.diff(cc.node(n), 2, axis=0), axis=1) for n in ('hand_r', 'lowerarm_r')]
            hf.append([float(np.sqrt(np.mean(x * x))) * 1000 for x in d2])
        i, j = c.rig.index['gun'], c.rig.index['gun_socket']
        rel = np.einsum('fji,fjk->fik', c.R[:, i], c.R[:, j])
        ang = np.unwrap(np.arctan2(rel[:, 1, 0], rel[:, 0, 0]))
        print('gun: %s Work: buzz (second difference, rms) wrist %.2f mm, forearm %.2f mm (still: %.2f, %.2f); '
              'socket %.1f turns' % (role, hf[0][0], hf[0][1], hf[1][0], hf[1][1],
                                     abs(ang[-1] - ang[0]) / (2 * math.pi)))


def crossings(by_step, step, staggered):
    """The walks of one step (the pelvis's track on the ground) that cross another man's, and the time between the
    two men there (staggered: each from his role's turn out of the garage, else all at once)."""
    tracks = []
    for r, (role, steps) in enumerate(by_step.items()):
        if step not in steps:
            continue
        c = steps[step][0]
        t0 = STAGGER * r if staggered else 0.0
        tracks.append((role, c.node('pelvis')[:, [0, 2]], t0))
    found = []
    for a in range(len(tracks)):
        for b in range(a + 1, len(tracks)):
            hit = cross_time(tracks[a][1], tracks[b][1])
            if hit:
                ia, ib = hit
                found.append((abs((tracks[a][2] + ia / FPS) - (tracks[b][2] + ib / FPS)),
                              tracks[a][0], tracks[b][0]))
    found.sort()
    close = [f for f in found if f[0] < 1.0]
    print('paths: %s: %d crossings of two men\'s walks, %d less than 1 s apart%s' % (
        step, len(found), len(close), (': ' + ', '.join('%s/%s %.2f s' % (f[1], f[2], f[0]) for f in close))
        if close else ''))


def cross_time(p, q):
    """The frames where two tracks first cross (segment against segment), or None."""
    for i in range(0, len(p) - 1, 2):
        a0, a1 = p[i], p[min(i + 2, len(p) - 1)]
        for j in range(0, len(q) - 1, 2):
            b0, b1 = q[j], q[min(j + 2, len(q) - 1)]
            d = (a1[0] - a0[0]) * (b1[1] - b0[1]) - (a1[1] - a0[1]) * (b1[0] - b0[0])
            if abs(d) < 1e-12:
                continue
            s = ((b0[0] - a0[0]) * (b1[1] - b0[1]) - (b0[1] - a0[1]) * (b1[0] - b0[0])) / d
            t = ((b0[0] - a0[0]) * (a1[1] - a0[1]) - (b0[1] - a0[1]) * (a1[0] - a0[0])) / d
            if 0 <= s <= 1 and 0 <= t <= 1:
                return i, j
    return None


def styles(by_step, fp):
    """Each man's cadence and stride on his walk back."""
    out = []
    for role, steps in by_step.items():
        if 'Back' not in steps:
            continue
        c = steps['Back'][0]
        down, _f = landings(c, fp)
        if len(down) < 4:
            continue
        mid = down[1:-1]
        dist = float(np.sum(np.linalg.norm(np.diff(c.node('pelvis')[mid[0]:mid[-1] + 1, [0, 2]], axis=0), axis=1)))
        steps_s = (len(mid) - 1) / ((mid[-1] - mid[0]) / FPS)
        out.append((role, steps_s * 60, dist / (len(mid) - 1)))
    if out:
        cad = [o[1] for o in out]
        st = [o[2] for o in out]
        print('style: walk back: cadence %.0f to %.0f steps a minute, step %.2f to %.2f m (%s)' % (
            min(cad), max(cad), min(st), max(st), ', '.join('%s %.0f/%.2f' % o for o in out)))
    print("style: each man's Style drawn by the generator's own sequence (PCG64 seeded with his role "
          "name's CRC-32), never the game's random numbers")


def models(inputs, model_dir, rig):
    """The PC's and the PS Vita's triangles, and the files' sizes."""
    for lod, name in ((0, 'crew.glb'), (1, 'crew_low.glb')):
        tris = sum(len(p.tris) for p in read_parts(os.path.join(inputs, 'mech_low.glb' if lod else 'mech_pc.glb'),
                                                   rig, inputs))
        props = sum(len(m.arrays()[5]) for m in pm.all_meshes(lod, inputs))
        size = os.path.getsize(os.path.join(model_dir, name)) if model_dir else 0
        print('model: %s: a man %d triangles, the props %d%s' % (name, tris, props,
                                                                 ', %.1f MB' % (size / 1e6) if size else ''))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--inputs', required=True, help='the MakeHuman mechanic and the wheel gun (make_set.py)')
    ap.add_argument('--mocap', help='the motion capture folder of the walks and turns (mocap_walk.py; none: gait.py)')
    ap.add_argument('--only', help='only these roles')
    ap.add_argument('--model', help='the set\'s folder, for the models\' sizes')
    ap.add_argument('--poses', help="the test word crewposes' dump: the anatomy's figures of what the game drew")
    a = ap.parse_args()
    rig, solver = gt_set.make_rig(a.inputs)
    if a.poses:
        check_anatomy.run_time(a.poses, rig, solver.guard.an, a.model)
        return
    mocap_walk.use(a.mocap)
    sts = gt_set.stories(solver, a.only.split(',') if a.only else None)
    roles = {st.role: st for st in sts}
    clips, by_step = [], {}
    solved = gt_set.solve_all(a.inputs, sts, a.only.split(',') if a.only else None)
    for st in sts:
        by_step[st.role] = {}
        for step, cl in st.steps.items():
            for clip in cl:
                c = Clipped(rig, st.role, clip, list(zip(*solved[clip.name])), step)
                clips.append(c)
                by_step[st.role].setdefault(step, []).append(c)
    sole = min(float(np.min(p.pos[:, 1])) for p in read_parts(os.path.join(a.inputs, 'mech_pc.glb'), rig, a.inputs)
               if p.name == 'shoes')
    fp = foot_points(rig, sole + 0.003)
    print('%d roles, %d clips, %.0f s of motion' % (len(sts), len(clips), sum(c.clip.duration for c in clips)))
    feet(clips, fp)
    check_motion.turns(clips)
    knees(clips)
    gait(clips, fp)
    speeds(by_step)
    loads(clips, fp, by_step)
    hands(clips)
    gun(by_step)
    crossings(by_step, 'Out', True)
    crossings(by_step, 'Back', False)
    styles(by_step, fp)
    ground_and_car(clips, Skins(rig, a.inputs, lod=1), roles)
    on_glass(clips, roles)
    models(a.inputs, a.model, rig)
    items = [(c.name, c.R, c.P) for c in clips]
    check_anatomy.report(items, solver.guard.an, "the clips' anatomy")
    check_anatomy.seams_report(items, check_anatomy.Seams(rig, a.inputs))


if __name__ == '__main__':
    main()
