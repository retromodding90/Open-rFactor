# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""Captured pieces put end to end and laid on a new way.

A Strip is a run of local Body frames (mocap_retarget.Take's: each seen from the man's own ground point and facing)
with the man's own motion between frames: how far his ground point went forward and to his left, how far his facing
turned (each from the frame before). Strips are cut from takes, played faster or slower, mirrored, and joined at a
moment they share (a heel strike of the same foot): the two overlap a few frames and are blended there (motion.py
blend_body), so a join never jumps. Their motion summed gives a track; on_path lays a walk along a Path, its facing the
way's (or turning from the facing he starts with to the one he ends with); placed lays any strip from where a man
stands, its track turned and scaled to end where asked.
"""

import numpy as np

from mathx import angle_lerp, ease, forward, left_of, lerp, window, wrap_angle
from motion import FPS, blend_body

JOIN_FRAMES = 4   # frames each side of a join blended
WAY_SPAN = 2.0    # m: a bend of the way turned into over this


class Strip:
    """frames: local Bodies; step (n, 2): the ground point's move from the frame before, (forward, left) in that
    frame's facing; turn (n,): the facing's turn from the frame before (radians); contacts {'l': (heel, ball)}."""

    def __init__(self, frames, step, turn, contacts, name=''):
        self.frames = list(frames)
        self.step = np.asarray(step, dtype=np.float64).reshape(-1, 2)
        self.turn = np.asarray(turn, dtype=np.float64)
        self.contacts = {s: (np.asarray(h, dtype=bool), np.asarray(b, dtype=bool)) for s, (h, b) in contacts.items()}
        self.name = name

    def __len__(self):
        return len(self.frames)

    def track(self, yaw0=0.0):
        """The ground points (n, 3) and facings (n,) of the strip from the origin facing yaw0."""
        n = len(self)
        pos = np.zeros((n, 3))
        yaw = np.zeros(n)
        yaw[0] = yaw0
        for k in range(1, n):
            y = yaw[k - 1]
            pos[k] = pos[k - 1] + forward(y) * self.step[k, 0] + left_of(y) * self.step[k, 1]
            yaw[k] = y + self.turn[k]
        return pos, yaw

    def forward_at(self):
        """How far forward he has gone at each frame (the steps' forward parts summed)."""
        return np.cumsum(self.step[:, 0])

    def cut(self, a, b=None):
        """Frames a..b-1 (to the end: b None; the first one's own move cleared)."""
        b = len(self) if b is None else b
        st = self.step[a:b].copy()
        tu = self.turn[a:b].copy()
        st[0] = 0.0
        tu[0] = 0.0
        return Strip(self.frames[a:b], st, tu, {s: (h[a:b], c[a:b]) for s, (h, c) in self.contacts.items()},
                     self.name)

    def strikes(self, s):
        """The frames where foot s comes down."""
        h, b = self.contacts[s]
        down = h | b
        return [k for k in range(1, len(down)) if down[k] and not down[k - 1]]


def strip_of(take, a=0, b=None):
    """A take's frames a..b as a strip (its track's moves read in each frame's facing)."""
    b = len(take) if b is None else b
    g, y = take.ground[a:b], take.yaw[a:b]
    n = b - a
    step = np.zeros((n, 2))
    turn = np.zeros(n)
    for k in range(1, n):
        d = g[k] - g[k - 1]
        step[k] = (float(np.dot(d, forward(y[k - 1]))), float(np.dot(d, left_of(y[k - 1]))))
        turn[k] = float(wrap_angle(y[k] - y[k - 1]))
    con = {s: (h[a:b], c[a:b]) for s, (h, c) in take.contacts.items()}
    return Strip(take.frames[a:b], step, turn, con, take.name)


def retimed(strip, rate, scale=1.0):
    """The strip played rate times as fast (its frames blended between the source's), its moves scaled by scale."""
    n = len(strip)
    m = max(2, int(round((n - 1) / rate)) + 1)
    pos, yaw = strip.track()
    frames, out_pos, out_yaw = [], [], []
    con = {s: ([], []) for s in strip.contacts}
    for k in range(m):
        t = min(n - 1.0, k * (n - 1) / (m - 1))
        i = min(int(t), n - 2)
        u = t - i
        frames.append(blend_body(strip.frames[i], strip.frames[i + 1], u) if 0 < u < 1 else
                      strip.frames[i + (1 if u >= 1 else 0)])
        out_pos.append(lerp(pos[i], pos[i + 1], u))
        out_yaw.append(angle_lerp(yaw[i], yaw[i + 1], u))
        j = i + (1 if u >= 0.5 else 0)
        for s in con:
            con[s][0].append(strip.contacts[s][0][j])
            con[s][1].append(strip.contacts[s][1][j])
    return _from_track(frames, np.array(out_pos) * scale, np.array(out_yaw), con, strip.name)


def _from_track(frames, pos, yaw, contacts, name=''):
    n = len(frames)
    step = np.zeros((n, 2))
    turn = np.zeros(n)
    for k in range(1, n):
        d = pos[k] - pos[k - 1]
        step[k] = (float(np.dot(d, forward(yaw[k - 1]))), float(np.dot(d, left_of(yaw[k - 1]))))
        turn[k] = float(wrap_angle(yaw[k] - yaw[k - 1]))
    return Strip(frames, step, turn, contacts, name)


def mirrored(strip):
    """The strip mirrored left for right."""
    from mocap_retarget import mirror_body
    step = strip.step * np.array([1.0, -1.0])
    con = {'l': strip.contacts['r'], 'r': strip.contacts['l']}
    return Strip([mirror_body(b) for b in strip.frames], step, -strip.turn, con, strip.name + '~m')


def joined(a, b, at_a, at_b, half=JOIN_FRAMES):
    """Strip a up to its frame at_a, then strip b from its frame at_b, the two blended over half frames each side of
    the join (eased), their moves too. The two moments should match (the same foot coming down)."""
    half = max(1, min(half, at_a, len(a) - at_a - 1, at_b, len(b) - at_b - 1))
    frames = list(a.frames[:at_a - half])
    step = list(a.step[:at_a - half])
    turn = list(a.turn[:at_a - half])
    con = {s: (list(a.contacts[s][0][:at_a - half]), list(a.contacts[s][1][:at_a - half])) for s in 'lr'}
    for k in range(2 * half + 1):
        ia, ib = at_a - half + k, at_b - half + k
        w = ease((k + 0.5) / (2 * half + 1))
        frames.append(blend_body(a.frames[ia], b.frames[ib], w))
        step.append(a.step[ia] * (1 - w) + b.step[ib] * w)
        turn.append(a.turn[ia] * (1 - w) + b.turn[ib] * w)
        src = a if k < half else b
        i = ia if k < half else ib
        for s in 'lr':
            con[s][0].append(src.contacts[s][0][i])
            con[s][1].append(src.contacts[s][1][i])
    rest = at_b + half + 1
    frames += b.frames[rest:]
    step += list(b.step[rest:])
    turn += list(b.turn[rest:])
    for s in 'lr':
        con[s][0].extend(b.contacts[s][0][rest:])
        con[s][1].extend(b.contacts[s][1][rest:])
    return Strip(frames, step, turn, con, a.name + '+' + b.name)


def on_path(strip, path, yaw0, yaw1, turn_in=0.5, turn_out=0.9, length=None, out_time=None):
    """The strip's frames laid along a path (motion.Path), each placed at the point its forward progress reached (the
    progress scaled to the path's length, or length), facing the way there; from the facing yaw0 at the start (over
    turn_in s) to yaw1 at the end (over the last turn_out m, or out_time: (its s, the s after it)). Returns world
    Bodies (mocap_retarget.moved)."""
    from mocap_retarget import moved
    prog = strip.forward_at()
    total = max(float(prog[-1]), 1e-6)
    S = path.length if length is None else length
    k_s = S / total
    n = len(strip)
    T = (n - 1) / FPS
    way = _way_yaws(path, S)
    out = []
    for k in range(n):
        s = min(S, max(0.0, prog[k] * k_s))
        c = path.point(s)
        y = way(s)
        t = k / FPS
        y = angle_lerp(yaw0, y, window(t, 0.0, min(turn_in, 0.45 * T)))
        if out_time is None:
            y = angle_lerp(y, yaw1, window(s, max(0.0, S - turn_out), S))
        else:
            y = angle_lerp(y, yaw1, window(t, T - out_time[0] - out_time[1], T - out_time[1]))
        out.append(moved(strip.frames[k], np.array([c[0], 0.0, c[1]]), y))
    return out


def _way_yaws(path, S):
    """The way's direction along a path (unwrapped), averaged over WAY_SPAN m about a little ahead of the point: a bend
    is turned into as it comes, over a step or two, as a man walking does."""
    xs = np.linspace(0.0, S, max(8, int(S / 0.05)))
    ys = np.unwrap([path.yaw_at(min(S, x + 0.15)) for x in xs])
    r = max(1, int(WAY_SPAN / 2 / max(xs[1] - xs[0], 1e-6)))
    pad = np.pad(ys, (r, r), mode='edge')
    ys = np.convolve(pad, np.ones(2 * r + 1) / (2 * r + 1), mode='valid')
    return lambda s: float(np.interp(s, xs, ys))


def placed(strip, ground, yaw, turn_scale=1.0, end=None):
    """The strip's frames placed from a man standing at ground facing yaw: its own track turned with him, its turns
    scaled by turn_scale; end (a ground point): the track's drift bent so that it ends there."""
    from mocap_retarget import moved
    st = Strip(strip.frames, strip.step, strip.turn * turn_scale, strip.contacts)
    pos, yw = st.track(yaw)
    ground = np.array([ground[0], 0.0, ground[2]])
    pos = pos + ground
    if end is not None:
        miss = np.array([end[0], 0.0, end[2]]) - pos[-1]
        n = len(pos)
        for k in range(n):
            pos[k] = pos[k] + miss * ease(k / max(1, n - 1))
    return [moved(strip.frames[k], pos[k], yw[k]) for k in range(len(strip))]
