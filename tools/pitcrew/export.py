# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""A crew set's model written as glTF 2.0 binary (crew.glb for the PC, crew_low.glb for the PS Vita), as the port
reads it (game/crew_load.c): the skeleton's nodes under one armature node, one node per mesh with its own skin (every
part of the mechanic, every prop), the materials and their maps (DDS in BC1 through MSFT_texture_dds; a tool's team
mask in PNG, named in its material's extras), and every clip as an animation (rotations of every bone that moves,
translations of the free nodes, keys thinned where a straight line between two keys stays within a tolerance).
"""
import io
import json
import math

import numpy as np
from PIL import Image

from dds import dds_bc1
from gltf_io import GlbWriter
from mathx import quat_of
from motion import FPS

ROT_TOL = math.radians(0.12)  # a rotation key dropped when the line between its neighbours stays this near
POS_TOL = 0.0006              # m: the same for a translation
# the PS Vita's model (crew_low.glb, coarse): its keys thinned that much more, by the bones' share of what is seen (the
# legs carry the feet that must stay planted; the fingers are small)
COARSE = (('index', 8.0), ('middle', 8.0), ('pinky', 8.0), ('ring', 8.0), ('thumb', 8.0), ('thigh', 1.5),
          ('calf', 1.5), ('foot', 1.5), ('ball', 1.5), ('pelvis', 1.5), ('Root', 1.5))
COARSE_OTHER = 3.0
# and the channels of one limb (or one prop) share their keys' times there: a key kept where any of them needs it
LIMBS = (('Root', 'hips'), ('pelvis', 'hips'), ('spine', 'trunk'), ('neck', 'trunk'), ('head', 'trunk'),
         ('clavicle', 'arm'), ('upperarm', 'arm'), ('lowerarm', 'arm'), ('hand', 'arm'), ('thigh', 'leg'),
         ('calf', 'leg'), ('foot', 'leg'), ('ball', 'leg'))


def _png(img):
    buf = io.BytesIO()
    img.save(buf, format='PNG', optimize=True)
    return buf.getvalue()


class Model:
    """The model being written: the rig's nodes, meshes added one by one, clips, then write()."""

    def __init__(self, rig, coarse=False):
        self.rig = rig
        self.coarse = coarse
        self.w = GlbWriter(short_floats=coarse)
        doc = self.w.doc
        doc['extensionsUsed'] = ['MSFT_texture_dds']
        doc['samplers'] = [{'magFilter': 9729, 'minFilter': 9987, 'wrapS': 10497, 'wrapT': 10497}]
        arm = {'name': rig.arm_name, 'children': []}
        doc['nodes'].append(arm)
        self.base = 1
        for i, name in enumerate(rig.names):
            node = {'name': name}
            t = rig.rest_t[i]
            if np.linalg.norm(t) > 0:
                node['translation'] = [float(v) for v in t]
            q = quat_of(rig.rest_r[i])
            if abs(q[3]) < 0.999999:
                node['rotation'] = [float(v) for v in q]
            doc['nodes'].append(node)
        for i, p in enumerate(rig.parent):
            if p < 0:
                arm['children'].append(self.base + i)
            else:
                doc['nodes'][self.base + p].setdefault('children', []).append(self.base + i)
        doc['scenes'][0]['nodes'].append(0)
        self.rest_world = []
        for i in range(len(rig.names)):
            m = np.eye(4)
            m[:3, :3] = rig.rest_rot[i]
            m[:3, 3] = rig.rest_pos[i]
            self.rest_world.append(m)

    def material(self, name, rgb, mask=None, rough=0.8):
        """A material with its map (an RGB array) in DDS; mask: a PIL picture, the tool's team mask (PNG)."""
        w = self.w
        img = w.add('images', {'name': name, 'mimeType': 'image/vnd-ms.dds', 'bufferView': w.view(dds_bc1(rgb))})
        tex = w.add('textures', {'source': img, 'sampler': 0, 'extensions': {'MSFT_texture_dds': {'source': img}}})
        mat = {'name': name, 'pbrMetallicRoughness': {'baseColorTexture': {'index': tex}, 'metallicFactor': 0.0,
                                                       'roughnessFactor': rough}}
        if mask is not None:
            mimg = w.add('images', {'name': name + '_team_mask', 'mimeType': 'image/png',
                                    'bufferView': w.view(_png(mask))})
            mtex = w.add('textures', {'source': mimg, 'sampler': 0})
            mat['extras'] = {'team_mask': mtex}
        return w.add('materials', mat)

    def mesh(self, name, pos, nrm, uv, joints, weights, tris, material, joint_names, bind_world=None):
        """A skinned mesh: joints index joint_names (rig nodes); its vertices in bind space (bind_world: the 4 x 4 that
        takes the given places there, else they are already)."""
        w = self.w
        pos = np.asarray(pos, dtype=np.float64)
        nrm = np.asarray(nrm, dtype=np.float64)
        if bind_world is not None:
            pos = pos @ bind_world[:3, :3].T + bind_world[:3, 3]
            nrm = nrm @ bind_world[:3, :3].T
        nrm = nrm / np.maximum(np.linalg.norm(nrm, axis=1, keepdims=True), 1e-9)
        used = sorted(set(int(j) for j, wt in zip(np.asarray(joints).ravel(), np.asarray(weights).ravel()) if wt > 0))
        local = {j: k for k, j in enumerate(used)}
        jl = np.vectorize(lambda j: local.get(int(j), 0))(np.asarray(joints)).astype(np.uint8)
        wt = np.asarray(weights, dtype=np.float64)
        wt = wt / np.maximum(wt.sum(axis=1, keepdims=True), 1e-9)
        attrs = {'POSITION': w.accessor(pos.astype(np.float32), target=34962, bounds=True),
                 'NORMAL': w.accessor(nrm.astype(np.float32), target=34962),
                 'TEXCOORD_0': w.accessor(np.asarray(uv, dtype=np.float32), target=34962),
                 'JOINTS_0': w.accessor(jl, target=34962),
                 'WEIGHTS_0': w.accessor(wt.astype(np.float32), target=34962)}
        idx = np.asarray(tris, dtype=np.uint16 if len(pos) < 65536 else np.uint32).ravel()
        prim = {'attributes': attrs, 'indices': w.accessor(idx, target=34963), 'material': material}
        mi = w.add('meshes', {'name': name, 'primitives': [prim]})
        gidx = [self.base + self.rig.index[joint_names[j]] for j in used]
        ibm = np.stack([np.linalg.inv(self.rest_world[self.rig.index[joint_names[j]]]) for j in used])
        ibm_acc = w.accessor(ibm.transpose(0, 2, 1).reshape(-1, 16).astype(np.float32))
        si = w.add('skins', {'name': name, 'joints': gidx, 'inverseBindMatrices': ibm_acc})
        ni = w.add('nodes', {'name': name, 'mesh': mi, 'skin': si})
        w.doc['scenes'][0]['nodes'].append(ni)

    def _scale(self, node):
        """How much coarser a node's keys are in this model."""
        if not self.coarse:
            return 1.0
        name = self.rig.names[node]
        return next((s for part, s in COARSE if name.startswith(part)), COARSE_OTHER)

    def _at_rest(self, node, path, value, tol):
        """Whether a channel's one value is its node's rest pose, within tol."""
        if path == 'translation':
            return float(np.linalg.norm(np.asarray(value) - self.rig.rest_t[node])) <= tol
        q = quat_of(self.rig.rest_r[node])
        return 2.0 * math.acos(min(1.0, abs(float(np.dot(np.asarray(value), q))))) <= tol

    def _limb(self, node):
        """The group whose channels share their keys' times in the PS Vita's model: a limb of the body, or a prop
        (its nodes' names without their numbers)."""
        name = self.rig.names[node]
        limb = next((g for part, g in LIMBS if name.startswith(part)), None)
        if limb is None:
            return name.rstrip('0123456789_')
        return limb + name[-2:] if name[-2:] in ('_l', '_r') else limb

    def _keeps(self, times, entries):
        """Each channel's keys kept (entries: (node, path, values, tolerance)): its own, or in the PS Vita's model
        its limb's (one set of times for the limb's moving channels: a third of the file's keys are times
        otherwise)."""
        keeps = [_thin(times, vals, path == 'rotation', tol) for _node, path, vals, tol in entries]
        if not self.coarse:
            return keeps
        limbs = {}
        for k, (node, _path, _vals, _tol) in enumerate(entries):
            if len(keeps[k]) > 1:
                limbs.setdefault(self._limb(node), []).append(k)
        for ks in limbs.values():
            joint = _thin_together(times, [(entries[k][2], entries[k][1] == 'rotation', entries[k][3]) for k in ks])
            for k in ks:
                keeps[k] = joint
        return keeps

    def clip(self, name, times, channels, duration):
        """An animation: channels {node index: (rotations (n, 4) or None, translations (n, 3) or None)} over times.
        Its channels with the same keys' times share their times' accessor; every key goes in the file's one packed
        view."""
        w = self.w
        samplers, chans, inputs = [], [], {}
        entries = []
        for node, (rot, tra) in sorted(channels.items()):
            scale = self._scale(node)
            for path, vals, tol in (('rotation', rot, ROT_TOL), ('translation', tra, POS_TOL)):
                if vals is not None:
                    entries.append((node, path, vals, tol * scale))
        for (node, path, vals, tol), keep in zip(entries, self._keeps(times, entries)):
            if len(keep) == 1 and self._at_rest(node, path, vals[0], tol):
                # (a node the clip leaves at its rest pose: no channel, the port poses it at rest)
                continue
            if tuple(keep) not in inputs:
                inputs[tuple(keep)] = w.packed(np.asarray(times, dtype=np.float32)[keep], bounds=True)
            v = np.asarray(vals, dtype=np.float32)[keep]
            if self.coarse and path == 'rotation':
                # (the PS Vita's model: a rotation's four numbers in 16 bits each, 0.003 degrees apart at most)
                out = w.packed(np.round(v * 32767.0).astype(np.int16), normalized=True)
            else:
                out = w.packed(v)
            si = len(samplers)
            samplers.append({'input': inputs[tuple(keep)], 'output': out})
            if not self.coarse:
                samplers[-1]['interpolation'] = 'LINEAR'   # (glTF's default: the PS Vita's model leaves it out)
            chans.append({'sampler': si, 'target': {'node': self.base + node, 'path': path}})
        w.add('animations', {'name': name, 'channels': chans, 'samplers': samplers,
                             'extras': {'duration': round(float(duration), 4)}})

    def write(self, path):
        self.w.write(path)


def _one_side(vals, rot):
    """A channel's values as floats, a rotation's on one hemisphere along the clip (the port interpolates the shorter
    way)."""
    vals = np.array(vals, dtype=np.float64)
    if rot:
        for k in range(1, len(vals)):
            if np.dot(vals[k], vals[k - 1]) < 0:
                vals[k] = -vals[k]
    return vals


def _thin(times, vals, rot, tol):
    """The keys kept: the first, the last, and each one a straight line from the last kept to the next would miss."""
    n = len(times)
    if n <= 2:
        return list(range(n))
    # a constant channel: one key
    if np.max(np.abs(_one_side(vals, rot) - _one_side(vals, rot)[0])) < 1e-5:
        return [0]
    return _thin_together(times, [(vals, rot, tol)])


def _thin_together(times, channels):
    """The keys several channels (values, rotation or not, tolerance) keep together: the first, the last, and each
    one a straight line from the last kept to the next would miss in any of them."""
    n = len(times)
    if n <= 2:
        return list(range(n))
    channels = [(_one_side(vals, rot), rot, tol) for vals, rot, tol in channels]

    def misses(a, k):
        for j in range(a + 1, k):
            u = (times[j] - times[a]) / (times[k] - times[a])
            for vals, rot, tol in channels:
                p = vals[a] * (1 - u) + vals[k] * u
                if rot:
                    p = p / np.linalg.norm(p)
                    err = 2.0 * math.acos(min(1.0, abs(float(np.dot(p, vals[j])))))
                else:
                    err = float(np.linalg.norm(p - vals[j]))
                if err > tol:
                    return True
        return False
    keep = [0]
    a = 0
    for k in range(2, n):
        if misses(a, k):
            keep.append(k - 1)
            a = k - 1
    keep.append(n - 1)
    return keep


def channels_of(rig, locals_per_frame, nodes):
    """Per node of nodes: its rotations (and translations for a free node) over the frames."""
    out = {}
    for i in nodes:
        rot = np.array([f[i][0] for f in locals_per_frame])
        tra = np.array([f[i][1] for f in locals_per_frame]) if rig.names[i] in rig.free else None
        out[i] = (rot, tra)
    return out


def frame_times(n):
    return [k / FPS for k in range(n)]


def atlas_pack(images, cells, size):
    """The PS Vita's atlas: each picture resized into its cell (x, y, side) of a square of size: (RGB array, uv maps:
    name -> (u0, v0, su, sv))."""
    atlas = Image.new('RGB', (size, size), (128, 128, 128))
    maps = {}
    for name, img in images.items():
        x, y, s = cells[name]
        atlas.paste(img.convert('RGB').resize((s, s), Image.LANCZOS), (x, y))
        maps[name] = (x / size, y / size, s / size, s / size)
    return np.asarray(atlas), maps


def to_cell(uv, cell):
    """Map coordinates into an atlas cell (wrapped into the picture first), kept half a texel in."""
    u0, v0, su, sv = cell
    uv = np.asarray(uv, dtype=np.float64)
    f = uv - np.floor(uv)
    f = np.clip(f, 0.002, 0.998)
    return np.stack([u0 + f[:, 0] * su, v0 + f[:, 1] * sv], axis=1)


def json_dump(obj):
    return json.dumps(obj, indent=1)
