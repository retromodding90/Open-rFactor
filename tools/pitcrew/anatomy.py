# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""A man's joints against the human ranges of motion and his limbs against one another: the measures check.py reports
and the solver keeps within (limits.py).

Every angle is read in the body's own anatomical frame: forward, up and the side's outward direction of the rest pose
(glTF: +Z forward, +Y up, +X his left) carried by the parent bone (the chest for a shoulder, the hips for a hip). The
turns about a limb (an arm's and a thigh's rotation, the forearm's, the wrist's, the ankle's, the toes') count from the
rest pose, the mechanic's neutral; the bends (an elbow's, a knee's, a shoulder's, a hip's) are the anatomical angles.
The ranges are LIMITS (degrees), their sources in docs/PORTING.md "The GT set's windscreen, air jack and damage
crews" (the men's anatomy). The limbs are capsules narrowing from one end to the other (an upper arm's, a forearm's, a
hand's, a thigh's, a shin's), the trunk elliptic cylinders (the pelvis', each spine bone's) and the head a sphere, their
sizes measured on the mechanic's mesh at rest: a penetration is how deep one goes into another.

The measures take arrays of vectors (n, 3): a clip's frames (check.py) or a joint's candidate poses (limits.py).
"""
import os

import numpy as np

from mechanic import read_parts

F = np.array([0.0, 0.0, 1.0])
U = np.array([0.0, 1.0, 0.0])
LEFT = np.array([1.0, 0.0, 0.0])
AHEAD = np.array([1.0, 0.0, 0.0])   # forward in a joint's own coordinates (forward, up, out)

# (joint, axis): (the movement the negative side is, its limit; the positive side's, its limit), degrees
LIMITS = {
    ('shoulder', 'extension'): (None, 0, 'extension', 60),
    ('shoulder', 'across'): (None, 0, 'adduction across the body', 45),
    ('shoulder', 'rotation'): ('external rotation', 90, 'internal rotation', 70),
    ('clavicle', 'elevation'): ('depression', 10, 'elevation', 30),
    ('clavicle', 'protraction'): ('retraction', 30, 'protraction', 30),
    ('elbow', 'flexion'): ('hyperextension', 5, 'flexion', 150),
    ('elbow', 'sideways'): ('bend out of its hinge', 5, 'bend out of its hinge', 5),
    ('forearm', 'pronation'): ('supination', 80, 'pronation', 80),
    ('wrist', 'flexion'): ('extension', 70, 'flexion', 80),
    ('wrist', 'deviation'): ('ulnar deviation', 30, 'radial deviation', 20),
    ('hip', 'flexion'): ('extension', 30, 'flexion', 120),
    ('hip', 'abduction'): ('adduction', 30, 'abduction', 45),
    ('hip', 'rotation'): ('external rotation', 45, 'internal rotation', 45),
    ('knee', 'flexion'): ('hyperextension', 5, 'flexion', 160),
    ('knee', 'sideways'): ('bend out of its hinge', 5, 'bend out of its hinge', 5),
    ('ankle', 'dorsiflexion'): ('plantar flexion', 50, 'dorsiflexion', 45),
    ('ankle', 'inversion'): ('eversion', 15, 'inversion', 35),
    ('ankle', 'turn'): ('foot turned in on the shin', 0, 'foot turned out on the shin', 0),  # TURN_LIMIT
    ('toes', 'extension'): ('flexion', 40, 'extension', 70),
    ('spine', 'flexion'): ('extension', 25, 'flexion', 80),
    ('spine', 'lateral'): ('lateral flexion', 35, 'lateral flexion', 35),
    ('spine', 'rotation'): ('rotation', 45, 'rotation', 45),
    ('neck', 'flexion'): ('extension', 45, 'flexion', 45),
    ('neck', 'lateral'): ('lateral flexion', 45, 'lateral flexion', 45),
    ('neck', 'rotation'): ('rotation', 60, 'rotation', 60),
}
# the foot turned about the shin: the knee's own rotation, none straight, 30 degrees bent 90 (Kapandji), and 10 more
# of the ankle's
TURN_LIMIT = (10.0, 30.0)
SHOULDER_IN_LOW = 90.0      # degrees: the upper arm's internal rotation by his side (below 45 degrees of elevation)
ROT_SKIP_ELEVATION = 160.0  # degrees: an arm raised this high has no measured rotation (its axis near the trunk's)
OUT_BY = 0.5                # degrees: a joint counted out of its range past this
ARM_FREE = 0.35             # of an upper arm from its shoulder: its armpit's part, not measured against the trunk
THIGH_FREE = 0.30           # of a thigh from its hip: its crotch's part, not measured against the other thigh
HAND_LENGTH = 0.09          # m: the hand's capsule from the wrist towards the knuckles
SAMPLES = 7                 # points along a limb measured against the trunk's cylinders
TRUNK_CLOTH = 0.9           # of the trunk's skin's width and depth: its body under the loose overalls
END_SHARE = 0.3             # of a limb's length at each end: where its radius there is measured
# the self-collision's groups (check.py reports each one's deepest)
GROUPS = ('arm into the trunk', 'arm into the other arm', 'arm into a leg', 'leg into the other leg',
          'hand into the head', 'hand into his own body or head')
# the turns counted from the rest pose (its value there taken off)
FROM_REST = ('rotation', 'pronation', 'wrist', 'ankle', 'toes')


def unit(v):
    n = np.linalg.norm(v, axis=-1, keepdims=True)
    return v / np.maximum(n, 1e-12)


def dot(a, b):
    return np.sum(a * b, axis=-1)


def deg(x):
    return np.degrees(x)


def across(v, axis):
    """v's part at right angles to the unit axis, made unit (each (n, 3))."""
    return unit(v - axis * dot(v, axis)[..., None])


def signed_angle(a, b, axis):
    """The angle from a to b about axis (each (n, 3), a and b at right angles to axis), radians."""
    return np.arctan2(dot(np.cross(a, b), axis), dot(a, b))


def rotate(v, axis, ang):
    """v turned about the unit axis by ang (Rodrigues), each (n, 3) or broadcast."""
    c, s = np.cos(ang)[..., None], np.sin(ang)[..., None]
    return v * c + np.cross(axis, v) * s + axis * dot(axis, v)[..., None] * (1.0 - c)


def frames(a, b):
    """Orthonormal frames (n, 3, 3) whose columns are a, the side across a and b, and the third (b's part across a): the
    rotation a joint's rest frame maps to its pose's is frames(new) @ frames(rest).T."""
    x = unit(a)
    z = across(b, x)
    return np.stack([x, np.cross(z, x), z], axis=-1)


def smoothstep(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def seg_seg(p1, q1, p2, q2):
    """The nearest points of segments p1-q1 and p2-q2 (each (n, 3)): their parameters s and t along each and their
    distance, as in Ericson's Real-Time Collision Detection, 5.1.9."""
    d1, d2, r = q1 - p1, q2 - p2, p1 - p2
    a, e, f = dot(d1, d1), dot(d2, d2), dot(d2, r)
    c, b = dot(d1, r), dot(d1, d2)
    a_, e_ = np.maximum(a, 1e-12), np.maximum(e, 1e-12)
    den = np.maximum(a * e - b * b, 1e-12)
    s = np.clip((b * f - c * e) / den, 0.0, 1.0)
    t = (b * s + f) / e_
    s = np.where(t < 0, np.clip(-c / a_, 0.0, 1.0), np.where(t > 1, np.clip((b - c) / a_, 0.0, 1.0), s))
    t = np.clip(t, 0.0, 1.0)
    return s, t, np.linalg.norm(p1 + d1 * s[..., None] - (p2 + d2 * t[..., None]), axis=-1)


def capsule_depth(a, b):
    """How deep capsule a goes into capsule b (each (p, q, radius at p, radius at q), arrays (n, 3) and (n,))."""
    s, t, d = seg_seg(a[0], a[1], b[0], b[1])
    return a[2] + (a[3] - a[2]) * s + b[2] + (b[3] - b[2]) * t - d


def excess(key, values, limit=None, margin=0.0):
    """How far each value is beyond its limits less margin (degrees, 0 within), and the movement's name. limit: the
    limits (negative side, positive side) that depend on the pose (Anatomy.angles' '_limit' entries), else LIMITS'."""
    neg_name, neg, pos_name, pos = LIMITS[key]
    if limit is not None:
        neg, pos = limit
    v = np.nan_to_num(values, nan=0.0)
    over = np.maximum(v - (pos - margin), 0.0)
    under = np.maximum(-v - (neg - margin), 0.0) if neg_name else np.zeros_like(v)
    return np.maximum(over, under), np.where(over >= under, pos_name, neg_name)


# ---- the joints' measures, from the limbs' lines and the bones' frames
def swung(dirs, v):
    """v carried from the hanging limb's frame (its line straight down) to a limb along dirs by the shortest turn (each
    (n, 3) in the frame's coordinates: forward, up, out)."""
    down = np.array([0.0, -1.0, 0.0])
    k = np.cross(down, dirs)
    sn = np.linalg.norm(k, axis=-1)
    ang = np.arctan2(sn, dirs @ down)
    k = k / np.maximum(sn, 1e-12)[..., None]
    return rotate(np.broadcast_to(v, dirs.shape), k, ang)


def coords(v, fwd, up, out):
    return np.stack([dot(v, fwd), dot(v, up), dot(v, out)], axis=-1)


def shoulder(u, hinge, fwd, up, out):
    """The upper arm (u its line, hinge its elbow's axis) in the chest's frame: its extension, its adduction across the
    body and its rotation (internal +): its front against a reference that is the hanging arm's front carried by the
    shortest turn below 30 degrees of elevation and, above 90, the plane of elevation's (the ISB's: Wu et al. 2005),
    blended between."""
    sc = coords(u, fwd, up, out)
    ac = coords(np.cross(hinge, u), fwd, up, out)
    elev = deg(np.arccos(np.clip(-sc[..., 1], -1, 1)))
    ref = swung(sc, AHEAD)
    phi = np.arctan2(sc[..., 0], sc[..., 2])
    plane = np.stack([np.cos(phi), np.zeros_like(phi), -np.sin(phi)], axis=-1)
    w = smoothstep(30.0, 90.0, elev)
    ref = rotate(ref, sc, w * signed_angle(ref, across(plane, sc), sc))
    rot = -deg(signed_angle(ref, ac, sc))
    return (deg(np.arcsin(np.clip(-sc[..., 0], 0, 1))), deg(np.arcsin(np.clip(-sc[..., 2], 0, 1))),
            np.where(elev > ROT_SKIP_ELEVATION, np.nan, rot), elev)


def shoulder_rotation_limits(elev):
    """The upper arm's rotation's limits (external, internal) at an elevation (degrees): LIMITS' internal rotation is
    measured with the arm raised 90 degrees; by the side the forearm reaches across the belly (SHOULDER_IN_LOW)."""
    w = np.clip((elev - 45.0) / 45.0, 0.0, 1.0)
    return LIMITS[('shoulder', 'rotation')][1], SHOULDER_IN_LOW + (LIMITS[('shoulder', 'rotation')][3] -
                                                                   SHOULDER_IN_LOW) * w


def turn_limits(knee):
    """The foot's turn on the shin's limits at a knee's flexion (degrees): TURN_LIMIT."""
    t = TURN_LIMIT[0] + TURN_LIMIT[1] * np.clip(knee / 90.0, 0.0, 1.0)
    return t, t


def hinge_joint(a, b, hinge):
    """A hinge (an elbow, a knee): its flexion from the bone a to the bone b (lines), bent towards cross(hinge, a), and
    its bend out of the hinge's plane."""
    return deg(np.arctan2(dot(b, np.cross(hinge, a)), dot(b, a))), deg(np.arcsin(np.clip(dot(b, hinge), -1, 1)))


def forearm(f, hinge, lw, side):
    """The forearm's turn: the hand's radial side lw about the forearm f from the thumb-up neutral (across the elbow's
    hinge), pronation (+) towards the body's middle."""
    return side * deg(signed_angle(unit(-np.cross(f, hinge)), across(lw, f), f))


def wrist(f, fh, nh, lw):
    """The wrist: the forearm's line f in the hand's frame (fh its length, nh out of its palm, lw its radial side):
    flexion (+) towards the palm, then deviation (radial +)."""
    return (deg(np.arctan2(-dot(f, nh), dot(f, fh))),
            deg(np.arctan2(-dot(f, lw), np.hypot(dot(f, fh), dot(f, nh)))))


def hip(t, hinge, fwd, up, out):
    """The thigh (t its line, hinge its knee's axis) in the pelvis' frame: flexion, abduction and rotation (internal +),
    the ISB's joint coordinate system (Wu et al. 2002): flexion about the pelvis' side to side axis, abduction about
    the floating axis, the rotation about the thigh's own line, the knee's front against where flexion and abduction
    alone leave it (a squat's knees out over the toes is flexion and abduction, not the twist a shortest turn from the
    hanging thigh would count)."""
    tc = coords(t, fwd, up, out)
    kc = coords(np.cross(t, hinge), fwd, up, out)
    flex = np.arctan2(tc[..., 0], -tc[..., 1])
    # (abduction turns the thigh about the flexed knee's front: that front is flexion's alone)
    front = np.stack([np.cos(flex), np.sin(flex), np.zeros_like(flex)], axis=-1)
    return (deg(flex), deg(np.arcsin(np.clip(tc[..., 2], -1, 1))),
            -deg(signed_angle(across(front, tc), across(kc, tc), tc)))


def shin_frame(sn, calf_fwd, calf_out):
    """The shin's forward and outward directions across its line sn, from its bone's carried rest directions."""
    ks = across(calf_fwd, sn)
    return ks, unit(np.cross(sn, ks)) * np.sign(dot(np.cross(sn, ks), calf_out))[..., None]


def ankle(sn, ks, ls, ff, nf):
    """The foot (ff its length, nf its up) on the shin (sn its line down, ks forward, ls outward): dorsiflexion (the
    toes up), inversion (the sole turned in) and its turn about the shin (out +)."""
    up = -sn
    r_lat = across(ls, ff)
    r_up = np.cross(r_lat, ff)
    r_up = r_up * np.sign(dot(r_up, up))[..., None]
    return (deg(np.arctan2(dot(ff, up), dot(ff, ks))), deg(np.arctan2(dot(nf, r_lat), dot(nf, r_up))),
            deg(np.arcsin(np.clip(dot(ff, ls), -1, 1))))


class Anatomy:
    """The rig's rest axes of each joint, its rest values and the mechanic's sizes."""

    def __init__(self, rig, inputs):
        self.rig = rig
        ix = rig.index
        p0 = lambda n: rig.rest_pos[ix[n]]
        self.rest = {}
        for s in 'lr':
            sh, el, wr = p0('upperarm_' + s), p0('lowerarm_' + s), p0('hand_' + s)
            u0, d0 = unit(el - sh), unit(wr - el)
            f0h = unit(p0('middle_01_' + s) - wr)                  # the hand's length (its third metacarpal)
            l0 = across(p0('index_01_' + s) - p0('pinky_01_' + s), f0h)  # its radial side (the thumb's)
            n0 = unit(np.cross(f0h, l0))
            if np.dot(n0, -wr * LEFT) < 0:                          # out of the palm: towards the body
                n0 = -n0
            hp, kn, an = p0('thigh_' + s), p0('calf_' + s), p0('foot_' + s)
            t0, s0 = unit(kn - hp), unit(an - kn)
            ff0 = unit(p0('ball_' + s) - an)
            self.rest[s] = dict(u0=u0, h0=unit(np.cross(u0, d0)), f0h=f0h, l0=l0, n0=n0, hand=np.column_stack(
                [f0h, n0, l0]), t0=t0, s0=s0, hk0=unit(np.cross(t0, s0)), c0=unit(sh - p0('clavicle_' + s)),
                ff0=ff0, nf0=across(U, ff0), foot=np.column_stack([ff0, across(U, ff0), np.cross(ff0, across(U, ff0))]),
                chir=float(np.sign(np.dot(np.cross(f0h, n0), l0))))
        self._sizes(inputs)
        self.zero = {}
        R0, P0 = np.array(rig.rest_rot)[None], np.array(rig.rest_pos)[None]
        self.zero = {k: float(v[0]) for k, v in self.angles(R0, P0).items()
                     if any(w in k[2] or w == k[0] for w in FROM_REST) and not k[2].endswith('_limit')}

    def _sizes(self, inputs):
        """The limbs' radii at each end, the trunk's cylinders and the head's sphere, from the mechanic's mesh at
        rest."""
        rig = self.rig
        ix = rig.index
        parts = [p for p in read_parts(os.path.join(inputs, 'mech_pc.glb'), rig, inputs)
                 if p.name in ('suit', 'helmet', 'shoes', 'skin', 'gloves')]
        pos = np.concatenate([p.pos for p in parts])
        jnt = np.concatenate([p.joints for p in parts])
        wgt = np.concatenate([p.weights for p in parts])
        dom = jnt[np.arange(len(jnt)), wgt.argmax(1)]
        mine = lambda n: pos[(dom == ix[n]) & (wgt.max(1) > 0.5)]
        p0 = lambda n: rig.rest_pos[ix[n]]

        def radii(bone, child):
            v = mine(bone)
            a, b = p0(bone), p0(child)
            ab = b - a
            t = np.clip((v - a) @ ab / (ab @ ab), 0.0, 1.0)
            d = np.linalg.norm(v - (a + t[:, None] * ab), axis=1)
            return float(np.median(d[t < END_SHARE])), float(np.median(d[t > 1.0 - END_SHARE]))
        self.radius = {}
        for s in 'lr':
            self.radius['upper arm ' + s] = radii('upperarm_' + s, 'lowerarm_' + s)
            self.radius['forearm ' + s] = radii('lowerarm_' + s, 'hand_' + s)
            self.radius['hand ' + s] = radii('hand_' + s, 'middle_01_' + s)
            self.radius['thigh ' + s] = radii('thigh_' + s, 'calf_' + s)
            self.radius['shin ' + s] = radii('calf_' + s, 'foot_' + s)
        # the trunk: an elliptic cylinder a bone (in its rest frame: middle, half-width, half-depth, its height span;
        # the skin's from its 5th to its 95th percentile)
        self.trunk = {}
        for n in ('pelvis', 'spine_01', 'spine_02', 'spine_03'):
            v = mine(n)
            (x0, y0, z0), (x1, y1, z1) = np.percentile(v, 5, axis=0), np.percentile(v, 95, axis=0)
            self.trunk[n] = ((x0 + x1) / 2, (z0 + z1) / 2, (x1 - x0) / 2 * TRUNK_CLOTH, (z1 - z0) / 2 * TRUNK_CLOTH,
                             y0, y1)
        v = mine('head')
        c = v.mean(axis=0)
        self.head = (c - p0('head'), float(np.median(np.linalg.norm(v - c, axis=1))))
        # (his whole hand, to the last knuckle of his middle finger as it is at rest: the poses' dumps of the game have
        # no fingers; his neck from its bone to his head's, its skin's and collar's median radius; his helmet's shell)
        self.tip = {s: p0('middle_03_' + s) - p0('hand_' + s) for s in 'lr'}
        v = mine('neck_01')
        a, b = p0('neck_01'), p0('head')
        t = np.clip((v - a) @ (b - a) / ((b - a) @ (b - a)), 0.0, 1.0)
        self.neck = (p0('neck_01') - p0('spine_03'), float(np.median(np.linalg.norm(v - (a + t[:, None] * (b - a)),
                                                                               axis=1))))
        helmet = [p for p in parts if p.name == 'helmet']
        hv = np.concatenate([p.pos for p in helmet])
        hj = np.concatenate([p.joints for p in helmet])
        hw = np.concatenate([p.weights for p in helmet])
        hv = hv[(hj[np.arange(len(hj)), hw.argmax(1)] == ix['head']) & (hw.max(1) > 0.5)]
        c = hv.mean(axis=0)
        self.helmet = (c - p0('head'), float(np.median(np.linalg.norm(hv - c, axis=1))))

    # ---- the joints
    def angles(self, R, P):
        """Every joint's angles (degrees) over a clip's frames: R (frames, nodes, 3, 3) the world rotations, P (frames,
        nodes, 3) the places. A dict (joint, side, axis) -> (frames,) array, signed as LIMITS reads it (NaN: not
        measured that frame); (joint, side, axis + '_limit'): the limits that depend on the pose there (excess)."""
        rig = self.rig
        ix = rig.index
        R0 = rig.rest_rot
        M = lambda n: R[:, ix[n]] @ R0[ix[n]].T     # a rest-world vector of that bone -> the world now
        pos = lambda n: P[:, ix[n]]
        out = {}
        mc, mp = M('spine_03'), M('pelvis')
        for s in 'lr':
            rs = self.rest[s]
            lat = LEFT if s == 'l' else -LEFT
            side = 1.0 if s == 'l' else -1.0
            sh, el, wr = pos('upperarm_' + s), pos('lowerarm_' + s), pos('hand_' + s)
            u, f = unit(el - sh), unit(wr - el)
            hw = M('upperarm_' + s) @ rs['h0']
            ext, acr, rot, elev = shoulder(u, hw, mc @ F, mc @ U, mc @ lat)
            out[('shoulder', s, 'extension')], out[('shoulder', s, 'across')] = ext, acr
            out[('shoulder', s, 'rotation')] = rot
            out[('shoulder', s, 'rotation_limit')] = shoulder_rotation_limits(elev)
            # the clavicle in the chest's frame
            c = np.einsum('fji,fj->fi', mc, M('clavicle_' + s) @ rs['c0'])
            c0 = rs['c0']
            out[('clavicle', s, 'elevation')] = deg(np.arcsin(np.clip(c @ U, -1, 1)) - np.arcsin(c0 @ U))
            out[('clavicle', s, 'protraction')] = deg(np.arctan2(c @ F, c @ lat) - np.arctan2(c0 @ F, c0 @ lat))
            out[('elbow', s, 'flexion')], out[('elbow', s, 'sideways')] = hinge_joint(u, f, hw)
            mh = M('hand_' + s)
            lw = mh @ rs['l0']
            out[('forearm', s, 'pronation')] = forearm(f, hw, lw, side)
            out[('wrist', s, 'flexion')], out[('wrist', s, 'deviation')] = wrist(f, mh @ rs['f0h'], mh @ rs['n0'], lw)
            # the leg
            hp, kn, an = pos('thigh_' + s), pos('calf_' + s), pos('foot_' + s)
            t, sn = unit(kn - hp), unit(an - kn)
            hk = M('thigh_' + s) @ rs['hk0']
            out[('hip', s, 'flexion')], out[('hip', s, 'abduction')], out[('hip', s, 'rotation')] = \
                hip(t, hk, mp @ F, mp @ U, mp @ lat)
            knee, out[('knee', s, 'sideways')] = hinge_joint(t, sn, hk)
            out[('knee', s, 'flexion')] = knee
            mca, mf = M('calf_' + s), M('foot_' + s)
            ks, ls = shin_frame(sn, mca @ F, mca @ lat)
            ff = mf @ rs['ff0']
            out[('ankle', s, 'dorsiflexion')], out[('ankle', s, 'inversion')], out[('ankle', s, 'turn')] = \
                ankle(sn, ks, ls, ff, mf @ rs['nf0'])
            out[('ankle', s, 'turn_limit')] = turn_limits(knee)
            # the toes: the ball's bone in the foot's frame
            tb = np.einsum('fji,fj->fi', mf, M('ball_' + s) @ rs['ff0'])
            out[('toes', s, 'extension')] = deg(np.arctan2(tb @ rs['nf0'], tb @ rs['ff0']))
        # the spine: the chest on the pelvis; the neck: the head on the chest
        for name, lo, hi in (('spine', 'pelvis', 'spine_03'), ('neck', 'spine_03', 'head')):
            a = np.swapaxes(M(lo), 1, 2) @ M(hi)
            out.update(zip([(name, '', 'flexion'), (name, '', 'lateral'), (name, '', 'rotation')], trunk_turns(a)))
        for k, z in getattr(self, 'zero', {}).items():
            out[k] = out[k] - z
        return out

    # ---- the limbs against one another
    def capsules(self, R, P):
        """Every limb's capsule over a clip's frames: a dict name -> (p, q, radius at p, radius at q)."""
        rig = self.rig
        ix = rig.index
        pos = lambda n: P[:, ix[n]]
        n_f = len(P)
        caps = {}
        for s in 'lr':
            sh, el, wr = pos('upperarm_' + s), pos('lowerarm_' + s), pos('hand_' + s)
            fh = (R[:, ix['hand_' + s]] @ rig.rest_rot[ix['hand_' + s]].T) @ self.rest[s]['f0h']
            hp, kn, an = pos('thigh_' + s), pos('calf_' + s), pos('foot_' + s)
            for name, p, q in (('upper arm ', sh + (el - sh) * ARM_FREE, el), ('forearm ', el, wr),
                               ('hand ', wr, wr + fh * HAND_LENGTH), ('thigh ', hp + (kn - hp) * THIGH_FREE, kn),
                               ('shin ', kn, an)):
                ra, rb = self.radius[name + s]
                if name == 'upper arm ':
                    ra = ra + (rb - ra) * ARM_FREE
                if name == 'thigh ':
                    ra = ra + (rb - ra) * THIGH_FREE
                caps[name + s] = (p, q, np.full(n_f, ra), np.full(n_f, rb))
            ra, rb = self.radius['hand ' + s]
            caps['whole hand ' + s] = (wr, wr + (R[:, ix['hand_' + s]] @ rig.rest_rot[ix['hand_' + s]].T) @
                                       self.tip[s], np.full(n_f, ra), np.full(n_f, rb))
        # (his neck from the top of his trunk, his helmet a sphere: a capsule of no length)
        turned = lambda n, v: (R[:, ix[n]] @ rig.rest_rot[ix[n]].T) @ v
        neck = pos('spine_03') + turned('spine_03', self.neck[0])
        caps['neck'] = (neck, pos('head'), np.full(n_f, self.neck[1]), np.full(n_f, self.neck[1]))
        c = pos('head') + turned('head', self.helmet[0])
        caps['helmet'] = (c, c, np.full(n_f, self.helmet[1]), np.full(n_f, self.helmet[1]))
        return caps

    def trunk_poses(self, R, P):
        """Each trunk bone's world rotation and place now: a dict bone -> (R (n, 3, 3), P (n, 3))."""
        ix = self.rig.index
        return {n: (R[:, ix[n]], P[:, ix[n]]) for n in self.trunk}

    def head_sphere(self, R, P):
        i = self.rig.index['head']
        return P[:, i] + (R[:, i] @ self.rig.rest_rot[i].T) @ self.head[0], self.head[1]

    def collisions(self, R, P):
        """Each group's (GROUPS) penetration over a clip's frames: a dict group -> ((frames,) depth in metres, (frames,)
        the two parts' names)."""
        return group_depths(self, self.capsules(R, P), self.trunk_poses(R, P), self.head_sphere(R, P))

    def into_trunk(self, trunk_poses, bone, cap):
        """How deep a capsule goes into a trunk bone's elliptic cylinder (in its rest frame)."""
        i = self.rig.index[bone]
        Rb, Pb = trunk_poses[bone]
        cx, cz, ax, az, y0, y1 = self.trunk[bone]
        inv = self.rig.rest_rot[i] @ np.swapaxes(Rb, -1, -2)   # world now -> the bone's rest-world
        p, q, ra, rb = cap
        best = np.full(np.broadcast_shapes(p.shape, q.shape)[:-1], -1.0)
        for k in range(SAMPLES):
            u = k / (SAMPLES - 1.0)
            x = p + (q - p) * u
            loc = np.einsum('...ij,...j->...i', inv, x - Pb) + self.rig.rest_pos[i]
            dx, dz = loc[..., 0] - cx, loc[..., 2] - cz
            dist = np.hypot(dx, dz)
            edge = dist / np.maximum(np.hypot(dx / ax, dz / az), 1e-9)   # the cylinder's edge along that direction
            depth = np.where((loc[..., 1] > y0) & (loc[..., 1] < y1), edge + ra + (rb - ra) * u - dist, -1.0)
            best = np.maximum(best, depth)
        return best


def trunk_turns(a):
    """A trunk joint's flexion, lateral flexion (towards his left +) and rotation from the relative rotation a (n, 3, 3)
    of its upper bone on its lower one (rest-world vectors)."""
    uc, fc = a @ U, a @ F
    return deg(np.arctan2(uc @ F, uc @ U)), deg(np.arctan2(uc @ LEFT, uc @ U)), deg(np.arctan2(fc @ LEFT, fc @ F))


def group_depths(an, caps, trunk_poses, head, only=None):
    """Each group's deepest penetration: a dict group -> (depth (n,), names (n,)). caps: the limbs' capsules; only: the
    pairs counted must hold one of these limbs (limits.py: the limbs being chosen)."""
    arms = lambda s: ['upper arm ' + s, 'forearm ' + s, 'hand ' + s]
    legs = lambda s: ['thigh ' + s, 'shin ' + s]
    pairs = {
        'arm into the other arm': [(a, b) for a in arms('l') for b in arms('r')
                                   if not (a.startswith('hand') and b.startswith('hand'))],
        'arm into a leg': [(a, b) for s in 'lr' for a in arms(s) for t in 'lr' for b in legs(t)],
        'leg into the other leg': [(a, b) for a in legs('l') for b in legs('r')],
        'arm into the trunk': [(a, n) for s in 'lr' for a in arms(s) for n in an.trunk],
        'hand into the head': [(a, 'head') for s in 'lr' for a in ('hand ' + s, 'forearm ' + s)],
        # (his whole hand, fingers and all, into his trunk, his neck or his helmet: the coordinator's review of 12
        # December 2026, the dents man's fingers in his helmet as he drew his drill)
        'hand into his own body or head': [('whole hand ' + s, n) for s in 'lr'
                                           for n in list(an.trunk) + ['neck', 'helmet']],
    }
    out = {}
    for group, pl in pairs.items():
        best, names = None, None
        for a, b in pl:
            if a not in caps or (b not in caps and b not in an.trunk and b != 'head'):
                continue
            if only is not None and a not in only and b not in only:
                continue
            if b in an.trunk:
                depth = an.into_trunk(trunk_poses, b, caps[a])
            elif b == 'head':
                c, r = head
                p, q, ra, rb = caps[a]
                s, _t, d = seg_seg(p, q, c, c)
                depth = ra + (rb - ra) * s + r - d
            else:
                depth = capsule_depth(caps[a], caps[b])
            if best is None:
                best, names = depth, np.full(depth.shape, a + ' / ' + b, dtype=object)
            else:
                more = depth > best
                best = np.where(more, depth, best)
                names[more] = a + ' / ' + b
        if best is not None:
            out[group] = (best, names)
    return out
