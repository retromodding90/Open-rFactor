# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""The props' meshes, made by script in their own frames (props.py), and their map: one atlas of flat colour cells and
the pit board's two faces (lettered with the generator's own 5 x 7 dot font), for the PC model at 512 x 512 and the
PS Vita's at a quarter of it inside its atlas.

A Mesh is a list of vertices (position, normal, map coordinate) and triangles, each vertex skinned to the nodes named
in Mesh.nodes (four joints and weights a vertex: a rigid prop has one node; a hose's rings share two neighbours). The
low model's props have fewer sides (lod=1).
"""
import math

import numpy as np
from PIL import Image, ImageDraw

from props import (AIR_HOSE_LEN, AIR_POINTS, CLOTH_LONG, CLOTH_THICK, CLOTH_WIDE, DRILL_BATTERY, DRILL_BIT,
                   DRILL_BODY, DRILL_HANDLE, DRILL_TRIGGER, FUEL_HOSE_LEN, GUN_SOCKET, HOSE_POINTS, LANCE_BACK,
                   LANCE_TIP, NOZZLE_LEN, RIG_BOOM, RIG_HOOK, WRENCH_TIP, air_names, hose_names)

ATLAS = 512
CELL = 32
# the atlas's colour cells: name -> (column, row, colour)
COLOURS = {
    'rubber': (0, 0, (24, 24, 26)), 'metal': (1, 0, (88, 90, 94)), 'alu': (2, 0, (176, 180, 186)),
    'chrome': (3, 0, (210, 212, 216)), 'red': (4, 0, (196, 30, 28)), 'yellow': (5, 0, (232, 188, 24)),
    'white': (6, 0, (236, 236, 232)), 'orange': (7, 0, (236, 110, 20)), 'blue': (8, 0, (28, 70, 160)),
    'cloth': (9, 0, (40, 95, 200)), 'visor': (10, 0, (150, 112, 40)), 'hose': (11, 0, (34, 34, 36)),
    'green': (12, 0, (40, 140, 60)), 'dark': (13, 0, (52, 54, 58)), 'grey': (14, 0, (128, 130, 134)),
    'black': (15, 0, (12, 12, 12)),
}
BOARD_FRONT = (0, 256, 256, 128)  # x, y, w, h in the atlas
BOARD_BACK = (256, 256, 256, 128)

# the generator's own dot font: 5 x 7, one string of 35 dots a letter, rows from the top
FONT = {
    'A': '01110100011000111111100011000110001', 'B': '11110100011000111110100011000111110',
    'E': '11111100001000011110100001000011111', 'G': '01111100001000010111100011000101111',
    'K': '10001100101010011000101001001010001', 'N': '10001110011010110011100011000110001',
    'O': '01110100011000110001100011000101110', 'R': '11110100011000111110101001001010001',
    'S': '01111100001000001110000010000111110', 'T': '11111001000010000100001000010000100',
    'P': '11110100011000111110100001000010000', 'I': '01110001000010000100001000010001110',
    '1': '00100011000010000100001000010001110', ' ': '0' * 35,
}


class Mesh:
    def __init__(self, name, nodes):
        self.name = name
        self.nodes = list(nodes)
        self.frame_nodes = False  # True: each vertex given in its own (first) joint's frame, else in the first node's
        self.pos, self.nrm, self.uv, self.jnt, self.wgt, self.tris = [], [], [], [], [], []

    def add(self, pos, nrm, uv, joints=(0, 0, 0, 0), weights=(1.0, 0.0, 0.0, 0.0)):
        self.pos.append(np.asarray(pos, dtype=np.float64))
        n = np.asarray(nrm, dtype=np.float64)
        self.nrm.append(n / max(np.linalg.norm(n), 1e-9))
        self.uv.append(np.asarray(uv, dtype=np.float64))
        self.jnt.append(joints)
        self.wgt.append(weights)
        return len(self.pos) - 1

    def tri(self, a, b, c):
        self.tris.append((a, b, c))

    def arrays(self):
        return (np.array(self.pos), np.array(self.nrm), np.array(self.uv), np.array(self.jnt, dtype=np.int32),
                np.array(self.wgt), np.array(self.tris, dtype=np.int64))


def cell_uv(name):
    c, r, _col = COLOURS[name]
    return ((c + 0.5) * CELL / ATLAS, (r + 0.5) * CELL / ATLAS)


def _frame_of(axis):
    a = np.asarray(axis, dtype=np.float64)
    a = a / np.linalg.norm(a)
    ref = np.array([0.0, 1.0, 0.0]) if abs(a[1]) < 0.9 else np.array([1.0, 0.0, 0.0])
    u = np.cross(a, ref)
    u /= np.linalg.norm(u)
    return a, u, np.cross(a, u)


def cylinder(m, p0, p1, r0, r1, sides, colour, caps=True, joint=0):
    """A frustum from p0 (radius r0) to p1 (radius r1), its ends closed."""
    p0, p1 = np.asarray(p0, dtype=np.float64), np.asarray(p1, dtype=np.float64)
    a, u, v = _frame_of(p1 - p0)
    uv = cell_uv(colour)
    j = (joint, 0, 0, 0)
    ring0, ring1 = [], []
    for k in range(sides):
        t = 2 * math.pi * k / sides
        d = u * math.cos(t) + v * math.sin(t)
        n = d * (p1 - p0).dot(a) + a * (r0 - r1)
        ring0.append(m.add(p0 + d * r0, n, uv, j))
        ring1.append(m.add(p1 + d * r1, n, uv, j))
    for k in range(sides):
        k2 = (k + 1) % sides
        m.tri(ring0[k], ring0[k2], ring1[k2])
        m.tri(ring0[k], ring1[k2], ring1[k])
    if caps:
        for p, r, sgn in ((p0, r0, -1.0), (p1, r1, 1.0)):
            c = m.add(p, a * sgn, uv, j)
            ring = [m.add(p + (u * math.cos(2 * math.pi * k / sides) + v * math.sin(2 * math.pi * k / sides)) * r,
                          a * sgn, uv, j) for k in range(sides)]
            for k in range(sides):
                if sgn > 0:
                    m.tri(c, ring[k], ring[(k + 1) % sides])
                else:
                    m.tri(c, ring[(k + 1) % sides], ring[k])


def box(m, centre, half, colour, rot=None, joint=0, face_uv=None):
    """A box about centre with half sides half, turned by rot (3 x 3); face_uv: (face index, (u0, v0, u1, v1)) a face
    mapped over a rectangle of the atlas (the board's faces: read the right way round from outside), the others flat
    colour."""
    c = np.asarray(centre, dtype=np.float64)
    R = np.eye(3) if rot is None else np.asarray(rot, dtype=np.float64)
    h = np.asarray(half, dtype=np.float64)
    j = (joint, 0, 0, 0)
    faces = [((0, 1), (1, 2)), ((0, -1), (2, 1)), ((1, 1), (2, 0)), ((1, -1), (0, 2)), ((2, 1), (0, 1)),
             ((2, -1), (1, 0))]
    for fi, ((ax, sg), (ua, va)) in enumerate(faces):
        n = np.zeros(3)
        n[ax] = sg
        corners = []
        for su, sv in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
            p = n * h[ax]
            p = p.copy()
            p[ua] = su * h[ua]
            p[va] = sv * h[va]
            corners.append((p, su, sv))
        idx = []
        for p, su, sv in corners:
            if face_uv and face_uv[0] == fi:
                u0, v0, u1, v1 = face_uv[1]
                uv = (u0 + (u1 - u0) * (su * sg + 1) * 0.5, v0 + (v1 - v0) * (1 - sv) * 0.5)
            else:
                uv = cell_uv(colour)
            idx.append(m.add(c + R @ p, R @ n, uv, j))
        # wound so that the face looks out along n
        a, b, cc, d = idx
        if np.dot(np.cross(m.pos[b] - m.pos[a], m.pos[cc] - m.pos[a]), R @ n) < 0:
            m.tri(a, cc, b)
            m.tri(a, d, cc)
        else:
            m.tri(a, b, cc)
            m.tri(a, cc, d)


def ellipsoid(m, centre, radii, colour, sides=10, rings=6, joint=0):
    c = np.asarray(centre, dtype=np.float64)
    r = np.asarray(radii, dtype=np.float64)
    uv = cell_uv(colour)
    rows = []
    for i in range(rings + 1):
        th = math.pi * i / rings
        row = []
        for k in range(sides):
            ph = 2 * math.pi * k / sides
            d = np.array([math.sin(th) * math.cos(ph), math.cos(th), math.sin(th) * math.sin(ph)])
            row.append(m.add(c + d * r, d / r, uv, (joint, 0, 0, 0)))
        rows.append(row)
    for i in range(rings):
        for k in range(sides):
            k2 = (k + 1) % sides
            m.tri(rows[i][k], rows[i][k2], rows[i + 1][k2])
            m.tri(rows[i][k], rows[i + 1][k2], rows[i + 1][k])


def tube(m, nodes, length, radius, sides, colour, rings_per=3):
    """A hose bending with a chain of nodes: rings from one node to the next, each skinned to its two nodes by where it
    lies between them. Its bind pose: the chain straight along +X, its nodes length / (n - 1) apart (props.py gives the
    chains that rest), the places in the first node's frame."""
    n = len(nodes)
    seg = length / (n - 1)
    uv = cell_uv(colour)
    rings = []
    for k in range(n - 1):
        for q in range(rings_per):
            f = q / rings_per
            rings.append((k, f))
    rings.append((n - 2, 1.0))
    idx = []
    for k, f in rings:
        row = []
        for s in range(sides):
            t = 2 * math.pi * s / sides
            d = np.array([0.0, math.cos(t), math.sin(t)])
            p = np.array([(k + f) * seg, 0.0, 0.0]) + d * radius
            w0 = 1.0 - f
            j = (k, min(k + 1, n - 1), 0, 0)
            row.append(m.add(p, d, uv, j, (w0, 1.0 - w0, 0.0, 0.0)))
        idx.append(row)
    for i in range(len(idx) - 1):
        for s in range(sides):
            s2 = (s + 1) % sides
            m.tri(idx[i][s], idx[i][s2], idx[i + 1][s2])
            m.tri(idx[i][s], idx[i + 1][s2], idx[i + 1][s])


def board(lod):
    m = Mesh('prop_board', ['board'])
    sides = 8 if lod == 0 else 5
    cylinder(m, (0, -0.25, 0), (0, 1.48, 0), 0.016, 0.014, sides, 'alu')
    cylinder(m, (0, -0.30, 0), (0, -0.25, 0), 0.019, 0.019, sides, 'rubber')
    u0, v0 = BOARD_FRONT[0] / ATLAS, BOARD_FRONT[1] / ATLAS
    u1, v1 = (BOARD_FRONT[0] + BOARD_FRONT[2]) / ATLAS, (BOARD_FRONT[1] + BOARD_FRONT[3]) / ATLAS
    box(m, (0, 1.66, 0), (0.29, 0.20, 0.008), 'white', face_uv=(4, (u0, v0, u1, v1)))
    b0, c0 = BOARD_BACK[0] / ATLAS, BOARD_BACK[1] / ATLAS
    b1, c1 = (BOARD_BACK[0] + BOARD_BACK[2]) / ATLAS, (BOARD_BACK[1] + BOARD_BACK[3]) / ATLAS
    # the back face's own map: the same box's -Z face mapped over the back cell
    back = Mesh('tmp', ['board'])
    box(back, (0, 1.66, 0), (0.29, 0.20, 0.008), 'white', face_uv=(5, (b0, c0, b1, c1)))
    _merge_face(m, back, 5)
    box(m, (0, 1.66, 0), (0.30, 0.21, 0.004), 'dark')
    return m


def _merge_face(m, other, face):
    """The face of other's box (its two triangles) added to m (the board's back, mapped on its own cell)."""
    tris = other.tris[face * 2:face * 2 + 2]
    remap = {}
    for t in tris:
        for v in t:
            if v not in remap:
                remap[v] = m.add(other.pos[v], other.nrm[v], other.uv[v], other.jnt[v], other.wgt[v])
    for a, b, c in tris:
        m.tri(remap[a], remap[b], remap[c])


def cloth(lod):
    """The rag folded into a pad under the palm (props.py: its frame's +Y out of the palm, its origin the middle of
    its outer face, the pad behind it): its folded layers, a little apart at their edges, and its loose corner out
    from under the heel of the hand, turned up away from the glass."""
    m = Mesh('prop_cloth', ['cloth'])
    hl, hw, t = CLOTH_LONG * 0.5, CLOTH_WIDE * 0.5, CLOTH_THICK
    ellipsoid(m, (0.0, -t * 0.5, 0.0), (hl, t * 0.5, hw), 'cloth', 10 if lod == 0 else 6, 5 if lod == 0 else 3)
    if lod == 0:
        # (its folds: the layers' edges along the fingers, a little proud of the pad)
        for k, z in enumerate((-0.6, 0.55)):
            box(m, (0.0, -t * (0.35 + 0.3 * k), hw * z), (hl * 0.9, 0.004, hw * 0.42), 'cloth',
                rot=_rot_z(0.04 * (1 - 2 * k)))
    box(m, (-hl - 0.025, -t * 0.9, 0.01), (0.035, 0.003, hw * 0.6), 'cloth', rot=_rot_z(0.45))
    return m


def spray(lod):
    m = Mesh('prop_spray', ['spray'])
    s = 9 if lod == 0 else 6
    cylinder(m, (0, -0.09, 0), (0, 0.07, 0), 0.034, 0.032, s, 'white')
    cylinder(m, (0, 0.07, 0), (0, 0.10, 0), 0.016, 0.014, s, 'white')
    box(m, (0, 0.115, 0.012), (0.014, 0.018, 0.03), 'red')
    box(m, (0, 0.095, 0.035), (0.006, 0.02, 0.008), 'red')
    # its belt clip
    box(m, (0, 0.0, -0.036), (0.02, 0.05, 0.004), 'dark')
    return m


def visor(lod):
    """The fuel man's face shield over his helmet, gold-smoked."""
    m = Mesh('prop_visor', ['visor'])
    cols, rows = (10, 3) if lod == 0 else (6, 2)
    uv = cell_uv('visor')
    grid = []
    for i in range(rows + 1):
        y = -0.08 + 0.15 * i / rows
        row = []
        for k in range(cols + 1):
            a = -1.05 + 2.1 * k / cols
            r = 0.155 - 0.02 * (i / rows - 0.5) ** 2
            p = np.array([r * math.sin(a), y, r * math.cos(a) - 0.115])
            row.append(m.add(p, (math.sin(a), 0.0, math.cos(a)), uv))
        grid.append(row)
    for i in range(rows):
        for k in range(cols):
            m.tri(grid[i][k], grid[i][k + 1], grid[i + 1][k + 1])
            m.tri(grid[i][k], grid[i + 1][k + 1], grid[i + 1][k])
    return m


def lance(lod):
    m = Mesh('prop_lance', ['lance'])
    s = 8 if lod == 0 else 5
    cylinder(m, (-0.07, 0, 0), (0.07, 0, 0), 0.016, 0.016, s, 'rubber')
    cylinder(m, (0, 0, -LANCE_BACK), (0, 0, LANCE_TIP - 0.07), 0.014, 0.014, s, 'alu')
    cylinder(m, (0, 0, LANCE_TIP - 0.07), (0, 0, LANCE_TIP), 0.021, 0.012, s, 'chrome')
    cylinder(m, (0, 0, -LANCE_BACK - 0.04), (0, 0, -LANCE_BACK), 0.022, 0.022, s, 'yellow')
    return m


def nozzle(lod):
    """The fuel nozzle (the node hose_00, its origin at its tip, its body along +X)."""
    m = Mesh('prop_nozzle', ['hose_00'])
    s = 10 if lod == 0 else 6
    cylinder(m, (0, 0, 0), (0.09, 0, 0), 0.034, 0.042, s, 'chrome')
    cylinder(m, (0.09, 0, 0), (NOZZLE_LEN, 0, 0), 0.045, 0.032, s, 'red')
    box(m, (0.20, 0.075, 0), (0.08, 0.012, 0.014), 'rubber')
    box(m, (0.13, 0.05, 0), (0.01, 0.03, 0.012), 'rubber')
    box(m, (0.27, 0.05, 0), (0.01, 0.03, 0.012), 'rubber')
    box(m, (0.10, -0.06, 0), (0.035, 0.014, 0.014), 'rubber')
    return m


def fuel_hose(lod):
    m = Mesh('prop_fuelhose', hose_names()[1:])
    tube(m, list(range(HOSE_POINTS - 1)), FUEL_HOSE_LEN, 0.028, 8 if lod == 0 else 5, 'hose', 3 if lod == 0 else 1)
    return m


def air_hose(lod):
    m = Mesh('prop_airhose', air_names())
    tube(m, list(range(AIR_POINTS)), AIR_HOSE_LEN, 0.013, 6 if lod == 0 else 4, 'yellow', 3 if lod == 0 else 1)
    return m


def fuel_rig(lod):
    """The fuel rig at the garage line (without the fuel trolley): a weighted base, a column, a hook the nozzle rests
    on (props.py RIG_HOOK) and a boom the hose hangs from (props.py RIG_BOOM), both towards the car (+Z)."""
    m = Mesh('prop_fuelrig', ['fuel_rig'])
    s = 10 if lod == 0 else 6
    box(m, (0, 0.04, 0), (0.32, 0.04, 0.32), 'dark')
    box(m, (0.0, 0.30, 0.0), (0.20, 0.22, 0.20), 'red')
    cylinder(m, (0, 0.08, 0), (0, RIG_BOOM[1] + 0.13, 0), 0.055, 0.05, s, 'red')
    box(m, (-0.07, 1.45, 0.07), (0.05, 0.16, 0.03), 'grey')
    cylinder(m, (0, RIG_HOOK[1] - 0.10, 0.04), (0, RIG_HOOK[1] - 0.10, RIG_HOOK[2]), 0.022, 0.02, s, 'metal')
    box(m, (0, RIG_HOOK[1] - 0.10, RIG_HOOK[2]), (0.05, 0.03, 0.03), 'rubber')
    cylinder(m, (0, RIG_BOOM[1] + 0.13, 0), (0, RIG_BOOM[1] + 0.13, RIG_BOOM[2] - 0.05), 0.04, 0.035, s, 'red')
    cylinder(m, (0, RIG_BOOM[1] + 0.13, RIG_BOOM[2] - 0.05), RIG_BOOM, 0.03, 0.03, s, 'metal')
    return m


def drill(lod):
    m = Mesh('prop_drill', ['drill'])
    s = 8 if lod == 0 else 5
    box(m, DRILL_HANDLE[1], np.add(DRILL_HANDLE[2], (0.0, 0.008, 0.0)), 'rubber')   # (into the body and the battery)
    box(m, DRILL_TRIGGER[1], DRILL_TRIGGER[2], 'dark')
    box(m, DRILL_BODY[1], DRILL_BODY[2], 'yellow')
    front = DRILL_BODY[1][2] + DRILL_BODY[2][2]
    cylinder(m, (0, DRILL_BIT[1], front), DRILL_BIT, 0.016, 0.012, s, 'metal')
    box(m, DRILL_BATTERY[1], DRILL_BATTERY[2], 'rubber')
    return m


def wrench(lod):
    m = Mesh('prop_wrench', ['wrench'])
    s = 8 if lod == 0 else 5
    cylinder(m, (0, 0, -0.06), (0, 0, WRENCH_TIP - 0.04), 0.013, 0.013, s, 'chrome')
    cylinder(m, (0, 0, WRENCH_TIP - 0.04), (0, 0, WRENCH_TIP), 0.024, 0.024, s, 'chrome')
    cylinder(m, (0, 0, -0.06), (0, 0, 0.08), 0.017, 0.017, s, 'rubber')
    return m


def _rot_z(a):
    c, s = math.cos(a), math.sin(a)
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1.0]])


def _letters(draw, text, x0, y0, dot, colour):
    x = x0
    for ch in text:
        g = FONT.get(ch, FONT[' '])
        for r in range(7):
            for c in range(5):
                if g[r * 5 + c] == '1':
                    draw.rectangle([x + c * dot, y0 + r * dot, x + (c + 1) * dot - 2, y0 + (r + 1) * dot - 2],
                                   fill=colour)
        x += 6 * dot


def atlas():
    """The props' map (RGB, ATLAS square): the colour cells and the board's faces ("BRAKES ON" in front, "1ST GEAR"
    behind: what a GT board man shows the driver while he waits, then as he lifts it)."""
    img = Image.new('RGB', (ATLAS, ATLAS), (128, 128, 128))
    d = ImageDraw.Draw(img)
    for name, (c, r, col) in COLOURS.items():
        d.rectangle([c * CELL, r * CELL, (c + 1) * CELL - 1, (r + 1) * CELL - 1], fill=col)
    for (x, y, w, h), lines, bg in ((BOARD_FRONT, ('BRAKES', 'ON'), (236, 236, 232)),
                                    (BOARD_BACK, ('1', 'GEAR'), (240, 200, 30))):
        d.rectangle([x, y, x + w - 1, y + h - 1], fill=bg)
        d.rectangle([x + 3, y + 3, x + w - 4, y + h - 4], outline=(20, 20, 20), width=3)
        dot = 6
        for k, line in enumerate(lines):
            tw = len(line) * 6 * dot - dot
            _letters(d, line, x + (w - tw) // 2, y + 14 + k * 8 * dot, dot, (20, 20, 20))
    return img


def gun(lod, inputs):
    """The wheel gun (Wilbruh's model, CC BY 4.0: CREDITS.txt) on its node, its socket on its own node (it turns as
    the nut runs): the triangles all of whose corners lie round the socket's axis ahead of the nose."""
    import os
    d = np.load(os.path.join(inputs, 'gun.npz'))
    k = 'low_' if lod else 'pc_'
    p, n, uv, tris = d[k + 'p'], d[k + 'n'], d[k + 'uv'], d[k + 'tris']
    sx, sy, sz = GUN_SOCKET
    in_socket = (p[:, 2] > sz - 0.012) & (np.hypot(p[:, 0] - sx, p[:, 1] - sy) < 0.034)
    tri_socket = in_socket[tris].all(axis=1)
    m = Mesh('prop_gun', ['gun', 'gun_socket'])
    m.frame_nodes = True
    remap = {}
    for t, sock in zip(tris, tri_socket):
        idx = []
        for v in t:
            key = (int(v), bool(sock))
            if key not in remap:
                q = p[v] - (np.array(GUN_SOCKET) if sock else 0.0)
                remap[key] = m.add(q, n[v], uv[v], (1 if sock else 0, 0, 0, 0))
            idx.append(remap[key])
        m.tri(*idx)
    return m


# each prop mesh's nodes (the nodes a role that shows it animates)
MESH_NODES = {
    'prop_board': ['board'], 'prop_cloth': ['cloth'], 'prop_spray': ['spray'],
    'prop_visor': ['visor'], 'prop_lance': ['lance', 'lance_tip'], 'prop_nozzle': ['hose_00'],
    'prop_fuelhose': hose_names()[1:], 'prop_airhose': air_names(), 'prop_fuelrig': ['fuel_rig'],
    'prop_drill': ['drill'], 'prop_wrench': ['wrench'], 'prop_gun': ['gun', 'gun_socket', 'gun_tip'],
}


def all_meshes(lod, inputs):
    return [board(lod), cloth(lod), spray(lod), visor(lod), lance(lod), nozzle(lod), fuel_hose(lod), air_hose(lod),
            fuel_rig(lod), drill(lod), wrench(lod), gun(lod, inputs)]
