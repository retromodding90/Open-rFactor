# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""Never a statue: wherever a man of a clip stays still (his hips and hands moving less than STILL_MS for STILL_S or
more: a hold between two gestures, a kneel at a wheel waiting for the gun, his hands on the piece), he goes on
breathing and his weight goes on moving from one foot to the other, at his own pace (style.Style: his breath's length,
his sway; his own phase), faded in and out over FADE_S so that a gesture's start and end are its own. His hands stay
where they are (their targets are the world's: the body moves round them); a man on a knee or in a squat only breathes
(KNEEL_SHARE). Never at a clip's ends (the port blends one step into the next there). A loop (a step the port plays
again and again: a man steadying a wheel, holding the hose in, waiting at the end) breathes and shifts all along, in
whole cycles over its length (its last frame its first again: acts.cycles), from nothing at its start; a wait made by
gt_common.idle has its own. Before (the author's review of 14 December 2026: "not realistic, not natural"): a man
waiting for the gun, holding the piece or steadying a wheel stood frozen, as a statue, between his gestures.
"""
import zlib

import numpy as np

import acts
from mathx import rot_y, smooth
from motion import FPS

STILL_MS = 0.06     # m/s: his hips and hands slower than this: still
STILL_S = 0.7       # s: still this long or more is a statue's stretch
FADE_S = 0.35       # s: the life faded in and out at a stretch's ends
ENDS_S = 0.2        # s: the clip's first and last frames kept as they are over this
SWAY_SHARE = 0.8    # his sway's share while standing (style.sway: 1 is 25 mm of his hips each way)
KNEEL_SHARE = 0.0   # and none on a knee or in a squat (the wheel men kneel by one another: their breathing only)
SWAY_BREATHS = 1.7  # his weight goes from one foot to the other and back over this many breaths


def _points(b):
    pts = [np.asarray(b.ground, dtype=np.float64) + rot_y(b.yaw) @ np.asarray(b.hips, dtype=np.float64)]
    pts += [np.asarray(b.hand[s].pos, dtype=np.float64) for s in 'lr' if b.hand[s] is not None]
    return pts


def still_runs(frames):
    """The stretches (first frame, last frame) where the man stays still STILL_S or more."""
    n = len(frames)
    pts = [_points(b) for b in frames]
    still = [False] + [len(pts[f]) == len(pts[f - 1]) and
                       max(float(np.linalg.norm(a - c)) for a, c in zip(pts[f], pts[f - 1])) * FPS < STILL_MS
                       for f in range(1, n)]
    runs, start, least = [], None, int(round(STILL_S * FPS))
    for f in range(n + 1):
        if f < n and still[f]:
            start = f if start is None else start
            continue
        if start is not None and f - start >= least:
            runs.append((start, f - 1))
        start = None
    return runs


def breathe_still(frames, style, loop=False):
    """The frames with breathing and a weight shift over their still stretches (changed in place; frames returned)."""
    n = len(frames)
    if n < 4:
        return frames
    if loop:
        return _breathe_loop(frames, style)
    phase = (zlib.crc32(style.name.encode('utf-8')) % 628) / 100.0
    fade, ends = int(round(FADE_S * FPS)), int(round(ENDS_S * FPS))
    for a, b in still_runs(frames):
        for f in range(a, b + 1):
            w = smooth((f - a) / max(1, fade)) * smooth((b - f) / max(1, fade))
            w *= smooth(f / max(1, ends)) * smooth((n - 1 - f) / max(1, ends))
            if w <= 0.0:
                continue
            body = frames[f]
            t = f / FPS
            low = any(body.foot[s] is not None and body.foot[s].mid is not None for s in 'lr')
            share = SWAY_SHARE * (KNEEL_SHARE if low else 1.0)
            acts.breathe(body, t + phase, amount=w)
            acts.sway(body, t, amount=style.sway * share * w, period=style.breath * SWAY_BREATHS, phase=phase)
    return frames


def _breathe_loop(frames, style):
    """A loop's frames breathing and shifting all along, whole cycles over its length, nothing at its start and end."""
    length = (len(frames) - 1) / FPS
    for f, body in enumerate(frames):
        t = f / FPS
        low = any(body.foot[s] is not None and body.foot[s].mid is not None for s in 'lr')
        share = SWAY_SHARE * (KNEEL_SHARE if low else 1.0)
        acts.breathe(body, t, loop=length)
        acts.sway(body, t, loop=length, amount=style.sway * share, period=style.breath * SWAY_BREATHS)
    return frames
