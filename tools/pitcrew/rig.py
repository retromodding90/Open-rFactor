# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""The crew's skeleton: MakeHuman's "game_engine" rig (CC0, 53 bones, the fingers included) as the mechanic's own model
gives it, and the nodes of the things the men handle that the generator adds (props.py PROP_NODES): a free node is
placed by every pose (a wheel gun, the pit board, a wheel in the hands, the hoses' points); a fixed one follows its
parent bone (a cloth under the right palm, a spray bottle on the belt).

A pose is the world rotation of every bone and the world position of the free ones: Pose.rot[name] (3 x 3) and
Pose.pos[name] (3,). A node without a rotation of its own in a pose keeps its rest relation to its parent.
Rig.solve(pose) gives every node's world rotation and position (forward kinematics), Rig.chain(pose, name) only the
chain from the root to one node (the solver's many small questions), Rig.local(solved) the glTF channels.
"""
import numpy as np

from gltf_io import accessor, read_glb
from mathx import quat_of, rot_of


class Rig:
    """The skeleton read from the mechanic's glTF (its skin's joints), the props' nodes added."""

    def __init__(self, mech_glb, prop_nodes):
        doc, binary = read_glb(mech_glb)
        nodes = doc['nodes']
        skin = doc['skins'][0]
        joints = skin['joints']
        parent_of = {}
        for i, n in enumerate(nodes):
            for c in n.get('children', []):
                parent_of[c] = i
        # the armature node above Root (the rig's object): its fixed world transform
        root_node = next(j for j in joints if parent_of.get(j) not in joints)
        self.armature = parent_of.get(root_node)
        self.names = [nodes[j]['name'] for j in joints]
        self.index = {n: i for i, n in enumerate(self.names)}
        self.parent = [self.index.get(nodes[parent_of[j]]['name'], -1) if j in parent_of else -1 for j in joints]
        self.rest_t = [np.array(nodes[j].get('translation', (0, 0, 0)), dtype=np.float64) for j in joints]
        self.rest_r = [rot_of(nodes[j].get('rotation', (0, 0, 0, 1))) for j in joints]
        self.inverse_bind = accessor(doc, binary, skin['inverseBindMatrices']).reshape(-1, 4, 4).transpose(0, 2, 1)
        arm = nodes[self.armature] if self.armature is not None else {}
        self.arm_name = arm.get('name', 'rig')
        self.arm_r = rot_of(arm.get('rotation', (0, 0, 0, 1)))
        self.arm_t = np.array(arm.get('translation', (0, 0, 0)), dtype=np.float64)
        self.bones = len(self.names)
        self.free = {'Root', 'pelvis'}
        self._rest_world()
        for name, parent, t, r, free in prop_nodes:
            self.add_node(name, parent, t, r, free)
        self._chains = {}

    def _rest_world(self):
        """Every bone's world rotation and position at rest."""
        n = len(self.names)
        self.rest_rot = [None] * n
        self.rest_pos = [None] * n
        for i in range(n):
            p = self.parent[i]
            pr, pp = (self.rest_rot[p], self.rest_pos[p]) if p >= 0 else (self.arm_r, self.arm_t)
            self.rest_rot[i] = pr @ self.rest_r[i]
            self.rest_pos[i] = pp + pr @ self.rest_t[i]

    def add_node(self, name, parent, translation, rotation, free):
        """A prop's node added under parent: its rest translation and rotation in the parent's frame (rotation None:
        the parent's), free when every pose places it."""
        p = self.index[parent]
        self.names.append(name)
        self.index[name] = len(self.names) - 1
        self.parent.append(p)
        self.rest_t.append(np.array(translation, dtype=np.float64))
        self.rest_r.append(np.eye(3) if rotation is None else np.asarray(rotation, dtype=np.float64))
        self.rest_rot.append(self.rest_rot[p] @ self.rest_r[-1])
        self.rest_pos.append(self.rest_pos[p] + self.rest_rot[p] @ self.rest_t[-1])
        if free:
            self.free.add(name)

    def _node(self, i, pose, rot, pos):
        p = self.parent[i]
        pr, pp = (rot[p], pos[p]) if p >= 0 else (self.arm_r, self.arm_t)
        name = self.names[i]
        # without a rotation of its own, a node keeps its rest relation to its parent
        rot[i] = pose.rot.get(name, pr @ self.rest_r[i])
        pos[i] = pose.pos[name] if name in self.free and name in pose.pos else pp + pr @ self.rest_t[i]

    def solve(self, pose):
        """World rotations and positions of every node for a pose (lists by node index)."""
        n = len(self.names)
        rot, pos = [None] * n, [None] * n
        for i in range(n):
            self._node(i, pose, rot, pos)
        return rot, pos

    def chain(self, pose, name):
        """World rotation and position of one node, its chain from the root alone."""
        idx = self._chains.get(name)
        if idx is None:
            idx = []
            i = self.index[name]
            while i >= 0:
                idx.append(i)
                i = self.parent[i]
            idx = idx[::-1]
            self._chains[name] = idx
        rot, pos = {}, {}
        for i in idx:
            p = self.parent[i]
            pr, pp = (rot[p], pos[p]) if p >= 0 else (self.arm_r, self.arm_t)
            nm = self.names[i]
            rot[i] = pose.rot.get(nm, pr @ self.rest_r[i])
            pos[i] = pose.pos[nm] if nm in self.free and nm in pose.pos else pp + pr @ self.rest_t[i]
        last = idx[-1]
        return rot[last], pos[last]

    def local(self, solved):
        """The glTF channels of a solved pose: (local rotation quaternion, local translation) per node."""
        rot, pos = solved
        out = []
        for i in range(len(self.names)):
            p = self.parent[i]
            pr, pp = (rot[p], pos[p]) if p >= 0 else (self.arm_r, self.arm_t)
            out.append((quat_of(pr.T @ rot[i]), pr.T @ (pos[i] - pp)))
        return out

    def world_of(self, name, solved):
        i = self.index[name]
        return solved[0][i], solved[1][i]


class Pose:
    """World rotations and free positions by node name."""

    def __init__(self):
        self.rot = {}
        self.pos = {}
