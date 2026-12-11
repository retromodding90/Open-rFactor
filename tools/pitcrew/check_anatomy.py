# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""check.py's anatomy: every joint of every frame against the human ranges (anatomy.LIMITS), the limbs against one
another and the trunk (anatomy.GROUPS), the skin at the shoulders, elbows and wrists (its twist and how thin it gets),
and the same figures of what the game drew (the test word crewposes' dump, crew_frame.c pose_dump)."""
import struct

import numpy as np

import anatomy as an
from mechanic import read_parts

DEEP = 0.01             # m: a penetration counted past this
# a seam of the skin: its two bones (the vertices weighted on both), the axis its twist is read about (the child
# bone's rest line, from -> to)
SEAMS = (('shoulder', 'upperarm_%s', 'clavicle_%s', ('upperarm_%s', 'lowerarm_%s')),
         ('elbow', 'lowerarm_%s', 'upperarm_%s', ('lowerarm_%s', 'hand_%s')),
         ('wrist', 'hand_%s', 'lowerarm_%s', ('hand_%s', 'middle_01_%s')))
SEAM_WEIGHT = 0.25      # a seam's vertices: both bones weigh at least this much
THIN_SHARE = 10         # percentile of a seam's vertices' distances from their bones read as its thickness


def joint_figures(items, anat):
    """Per joint and axis: the frames out of range and the worst (excess, value, movement, where); items: (name, R,
    P) of each clip. Returns (figures, frames out, frames, frames out by clip)."""
    worst, total, out_n, by_clip = {}, 0, 0, {}
    for name, R, P in items:
        ang = anat.angles(R, P)
        out = np.zeros(len(R), dtype=bool)
        for (j, s, ax), v in ang.items():
            if ax.endswith('_limit'):
                continue
            ex, mv = an.excess((j, ax), v, ang.get((j, s, ax + '_limit')))
            bad = ex > an.OUT_BY
            out |= bad
            w = worst.setdefault((j, ax), [0, (0.0, 0.0, '', '')])
            w[0] += int(bad.sum())
            k = int(np.argmax(ex))
            if ex[k] > w[1][0]:
                w[1] = (float(ex[k]), float(v[k]), str(mv[k]), '%s %s frame %d' % (name, s, k))
        total += len(R)
        out_n += int(out.sum())
        if out.any():
            by_clip[name] = int(out.sum())
    return worst, out_n, total, by_clip


def collision_figures(items, anat):
    """Per group: the deepest penetration, where, and the frames past DEEP."""
    out = {g: [-1.0, '', 0] for g in an.GROUPS}
    for name, R, P in items:
        for g, (d, names) in anat.collisions(R, P).items():
            k = int(np.argmax(d))
            out[g][2] += int((d > DEEP).sum())
            if d[k] > out[g][0]:
                out[g][0], out[g][1] = float(d[k]), '%s %s frame %d' % (name, names[k], k)
    return out


def report(items, anat, title):
    worst, out_n, total, by_clip = joint_figures(items, anat)
    print('%s: %d of %d frames with a joint out of its range%s' % (title, out_n, total, ''.join(
        '%s %s %d' % (', in' if k == 0 else ',', n, m)
        for k, (n, m) in enumerate(sorted(by_clip.items(), key=lambda x: -x[1])))))
    for (j, ax), (n, (ex, v, mv, where)) in sorted(worst.items()):
        print('  %-8s %-12s %5d frames out' % (j, ax, n) + ('  worst %.1f degrees past (%s %.1f) %s' % (
            ex, mv, v, where) if n else ''))
    for g, (d, where, n) in collision_figures(items, anat).items():
        print('  %-24s deepest %6.1f mm%s, %d frames past %.0f mm' % (g, d * 1000, ' (%s)' % where if d > 0 else '',
                                                                       n, DEEP * 1000))


def quat_axis_twist(Mrel, axis):
    """The twist (degrees) of relative rotations Mrel (n, 3, 3) about a unit axis (their swing-twist split)."""
    w = 0.5 * np.sqrt(np.maximum(1.0 + Mrel[:, 0, 0] + Mrel[:, 1, 1] + Mrel[:, 2, 2], 1e-12))
    v = np.stack([Mrel[:, 2, 1] - Mrel[:, 1, 2], Mrel[:, 0, 2] - Mrel[:, 2, 0], Mrel[:, 1, 0] - Mrel[:, 0, 1]], axis=1)
    v = v / (4.0 * w[:, None])
    return np.degrees(2.0 * np.arctan2(v @ axis, w))


class Seams:
    """The skin's seams at the shoulders, elbows and wrists: their vertices (the mechanic's skin and suit) and rest."""

    def __init__(self, rig, inputs):
        self.rig = rig
        parts = [p for p in read_parts(inputs + '/mech_pc.glb', rig, inputs) if p.name in ('suit', 'skin')]
        self.pos = np.concatenate([p.pos for p in parts])
        self.jnt = np.concatenate([p.joints for p in parts])
        self.wgt = np.concatenate([p.weights for p in parts])

    def figures(self, R, P):
        """Per seam and side: the worst twist (degrees) and the thinnest the skin gets there (its THIN_SHARE
        percentile's distance from the bones against the rest's, a share)."""
        rig, ix = self.rig, self.rig.index
        R0, P0 = np.array(rig.rest_rot), np.array(rig.rest_pos)
        out = {}
        for seam, child, parent, twist_axis in SEAMS:
            for s in 'lr':
                c, p = ix[child % s], ix[parent % s]
                wc = np.where(self.jnt == c, self.wgt, 0).sum(1)
                wp = np.where(self.jnt == p, self.wgt, 0).sum(1)
                sel = (wc >= SEAM_WEIGHT) & (wp >= SEAM_WEIGHT)
                if not sel.any():
                    continue
                v, J, W = self.pos[sel], self.jnt[sel], self.wgt[sel]
                M = R @ np.swapaxes(R0, 1, 2)[None]                  # (frames, nodes, 3, 3) rest-world -> world
                vb = v[None, :, None, :] - P0[J][None]               # (1, V, 4, 3)
                moved = np.einsum('fvkij,fvkj->fvki', M[:, J], np.broadcast_to(vb, (len(R),) + vb.shape[1:])) + P[:, J]
                skin = np.einsum('fvki,vk->fvi', moved, W)
                a, b = P[:, p], P[:, c]                              # the joint between the two bones' lines
                tip = P[:, ix[twist_axis[1] % s]]
                d = np.minimum(seg_dist(skin, a, b), seg_dist(skin, b, tip))
                a0, b0, tip0 = P0[p], P0[c], P0[ix[twist_axis[1] % s]]
                d0 = np.minimum(seg_dist(v[None], a0[None], b0[None]), seg_dist(v[None], b0[None], tip0[None]))[0]
                thin = np.percentile(d / np.maximum(d0, 1e-4)[None], THIN_SHARE, axis=1)
                rel = np.swapaxes(M[:, p], 1, 2) @ M[:, c]
                tw = quat_axis_twist(rel, an.unit(tip0 - P0[ix[twist_axis[0] % s]]))
                out[(seam, s)] = (float(np.max(np.abs(tw))), int(np.argmax(np.abs(tw))), float(np.min(thin)),
                                  int(np.argmin(thin)))
        return out


def seg_dist(x, a, b):
    """Each point of x (frames, V, 3) from the segment a-b (frames, 3)."""
    ab = (b - a)[:, None]
    t = np.clip(np.sum((x - a[:, None]) * ab, -1) / np.maximum(np.sum(ab * ab, -1), 1e-12), 0.0, 1.0)
    return np.linalg.norm(x - (a[:, None] + ab * t[..., None]), axis=-1)


def seams_report(items, seams):
    worst = {}
    for name, R, P in items:
        for key, (tw, ft, thin, fth) in seams.figures(R, P).items():
            w = worst.setdefault(key, [0.0, '', 9.0, ''])
            if tw > w[0]:
                w[0], w[1] = tw, '%s frame %d' % (name, ft)
            if thin < w[2]:
                w[2], w[3] = thin, '%s frame %d' % (name, fth)
    print('the skin at the joints: the worst twist across a seam, and the thinnest the seam gets (of its rest)')
    for (seam, s), (tw, wt, thin, wh) in sorted(worst.items()):
        print('  %-8s %s  twist %5.1f degrees (%s)  thinnest %.2f (%s)' % (seam, s, tw, wt or '-', thin, wh))


def read_dump(path, rig):
    """The test word crewposes' dump: per role, its frames' (R, P) arrays of the rig's nodes (the bones it holds; the
    others at rest)."""
    data = open(path, 'rb').read()
    if data[:4] != b'CRP1':
        raise SystemExit('%s: not a crew pose dump' % path)
    n = struct.unpack_from('<i', data, 4)[0]
    off, names = 8, []
    for _ in range(n):
        e = data.index(b'\0', off)
        names.append(data[off:e].decode('ascii'))
        off = e + 1
    width = 2 + n * 12
    rec = np.frombuffer(data, dtype='<f4', offset=off)
    rec = rec[:len(rec) // width * width].reshape(-1, width).astype(np.float64)
    out = {}
    for r in sorted(set(int(x) for x in rec[:, 0])):
        rows = rec[rec[:, 0] == r]
        R = np.broadcast_to(np.array(rig.rest_rot), (len(rows), len(rig.names), 3, 3)).copy()
        P = np.broadcast_to(np.array(rig.rest_pos), (len(rows), len(rig.names), 3)).copy()
        for k, name in enumerate(names):
            b = rows[:, 2 + k * 12:2 + (k + 1) * 12]
            cols = b[:, :9].reshape(-1, 3, 3)                       # each row one axis: transpose to columns
            R[:, rig.index[name]] = np.swapaxes(cols, 1, 2) / np.linalg.norm(cols, axis=2)[:, None, :]
            P[:, rig.index[name]] = b[:, 9:12]
        out[r] = (rows[:, 1], R, P)
    return out


def role_names(model_dir):
    """The roles' names in the set's crew.ini's order (the game's role index)."""
    names = []
    for line in open(model_dir + '/crew.ini', encoding='utf-8', errors='replace'):
        if line.startswith('Name=') and names is not None:
            names.append(line.strip()[5:])
    return names[1:]   # (the [Set]'s own name first)


def run_time(path, rig, anat, model_dir=None):
    """The anatomy's figures of what the game drew during a stop (the test word crewposes' dump)."""
    roles = role_names(model_dir) if model_dir else []
    items = []
    for r, (t, R, P) in read_dump(path, rig).items():
        name = roles[r] if r < len(roles) else 'role %d' % r
        items.append((name, R, P))
    report(items, anat, 'the game\'s poses (%s, %d men)' % (path, len(items)))
