# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""The reference car the GT set's men work on: our own measures of a GT car (a two-door coupe of about 4.7 m), in the
set's frame (glTF: right-handed, y up, metres; the stall's mark at the origin, the car's front +Z, its left +X; the
garage on its right, -X). The port puts each man on the real car by his anchor (docs/PORTING.md "Animated pit crew"):
these numbers only have to be a plausible car, the real one's measures replace them at the stop.
"""
import math

import numpy as np

JACK_LIFT = 0.096  # m: how high the game's jacks lift a wheel (spec_stands 11.2)
BONNET_NOSE_Y = 0.72  # m: the bonnet's top at the nose
ARCH_GAP = 0.08       # m: a wheel arch's room round its tyre
ARCH_INNER = 0.20     # m: the arch's inner wall inside the tyre's inner face (the suspension's room)


class Car:
    def __init__(self):
        self.track = (1.64, 1.62)       # m between the wheels' centres, front and rear
        self.axle_z = (-1.05, -3.75)    # the front and the rear axle
        self.tyre_r = 0.34
        self.tyre_hw = 0.155            # half the tyre's width
        self.nut_out = 0.035            # the nut beyond the tyre's outer face
        self.nose_z, self.tail_z = 0.0, -4.70
        self.half_w = 0.99              # the body's half width at the wheel arches
        self.sill_y, self.belt_y, self.roof_y = 0.16, 0.86, 1.22
        self.garage_x = -6.4            # the garage's inside, where the men wait
        self.line_x = -3.25             # the garage line: the new tyres lie flat just outside it
        # the windscreen: its bottom edge (at the scuttle) and its top edge (at the roof), each (x half width, y, z);
        # bulging outwards by bulge in its middle
        self.screen_lo = (0.68, 0.90, -1.75)
        self.screen_hi = (0.56, 1.21, -2.45)
        self.screen_bulge = 0.05
        # the fuel filler on the garage's side, above and ahead of the rear wheel (its cap's centre, the way into it)
        self.filler = np.array([-0.89, 1.02, -3.38])
        self.filler_in = np.array([0.96, -0.22, 0.0]) / math.hypot(0.96, 0.22)
        # the air jack's coupling: at the car's back, a little to the garage's side of its middle under the bumper (the
        # lance goes in along +Z)
        self.jack = np.array([-0.20, 0.42, self.tail_z + 0.04])
        # the pieces the damage crew carries (each an axis-aligned box: lo, hi), its grips (each man's two hands)
        # (the nose as wide as the car's front: its men's hands on its ends outside the car's sides)
        self.front_piece = (np.array([-0.99, 0.07, -0.78]), np.array([0.99, 0.56, 0.0]))
        self.rear_wing = (np.array([-0.86, 1.10, -4.70]), np.array([0.86, 1.30, -4.38]))

    # ---- the wheels
    def hub(self, w, lifted=True):
        """A wheel's centre: w in FL FR RL RR; lifted: with the car on its jacks."""
        x = self.track[0 if w[0] == 'F' else 1] * 0.5 * (1 if w[1] == 'L' else -1)
        y = self.tyre_r + (JACK_LIFT if lifted else 0.0)
        return np.array([x, y, self.axle_z[0 if w[0] == 'F' else 1]])

    def side(self, w):
        return 1.0 if w[1] == 'L' else -1.0

    def nut(self, w, lifted=True):
        """The wheel's centre nut: its outer face, where the gun's socket meets it."""
        h = self.hub(w, lifted)
        return h + np.array([self.side(w) * (self.tyre_hw + self.nut_out), 0.0, 0.0])

    def tyre_face(self, w, lifted=True):
        h = self.hub(w, lifted)
        return h + np.array([self.side(w) * self.tyre_hw, 0.0, 0.0])

    # ---- the windscreen
    def screen_point(self, u, v):
        """A point of the windscreen's outer face: u across (-1 its right edge, +1 its left), v up (0 its bottom edge, 1
        its top), and the face's normal there (outwards)."""
        lo, hi = np.array(self.screen_lo), np.array(self.screen_hi)
        hw = lo[0] + (hi[0] - lo[0]) * v
        y = lo[1] + (hi[1] - lo[1]) * v
        z = lo[2] + (hi[2] - lo[2]) * v
        # the bulge: highest along the middle, across and up
        b = self.screen_bulge * (1.0 - u * u) * (1.0 - (2.0 * v - 1.0) ** 2 * 0.5)
        slope = np.array([0.0, hi[1] - lo[1], hi[2] - lo[2]])
        n = np.cross(slope, np.array([1.0, 0.0, 0.0]))
        n = n / np.linalg.norm(n)
        if n[1] < 0:
            n = -n
        p = np.array([u * hw, y, z]) + n * b
        # the normal tilted towards the edges by the bulge's slope across
        tilt = np.array([-2.0 * u * self.screen_bulge / max(hw, 1e-3), 0.0, 0.0])
        nn = n + tilt * (1 if u >= 0 else 1)
        return p, nn / np.linalg.norm(nn)

    def screen_frame(self):
        """The windscreen's middle, its normal, its across (towards the car's left) and up-the-glass directions, its
        width at mid height and its length up the glass: crew.ini Screen= for the port."""
        c, n = self.screen_point(0.0, 0.5)
        lo, hi = np.array(self.screen_lo), np.array(self.screen_hi)
        up = np.array([0.0, hi[1] - lo[1], hi[2] - lo[2]])
        length = float(np.linalg.norm(up))
        return c, n, np.array([1.0, 0.0, 0.0]), up / length, float(lo[0] + hi[0]), length

    # ---- the body's outline (the men's clearance, check.py)
    def bonnet_y(self, z):
        """The bonnet's and the front wings' top at a place along, ahead of the windscreen."""
        u = (np.asarray(z, dtype=np.float64) - self.screen_lo[2]) / (self.nose_z - self.screen_lo[2])
        return self.screen_lo[1] + (BONNET_NOSE_Y - self.screen_lo[1]) * u

    def glass_y(self, x, z):
        """The windscreen's outer face's height over (x, z) (its bulge in the middle); the roof's behind it, above
        everything ahead of it."""
        lo, hi = self.screen_lo, self.screen_hi
        v = np.clip((np.asarray(z, dtype=np.float64) - lo[2]) / (hi[2] - lo[2]), 0.0, 1.0)
        hw = lo[0] + (hi[0] - lo[0]) * v
        bulge = self.screen_bulge * np.maximum(0.0, 1.0 - (np.asarray(x) / hw) ** 2)
        y = lo[1] + (hi[1] - lo[1]) * v + bulge
        return np.where((z < lo[2]) & (z > hi[2]), y, np.where(z >= lo[2], 9.0, self.roof_y))

    def body_half_width(self, y, z):
        """The body's half width at heights and places along (arrays; 0 where there is no body): its sides up to the
        belt line, the cabin narrowing above it between the windscreen's bottom and the rear window's, the bonnet's
        top sloping from the windscreen's bottom down to BONNET_NOSE_Y at the nose, the boot's flat."""
        y, z = np.asarray(y, dtype=np.float64), np.asarray(z, dtype=np.float64)
        front = z > self.screen_lo[2]
        bonnet = self.bonnet_y(z)
        cabin = 0.80 - (y - self.belt_y) * 0.55
        hw = np.where(front, np.where(y > bonnet, 0.0, self.half_w),
                      np.where(y <= self.belt_y, self.half_w,
                               np.where(z < -3.55, np.where(y > 1.0, 0.0, self.half_w - 0.05), cabin)))
        out = (z > self.nose_z) | (z < self.tail_z) | (y < self.sill_y - 0.12) | (y > self.roof_y)
        return np.where(out, 0.0, np.maximum(hw, 0.0))

    def body_depth(self, p, lift=0.0):
        """How deep points (n, 3) are inside the body (0 outside): from its sides, ends, top and sill; the wheel
        arches (ARCH_GAP round each tyre, from the body's side to the arch's inner wall) are outside it. lift: the car
        that much up on its jacks."""
        x, y, z = np.abs(p[:, 0]), p[:, 1] - lift, p[:, 2]
        hw = self.body_half_width(y, z)
        top = np.where(z > self.screen_lo[2], self.bonnet_y(z), np.where(z < -3.55, 1.0, self.roof_y))
        top = np.minimum(top, self.glass_y(x, z))
        depth = np.minimum.reduce([hw - x, self.nose_z - z, z - self.tail_z, y - (self.sill_y - 0.12), top - y])
        arch = np.zeros(len(p), dtype=bool)
        for k, az in enumerate(self.axle_z):
            wx = self.track[k] * 0.5
            near = np.hypot(y - self.tyre_r, z - az) < self.tyre_r + ARCH_GAP
            arch |= near & (x > wx - self.tyre_hw - ARCH_INNER)
        return np.where((hw > 0) & (x < hw) & ~arch, depth, 0.0)


GT = Car()
