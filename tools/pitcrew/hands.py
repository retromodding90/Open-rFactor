# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""The hands on what they hold: the glove's shape, the shapes the things are held by, each finger closed until it
touches, and the measure of a hand on its thing.

The glove (HandShape, read from the mechanic's gloves at rest): the middle of its palm on its skin (body.py
PALM_CENTRE, checked against the mesh here), each finger's three bones and its tip as capsules as thick as the glove
there. A thing is held by its shape (props.py contact: boxes, a pole or a tyre in the thing's own frame, the first one
its handle or what the hand lies on), of four kinds:
  - handle: the fingers close round it, its long axis across the palm, its middle in the palm (a trigger in front of
    it where the index lies: a box of its own after the handle);
  - pole: the same anywhere along it (the board's pole, the lance's pipe);
  - face: the palm flat on it (a piece's face, the gun's motor, the drill's back);
  - tyre: the palm on a wheel's tread or side.
close_fingers() closes each finger as far as its hand's grip asks but no further than where it first touches what the
hand holds (BodySolver: Body.wrap). measure() gives, for a hand on its thing in a pose: how far the palm's middle is
from where it should be (on a handle's or a pole's surface facing the palm, at a handle's middle; on a face; on the
tyre), the angle between a handle's or pole's axis and the palm's across, how deep the glove goes into the thing, and
whether the four fingers touch a handle or a pole (closed round it)."""
import collections

import numpy as np

from mathx import axis_angle, unit

FINGERS = ('index', 'middle', 'ring', 'pinky', 'thumb')
BENDS = (0.9, 1.35, 0.9)   # radians at a grip of 1, its three joints
THUMB_SHARE = 0.55         # the thumb closes this share of a finger's bend
GRIP_OPEN = -0.15          # the farthest a finger opens to lie on what it holds (straighter than at rest)
THUMB_OPEN = -0.6          # and the thumb, raised off the palm
TOUCH = 0.001              # m: a finger stops this deep into what it touches at most
CLOSED_NEAR = 0.005        # m: a finger this near a handle (or nearer) touches it
PALM_OVER = 0.005          # m: the report's palm off the thing, or a handle's middle off the palm's, beyond this
AXIS_OVER = 15.0           # degrees: its handle's axis off the palm's across beyond this
DEPTH_OVER = 0.002         # m: its glove in what it holds beyond this
CONVERGE = {'index': 0.18, 'ring': -0.12, 'pinky': -0.35}  # radians at a grip of 1: each finger turned towards
# the middle one (the right hand's; the left's the other way)
TOGETHER_LEAST = 0.6       # the fingers drawn together at least as a grip of this draws them
CURL_LEAN = 1.0            # a converging finger's hinge leant by this share of its turn
# An empty hand at most this closed is a relaxed one: its fingers drawn together as a grip of RELAXED_TOGETHER draws
# them, its thumb along the index (the base of the thumb turned back towards the palm's plane by THUMB_RELAXED_BASE,
# swung towards the index by THUMB_RELAXED_SWING, bent as a grip of THUMB_RELAXED_GRIP). A closed empty hand (a fist
# that signals) keeps its grip. Before (the coordinator's review of 14 December 2026): a walking man's empty hands had
# their thumb and index in a ring, the fingers hooked.
RELAXED_UP_TO = 0.5
RELAXED_TOGETHER = 1.2
THUMB_RELAXED_GRIP = 0.15
THUMB_RELAXED_SWING = np.radians(15.0)   # the right hand's; the left's the other way
THUMB_RELAXED_BASE = np.radians(-35.0)
# the thumb's swings tried round a thing (radians)
THUMB_SWINGS = tuple(np.radians((0, -15, 15, -30, 30, -45, 45, -60, 60, -75, 75, -90, 90)))
THENAR_SOFT = 0.006        # m: the ball of the thumb pressed this far into what the hand holds at most
THENAR_STEP = 0.002        # m: deeper, its depths compared by this step (a swing that saves less: not worth it)
CLOSE_STEPS = 16           # a finger's closing tried in this many steps from open to its grip
STOP_STEPS = 5             # then halvings of the step where it touches
SEG_POINTS = (0.0, 0.34, 0.67, 1.0)  # where along each bone the glove is tried


class HandShape:
    """The glove at rest: its palm's middle (along the fingers, out of the palm, towards the index from the wrist, the
    hand's grip frame: body.py), each finger's bones (rig indices), the glove's thickness round each bone and each
    finger's tip beyond its last joint. The palm checked against body.py's PALM_CENTRE (the clips' grips are built on
    it: props.py round_grip)."""

    def __init__(self, rig, hand_rest, gloves, palm_centre, check=0.004):
        self.rig = rig
        self.hand_rest = hand_rest
        dom = gloves.joints[np.arange(len(gloves.pos)), np.argmax(gloves.weights, axis=1)]
        self.bones, self.radius, self.tip = {}, {}, {}
        for s in 'lr':
            w = rig.rest_pos[rig.index['hand_' + s]]
            f0, n0, _lat = hand_rest[s]
            idx = rig.index['index_01_' + s]
            to_index = unit(np.cross(f0, n0)) * (1.0 if np.dot(np.cross(f0, n0), rig.rest_pos[idx] - w) > 0 else -1.0)
            local = (gloves.pos[dom == rig.index['hand_' + s]] - w) @ np.column_stack([f0, n0, to_index])
            # (half way from the wrist to the four fingers' roots, across where their middle is, on the palm's skin)
            roots = np.array([(rig.rest_pos[rig.index['%s_01_%s' % (g, s)]] - w) @ np.column_stack([f0, n0, to_index])
                              for g in FINGERS[:4]])
            along, across = float(np.mean(roots[:, 0])) * 0.5, float(np.mean(roots[:, 2]))
            near = (np.abs(local[:, 0] - along) < 0.02) & (np.abs(local[:, 2] - across) < 0.02) & (local[:, 1] > 0)
            got = np.array([along, float(np.max(local[near, 1])), across])
            self.palm_measured = got
            self.palm_centre = tuple(palm_centre)
            if np.max(np.abs(got - np.asarray(palm_centre))) > check:
                raise ValueError('the glove\'s palm (%s) is not body.py PALM_CENTRE (%s): measure it again'
                                 % (np.round(got, 4), palm_centre))
            for g in FINGERS:
                ids = [rig.index['%s_%02d_%s' % (g, k, s)] for k in (1, 2, 3)]
                self.bones[(s, g)] = ids
                rad = []
                for k, i in enumerate(ids):
                    a = rig.rest_pos[i]
                    u = unit(rig.rest_rot[i] @ np.array([0.0, 1.0, 0.0]))
                    v = gloves.pos[dom == i] - a
                    along = v @ u
                    rad.append(float(np.median(np.linalg.norm(v - np.outer(along, u), axis=1))))
                    if k == 2:
                        self.tip[(s, g)] = max(0.005, float(np.max(along)) - rad[-1])
                self.radius[(s, g)] = rad

    def capsules(self, s, rot, pos):
        """The glove's finger bones of hand s in a pose (rot, pos: world rotations and positions by rig index):
        [(finger, start, end, radius)]."""
        out = []
        for g in FINGERS:
            ids = self.bones[(s, g)]
            pts = [pos[i] for i in ids] + [pos[ids[2]] + rot[ids[2]] @ np.array([0.0, self.tip[(s, g)], 0.0])]
            for k in range(3):
                out.append((g, pts[k], pts[k + 1], self.radius[(s, g)][k]))
        return out


def palm_frame(rig, hand_rest, s, hand_rot, hand_pos, palm_centre):
    """Hand s's palm in the world: (its middle on its skin, the palm's normal out of it, its across towards the
    index), from the hand bone's world rotation and place."""
    i = rig.index['hand_' + s]
    delta = hand_rot @ rig.rest_rot[i].T
    f0, n0, _lat = hand_rest[s]
    f, n = delta @ f0, delta @ n0
    across = towards_index(s, f, n)
    a, b, c = palm_centre
    return hand_pos + f * a + n * b + across * c, n, across


def towards_index(s, f, n):
    """The palm's across towards the index for hand s, from its fingers' direction f and its palm's normal n (the grip
    frame's z, cross(f, n), points towards the right hand's index and the left hand's little finger)."""
    z = np.cross(f, n)
    return z if s == 'r' else -z


# ---- the things' shapes, placed in the world

def place(prims, rot, pos):
    """A thing's shape (props.py contact's primitives, its own frame; a box's axes its own when it gives them) where
    the thing is."""
    out = []
    for p in prims:
        if p[0] == 'box':
            axes = rot @ np.asarray(p[3], dtype=np.float64) if len(p) > 3 else rot
            out.append(('box', pos + rot @ np.asarray(p[1]), axes, np.asarray(p[2], dtype=np.float64)))
        elif p[0] == 'pole':
            out.append(('pole', pos + rot @ np.asarray(p[1]), pos + rot @ np.asarray(p[2]), float(p[3])))
        else:
            out.append(('tyre', pos, rot, float(p[1]), float(p[2])))
    return out


def sdf(world, pts):
    """The signed distance of points (n, 3) to a placed shape (union of its primitives): negative inside."""
    pts = np.atleast_2d(pts)
    best = np.full(len(pts), np.inf)
    for p in world:
        if p[0] == 'box':
            q = np.abs((pts - p[1]) @ p[2]) - p[3]
            d = np.linalg.norm(np.maximum(q, 0.0), axis=1) + np.minimum(np.max(q, axis=1), 0.0)
        elif p[0] == 'pole':
            ab = p[2] - p[1]
            t = np.clip(((pts - p[1]) @ ab) / max(float(ab @ ab), 1e-12), 0.0, 1.0)
            d = np.linalg.norm(pts - (p[1] + np.outer(t, ab)), axis=1) - p[3]
        else:
            q = (pts - p[1]) @ p[2]
            e = np.stack([np.abs(q[:, 0]) - p[4], np.hypot(q[:, 1], q[:, 2]) - p[3]], axis=1)
            d = np.linalg.norm(np.maximum(e, 0.0), axis=1) + np.minimum(np.max(e, axis=1), 0.0)
        best = np.minimum(best, d)
    return best


def depth_of(world, capsules):
    """How deep the glove's bones go into a placed shape (m, 0 none), and by finger."""
    worst, by = 0.0, {}
    for g, a, b, r in capsules:
        pts = np.array([a + (b - a) * t for t in SEG_POINTS])
        d = float(np.max(r - sdf(world, pts)))
        by[g] = max(by.get(g, 0.0), d)
        worst = max(worst, d)
    return max(worst, 0.0), by


# ---- the fingers

def finger_rotations(rig, hand_rot, n_now, s, g, amount, swing=0.0, together=None, base=0.0):
    """Finger g of hand s closed by amount (its grip): its three bones' world rotations, from the hand's world rotation.
    Its three joints bend about one axis, across its first bone and the palm's normal n_now (a hinge kept with the
    finger as it curls, never turned round when its tip goes past the palm's normal); swing turns its first bone first
    about the palm's normal (the thumb brought round what the hand holds), and the finger is drawn towards the middle
    one as much as a grip of together (by default its amount) draws it (CONVERGE; never less than a grip of
    TOGETHER_LEAST: a hand's fingers are never spread as the mesh's rest pose has them); base bends its first joint
    further (a negative one: back towards the palm's plane)."""
    out = []
    parent = hand_rot
    share = THUMB_SHARE if g == 'thumb' else 1.0
    # (a closing finger drawn towards the middle one, as a fist's fingers draw together: turned that way, and its
    # hinge leant so that it curls that way)
    lean = CONVERGE.get(g, 0.0) * max(amount if together is None else together, TOGETHER_LEAST) * (
        1.0 if s == 'r' else -1.0)
    axis = None
    for k in (1, 2, 3):
        i = rig.index['%s_%02d_%s' % (g, k, s)]
        neutral = parent @ rig.rest_r[i]
        if axis is None:
            if swing + lean:
                neutral = axis_angle(n_now, swing + lean) @ neutral
            d = neutral @ np.array([0.0, 1.0, 0.0])
            axis = axis_angle(d, CURL_LEAN * lean) @ np.cross(d, n_now)
        bend = amount * BENDS[k - 1] * share + (base if k == 1 else 0.0)
        r = axis_angle(axis, bend) @ neutral if np.linalg.norm(axis) > 1e-6 else neutral
        out.append(r)
        parent = r
    return out


def _finger_points(shape, rig, s, g, rots, hand_rot, hand_pos):
    """Finger g's glove (its bones' capsules) for its bones' world rotations, from the hand's place."""
    ids = shape.bones[(s, g)]
    pos, rot = hand_pos, hand_rot
    pts = []
    for k, i in enumerate(ids):
        pos = pos + rot @ rig.rest_t[i]
        rot = rots[k]
        pts.append(pos)
    pts.append(pos + rot @ np.array([0.0, shape.tip[(s, g)], 0.0]))
    return [(g, pts[k], pts[k + 1], shape.radius[(s, g)][k]) for k in range(3)]


def relaxed_rotations(rig, hand_rot, n_now, s, g, grip):
    """Finger g of an empty hand s at grip (no more than RELAXED_UP_TO): its three bones' world rotations, the
    fingers together and the thumb along the index (RELAXED_*)."""
    if g != 'thumb':
        return finger_rotations(rig, hand_rot, n_now, s, g, grip, together=RELAXED_TOGETHER)
    swing = THUMB_RELAXED_SWING * (1.0 if s == 'r' else -1.0)
    return finger_rotations(rig, hand_rot, n_now, s, g, THUMB_RELAXED_GRIP, swing, base=THUMB_RELAXED_BASE)


def close_fingers(shape, rig, s, hand_rot, hand_pos, n_now, grip, world):
    """Each finger of hand s closed by grip (no thing: all of them), or, holding a thing (world: its placed shape), as
    far as grip asks but no further than where it first touches the thing, closing from GRIP_OPEN (a finger in the
    thing there, as a straight index under a tool's body: closed on until it is out, then until it touches; one never
    out: where it goes least deep). The thumb is also swung round the palm's normal (THUMB_SWINGS) to where its two
    last bones close farthest out of the thing, its first bone (the ball of the thumb) pressed THENAR_SOFT into it at
    most, or as little as the swings allow: {finger: its three bones' world rotations}."""
    out = {}
    for g in FINGERS:
        if world is None:
            out[g] = finger_rotations(rig, hand_rot, n_now, s, g, grip)
            continue
        best = None
        for swing in (THUMB_SWINGS if g == 'thumb' else (0.0,)):
            def caps_at(a):
                return _finger_points(shape, rig, s, g, finger_rotations(rig, hand_rot, n_now, s, g, a, swing, grip),
                                      hand_rot, hand_pos)

            def depth(a):
                # (the thumb by its two last bones: the ball of the thumb weighed apart)
                return depth_of(world, caps_at(a)[1:] if g == 'thumb' else caps_at(a))[0]
            a = _touching_amount(depth, min(THUMB_OPEN if g == 'thumb' else GRIP_OPEN, grip), grip)
            ball = depth_of(world, caps_at(a)[:1])[0] if g == 'thumb' else 0.0
            key = (max(depth(a) - TOUCH, 0.0), round(max(ball - THENAR_SOFT, 0.0) / THENAR_STEP), -a, abs(swing))
            if best is None or key < best[0]:
                best = (key, a, swing)
        out[g] = finger_rotations(rig, hand_rot, n_now, s, g, best[1], best[2], grip)
    return out


def _touching_amount(depth, lo, hi):
    """How far a finger closes from lo towards hi (its grip) before it touches (depth(amount): how deep it goes): the
    last amount out of the thing (TOUCH deep at most) before it first goes in, once it is out; a finger in it all the
    way (its root on the thing's edge): closed until it goes deeper than at lo."""
    amounts = np.linspace(lo, hi, CLOSE_STEPS + 1)
    depths = [depth(a) for a in amounts]
    allowed = TOUCH
    out_at = [k for k, d in enumerate(depths) if d <= allowed]
    if not out_at:
        allowed = depths[0] + TOUCH
        out_at = [0]
    k = out_at[0]
    while k + 1 < len(amounts) and depths[k + 1] <= allowed:
        k += 1
    if k + 1 == len(amounts):
        return float(hi)
    a, b = float(amounts[k]), float(amounts[k + 1])
    for _ in range(STOP_STEPS):
        mid = 0.5 * (a + b)
        if depth(mid) <= allowed:
            a = mid
        else:
            b = mid
    return a


def wrap_fingers(shape, rig, R, P, frames, holds, contact):
    """A solved clip's fingers (R, P: each frame's world rotations and places by rig index, changed) stopped on what
    each hand holds in its frame (holds: each frame's {hand: (thing, ...)}, holds.py hold_frames; contact(thing,
    hand): its kind and shape, None held by no shape; a tyre's fingers kept out of it by contact.py), as far as the
    frame's grip closes them: after the passes that move the hands and the things they hold (holds.py
    keep_in_hands)."""
    for k, body in enumerate(frames):
        for s, (thing, _) in holds[k].items():
            shape_of = contact(thing, s)
            if shape_of is None or shape_of[0] == 'tyre' or thing not in rig.index:
                continue
            h = rig.index['hand_' + s]
            j = rig.index[thing]
            world = place(shape_of[1], R[k][j], P[k][j])
            n_now = R[k][h] @ rig.rest_rot[h].T @ shape.hand_rest[s][1]
            for g, rots in close_fingers(shape, rig, s, R[k][h], P[k][h], n_now, body.grip[s], world).items():
                pos, parent = P[k][h], R[k][h]
                for i, r in zip(shape.bones[(s, g)], rots):
                    pos = pos + parent @ rig.rest_t[i]
                    R[k][i], P[k][i] = r, pos
                    parent = r
    return R, P


# ---- the measure

def measure(kind, world, palm, capsules, trigger=None):
    """A posed hand on its thing, as Measure: the palm's middle off the thing's surface (m: on it, 0), a handle's
    middle off the palm's middle across the palm (m; 0 on a pole, a face, a tyre), the handle's or pole's axis against
    the palm's across (degrees, 0 for a face or a tyre), how deep the fingers go into it (the thumb's two last bones
    with them) and the ball of the thumb (m), whether the four fingers touch it (closed round a handle or a pole: on
    any of its parts) and, a thing with a trigger (its part number trigger), whether the index touches the trigger.
    palm: (its middle, its normal out of it, its across); world: the thing's placed shape (the first primitive the
    handle, the pole or what the hand lies on)."""
    centre, n, across = palm
    fingers = depth_of(world, [c for c in capsules if c[0] != 'thumb'] + _thumb_caps(capsules)[1:])[0]
    thenar = depth_of(world, _thumb_caps(capsules)[:1])[0]
    gap = abs(float(sdf(world[:1], centre[None, :])[0]))
    if kind not in ('handle', 'pole'):
        return Measure(gap, 0.0, 0.0, fingers, thenar, True, True)
    axis, mid, _r = _handle_at(world[0], centre, n)
    middle = abs(float(np.dot(mid - centre, unit(across)))) if kind == 'handle' and world[0][0] == 'box' else 0.0
    near = {}
    for g, a, b, rr in capsules:
        pts = np.array([a + (b - a) * t for t in SEG_POINTS])
        near[g] = min(near.get(g, np.inf), float(np.min(sdf(world, pts) - rr)))
    closed = all(near[g] <= CLOSED_NEAR for g in FINGERS[:4])
    on_trigger = True
    if trigger is not None:
        index = [c for c in capsules if c[0] == 'index']
        on_trigger = min(float(np.min(sdf(world[trigger:trigger + 1], np.array([a + (b - a) * t for t in SEG_POINTS]))
                                      - rr)) for _g, a, b, rr in index) <= CLOSED_NEAR
    return Measure(gap, middle, _across_angle(across, axis), fingers, thenar, closed, on_trigger)


def _thumb_caps(capsules):
    return [c for c in capsules if c[0] == 'thumb']


# measure()'s figures (m, m, degrees, m, m, and two truths)
Measure = collections.namedtuple('Measure', 'palm middle axis fingers thenar closed on_trigger')


def hold_measures(shape, rig, R, P, holds, contact, triggers):
    """A solved clip's hands on what they hold (holds: each frame's {hand: (thing, ...)}; contact as wrap_fingers';
    triggers: {(thing, hand): its trigger's part number}), each frame: [(thing, hand, measure())]."""
    out = []
    for k, hs in enumerate(holds):
        for s, (thing, _) in hs.items():
            shape_of = contact(thing, s)
            if shape_of is None or thing not in rig.index:
                continue
            h, j = rig.index['hand_' + s], rig.index[thing]
            palm = palm_frame(rig, shape.hand_rest, s, R[k][h], P[k][h], shape.palm_centre)
            caps = shape.capsules(s, R[k], P[k])
            out.append((thing, s, measure(shape_of[0], place(shape_of[1], R[k][j], P[k][j]), palm, caps,
                                          triggers.get((thing, s)))))
    return out


def report(rows):
    """The lines of the hands' report from [(role, thing, hand, Measure)]: by role, thing and hand, how many frames
    hold it, then the most and the frames beyond its limit of: the palm's middle off it (PALM_OVER), a handle's middle
    off the palm's middle (PALM_OVER), the axis off the palm's across (AXIS_OVER), the fingers in it and the ball of
    the thumb in it (DEPTH_OVER, THENAR_SOFT); the frames with a finger off a handle or a pole, the index off its
    trigger."""
    by = {}
    for role, thing, s, m in rows:
        by.setdefault((role, thing, s), []).append(m)
    lines = []
    for (role, thing, s), ms in sorted(by.items()):
        def most(name, over, scale=1000.0):
            v = np.array([getattr(m, name) for m in ms])
            return '%s %5.1f (%4d)' % (name, v.max() * scale, int((v > over).sum()))
        lines.append('%-11s %-7s %s %5d frames, most (frames beyond): %s, %s, %s, %s, %s; open %d, off trigger %d' % (
            role, thing, s, len(ms), most('palm', PALM_OVER), most('middle', PALM_OVER),
            most('axis', AXIS_OVER, 1.0), most('fingers', DEPTH_OVER), most('thenar', THENAR_SOFT + DEPTH_OVER),
            sum(1 for m in ms if not m.closed), sum(1 for m in ms if not m.on_trigger)))
    return lines


def _handle_at(first, centre, n):
    """A placed handle or pole for a palm at centre (its normal n): its axis, the point of its axis the palm's middle
    should face (a handle's middle; on a pole, the nearest) and its half thickness towards the palm."""
    if first[0] == 'box':
        k = int(np.argmax(first[3]))
        axis = first[2][:, k]
        side = unit(n - axis * float(np.dot(n, axis)))
        r = sum(abs(float(np.dot(side, first[2][:, j]))) * first[3][j] for j in range(3) if j != k)
        return axis, first[1], r
    ab = first[2] - first[1]
    axis = unit(ab)
    side = unit(n - axis * float(np.dot(n, axis)))
    q = centre + side * first[3]
    t = min(1.0, max(0.0, float(np.dot(q - first[1], ab)) / float(ab @ ab)))
    return axis, first[1] + ab * t, first[3]


def _across_angle(across, axis):
    """The angle between the palm's across and an axis (degrees, either way along it)."""
    c = abs(float(np.dot(unit(across), unit(axis))))
    return float(np.degrees(np.arccos(min(1.0, c))))
