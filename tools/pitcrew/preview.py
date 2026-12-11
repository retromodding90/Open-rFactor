# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""Pictures of the set as the generator made it (a check by eye, never shipped): the men skinned on the processor,
the reference car's outline and the ground, drawn with flat shading from a camera, painter's order.
"""
import math
import os

import numpy as np
from PIL import Image, ImageDraw

import prop_meshes as pm
from car import GT
from mechanic import read_parts

COLOURS = {'suit': (60, 70, 110), 'helmet': (200, 200, 205), 'gloves': (40, 40, 40), 'shoes': (30, 30, 30),
           'skin': (205, 160, 130), 'props': (180, 60, 40), 'prop_gun': (40, 40, 40), 'wheel': (20, 20, 20)}


class Skins:
    """The meshes in bind space with their joints as rig indices (the low model: fewer triangles)."""

    def __init__(self, rig, inputs, lod=1):
        self.rig = rig
        self.items = []
        for part in read_parts(os.path.join(inputs, 'mech_low.glb' if lod else 'mech_pc.glb'), rig, inputs):
            self.items.append((part.name, part.pos, part.joints, part.weights, part.tris))
        for m in pm.all_meshes(lod, inputs):
            pos, _n, _uv, jnt, wgt, tris = m.arrays()
            idx = np.array([rig.index[n] for n in m.nodes])
            gj = idx[jnt]
            if m.frame_nodes:
                p2 = pos.copy()
                for k, nd in enumerate(m.nodes):
                    i = rig.index[nd]
                    sel = jnt[:, 0] == k
                    p2[sel] = pos[sel] @ rig.rest_rot[i].T + rig.rest_pos[i]
                pos = p2
            else:
                i = rig.index[m.nodes[0]]
                pos = pos @ rig.rest_rot[i].T + rig.rest_pos[i]
            self.items.append((m.name, pos, gj, wgt, tris))
        # the car's wheel at the wheel node (the port draws the car's own there)
        wm = pm.Mesh('wheel', ['wheel'])
        pm.cylinder(wm, (-GT.tyre_hw, 0, 0), (GT.tyre_hw, 0, 0), GT.tyre_r, GT.tyre_r, 14, 'rubber')
        pos, _n, _uv, jnt, wgt, tris = wm.arrays()
        i = rig.index['wheel']
        self.items.append(('wheel', pos @ rig.rest_rot[i].T + rig.rest_pos[i], np.full_like(jnt, i), wgt, tris))
        n = len(rig.names)
        self.ibm = np.zeros((n, 4, 4))
        for i in range(n):
            w = np.eye(4)
            w[:3, :3] = rig.rest_rot[i]
            w[:3, 3] = rig.rest_pos[i]
            self.ibm[i] = np.linalg.inv(w)

    def posed(self, solved, names):
        """The triangles (world corners) of the meshes named, for a solved pose."""
        rot, pos = solved
        n = len(rot)
        M = np.zeros((n, 4, 4))
        for i in range(n):
            M[i, :3, :3] = rot[i]
            M[i, :3, 3] = pos[i]
            M[i, 3, 3] = 1.0
        skin = M @ self.ibm
        out = []
        for name, p, j, w, tris in self.items:
            if name not in names:
                continue
            ph = np.concatenate([p, np.ones((len(p), 1))], axis=1)
            acc = np.zeros((len(p), 3))
            for k in range(j.shape[1]):
                acc += w[:, k:k + 1] * np.einsum('vij,vj->vi', skin[j[:, k]], ph)[:, :3]
            col = COLOURS.get(name, COLOURS['props'])
            out.append((acc[tris], col))
        return out


def car_tris(lifted=True):
    """The reference car as a few boxes (body, cabin, wheels), for the eye."""
    boxes = []
    lift = 0.096 if lifted else 0.0
    boxes.append(((-GT.half_w, GT.sill_y + lift, GT.tail_z), (GT.half_w, GT.belt_y + lift, GT.nose_z), (150, 20, 20)))
    boxes.append(((-0.78, GT.belt_y + lift, -3.5), (0.78, GT.roof_y + lift, GT.screen_lo[2]), (120, 20, 20)))
    for w in ('FL', 'FR', 'RL', 'RR'):
        h = GT.hub(w, lifted)
        boxes.append(((h[0] - GT.tyre_hw, h[1] - GT.tyre_r, h[2] - GT.tyre_r),
                      (h[0] + GT.tyre_hw, h[1] + GT.tyre_r, h[2] + GT.tyre_r), (25, 25, 25)))
    out = []
    for lo, hi, col in boxes:
        x0, y0, z0 = lo
        x1, y1, z1 = hi
        c = np.array([[x0, y0, z0], [x1, y0, z0], [x1, y1, z0], [x0, y1, z0], [x0, y0, z1], [x1, y0, z1],
                      [x1, y1, z1], [x0, y1, z1]])
        quads = [(0, 1, 2, 3), (4, 7, 6, 5), (0, 4, 5, 1), (3, 2, 6, 7), (0, 3, 7, 4), (1, 5, 6, 2)]
        tris = []
        for a, b, cc, d in quads:
            tris += [(a, b, cc), (a, cc, d)]
        out.append((c[np.array(tris)], col))
    return out


def box_tris(pos, rot, who=''):
    """The carried piece as its box (the reference car's front piece or rear wing, by who's team)."""
    lo, hi = GT.front_piece if who.startswith('nose') else GT.rear_wing
    h = 0.5 * (np.asarray(hi) - np.asarray(lo))
    c = np.array([[sx * h[0], sy * h[1], sz * h[2]] for sx, sy, sz in
                  ((-1, -1, -1), (1, -1, -1), (1, 1, -1), (-1, 1, -1), (-1, -1, 1), (1, -1, 1), (1, 1, 1), (-1, 1, 1))])
    c = c @ np.asarray(rot).T + np.asarray(pos)
    quads = [(0, 1, 2, 3), (4, 7, 6, 5), (0, 4, 5, 1), (3, 2, 6, 7), (0, 3, 7, 4), (1, 5, 6, 2)]
    tris = []
    for a, b, cc, d in quads:
        tris += [(a, b, cc), (a, cc, d)]
    return [(c[np.array(tris)], (40, 140, 60))]


def render(groups, eye, target, size=(960, 540), fov=45.0, ground=True):
    """A picture of triangle groups [(tris (n, 3, 3), colour)] from eye towards target."""
    eye, target = np.asarray(eye, float), np.asarray(target, float)
    f = target - eye
    f /= np.linalg.norm(f)
    r = np.cross(f, (0, 1, 0))
    r /= np.linalg.norm(r)
    u = np.cross(r, f)
    W, H = size
    foc = 0.5 * H / math.tan(math.radians(fov) * 0.5)
    img = Image.new('RGB', size, (205, 210, 215))
    d = ImageDraw.Draw(img)
    light = np.array([0.4, 0.8, 0.45])
    light /= np.linalg.norm(light)
    polys = []
    if ground:
        for gx in range(-8, 5):
            for gz in range(-8, 5):
                col = (120, 122, 125) if (gx + gz) % 2 else (128, 130, 133)
                q = np.array([[gx, 0, gz], [gx + 1, 0, gz], [gx + 1, 0, gz + 1], [gx, 0, gz + 1]], float)
                polys.append((q, col, True))
    for tris, col in groups:
        for t in tris:
            polys.append((t, col, False))
    items = []
    for q, col, flat in polys:
        rel = q - eye
        z = rel @ f
        if (z < 0.1).any():
            continue
        x = rel @ r
        y = rel @ u
        pts = [(W / 2 + foc * x[i] / z[i], H / 2 - foc * y[i] / z[i]) for i in range(len(q))]
        if flat:
            shade = 1.0
        else:
            n = np.cross(q[1] - q[0], q[2] - q[0])
            ln = np.linalg.norm(n)
            if ln < 1e-12:
                continue
            n /= ln
            if np.dot(n, eye - q[0]) < 0:
                n = -n
            shade = 0.45 + 0.55 * max(0.0, float(np.dot(n, light)))
        items.append((float(z.mean()) + (1000.0 if flat else 0.0), pts, tuple(int(c * shade) for c in col)))
    items.sort(key=lambda it: -it[0])
    for _z, pts, col in items:
        d.polygon(pts, fill=col)
    return img


def sheet(images, cols, path, labels=None):
    w, h = images[0].size
    rows = (len(images) + cols - 1) // cols
    out = Image.new('RGB', (w * cols, h * rows), (255, 255, 255))
    d = ImageDraw.Draw(out)
    for k, im in enumerate(images):
        x, y = (k % cols) * w, (k // cols) * h
        out.paste(im, (x, y))
        if labels:
            d.text((x + 6, y + 6), labels[k], fill=(0, 0, 0))
    out.save(path)
