# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""The mechanic's meshes and maps from the MakeHuman inputs (docs/PORTING.md "The GT set's windscreen, air jack and
damage crews", its inputs): mech_pc.glb (the PC model) and mech_low.glb (the PS Vita's), each part skinned to the rig's
53 bones with MakeHuman's own weights, and the parts' colour maps (*_diffuse.png: the neutral suit, gloves and helmet
with their shading baked, the shoes' and the skin's own maps).

Part names here (crew.ini Meshes=): suit (MakeHuman "Elvs Male Coveralls 1", CC-BY), helmet ("Motorcycle Helmet",
CC0), gloves ("Crude gloves", CC0), shoes (shoes02, CC0), skin (the base mesh's proxy male1591, CC0: only its head and
neck, the rest is under the clothes).
"""
import os

import numpy as np

from gltf_io import accessor, read_glb

PARTS = (('suit', 'coverall', 'coveralls_diffuse.png'), ('helmet', 'helmet', 'helmet_diffuse.png'),
         ('gloves', 'glove', 'gloves_diffuse.png'), ('shoes', 'shoe', 'shoes_diffuse.png'),
         ('skin', 'male', 'skin_diffuse.png'))


class Part:
    """One part: vertices (positions, normals, uvs), joints as rig bone names' indices, weights, triangles."""

    def __init__(self, name, pos, nrm, uv, joints, weights, tris, image):
        self.name = name
        self.pos, self.nrm, self.uv = pos, nrm, uv
        self.joints, self.weights, self.tris = joints, weights, tris
        self.image = image


def read_parts(path, rig, inputs):
    """The parts of a mechanic's model, their joints renumbered to the rig's bones (rig.index)."""
    doc, binary = read_glb(path)
    skin = doc['skins'][0]
    jnames = [doc['nodes'][j]['name'] for j in skin['joints']]
    remap = np.array([rig.index[n] for n in jnames], dtype=np.int32)
    parts = []
    for node in doc['nodes']:
        if 'mesh' not in node:
            continue
        mesh = doc['meshes'][node['mesh']]
        key = (mesh.get('name', '') + ' ' + node.get('name', '')).lower()
        spec = next((p for p in PARTS if p[1] in key), None)
        if spec is None:
            continue
        for prim in mesh['primitives']:
            a = prim['attributes']
            pos = accessor(doc, binary, a['POSITION']).astype(np.float64)
            nrm = accessor(doc, binary, a['NORMAL']).astype(np.float64)
            uv = accessor(doc, binary, a['TEXCOORD_0']).astype(np.float64)
            joints = remap[accessor(doc, binary, a['JOINTS_0']).astype(np.int32)]
            weights = accessor(doc, binary, a['WEIGHTS_0']).astype(np.float64)
            tris = accessor(doc, binary, prim['indices']).astype(np.int64).reshape(-1, 3)
            part = Part(spec[0], pos, nrm, uv, joints, weights, tris, os.path.join(inputs, spec[2]))
            if spec[0] == 'skin':
                part = _visible_skin(part, rig)
            if spec[0] == 'shoes':
                _rigid_soles(part, rig)
            parts.append(part)
    order = [p[0] for p in PARTS]
    parts.sort(key=lambda p: order.index(p.name))
    return parts


def _rigid_soles(part, rig):
    """A shoe below the ankle moves with the foot alone: the calf's share of its weights there given to the foot (a
    bent knee would otherwise drag the heel's sole into the ground)."""
    for s in 'lr':
        calf, foot = rig.index['calf_' + s], rig.index['foot_' + s]
        below = part.pos[:, 1] < rig.rest_pos[foot][1]
        for k in range(part.joints.shape[1]):
            sel = below & (part.joints[:, k] == calf)
            part.joints[sel, k] = foot
        # (a vertex weighing on both: its two shares on the foot, merged)
        for k in range(1, part.joints.shape[1]):
            for m in range(k):
                same = below & (part.joints[:, k] == part.joints[:, m]) & (part.weights[:, k] > 0)
                part.weights[same, m] += part.weights[same, k]
                part.weights[same, k] = 0.0


def _visible_skin(part, rig):
    """The body's proxy cut to what the clothes leave seen: the triangles whose corners all weigh mostly on the head
    and the neck (the face under the helmet, the neck above the collar)."""
    head = {rig.index['head'], rig.index['neck_01']}
    w_head = np.zeros(len(part.pos))
    for k in range(part.joints.shape[1]):
        w_head += np.where(np.isin(part.joints[:, k], list(head)), part.weights[:, k], 0.0)
    keep_v = w_head >= 0.5
    keep_t = keep_v[part.tris].all(axis=1)
    tris = part.tris[keep_t]
    used = np.unique(tris)
    new = -np.ones(len(part.pos), dtype=np.int64)
    new[used] = np.arange(len(used))
    return Part(part.name, part.pos[used], part.nrm[used], part.uv[used], part.joints[used], part.weights[used],
                new[tris], part.image)
