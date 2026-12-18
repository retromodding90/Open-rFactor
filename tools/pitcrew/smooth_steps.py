# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""A solved clip's jerks smoothed out: where a bone of the body jerks in a frame (its place's second difference from
one frame to the next past STEP_M, STEP_LEGS_M for a shin or a foot: the pack's measure of a pop), the turns of the
joints of its chain (from the spine's first, or the thigh, down to it) are smoothed round that frame: each joint's
turn on its parent averaged over a few frames (a Gaussian of SIGMAS frames, the least that takes the jerk out),
blended in and out over the window's edges, the bones under them placed again from their parents; the hips (the
clip's place on the ground), the clip's first and last frames and the props' free nodes kept.

Most jerks come from the passes after the solve: a hand brought onto what it holds where the hold starts or ends
(holds.keep_in_hands: the solver's hand short of the thing by 10 to 18 cm on the damage men's pieces, the arm swung
fast and stopped dead), a captured kneel joined to a pose made by hand. Before (the coordinator's review of 12
December 2026): round 7's pack had 856 frames with a pop against main's 606, its gestures jerkier.
"""
import numpy as np

STEP_M = 0.05       # m a frame squared: a jerk of a bone of the body (the pack's measure counts 0.06)
STEP_LEGS_M = 0.14  # m: of a shin, a foot or its toes (0.16; a running foot landing stops 0.13 m a frame)
BONES = ('spine_', 'neck_', 'head', 'clavicle_', 'upperarm_', 'lowerarm_', 'hand_', 'thigh_', 'calf_', 'foot_',
         'ball_')
LEGS = ('calf_', 'foot_', 'ball_')
TOPS = ('spine_01', 'thigh_l', 'thigh_r')   # a chain's top joint: the hips above it are never moved
SIGMAS = (1.0, 1.6, 2.5, 4.0)   # frames: the smoothing tried, the least that takes the jerk out
PASSES = 4          # the clip measured again after each round (a smoothed jerk can leave a smaller one by it)
DEEPER_M = 0.02     # m: a smoothing that puts a hand this much deeper into its own man's head or body in any frame
                    # is not taken (before (14 December 2026) a gun man's raised hand, smoothed, came 6 cm into his
                    # helmet)
HEAD_KEEP_M = 0.045  # m: a smoothing that moves his head farther than this from where it was is not taken: it takes
                     # the jerk out, never his place (before (14 December 2026) a gun man's head, smoothed round his
                     # pull of the old wheel, stayed up to 7 cm farther back, into the hand of the tyre man coming in)
HOLD_KEEP_M = 0.015  # m: a smoothing that moves a hand holding a thing (the thing placed from the hand by the solve,
                     # not smoothed with it) farther than this is not taken (before (the coordinator's review of 14
                     # December 2026) a gun man's hand, smoothed round his gun's quick moves, came 5 to 9 cm off it)
# nor one that slides a foot standing on the ground (its ankle under PLANTED_Y, moving PLANTED_M a frame at most)
# farther than FOOT_KEEP_M (before (the coordinator's review of 14 December 2026) the near gun man's right foot,
# smoothed round the start of his way up from his knee, slid 2 to 3 cm to and fro, onto the old front wheel lying by it
# (those smoothings slid it 5 to 18 cm); at 1.5 cm, the far tyre man's step left unsmoothed by an 18 mm one, his toes
# swung into the new rear wheel he walks up to at Brianza_JR, and at 2.5 cm the set kept 8 pops more than main's)
FOOT_KEEP_M = 0.04
PLANTED_Y = 0.25
PLANTED_M = 0.004


def _quats(L):
    """Rotation matrices (n, 3, 3) as unit quaternions (n, 4: x, y, z, w), each on the same side as the one before."""
    n = len(L)
    q = np.empty((n, 4))
    tr = np.trace(L, axis1=1, axis2=2)
    for m in range(n):
        r = L[m]
        if tr[m] > 0:
            s = np.sqrt(tr[m] + 1.0) * 2
            q[m] = ((r[2, 1] - r[1, 2]) / s, (r[0, 2] - r[2, 0]) / s, (r[1, 0] - r[0, 1]) / s, 0.25 * s)
        elif r[0, 0] > r[1, 1] and r[0, 0] > r[2, 2]:
            s = np.sqrt(1.0 + r[0, 0] - r[1, 1] - r[2, 2]) * 2
            q[m] = (0.25 * s, (r[0, 1] + r[1, 0]) / s, (r[0, 2] + r[2, 0]) / s, (r[2, 1] - r[1, 2]) / s)
        elif r[1, 1] > r[2, 2]:
            s = np.sqrt(1.0 + r[1, 1] - r[0, 0] - r[2, 2]) * 2
            q[m] = ((r[0, 1] + r[1, 0]) / s, 0.25 * s, (r[1, 2] + r[2, 1]) / s, (r[0, 2] - r[2, 0]) / s)
        else:
            s = np.sqrt(1.0 + r[2, 2] - r[0, 0] - r[1, 1]) * 2
            q[m] = ((r[0, 2] + r[2, 0]) / s, (r[1, 2] + r[2, 1]) / s, 0.25 * s, (r[1, 0] - r[0, 1]) / s)
        if m and np.dot(q[m], q[m - 1]) < 0:
            q[m] = -q[m]
    return q / np.linalg.norm(q, axis=1)[:, None]


def _mats(q):
    """Unit quaternions (n, 4) as rotation matrices (n, 3, 3)."""
    x, y, z, w = q[:, 0], q[:, 1], q[:, 2], q[:, 3]
    return np.stack([np.stack([1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], axis=1),
                     np.stack([2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], axis=1),
                     np.stack([2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)], axis=1)], axis=1)


class Steps:
    """The skeleton's chains for a rig (parent: each node's parent index, -1 the root; names: the nodes' names)."""

    def __init__(self, parent, names):
        self.parent, self.names = list(parent), list(names)
        self.bones = [i for i, n in enumerate(names) if n.startswith(BONES)]
        self.limit = np.array([STEP_LEGS_M if names[i].startswith(LEGS) else STEP_M for i in self.bones])
        kids = {}
        for c, p in enumerate(self.parent):
            kids.setdefault(p, []).append(c)
        self.kids = kids
        self.tops = {names.index(n) for n in TOPS if n in names}
        self.head = names.index('head') if 'head' in names else None

    def below(self, j):
        """j and every node under it, each after its parent."""
        out, todo = [], [j]
        while todo:
            c = todo.pop(0)
            out.append(c)
            todo.extend(self.kids.get(c, []))
        return out

    def chain(self, j):
        """The joints from j up to its chain's top (TOPS), top first; [] for a bone above them."""
        out = []
        while j >= 0:
            out.append(j)
            if j in self.tops:
                return out[::-1]
            j = self.parent[j]
        return []

    def pops(self, P):
        """The frames with a jerk: (frame f, its worst bone) for each f whose place's second difference
        (P[f + 1] - 2 P[f] + P[f - 1]) is past the limit."""
        if len(P) < 3:
            return []
        a = np.linalg.norm(P[2:, self.bones] - 2 * P[1:-1, self.bones] + P[:-2, self.bones], axis=2) / self.limit
        return [(int(f) + 1, self.bones[int(np.argmax(a[f]))]) for f in np.nonzero((a > 1.0).any(axis=1))[0]]


def _smoothed(R, P, st, chain, f, sigma):
    """R, P (copies) with the turns of chain's joints smoothed round frame f (a Gaussian of sigma frames, blended in
    and out over the window's outer sigma frames on each side), the nodes under its top placed again."""
    n = len(R)
    half = int(np.ceil(3.0 * sigma)) + 1
    a, b = max(1, f - 2 * half), min(n - 2, f + 2 * half)
    if b < a:
        return None
    k = np.arange(-half, half + 1)
    g = np.exp(-0.5 * (k / sigma) ** 2)
    m = np.arange(a, b + 1)
    edge = np.minimum(m - (a - 1), (b + 1) - m) / float(half + 1)
    mask = np.clip(edge, 0.0, 1.0)
    mask = mask * mask * (3.0 - 2.0 * mask)
    new_local = {}
    for j in chain:
        p = st.parent[j]
        L = np.swapaxes(R[:, p], 1, 2) @ R[:, j]
        q = _quats(L)
        idx = np.clip(m[:, None] + k[None, :], 0, n - 1)
        sm = np.einsum('k,mkc->mc', g, q[idx])
        sm /= np.linalg.norm(sm, axis=1)[:, None]
        mix = q[m] * (1.0 - mask[:, None]) + sm * mask[:, None]
        mix /= np.linalg.norm(mix, axis=1)[:, None]
        new_local[j] = _mats(mix)
    R2, P2 = R.copy(), P.copy()
    top = chain[0]
    for c in st.below(top):
        p = st.parent[c]
        off = np.einsum('mji,mj->mi', R[m, p], P[m, c] - P[m, p])     # (its place in its parent's frame)
        Lc = new_local[c] if c in new_local else np.swapaxes(R[m, p], 1, 2) @ R[m, c]
        R2[m, c] = R2[m, p] @ Lc
        P2[m, c] = P2[m, p] + np.einsum('mij,mj->mi', R2[m, p], off)
    return R2, P2


def _moved(before, after, node):
    """How far node (None: no node) moved at most between two runs of frames' places."""
    if node is None:
        return 0.0
    return float(np.max(np.linalg.norm(after[:, node] - before[:, node], axis=1)))


def _deeper(deep, R, P, R2, P2, a, b):
    """How much deeper a hand went into its own man's head or body in any frame from a to b, from R, P to R2, P2
    (deep: ranges.hand_depths)."""
    return float(np.max(deep(R2[a:b + 1], P2[a:b + 1]) - deep(R[a:b + 1], P[a:b + 1])))


def _hands_moved(st, before, after, a, holding):
    """How far a hand that holds a thing (holding: each frame's hands that do, from frame a on) moved at most between
    two runs of frames' places."""
    most = 0.0
    for k in range(len(before)):
        for s in holding[a + k]:
            j = st.names.index('hand_' + s)
            most = max(most, float(np.linalg.norm(after[k, j] - before[k, j])))
    return most


def _feet_slid(st, before, after):
    """How far a foot standing on the ground (PLANTED_Y, PLANTED_M) in a run of frames' places moved at most between
    two of them."""
    most = 0.0
    for s in 'lr':
        j = st.names.index('foot_' + s)
        step = np.linalg.norm(np.diff(before[:, j], axis=0), axis=1)
        still = np.concatenate([step[:1], step]) <= PLANTED_M
        planted = still & (before[:, j, 1] < PLANTED_Y)
        if planted.any():
            most = max(most, float(np.max(np.linalg.norm(after[planted, j] - before[planted, j], axis=1))))
    return most


def ease_steps(st, R, P, wrong=None, deep=None, holding=None):
    """A solved clip's world rotations R and places P (frames, nodes) with its jerks smoothed out (the module's
    comment); wrong(R, P): the frames out of a joint's range or with a limb in the body (ranges.wrong_frames), a
    smoothing that adds one not taken; deep(R, P): a hand's deepest into its own man's head or body frame by frame
    (ranges.hand_depths), a smoothing that goes DEEPER_M deeper not taken; holding: each frame's hands that hold a
    thing, a smoothing that moves one HOLD_KEEP_M not taken; nor one that slides a standing foot FOOT_KEEP_M. Returns
    R, P and the frames with a pop before and after."""
    before = len(st.pops(P))
    if not before:
        return R, P, 0, 0
    tried = set()
    for _ in range(PASSES):
        pops = st.pops(P)
        changed = False
        for f, bone in pops:
            chain = st.chain(bone)
            if not chain or (f, chain[0], bone) in tried:
                continue
            tried.add((f, chain[0], bone))
            for sigma in SIGMAS:
                half = 2 * (int(np.ceil(3.0 * sigma)) + 1)
                near = [x for x in st.pops(P) if abs(x[0] - f) <= half + 1]
                out = _smoothed(R, P, st, chain, f, sigma)
                if out is None:
                    break
                R2, P2 = out
                if len([x for x in st.pops(P2) if abs(x[0] - f) <= half + 1]) >= len(near):
                    continue
                a, b = max(0, f - half), min(len(R) - 1, f + half)
                if _moved(P[a:b + 1], P2[a:b + 1], st.head) > HEAD_KEEP_M:
                    continue
                if holding is not None and _hands_moved(st, P[a:b + 1], P2[a:b + 1], a, holding) > HOLD_KEEP_M:
                    continue
                if _feet_slid(st, P[a:b + 1], P2[a:b + 1]) > FOOT_KEEP_M:
                    continue
                if deep is not None and _deeper(deep, R, P, R2, P2, a, b) > DEEPER_M:
                    continue
                if wrong is not None and len(wrong(R2[a:b + 1], P2[a:b + 1])) > len(wrong(R[a:b + 1], P[a:b + 1])):
                    continue
                R, P = R2, P2
                changed = True
                break
        if not changed:
            break
    return R, P, before, len(st.pops(P))
