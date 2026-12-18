# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""A captured motion retargeted onto the mechanic: a span of a mocap file (mocap_read.Motion) turned into a Take, the
same man's Body instants (body.py) at the generator's frame rate, with where his feet touch the ground.

The retargeting reads the source by its joints' places and its bones' turns from the rest pose, never by its bones'
own axes, so that any of the three sources maps the same way (SKELETONS names each one's joints):
  - sizes: every place scaled by the mechanic's leg over the source's (the step lengths with it), the arms' reach by
    his arm over the source's; heights measured from the source's ankle standing flat to the mechanic's;
  - the pelvis: its turn from the rest pose as Body's facing, hips' turn, tilt and roll; its place from the middle of
    the hip joints;
  - the chest: its turn on the pelvis as Body's lean, side lean and twist (the solver shares them along the spine);
  - the head: the point it faces, 3 m ahead (the solver turns the neck and head towards it);
  - the hands: each wrist where the source's is from its shoulder (scaled by the arms), the elbow pointing where the
    source's does, the hand turned as the source's (its fingers' direction and its palm);
  - the feet: each ankle where the source's is, the foot turned by the source's foot from its own flat stance, the knee
    pointing where the source's does;
  - the contacts: a heel or a ball of the foot on the ground (low and still), per foot and frame (mocap_plant.py plants
    the feet on them).
A Take keeps its frames in its own frame: each Body as seen from the man's ground point and facing of that frame
(local); its track (ground point, facing) says where he went. mocap_compose.py moves them along a new way.
"""
import math

import numpy as np

from body import Body, Limb, hips_rotation
from mathx import axis_angle, forward, rot_y, unit, wrap_angle
from motion import FPS
from rig import Pose

UP = np.array([0.0, 1.0, 0.0])
TOE_OUT = math.radians(20)    # a foot's turn from his facing held within about this
HAND_FOLLOW = 0.25      # the share of the capture's own fingers' direction in a hand's
LOOK_AHEAD = 3.0        # m: the point the head faces, this far along its facing
LOOK_NOD = 0.7          # the share of the head's nod (from the skeleton's own standing one) kept in his look
LOOK_DOWN = math.radians(5)   # and his eyes this much below the level
FOOT_DOWN = math.radians(50)  # a foot pointing down no more than this off the level (a capture's toe off, quickened,
                              # points it straight down: its turn about the shin no longer read, the foot spins)
KNEE_IN, KNEE_OUT = 0.15, 0.2   # a knee pointing across its foot's way, in and out, no more than this of ahead
ARM_FLEX = math.radians(40)   # relaxed arms: an elbow bent no more than this as the arm swings
ELBOW_OUT = 0.3         # relaxed arms: an elbow out to the side no more than this share of its way backwards
HIPS_AHEAD = 0.03       # m: a walk's pelvis this far ahead of the middle of the ankles on the average
HIPS_AHEAD_RUN = 0.07   # and a run's (the captures' own: 4 to 19 cm, a man leaning to start)
FACING_SMOOTH = 0.45    # s: the facing is the pelvis's, smoothed over this (its swing within a step taken out)
GROUND_SMOOTH = 0.55    # s: the ground point is the middle of the ankles, smoothed over this
HEEL_UP = 0.035         # m: a heel this little above its standing height is on the ground
BALL_UP = 0.03          # m: the ball of the foot likewise
STILL = 0.60            # m/s: and moving no faster than this over the ground (a heel striking still slides)
CONTACT_MIN = 3         # frames: a contact shorter than this is none
ANKLE_FLAT = 20         # percentile of the ankles' lowest height over a file: the ankle standing flat
LEVEL_SPAN = 1.5        # m: a capture whose man went this far is checked for a sloping floor
LEVEL_MIN = 0.005       # and a slope under this (m a metre) is none

# each source's joints: the pelvis, the chest (the top of the spine), the head and its top, and per side the leg's and
# the arm's (the thumb's tip and the hand's end None where the skeleton has no fingers)
# each skeleton's joints, and its trunk, pelvis and head standing upright and looking ahead (degrees: the line from the
# hips to the chest from the vertical, forward +; the pelvis's tilt from its rest pose, forward +; the head's nod, down
# -; measured on its men standing and walking: CMU 69_01, 100STYLE Neutral_ID and Neutral_FW; a rest pose's trunk and
# pelvis are drawn at any angle)
SKELETONS = {
    'cmu': dict(pelvis='root', chest='thorax', head='head', head_end='head_end', upright=-4.8, tilt=0.0, nod=-15.7,
                side={s: dict(hip=s + 'femur', knee=s + 'tibia', ankle=s + 'foot', toe=s + 'toes',
                              toe_end=s + 'toes_end', shoulder=s + 'humerus', elbow=s + 'radius', wrist=s + 'wrist',
                              fingers=s + 'fingers_end', thumb=s + 'thumb_end', hand=s + 'hand')
                      for s in 'lr'}),
    '100style': dict(pelvis='Hips', chest='Chest4', head='Head', head_end='Head_end', upright=-2.6, tilt=-4.0,
                     nod=-18.2,
                     side={s: dict(hip=w + 'Hip', knee=w + 'Knee', ankle=w + 'Ankle', toe=w + 'Toe',
                                   toe_end=w + 'Toe_end', shoulder=w + 'Shoulder', elbow=w + 'Elbow',
                                   wrist=w + 'Wrist', fingers=w + 'Wrist_end', thumb=None, hand=None)
                           for s, w in (('l', 'Left'), ('r', 'Right'))}),
}


class Take:
    """A retargeted span: local Body frames (each in the man's own frame of that instant: his ground point at the
    origin, his facing +Z), the track (ground points (n, 3), facings (n,)), the contacts per foot ({'l': (heel, ball)}
    boolean arrays), and its name and source."""

    def __init__(self, name, frames, ground, yaw, contacts, source=''):
        self.name = name
        self.frames = frames
        self.ground = np.asarray(ground, dtype=np.float64)
        self.yaw = np.asarray(yaw, dtype=np.float64)
        self.contacts = contacts
        self.source = source

    def __len__(self):
        return len(self.frames)

    def world(self, k):
        """Frame k where the man was (his track)."""
        return moved(self.frames[k], self.ground[k], self.yaw[k])

    def mirrored(self):
        """The same take mirrored left for right (the stall's X turned over): the other foot leads, turns go the
        other way."""
        frames = [mirror_body(b) for b in self.frames]
        g = self.ground * np.array([-1.0, 1.0, 1.0])
        c = {'l': self.contacts['r'], 'r': self.contacts['l']}
        return Take(self.name + '~m', frames, g, -self.yaw, c, self.source)


# ---- moving a Body: its points with its ground point and facing

def _move_point(p, g, turn):
    return None if p is None else g + turn @ np.asarray(p, dtype=np.float64)


def _move_limb(lim, g0, turn, g):
    if lim is None:
        return None
    out = Limb(_move_point(lim.pos - g0, g, turn), None if lim.pole is None else _move_point(lim.pole - g0, g, turn),
               None if lim.orient is None else (turn @ lim.orient[0], turn @ lim.orient[1]),
               None if lim.mid is None else _move_point(lim.mid - g0, g, turn))
    if lim.knee is not None:
        out.knee = _move_point(lim.knee - g0, g, turn)
    return out


def moved(local, ground, yaw):
    """A local Body (its ground point at the origin, facing +Z: Take.frames) placed at ground, facing yaw: every
    point and direction of it turned and moved with him (hands, feet, poles, the look, the things placed)."""
    return moved_from(local, np.zeros(3), 0.0, ground, yaw)


def moved_from(body, g0, yaw0, ground, yaw):
    """A Body standing at g0 facing yaw0 moved to stand at ground facing yaw, every point of it with him."""
    g0 = np.asarray(g0, dtype=np.float64)
    g = np.array([ground[0], 0.0, ground[2]])
    turn = rot_y(yaw - yaw0)
    b = Body()
    b.__dict__.update({k: v for k, v in body.__dict__.items()})
    b.ground = g + turn @ (np.asarray(body.ground, dtype=np.float64) - g0)
    b.yaw = body.yaw + (yaw - yaw0)
    b.look = _move_point(None if body.look is None else body.look - g0, g, turn)
    b.hand = {s: _move_limb(body.hand[s], g0, turn, g) for s in 'lr'}
    b.foot = {s: _move_limb(body.foot[s], g0, turn, g) for s in 'lr'}
    b.hand_from = dict(body.hand_from)
    b.grip = dict(body.grip)
    b.arm_swing = dict(body.arm_swing)
    b.props = {k: (_move_point(p - g0, g, turn), turn @ r) for k, (p, r) in body.props.items()}
    b.held = dict(body.held)
    b.hips = np.asarray(body.hips, dtype=np.float64).copy()
    return b


def local_of(body, ground, yaw):
    """A world Body seen from (ground, yaw): the inverse of moved."""
    return moved_from(body, ground, yaw, np.zeros(3), 0.0)


MIRROR = np.diag([-1.0, 1.0, 1.0])


def _mirror_limb(lim):
    if lim is None:
        return None
    out = Limb(MIRROR @ lim.pos, None if lim.pole is None else MIRROR @ lim.pole,
               None if lim.orient is None else (MIRROR @ lim.orient[0], MIRROR @ lim.orient[1]),
               None if lim.mid is None else MIRROR @ lim.mid)
    if lim.knee is not None:
        out.knee = MIRROR @ lim.knee
    return out


def mirror_body(b):
    """A local Body mirrored left for right (its X turned over): its left limbs become the right ones."""
    o = Body()
    o.__dict__.update({k: v for k, v in b.__dict__.items()})
    o.ground = MIRROR @ b.ground
    o.yaw = -b.yaw
    o.hips = b.hips * np.array([-1.0, 1.0, 1.0])
    o.hips_turn, o.hips_roll, o.side_lean, o.twist = -b.hips_turn, -b.hips_roll, -b.side_lean, -b.twist
    o.look = None if b.look is None else MIRROR @ b.look
    o.hand = {'l': _mirror_limb(b.hand['r']), 'r': _mirror_limb(b.hand['l'])}
    o.foot = {'l': _mirror_limb(b.foot['r']), 'r': _mirror_limb(b.foot['l'])}
    o.grip = {'l': b.grip['r'], 'r': b.grip['l']}
    o.hand_from = {'l': None, 'r': None}
    o.arm_swing = {'l': b.arm_swing['r'], 'r': b.arm_swing['l']}
    o.props = {k: (MIRROR @ p, MIRROR @ r @ MIRROR) for k, (p, r) in b.props.items()}
    o.held = {}
    return o


# ---- angles

def yxz(R):
    """The angles (a, b, c) of R = Ry(a) Rx(b) Rz(c), for arrays (n, 3, 3)."""
    b = np.arcsin(np.clip(-R[:, 1, 2], -1.0, 1.0))
    a = np.arctan2(R[:, 0, 2], R[:, 2, 2])
    c = np.arctan2(R[:, 1, 0], R[:, 1, 1])
    return a, b, c


def smoothed(x, seconds, angle=False):
    """A track (n,) or (n, k) smoothed by a Gaussian of about seconds wide at FPS, its ends held (an angle unwrapped
    first)."""
    x = np.asarray(x, dtype=np.float64)
    if angle:
        x = np.unwrap(x)
    sigma = max(1e-3, seconds * FPS / 4.0)
    r = int(math.ceil(3 * sigma))
    k = np.exp(-0.5 * (np.arange(-r, r + 1) / sigma) ** 2)
    k /= k.sum()
    pad = np.pad(x, [(r, r)] + [(0, 0)] * (x.ndim - 1), mode='edge')
    if x.ndim == 1:
        return np.convolve(pad, k, mode='valid')
    return np.stack([np.convolve(pad[:, c], k, mode='valid') for c in range(x.shape[1])], axis=1)


# ---- the source read once: its places and turns at the generator's rate

class Source:
    """A mocap file's motion at FPS (every k-th frame) with what retargeting needs: its joints' world places P and
    rotations R (frames, joints), its kind (SKELETONS), its sizes, the ankle's standing height."""

    def __init__(self, motion, kind):
        self.motion = motion
        self.kind = kind
        self.spec = SKELETONS[kind]
        step = max(1, int(round(motion.fps / FPS)))
        R, P = motion.world()
        self.R, self.P = R[::step], P[::step].copy()
        self.R0, self.P0 = motion.rest_world()
        j = self.j
        sp = self.spec['side']['l']
        self._level_floor()
        p0 = lambda n: self.P0[j(n)]
        self.leg = float(np.linalg.norm(p0(sp['knee']) - p0(sp['hip'])) +
                         np.linalg.norm(p0(sp['ankle']) - p0(sp['knee'])))
        self.arm = float(np.linalg.norm(p0(sp['elbow']) - p0(sp['shoulder'])) +
                         np.linalg.norm(p0(sp['wrist']) - p0(sp['elbow'])))
        ankles = np.minimum(self.P[:, j(sp['ankle']), 1], self.P[:, j(self.spec['side']['r']['ankle']), 1])
        self.ankle_flat = float(np.percentile(ankles, ANKLE_FLAT))
        toes = np.minimum(self.P[:, j(sp['toe']), 1], self.P[:, j(self.spec['side']['r']['toe']), 1])
        self.toe_flat = float(np.percentile(toes, ANKLE_FLAT))
        self.foot_pitch = self._flat_pitch()
        self.name = motion.source

    def j(self, name):
        return self.motion.index[name]

    def _flat_pitch(self):
        """The foot's own slope (ankle to ball) standing flat: its middle value over the frames both are at their
        lowest (the rest pose's says nothing of it: a skeleton's foot is drawn at any angle)."""
        out = []
        for s in 'lr':
            d = self.spec['side'][s]
            ankle, toe = self.P[:, self.j(d['ankle'])], self.P[:, self.j(d['toe'])]
            low = (ankle[:, 1] < self.ankle_flat + 0.01) & (toe[:, 1] < self.toe_flat + 0.01)
            f = (toe - ankle)[low]
            out.extend(np.arctan2(f[:, 1], np.hypot(f[:, 0], f[:, 2])))
        if not out:
            d = self.spec['side']['l']
            f = self.P0[self.j(d['toe'])] - self.P0[self.j(d['ankle'])]
            return math.atan2(f[1], math.hypot(f[0], f[2]))
        return float(np.median(out))

    def _level_floor(self):
        """Some captures' floor is not level in their own frame (a slope of a degree or two along the walk): the
        ankles' lowest heights, a stance's worth each, fitted to a plane over the walked ground and that slope taken
        out of every height (only where the man went far enough for a slope to be read)."""
        sd = self.spec['side']
        j = self.j
        low = np.minimum(self.P[:, j(sd['l']['ankle']), 1], self.P[:, j(sd['r']['ankle']), 1])
        root = self.P[:, 0]
        if np.ptp(root[:, 0]) < LEVEL_SPAN and np.ptp(root[:, 2]) < LEVEL_SPAN:
            return
        r = int(FPS * 0.5)
        env = np.array([low[max(0, k - r):k + r + 1].min() for k in range(len(low))])
        A = np.column_stack([np.ones(len(env)), root[:, 0], root[:, 2]])
        coef, *_ = np.linalg.lstsq(A, env, rcond=None)
        if math.hypot(coef[1], coef[2]) < LEVEL_MIN:
            return
        self.P[..., 1] -= coef[1] * self.P[..., 0] + coef[2] * self.P[..., 2]

    @property
    def frames(self):
        return len(self.P)


class Mapper:
    """The source's places in the mechanic's sizes (BodySolver: solver)."""

    def __init__(self, src, solver):
        self.src = src
        self.solver = solver
        self.s_leg = solver.leg / src.leg
        self.s_arm = solver.arm / src.arm
        rig = solver.rig
        rp = lambda n: rig.rest_pos[rig.index[n]]
        self.mid_hip_to_pelvis = rp('pelvis') - 0.5 * (rp('thigh_l') + rp('thigh_r'))
        self.upper = float(np.linalg.norm(rp('lowerarm_l') - rp('upperarm_l')))
        self.fore = float(np.linalg.norm(rp('hand_l') - rp('lowerarm_l')))
        self.head_up = float(rp('head')[1] - rp('pelvis')[1])

    def place(self, p):
        """A source place (…, 3) in the mechanic's sizes: scaled by the legs, its height from the ankle standing
        flat to the mechanic's."""
        p = np.asarray(p, dtype=np.float64) * self.s_leg
        out = p.copy()
        out[..., 1] = (p[..., 1] - self.src.ankle_flat * self.s_leg) + self.solver.foot_drop
        return out


def take_of(src, solver, a, b, name=None, relaxed=False):
    """Frames a..b (at FPS) of a Source retargeted onto the mechanic (solver: gt_set.make_rig's). His trunk leans as
    the line from the source's hips to its chest does, less its skeleton's upright one (the rest poses' own trunks
    differ by up to 10 degrees); relaxed: his arms swing as a walker's (_relaxed)."""
    mp = Mapper(src, solver)
    sp, sd = src.spec, src.spec['side']
    j = src.j
    idx = np.arange(a, b)
    R, P = src.R[idx], src.P[idx]
    rest_rot = lambda n: src.R0[j(n)]
    Rp = R[:, j(sp['pelvis'])] @ rest_rot(sp['pelvis']).T
    Rc = R[:, j(sp['chest'])] @ rest_rot(sp['chest']).T
    # the facing: the pelvis's own, smoothed; the ground point: the middle of the ankles, smoothed
    fw = Rp @ np.array([0.0, 0.0, 1.0])
    yaw = smoothed(np.arctan2(fw[:, 0], fw[:, 2]), FACING_SMOOTH, angle=True)
    ankles = mp.place(0.5 * (P[:, j(sd['l']['ankle'])] + P[:, j(sd['r']['ankle'])]))
    ground = smoothed(ankles, GROUND_SMOOTH) * np.array([1.0, 0.0, 1.0])
    pa, pb, pc = yxz(Rp)
    ta, tb, tc = yxz(np.swapaxes(Rp, 1, 2) @ Rc)
    mid_hip = mp.place(0.5 * (P[:, j(sd['l']['hip'])] + P[:, j(sd['r']['hip'])]))
    trunk = mp.place(P[:, j(sp['chest'])]) - mid_hip
    fwd = np.column_stack([np.sin(yaw), np.zeros(len(yaw)), np.cos(yaw)])
    pitch = np.arctan2(np.sum(trunk * fwd, axis=1), trunk[:, 1]) - math.radians(sp['upright'])
    contacts = feet_contacts(src, mp, idx)
    frames = []
    for k in range(len(idx)):
        b_ = Body()
        b_.ground = ground[k].copy()
        b_.yaw = float(yaw[k])
        b_.hips_turn = float(wrap_angle(pa[k] - yaw[k]))
        b_.hips_tilt, b_.hips_roll = float(pb[k]) - math.radians(sp['tilt']), float(-pc[k])
        b_.twist, b_.lean, b_.side_lean = float(ta[k]), float(pitch[k]) - b_.hips_tilt, float(-tc[k])
        pelvis = mid_hip[k] + Rp[k] @ mp.mid_hip_to_pelvis
        b_.hips = rot_y(b_.yaw).T @ (pelvis - ground[k]) - solver.rest_pelvis
        b_.look = look_point(mp.place(P[k, j(sp['head'])]), R[k, j(sp['head'])] @ rest_rot(sp['head']).T,
                             math.radians(sp['nod']))
        for s in 'lr':
            b_.foot[s] = _foot(src, mp, P[k], R[k], s, b_.yaw)
            b_.grip[s] = 0.45   # (an empty hand relaxed: mocap_walk.GRIP_RELAXED)
        _arms(src, mp, solver, b_, P[k], R[k], pelvis, relaxed)
        frames.append(local_of(b_, ground[k], yaw[k]))
    return Take(name or '%s[%d:%d]' % (src.name, a, b), frames, ground, yaw, contacts, src.name)


def look_point(head, turn, nod0):
    """The point a head turned by turn (from the rest pose, facing +Z) looks at: LOOK_AHEAD m ahead of it, its own
    turn to the sides kept, its nod from its skeleton's standing one (nod0) only in part (LOOK_NOD: the captures' men
    watch the floor of a laboratory) and a little down (LOOK_DOWN). The walks look along their way instead."""
    d = turn @ np.array([0.0, 0.0, 1.0])
    yaw = math.atan2(d[0], d[2])
    pitch = (math.asin(max(-1.0, min(1.0, float(d[1])))) - nod0) * LOOK_NOD - LOOK_DOWN
    return head + np.array([math.sin(yaw) * math.cos(pitch), math.sin(pitch),
                            math.cos(yaw) * math.cos(pitch)]) * LOOK_AHEAD


def toe_out(turn):
    """A foot's turn from the man's facing, softly held within TOE_OUT (the captures' swinging feet turn out
    further than the mechanic's hips let them)."""
    turn = wrap_angle(turn)
    return TOE_OUT * math.tanh(turn / TOE_OUT)


def _foot(src, mp, P, R, s, facing):
    """A foot's target from the source: its ankle, its facing from its own side axis (steady when the foot points
    down), its slope from the toes' direction less the source foot's flat stance, its knee's way."""
    sd = src.spec['side'][s]
    j = src.j
    ankle = mp.place(P[j(sd['ankle'])])
    f = unit(P[j(sd['toe'])] - P[j(sd['ankle'])])
    rest_f = src.P0[j(sd['toe'])] - src.P0[j(sd['ankle'])]
    side = R[j(sd['ankle'])] @ src.R0[j(sd['ankle'])].T @ unit(np.cross(UP, rest_f))
    yaw_f = facing + toe_out(math.atan2(-side[2], side[0]) - facing)
    pitch = max(-FOOT_DOWN, math.asin(max(-1.0, min(1.0, float(f[1])))) - src.foot_pitch)
    lat = np.array([math.cos(yaw_f), 0.0, -math.sin(yaw_f)])
    turn = axis_angle(lat, -pitch)
    knee = mp.place(P[j(sd['knee'])])
    mid = 0.5 * (mp.place(P[j(sd['hip'])]) + ankle)
    return Limb(ankle, pole=mid + _knee_way(knee - mid, yaw_f, s) * 3.0, orient=(turn @ forward(yaw_f), turn @ UP))


def _knee_way(bend, yaw, s):
    """A knee's bend (from the middle of the hip and the ankle) pointing ahead of its foot, across no more than KNEE_IN
    inwards and KNEE_OUT outwards of that (a straight leg's own says little: the knees knocked together, or turned
    out past the hip's range)."""
    f = forward(yaw)
    out = np.array([math.cos(yaw), 0.0, -math.sin(yaw)]) * (1.0 if s == 'l' else -1.0)
    bend = bend + f * 0.02           # (a straight knee's way: ahead)
    ahead = max(0.02, float(np.dot(bend, f)))
    side = float(np.dot(bend, out))
    keep = min(KNEE_OUT * ahead, max(-KNEE_IN * ahead, side))
    return bend + f * (ahead - float(np.dot(bend, f))) + out * (keep - side)


def _arms(src, mp, solver, b, P, R, pelvis, relaxed):
    """The hands' targets from the source: each wrist where the source's is from its shoulder (the arm's sizes), the
    elbow's way, the hand's turn (fingers' direction and palm's normal); relaxed: as a walker's (_relaxed)."""
    sh = mech_shoulders(solver, b, pelvis)
    sd = src.spec['side']
    j = src.j
    for s in 'lr':
        d = sd[s]
        s_sh, s_el, s_wr = P[j(d['shoulder'])], P[j(d['elbow'])], P[j(d['wrist'])]
        wrist = sh[s] + (s_wr - s_sh) * mp.s_arm
        elbow = sh[s] + (s_el - s_sh) * mp.s_arm
        inward = np.array([math.cos(b.yaw), 0.0, -math.sin(b.yaw)]) * (-1.0 if s == 'l' else 1.0)
        bend = elbow - 0.5 * (sh[s] + wrist)
        if relaxed:
            wrist, bend = _relaxed(mp, sh[s], wrist, bend, -inward, forward(b.yaw))
        pole = 0.5 * (sh[s] + wrist) + bend * 3.0
        b.hand[s] = Limb(wrist, pole=pole, orient=relaxed_hand(hand_frame(src, P, R, s)[0], wrist - elbow, inward))


def _relaxed(mp, shoulder, wrist, bend, out, fwd):
    """A walker's arm from a capture's: its elbow bent no more than ARM_FLEX (the wrist moved out along the arm's
    line) and pointing backwards, out to the side no more than ELBOW_OUT of that (a capture's forward swing brings
    the hand to the belly, its elbow out: on the mechanic's wide suit, an ape's arms). Returns (wrist, bend)."""
    v = wrist - shoulder
    d = float(np.linalg.norm(v))
    least = math.sqrt(mp.upper ** 2 + mp.fore ** 2 + 2.0 * mp.upper * mp.fore * math.cos(ARM_FLEX))
    if d < least:
        wrist = shoulder + v * (least / max(d, 1e-6))
    bend = bend - fwd * 0.02 + out * 0.005    # (a straight arm's elbow: backwards, a little out)
    back = max(0.01, -float(np.dot(bend, fwd)))
    side = float(np.dot(bend, out))
    if side > ELBOW_OUT * back:
        bend = bend - out * (side - ELBOW_OUT * back)
    return wrist, bend


def recentred(take, solver):
    """A walk's take with the man's pelvis over his feet as the mechanic walks: HIPS_AHEAD (HIPS_AHEAD_RUN running)
    ahead of the middle of his ankles on the average, its height raised to keep his legs' reach (the captures' men
    lean ahead as they set off; a CMU skeleton's hips stand ahead of its ankles); his hands go with his trunk."""
    pelvis = np.array([f.hips + solver.rest_pelvis for f in take.frames])
    ankles = np.array([0.5 * (f.foot['l'].pos + f.foot['r'].pos) for f in take.frames])
    d = pelvis - ankles
    span = float(np.sum(np.linalg.norm(np.diff(take.ground[:, [0, 2]], axis=0), axis=1)))
    v = span * FPS / max(1, len(take) - 1)
    ahead = HIPS_AHEAD + (HIPS_AHEAD_RUN - HIPS_AHEAD) * min(1.0, max(0.0, (v - 1.8) / 1.6))
    z0, y0 = float(np.mean(d[:, 2])), float(np.mean(d[:, 1]))
    shift = np.array([0.0, math.sqrt(max(0.0, y0 * y0 + z0 * z0 - ahead * ahead)) - y0, ahead - z0])
    frames = []
    for f in take.frames:
        g = f.copy()
        g.hips = f.hips + shift
        for s in 'lr':
            h = f.hand[s]
            g.hand[s] = Limb(h.pos + shift, pole=None if h.pole is None else h.pole + shift, orient=h.orient,
                             mid=h.mid)
        frames.append(g)
    return Take(take.name, frames, take.ground, take.yaw, take.contacts, take.source)


def under_pelvis(frames, solver):
    """Placed frames standing on the point under their pelvis (gait.py's ground: what he carries is placed from it,
    never lagging behind him as he sets off or stops), smoothed over GROUND_SMOOTH: nothing of him moves."""
    rest = np.asarray(solver.rest_pelvis, dtype=np.float64)
    flat = np.array([rest[0], 0.0, rest[2]])
    pelvis = np.array([f.ground + rot_y(f.yaw) @ (rest + f.hips) for f in frames])
    under = np.array([pelvis[k] - rot_y(f.yaw) @ flat for k, f in enumerate(frames)])
    ground = smoothed(under, GROUND_SMOOTH) * np.array([1.0, 0.0, 1.0])
    out = []
    for k, f in enumerate(frames):
        b = f.copy()
        b.ground = ground[k]
        b.hips = rot_y(f.yaw).T @ (pelvis[k] - ground[k]) - rest
        out.append(b)
    return out


def relaxed_hand(fingers, forearm, inward):
    """A hand's turn from the capture's, relaxed: its fingers between the forearm's line and the capture's fingers
    (HAND_FOLLOW of the capture: its hands' markers are the least sure), its palm towards the body's middle
    (inward), as a hanging or swinging hand holds it."""
    f = unit(unit(forearm) * (1.0 - HAND_FOLLOW) + unit(fingers) * HAND_FOLLOW)
    n = np.asarray(inward, dtype=np.float64)
    n = n - f * float(np.dot(n, f))
    if float(np.linalg.norm(n)) < 1e-6:
        n = np.cross(f, UP)
    return f, unit(n)


def hand_frame(src, P, R, s):
    """A source hand's fingers' direction and palm's normal (out of the palm, towards the body's middle with the arm
    hanging, as body.py's hands): from its fingers and thumb, or from the wrist's turn from the T-pose (palms down)."""
    d = src.spec['side'][s]
    j = src.j
    if d['thumb'] is not None:
        f = unit(P[j(d['fingers'])] - P[j(d['wrist'])])
        t = P[j(d['thumb'])] - P[j(d['hand'])]
        t = unit(t - f * float(np.dot(t, f)))
        n = np.cross(f, t) if s == 'l' else np.cross(t, f)
    else:
        w = R[j(d['wrist'])] @ src.R0[j(d['wrist'])].T
        f = unit(w @ np.array([1.0 if s == 'l' else -1.0, 0.0, 0.0]))
        n = unit(w @ np.array([0.0, -1.0, 0.0]))
    return f, unit(n - f * float(np.dot(n, f)))


def mech_shoulders(solver, b, pelvis):
    """The mechanic's shoulder joints for a Body's trunk (his pelvis at pelvis): the hips and spine turned as the
    solver turns them (BodySolver._trunk), the clavicles at rest."""
    rig = solver.rig
    rest = lambda n: rig.rest_rot[rig.index[n]]
    pose = Pose()
    yaw = rot_y(b.yaw)
    hips_r = yaw @ hips_rotation(b)
    pose.rot['Root'] = yaw @ rest('Root')
    pose.pos['Root'] = b.ground.copy()
    pose.rot['pelvis'] = hips_r @ rest('pelvis')
    pose.pos['pelvis'] = pelvis
    chest = solver._trunk(pose, hips_r, (b.lean, b.side_lean, b.twist))
    for s in 'lr':
        pose.rot['clavicle_' + s] = hips_r @ chest @ rest('clavicle_' + s)
    return {s: rig.chain(pose, 'upperarm_' + s)[1] for s in 'lr'}


# ---- contacts

def feet_contacts(src, mp, idx):
    """Per foot, per frame: (heel down, ball down): low (HEEL_UP, BALL_UP above their flat heights) and still
    (STILL), each kept only for CONTACT_MIN frames or more."""
    out = {}
    j = src.j
    for s in 'lr':
        d = src.spec['side'][s]
        ankle = src.P[idx, j(d['ankle'])]
        toe = src.P[idx, j(d['toe'])]
        res = []
        for pts, flat, up in ((ankle, src.ankle_flat, HEEL_UP), (toe, src.toe_flat, BALL_UP)):
            h = (pts[:, 1] - flat) * mp.s_leg
            v = np.linalg.norm(np.gradient(pts[:, [0, 2]], axis=0), axis=1) * FPS * mp.s_leg if len(pts) > 1 else \
                np.zeros(len(pts))
            res.append(_min_runs((h < up) & (v < STILL), CONTACT_MIN))
        out[s] = tuple(res)
    return out


def _min_runs(mask, least):
    """mask with its true runs shorter than least frames cleared."""
    out = mask.copy()
    k = 0
    while k < len(mask):
        if not mask[k]:
            k += 1
            continue
        e = k
        while e < len(mask) and mask[e]:
            e += 1
        if e - k < least:
            out[k:e] = False
        k = e
    return out
