# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""Motion capture files read for the pit crew's clips: BVH (the 100STYLE dataset), ASF/AMC (the CMU database) and the
animations of a binary glTF (the Quaternius library), each into one form, Motion.

The files are data from outside the project: they are only read here, as text or as glTF, never run; every reader is
bounded (a file's size, its joints, its frames, its numbers) and refuses what it does not understand with a ValueError.

Motion holds a skeleton (its joints' names, parents and rest offsets, an end site of a leaf joint named '<joint>_end')
and its frames (each joint's local rotation, the root's place), at its own frame rate. world() gives every joint's
world rotation and place per frame in metres, Y up (the three sources' own axes: Y up, the man facing +Z at rest, his
left +X, as the mechanic's rig).
"""
import math
import os

import numpy as np

from gltf_io import accessor, read_glb
from mathx import rot_of

MAX_BYTES = 64 * 1024 * 1024   # a mocap file larger than this is refused
MAX_JOINTS = 256
MAX_FRAMES = 200000
MAX_VALUE = 1.0e6              # a number larger than this (degrees or length units) is refused
INCH = 0.0254                  # m


class Motion:
    """A skeleton and its frames: names, parents (-1 the root), offsets (each joint's rest place from its parent's, in
    the parent's frame, metres), rest (each joint's rest rotation on its parent: identity for BVH and ASF), local
    (frames, joints, 3, 3) rotations on the parent's frame, root (frames, 3) the root's place, fps."""

    def __init__(self, names, parents, offsets, local, root, fps, rest=None, source=''):
        self.names = list(names)
        self.index = {n: i for i, n in enumerate(self.names)}
        self.parents = list(parents)
        self.offsets = np.asarray(offsets, dtype=np.float64)
        self.local = np.asarray(local, dtype=np.float64)
        self.root = np.asarray(root, dtype=np.float64)
        self.fps = float(fps)
        self.rest = rest
        self.source = source

    @property
    def frames(self):
        return len(self.root)

    def world(self):
        """Every joint's world rotation (frames, joints, 3, 3) and place (frames, joints, 3)."""
        n, j = self.frames, len(self.names)
        R = np.zeros((n, j, 3, 3))
        P = np.zeros((n, j, 3))
        for i, p in enumerate(self.parents):
            if p < 0:
                R[:, i] = self.local[:, i]
                P[:, i] = self.root
                continue
            R[:, i] = R[:, p] @ self.local[:, i]
            P[:, i] = P[:, p] + np.einsum('fij,j->fi', R[:, p], self.offsets[i])
        return R, P

    def rest_world(self):
        """Every joint's world rotation and place at rest (the zero pose, the root at the origin)."""
        j = len(self.names)
        R = np.zeros((j, 3, 3))
        P = np.zeros((j, 3))
        for i, p in enumerate(self.parents):
            r = np.eye(3) if self.rest is None else self.rest[i]
            if p < 0:
                R[i], P[i] = r, 0.0
                continue
            R[i] = R[p] @ r
            P[i] = P[p] + R[p] @ self.offsets[i]
        return R, P


def _checked(path):
    size = os.path.getsize(path)
    if size > MAX_BYTES:
        raise ValueError('%s: %d bytes, more than a mocap file this reader takes' % (path, size))
    with open(path, 'r', encoding='ascii', errors='replace') as f:
        return f.read()


def _number(tok):
    v = float(tok)
    if not math.isfinite(v) or abs(v) > MAX_VALUE:
        raise ValueError('a number out of range: %r' % tok)
    return v


def euler(angles_deg, axes):
    """Rotation matrices (n, 3, 3) of Euler angles (n, k) in degrees about axes (a string of 'x', 'y', 'z'), applied
    as the BVH and ASF files mean them: R = R(axes[0]) @ R(axes[1]) @ ... (each about the frame turned by the ones
    before)."""
    a = np.radians(np.asarray(angles_deg, dtype=np.float64))
    n = a.shape[0]
    R = np.broadcast_to(np.eye(3), (n, 3, 3)).copy()
    for k, ax in enumerate(axes):
        c, s = np.cos(a[:, k]), np.sin(a[:, k])
        M = np.zeros((n, 3, 3))
        i = 'xyz'.index(ax)
        j, l = (i + 1) % 3, (i + 2) % 3
        M[:, i, i] = 1.0
        M[:, j, j], M[:, j, l], M[:, l, j], M[:, l, l] = c, -s, s, c
        R = R @ M
    return R


# ---- BVH

def read_bvh(path, unit=0.01):
    """A BVH file (unit: metres per length unit of the file; 100STYLE's are centimetres)."""
    toks = _checked(path).split()
    pos = 0
    names, parents, offsets, channels = [], [], [], []
    stack = []

    def take():
        nonlocal pos
        if pos >= len(toks):
            raise ValueError('%s: the file ends too early' % path)
        pos += 1
        return toks[pos - 1]

    if take() != 'HIERARCHY':
        raise ValueError('%s: not a BVH file' % path)
    last = -1
    while True:
        t = take()
        if t in ('ROOT', 'JOINT'):
            name = take()
            parent = stack[-1] if stack else -1
            if t == 'ROOT' and names:
                raise ValueError('%s: more than one root' % path)
            names.append(name)
            parents.append(parent)
            offsets.append(None)
            channels.append([])
            last = len(names) - 1
        elif t == 'End':
            take()   # 'Site'
            names.append(names[stack[-1]] + '_end')
            parents.append(stack[-1])
            offsets.append(None)
            channels.append([])
            last = len(names) - 1
        elif t == '{':
            stack.append(last)
        elif t == '}':
            stack.pop()
            if not stack:
                break
        elif t == 'OFFSET':
            offsets[last] = [_number(take()) * unit for _ in range(3)]
        elif t == 'CHANNELS':
            k = int(take())
            if not 0 <= k <= 6:
                raise ValueError('%s: %d channels' % (path, k))
            channels[last] = [take().lower() for _ in range(k)]
        else:
            raise ValueError('%s: unexpected %r in the hierarchy' % (path, t))
        if len(names) > MAX_JOINTS:
            raise ValueError('%s: too many joints' % path)
    if take() != 'MOTION' or take() != 'Frames:':
        raise ValueError('%s: no motion' % path)
    n = int(take())
    if take() != 'Frame' or take() != 'Time:':
        raise ValueError('%s: no frame time' % path)
    dt = _number(take())
    if not 0 < n <= MAX_FRAMES or not 1e-4 < dt < 1.0:
        raise ValueError('%s: %d frames of %g s' % (path, n, dt))
    width = sum(len(c) for c in channels)
    data = np.array(toks[pos:pos + n * width], dtype=np.float64)
    if len(data) != n * width or not np.all(np.isfinite(data)) or np.max(np.abs(data)) > MAX_VALUE:
        raise ValueError('%s: the motion data is short or out of range' % path)
    data = data.reshape(n, width)
    local = np.broadcast_to(np.eye(3), (n, len(names), 3, 3)).copy()
    root = np.zeros((n, 3))
    col = 0
    for i, ch in enumerate(channels):
        rots = [c[0] for c in ch if c.endswith('rotation')]
        if rots:
            cols = [col + k for k, c in enumerate(ch) if c.endswith('rotation')]
            local[:, i] = euler(data[:, cols], rots)
        if parents[i] < 0:
            for k, c in enumerate(ch):
                if c.endswith('position'):
                    root[:, 'xyz'.index(c[0])] = data[:, col + k] * unit
        col += len(ch)
    offsets = [o if o is not None else [0.0, 0.0, 0.0] for o in offsets]
    return Motion(names, parents, offsets, local, root, 1.0 / dt, source=os.path.basename(path))


# ---- ASF / AMC

def _asf_sections(text):
    """The ASF's sections: name -> list of lines (comments out)."""
    out, cur = {}, None
    for line in text.splitlines():
        line = line.split('#')[0].rstrip()
        if not line.strip():
            continue
        if line.startswith(':'):
            parts = line[1:].split(None, 1)
            cur = parts[0]
            out.setdefault(cur, [])
            if len(parts) > 1:
                out[cur].append(parts[1])
            continue
        if cur is not None:
            out[cur].append(line.strip())
    return out


def _asf_bones(lines, scale):
    """The bones of an ASF's :bonedata: name -> dict(direction, length (m), axis (3x3), dof)."""
    bones, cur = {}, None
    for line in lines:
        tok = line.split()
        if tok[0] == 'begin':
            cur = {'dof': []}
        elif tok[0] == 'end':
            if cur is None or 'name' not in cur:
                raise ValueError('a bone without a name')
            bones[cur['name']] = cur
            cur = None
            if len(bones) > MAX_JOINTS:
                raise ValueError('too many bones')
        elif cur is None:
            continue
        elif tok[0] == 'name':
            cur['name'] = tok[1]
        elif tok[0] == 'direction':
            d = np.array([_number(x) for x in tok[1:4]])
            cur['direction'] = d / max(float(np.linalg.norm(d)), 1e-12)
        elif tok[0] == 'length':
            cur['length'] = _number(tok[1]) * scale
        elif tok[0] == 'axis':
            # (the angles applied in the letters' order about fixed axes: the matrix R(last) ... R(first))
            vals = [_number(x) for x in tok[1:4]]
            cur['axis'] = euler(np.array([vals[::-1]]), tok[4].lower()[::-1])[0]
        elif tok[0] == 'dof':
            cur['dof'] = [d.lower() for d in tok[1:]]
    return bones


def read_asf_amc(asf_path, amc_path, fps=120.0):
    """A CMU skeleton (.asf) and one of its trials (.amc). A bone's joint is where it starts (its parent's end); a
    bone's end is the joint '<bone>_end' of a leaf. A bone's world rotation is its parent's turned by its axis frame C
    and its motion M: C M C^-1, M from its dofs (rx ry rz, applied z then y then x as the CMU tools do)."""
    sec = _asf_sections(_checked(asf_path))
    units = dict(l.split()[:2] for l in sec.get('units', []) if len(l.split()) >= 2)
    scale = INCH / _number(units.get('length', '1.0'))
    bones = _asf_bones(sec.get('bonedata', []), scale)
    children = {}
    for line in sec.get('hierarchy', []):
        tok = line.split()
        if tok[0] in ('begin', 'end'):
            continue
        children.setdefault(tok[0], []).extend(tok[1:])
    root_order = next((l.split()[1:] for l in sec.get('root', []) if l.startswith('order')), [])
    names, parents, offsets, kinds = ['root'], [-1], [np.zeros(3)], [None]

    def add(name, parent_i, parent_bone):
        if name not in bones:
            raise ValueError('%s: the hierarchy names an unknown bone %s' % (asf_path, name))
        off = np.zeros(3) if parent_bone is None else parent_bone['direction'] * parent_bone['length']
        names.append(name)
        parents.append(parent_i)
        offsets.append(off)
        kinds.append(bones[name])
        me = len(names) - 1
        kids = children.get(name, [])
        for c in kids:
            add(c, me, bones[name])
        if not kids:
            names.append(name + '_end')
            parents.append(me)
            offsets.append(bones[name]['direction'] * bones[name]['length'])
            kinds.append(None)
        if len(names) > MAX_JOINTS:
            raise ValueError('%s: too many joints' % asf_path)
    for c in children.get('root', []):
        add(c, 0, None)
    frames = _amc_frames(_checked(amc_path), amc_path)
    n = len(frames)
    local = np.broadcast_to(np.eye(3), (n, len(names), 3, 3)).copy()
    root = np.zeros((n, 3))
    rvals = np.array([f.get('root', [0.0] * 6) for f in frames])
    if rvals.shape[1] < 6:
        raise ValueError('%s: a root with %d values' % (amc_path, rvals.shape[1]))
    tr = [k for k, o in enumerate(root_order) if o.upper().startswith('T')]
    rr = [k for k, o in enumerate(root_order) if o.upper().startswith('R')]
    root = rvals[:, tr] * scale
    root_r = euler(rvals[:, rr][:, ::-1], ''.join(root_order[k][1].lower() for k in rr)[::-1])
    local[:, 0] = root_r
    world_axis = [np.eye(3)] * len(names)
    for i, b in enumerate(kinds):
        if b is None:
            continue
        world_axis[i] = b.get('axis', np.eye(3))
    for i, b in enumerate(kinds):
        if b is None or not b['dof']:
            continue
        vals = np.array([f.get(names[i], [0.0] * len(b['dof'])) for f in frames])
        if vals.shape[1] != len(b['dof']):
            raise ValueError('%s: bone %s has %d values for %d dofs' % (amc_path, names[i], vals.shape[1],
                                                                       len(b['dof'])))
        rot_dofs = [(k, d[1]) for k, d in enumerate(b['dof']) if d.startswith('r')]
        # (applied z, then y, then x: the matrix Rz Ry Rx of the CMU tools)
        order = sorted(rot_dofs, key=lambda kd: 'zyx'.index(kd[1]))
        M = euler(vals[:, [k for k, _d in order]], ''.join(d for _k, d in order))
        C = world_axis[i]
        # (C M C^-1 in the world, the parent's such turn taken out: the local rotation on the parent's frame)
        local[:, i] = C @ M @ C.T
    # the joints' world rotations are products of these C M C^-1 down the chain; the offsets are given in the world
    # frame at rest, which is every frame's parent frame at rest (all rest rotations are the identity)
    return Motion(names, parents, offsets, local, root, fps, source=os.path.basename(amc_path))


def _amc_frames(text, path):
    """An AMC's frames: a list of {bone: values}."""
    frames, cur = [], None
    for line in text.splitlines():
        line = line.strip()
        if not line or line.startswith('#') or line.startswith(':'):
            continue
        tok = line.split()
        if len(tok) == 1 and tok[0].isdigit():
            cur = {}
            frames.append(cur)
            if len(frames) > MAX_FRAMES:
                raise ValueError('%s: too many frames' % path)
            continue
        if cur is None:
            raise ValueError('%s: values before the first frame' % path)
        cur[tok[0]] = [_number(x) for x in tok[1:]]
    if not frames:
        raise ValueError('%s: no frame' % path)
    return frames


# ---- glTF animations (the Quaternius library)

def gltf_clip_names(path):
    """The names of a .glb's animations."""
    doc, _binary = read_glb(path)
    return [a.get('name', 'anim%d' % k) for k, a in enumerate(doc.get('animations', []))]


def read_gltf_clip(path, clip, fps=30.0):
    """One animation of a .glb's skin, sampled at fps (its keys interpolated linearly, rotations by normalised lerp of
    quaternions the short way)."""
    if os.path.getsize(path) > 4 * MAX_BYTES:
        raise ValueError('%s: too large' % path)
    doc, binary = read_glb(path)
    skin = doc['skins'][0]
    joints = skin['joints']
    if len(joints) > MAX_JOINTS:
        raise ValueError('%s: too many joints' % path)
    nodes = doc['nodes']
    parent_of = {c: i for i, n in enumerate(nodes) for c in n.get('children', [])}
    names = [nodes[j].get('name', 'joint%d' % j) for j in joints]
    jset = {j: k for k, j in enumerate(joints)}
    parents = [jset.get(parent_of.get(j), -1) for j in joints]
    rest_t = np.array([nodes[j].get('translation', (0, 0, 0)) for j in joints], dtype=np.float64)
    rest_q = np.array([nodes[j].get('rotation', (0, 0, 0, 1)) for j in joints], dtype=np.float64)
    anims = doc.get('animations', [])
    a = next((x for x in anims if x.get('name') == clip), None)
    if a is None:
        raise ValueError('%s: no animation %s' % (path, clip))
    tracks, t_end = {}, 0.0
    for ch in a['channels']:
        node = ch['target'].get('node')
        if node not in jset or ch['target']['path'] not in ('rotation', 'translation'):
            continue
        smp = a['samplers'][ch['sampler']]
        times = accessor(doc, binary, smp['input']).astype(np.float64)
        vals = accessor(doc, binary, smp['output']).astype(np.float64)
        if smp.get('interpolation', 'LINEAR') == 'CUBICSPLINE':
            vals = vals.reshape(len(times), 3, -1)[:, 1]
        tracks[(jset[node], ch['target']['path'])] = (times, vals)
        t_end = max(t_end, float(times[-1]))
    n = max(2, int(round(t_end * fps)) + 1)
    if n > MAX_FRAMES:
        raise ValueError('%s: %s too long' % (path, clip))
    ts = np.arange(n) / fps
    q = np.broadcast_to(rest_q, (n,) + rest_q.shape).copy()
    t = np.broadcast_to(rest_t, (n,) + rest_t.shape).copy()
    for (k, what), (times, vals) in tracks.items():
        if what == 'translation':
            for c in range(3):
                t[:, k, c] = np.interp(ts, times, vals[:, c])
            continue
        vals = vals.copy()
        for i in range(1, len(vals)):
            if np.dot(vals[i], vals[i - 1]) < 0:
                vals[i] = -vals[i]
        qq = np.stack([np.interp(ts, times, vals[:, c]) for c in range(4)], axis=1)
        q[:, k] = qq / np.linalg.norm(qq, axis=1, keepdims=True)
    local = np.array([[rot_of(q[f, k]) for k in range(len(joints))] for f in range(n)])
    rest = [rot_of(x) for x in rest_q]
    # (each joint's translation on its parent may be animated: the offsets are the rest's, the root's the frames')
    root_k = parents.index(-1)
    arm = parent_of.get(joints[root_k])
    arm_r = rot_of(nodes[arm].get('rotation', (0, 0, 0, 1))) if arm is not None else np.eye(3)
    arm_s = float(np.mean(nodes[arm].get('scale', (1, 1, 1)))) if arm is not None else 1.0
    m = Motion(names, parents, rest_t * arm_s, local, t[:, root_k] * arm_s, fps, rest=rest, source=clip)
    m.translations = t * arm_s
    m.armature = arm_r
    return m
