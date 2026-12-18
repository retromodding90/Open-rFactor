# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""His eyes before his hands: a man looks where his hand is going before it gets there. Over a clip's frames (bodies,
before they are solved), each reach of a hand (its target moving REACH_M or more, from one stop to the next) turns his
look to the reach's end LEAD_S before the hand sets off, holds it there until the hand has arrived and a moment more
(HOLD_S), then gives it back to the clip's own look; one reach at a time, the longer of the two hands' when both move.
Never while he walks (his look ahead on his way is the gait's), never to a hand raised to a signal or coming back to
him, never at the clip's ends (the port blends one step into the next there) nor in a loop (its end its start again).
Before (the author's review of 14 December 2026: "not realistic, not natural"): his head stayed where the gesture's
own look had it while his hands went to the wheel, the nut or the piece, or followed them late.
"""
import numpy as np

from mathx import smooth
from motion import FPS, look_between

REACH_M = 0.20      # m: a hand's way this long is a reach his eyes lead
MOVING_MS = 0.15    # m/s: a hand's target faster than this is on its way
GAP_S = 0.1         # s: a stop this short within a reach does not end it
LEAD_S = 0.3        # s: his look turns to the reach's end this long before the hand sets off
TURN_S = 0.25       # s: over this long
HOLD_S = 0.3        # s: and stays there this long after the hand has arrived, then goes back over TURN_S
WALKING_MS = 0.3    # m/s: his ground faster than this: walking, his look his gait's
ENDS_S = 0.2        # s: the clip's first and last frames kept as they are over this
BACK_M = 0.10       # m: a reach ending this much nearer him than it started brings the hand back to him (a tool to
                    # his hip): his eyes stay on the work it leaves (before (14 December 2026) a gun man watched his gun
                    # back to his hip, his head down over the wheel 12 to 15 cm longer, into the tyre man's hand)


def _reaches(frames, s):
    """Hand s's reaches over the frames: (first frame moving, last frame moving, its way's length, its end)."""
    pos = [None if b.hand[s] is None else np.asarray(b.hand[s].pos, dtype=np.float64) for b in frames]
    moving = [pos[f] is not None and pos[f - 1] is not None and
              float(np.linalg.norm(pos[f] - pos[f - 1])) * FPS > MOVING_MS for f in range(1, len(frames))]
    runs, gap = [], int(round(GAP_S * FPS))
    for f, m in enumerate(moving, start=1):
        if not m:
            continue
        if runs and f - runs[-1][1] <= gap + 1:
            runs[-1][1] = f
        else:
            runs.append([f, f])
    out = []
    for a, b in runs:
        if pos[a - 1] is None or pos[b] is None:
            continue
        # (a hand raised to a signal (acts.raised_hand): before (14 December 2026) a gun man's look turned up to his
        # own signal, his helmet into his raised hand, 58 to 66 mm)
        ground = np.asarray(frames[b].ground, dtype=np.float64)
        if any(getattr(frames[f], 'signal', None) == s for f in range(a - 1, b + 1)) or \
                _flat(pos[b] - ground) < _flat(pos[a - 1] - ground) - BACK_M:
            continue
        way = float(np.linalg.norm(pos[b] - pos[a - 1]))
        if way >= REACH_M:
            out.append((a, b, way, pos[b]))
    return out


def lead_hands(frames, loop=False):
    """The frames' looks led by their hands' reaches (changed in place; frames returned)."""
    n = len(frames)
    if loop or n < 4:
        return frames
    reaches = sorted((r for s in 'lr' for r in _reaches(frames, s)), key=lambda r: (r[0], r[1]))
    # (one at a time: of two that overlap, the longer)
    kept = []
    for r in reaches:
        if kept and r[0] <= kept[-1][1]:
            if r[2] > kept[-1][2]:
                kept[-1] = r
            continue
        kept.append(r)
    own = [b.look for b in frames]
    lead, turn, hold, ends = (int(round(x * FPS)) for x in (LEAD_S, TURN_S, HOLD_S, ENDS_S))
    for a, b, _way, end in kept:
        f0, f3 = max(0, a - lead), min(n - 1, b + hold + turn)
        for f in range(f0, f3 + 1):
            body = frames[f]
            if own[f] is None or _walking(frames, f):
                continue
            w = smooth((f - f0) / max(1, turn)) * (1.0 - smooth((f - (b + hold)) / max(1, turn)))
            w *= smooth(f / max(1, ends)) * smooth((n - 1 - f) / max(1, ends))
            if w > 0.0:
                body.look = look_between(body.ground, own[f], end, w)
    return frames


def _flat(v):
    """Vector v's length over the ground."""
    return float(np.hypot(v[0], v[2]))


def _walking(frames, f):
    g = lambda k: np.asarray(frames[min(len(frames) - 1, max(0, k))].ground, dtype=np.float64)
    return float(np.linalg.norm(g(f + 1) - g(f - 1))) * FPS * 0.5 > WALKING_MS
