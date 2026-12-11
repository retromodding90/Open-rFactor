# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""check.py's turns: how fast each man turns and how sharply that changes, his facing (the root's, the pelvis's) and
every joint's rotation on its parent bone, and whether a rotation ever jumps (a flip) from one frame to the next.

A whole-body turn is measured on the man's facing (Body.yaw, the frames' root) and on his pelvis; its speed in
degrees a second and its angular acceleration in degrees a second squared, from the frames' differences at the clips'
30 frames a second. A load carried (a wheel, a piece) has its own, lower, limit. A joint's speed and acceleration are
those of its rotation on its parent (the angular velocity between two frames, and its change); the gun man's hands on
the buzzing gun and the fingers are left out (their shake is the gun's, the fingers close on a grip)."""
import numpy as np

from motion import FPS, carrying

# the root's facing: a brisk turn on the spot, a half turn in about a second (two steps), peaks at about twice its mean
TURN_RATE_MAX = 400.0      # degrees/s, empty-handed
TURN_RATE_LOADED = 250.0   # degrees/s, a wheel or a piece in his hands
TURN_ACCEL_MAX = 2500.0    # degrees/s^2: the peak reached within about a sixth of a second, never at once
# a joint: its rotation on its parent bone
JOINT_RATE_MAX = 720.0     # degrees/s (two turns a second: beyond a running knee's swing)
JOINT_ACCEL_MAX = 15000.0  # degrees/s^2: a spike, a rotation that starts or stops at once
FLIP = 90.0                # degrees in one frame: a rotation flipped (the short way lost)
JOINTS = ('pelvis', 'spine_01', 'spine_02', 'spine_03', 'neck_01', 'head', 'clavicle_l', 'upperarm_l', 'lowerarm_l',
          'hand_l', 'clavicle_r', 'upperarm_r', 'lowerarm_r', 'hand_r', 'thigh_l', 'calf_l', 'foot_l', 'ball_l',
          'thigh_r', 'calf_r', 'foot_r', 'ball_r')
BUZZ = ('Fill',)           # a gun man's steps with the gun buzzing in his hands (crew_internal.h S_FILL: Work)


def facing_of(c, name):
    """A node's facing (yaw about +Y from +Z) per frame: the rest pose faces +Z."""
    i = c.rig.index[name]
    f = np.einsum('fij,j->fi', c.R[:, i], c.rig.rest_rot[i].T @ np.array([0.0, 0.0, 1.0]))
    return np.arctan2(f[:, 0], f[:, 2])


def unwrap_deg(yaw):
    return np.degrees(np.unwrap(np.asarray(yaw, dtype=np.float64)))


def rate_accel(deg):
    """Per frame: the speed (degrees/s, central) and the acceleration (degrees/s^2) of an angle along a clip."""
    if len(deg) < 3:
        return np.zeros(1), np.zeros(1)
    v = np.gradient(deg) * FPS
    a = np.diff(deg, 2) * FPS * FPS
    return v, a


def rot_vec(M):
    """The rotation vectors (axis times angle, radians) of rotation matrices (n, 3, 3)."""
    tr = np.clip((M[:, 0, 0] + M[:, 1, 1] + M[:, 2, 2] - 1.0) * 0.5, -1.0, 1.0)
    ang = np.arccos(tr)
    v = np.stack([M[:, 2, 1] - M[:, 1, 2], M[:, 0, 2] - M[:, 2, 0], M[:, 1, 0] - M[:, 0, 1]], axis=1)
    s = np.sin(ang)
    k = np.where(s > 1e-6, ang / np.maximum(2.0 * s, 1e-12), 0.5)
    return v * k[:, None], ang


def joint_motion(c, name):
    """A joint's angular speed (degrees/s, per frame step) and acceleration (degrees/s^2) on its parent bone, and the
    largest single frame's turn (degrees)."""
    i = c.rig.index[name]
    p = c.rig.parent[i]
    R = c.R[:, i] if p < 0 else np.swapaxes(c.R[:, p], 1, 2) @ c.R[:, i]
    if len(R) < 3:
        return np.zeros(1), np.zeros(1), 0.0
    d = np.swapaxes(R[:-1], 1, 2) @ R[1:]                     # each frame's turn, in the joint's own frame
    w, ang = rot_vec(d)
    w = np.einsum('fij,fj->fi', R[:-1], w) * FPS              # (in the parent's frame, to compare frames)
    spd = np.degrees(np.linalg.norm(w, axis=1))
    acc = np.degrees(np.linalg.norm(np.diff(w, axis=0), axis=1)) * FPS
    return spd, acc, float(np.degrees(np.max(ang)))


def loaded(c):
    return np.array([carrying(b) for b in c.frames])


def turns(clips):
    """The men's turns (root and pelvis) and the joints' speeds: the worst of each, the frames past the limits."""
    root = {'free': [0.0, '', 0.0, ''], 'load': [0.0, '', 0.0, '']}
    pelvis = [0.0, '', 0.0, '']
    over = {'rate': 0, 'accel': 0, 'frames': 0}
    for c in clips:
        if len(c.frames) < 4:
            continue
        held = loaded(c)
        v, a = rate_accel(unwrap_deg([b.yaw for b in c.frames]))
        for key, sel in (('free', ~held), ('load', held)):
            if not sel.any():
                continue
            lim = TURN_RATE_LOADED if key == 'load' else TURN_RATE_MAX
            vs = np.abs(v[sel])
            aa = np.abs(a[sel[1:-1]]) if len(a) == len(sel) - 2 else np.zeros(1)
            w = root[key]
            k = int(np.argmax(vs))
            if vs[k] > w[0]:
                w[0], w[1] = float(vs[k]), '%s frame %d' % (c.name, int(np.flatnonzero(sel)[k]))
            if len(aa) and aa.max() > w[2]:
                k = int(np.flatnonzero(sel[1:-1])[np.argmax(aa)]) + 1
                w[2], w[3] = float(aa.max()), '%s frame %d' % (c.name, k)
            over['rate'] += int((vs > lim).sum())
            over['accel'] += int((aa > TURN_ACCEL_MAX).sum())
        over['frames'] += len(c.frames)
        pv, pa = rate_accel(unwrap_deg(facing_of(c, 'pelvis')))
        if np.abs(pv).max() > pelvis[0]:
            pelvis[0], pelvis[1] = float(np.abs(pv).max()), '%s frame %d' % (c.name, int(np.argmax(np.abs(pv))))
        if np.abs(pa).max() > pelvis[2]:
            pelvis[2], pelvis[3] = float(np.abs(pa).max()), '%s frame %d' % (c.name, int(np.argmax(np.abs(pa))) + 1)
    print('turns: his facing (the root): empty-handed %.0f deg/s at most (%s), carrying %.0f deg/s (%s); limits %.0f '
          'and %.0f' % (root['free'][0], root['free'][1] or '-', root['load'][0], root['load'][1] or '-',
                        TURN_RATE_MAX, TURN_RATE_LOADED))
    print('turns: his facing\'s angular acceleration %.0f deg/s^2 at most empty-handed (%s), %.0f carrying (%s); '
          'limit %.0f' % (root['free'][2], root['free'][3] or '-', root['load'][2], root['load'][3] or '-',
                          TURN_ACCEL_MAX))
    print('turns: frames past the limits: speed %d, acceleration %d, of %d' % (over['rate'], over['accel'],
                                                                                  over['frames']))
    print('turns: the pelvis (the hips\' own swing too): %.0f deg/s at most (%s), %.0f deg/s^2 (%s)' % tuple(pelvis))
    joints(clips)


def joints(clips):
    """Every joint's angular speed and acceleration on its parent bone: the worst, the frames past the limits and the
    flips."""
    worst = {}
    for c in clips:
        buzz = c.step in BUZZ and c.role.startswith('gun')
        for name in JOINTS:
            if buzz and name in ('hand_l', 'hand_r', 'lowerarm_l', 'lowerarm_r'):
                continue
            spd, acc, jump = joint_motion(c, name)
            w = worst.setdefault(name, [0.0, '', 0.0, '', 0, 0, 0, 0.0])
            if spd.max() > w[0]:
                w[0], w[1] = float(spd.max()), '%s frame %d' % (c.name, int(np.argmax(spd)))
            if len(acc) and acc.max() > w[2]:
                w[2], w[3] = float(acc.max()), '%s frame %d' % (c.name, int(np.argmax(acc)) + 1)
            w[4] += int((spd > JOINT_RATE_MAX).sum())
            w[5] += int((acc > JOINT_ACCEL_MAX).sum())
            w[6] += int(jump > FLIP)
            w[7] = max(w[7], jump)
    n_rate = sum(w[4] for w in worst.values())
    n_acc = sum(w[5] for w in worst.values())
    n_flip = sum(w[6] for w in worst.values())
    print('joints: on their parent bones, limits %.0f deg/s and %.0f deg/s^2: %d frame steps too fast, %d too sharp, '
          '%d flips (a turn past %.0f degrees in one frame)' % (JOINT_RATE_MAX, JOINT_ACCEL_MAX, n_rate, n_acc, n_flip,
                                                                FLIP))
    for name in JOINTS:
        if name not in worst:
            continue
        w = worst[name]
        print('  %-11s %5.0f deg/s (%s)  %6.0f deg/s^2 (%s)%s' % (
            name, w[0], w[1], w[2], w[3], '  %d too fast, %d too sharp' % (w[4], w[5]) if w[4] or w[5] else ''))


def strip_frames(c, fps):
    """The frames of a clip at fps (a strip of pictures), and their times."""
    step = max(1, int(round(FPS / fps)))
    idx = list(range(0, len(c.frames), step))
    return idx, [i / FPS for i in idx]


def turning_spans(c, least=60.0):
    """The spans of a clip where his facing turns by least degrees or more (a turn), as (first, last) frames."""
    deg = unwrap_deg([b.yaw for b in c.frames])
    v = np.gradient(deg) * FPS if len(deg) > 2 else np.zeros(len(deg))
    moving = np.abs(v) > 20.0
    out, a = [], None
    for i, m in enumerate(list(moving) + [False]):
        if m and a is None:
            a = i
        elif not m and a is not None:
            if abs(deg[min(i, len(deg) - 1)] - deg[a]) >= least:
                out.append((a, min(i, len(deg) - 1)))
            a = None
    return out

