# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""Each man his own way of moving: a Style drawn once from his role's name by the generator's own sequence (a PCG64
seeded with the name's CRC-32: the same man every time the set is made, never the game's random numbers), within the
ranges real people span: his stride and cadence, his bob and lean, how wide he stands, which hand leads, how fast he
reacts, how much he fidgets, how he breathes.
"""
import zlib

import numpy as np

from gait import Gait


class Style:
    def __init__(self, name, **fixed):
        rng = np.random.Generator(np.random.PCG64(zlib.crc32(name.encode('utf-8'))))
        u = lambda a, b: float(a + (b - a) * rng.random())
        self.name = name
        self.height_lean = u(-0.03, 0.05)   # his usual posture: leaning forward (+) or upright
        self.width = u(0.10, 0.16)          # half his stance
        self.toe_out = u(0.08, 0.22)
        self.hand = 'r' if rng.random() < 0.8 else 'l'  # the hand that leads (most men: the right)
        self.react = u(0.08, 0.22)          # s: his reaction before a move
        self.fidget = u(0.5, 1.4)           # how much he moves while he waits
        self.breath = u(3.0, 4.4)           # s a breath
        self.sway = u(0.6, 1.3)
        self.glance = u(1.6, 3.2)           # s between two looks
        self.head_tilt = u(-0.06, 0.06)     # his head's habitual tilt
        self.shoulders = u(-0.04, 0.06)     # his shoulders rounded forward (+)
        self.gait = Gait(stride=u(0.78, 0.88), run_stride=u(1.05, 1.25), width=u(0.08, 0.12), lift=u(0.08, 0.12),
                         run_lift=u(0.18, 0.26), swing=u(0.24, 0.40), bob=u(0.016, 0.028), run_bob=u(0.035, 0.055),
                         lean=u(0.02, 0.08), run_lean=u(0.15, 0.25), lead='l' if rng.random() < 0.5 else 'r',
                         toe_out=u(0.06, 0.16), heel=u(0.18, 0.26), toe_off=u(0.45, 0.62), arm_bend=u(1.30, 1.60))
        self.walk_speed = u(1.25, 1.55)     # m/s: his walk back
        self.run_speed = u(2.8, 3.4)        # m/s: his jog out to a car coming in
        self.hurry_speed = u(1.9, 2.3)      # m/s: a brisk walk at work (between two wheels)
        for k, v in fixed.items():
            setattr(self, k, v)
