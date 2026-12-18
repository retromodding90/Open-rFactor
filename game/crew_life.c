/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The men's life over their clips (the animated crew's, a port feature; the author of 11 December 2026: the GT crew's
   men robotic, frozen between their gestures): over each man's clips, his breathing (his chest and his shoulders
   rising, a breath every 3.4 to 4.6 s); in his waits his weight's slow sway over his hips and his head's small slow
   turns; at work his head's small quick turns over what his hands do (the clip's own look); and at any step his
   glance at a man of his crew coming by him (with a wheel, a piece, a tool) or at his car coming in or leaving (the
   author of 11 December 2026: life round the men at work). Each man's own (his rates, phases and sizes from his
   crew's slot and his role), a few degrees at most on each joint but the glance's neck, turned about the man's own
   axes (up, ahead, across: his hips') whatever the joints' own axes are. The whole body's sway stays off at work (a
   kneeling gun man's head swayed 2 cm into his carrier's hand). The set's [Set] Life names the joints (crew.ini: the
   hips' sway, the chest, the left and right shoulders, the neck, the head); a set without it is drawn as its clips
   say. The clips' contacts (a gun on a nut, hands on a piece) move by a centimetre at most. */
#include "crew.h"

#include "common.h"
#include "crewtrolley.h"
#include "gmt.h"
#include "scalar.h"
#include "shaders.h"
#include "third_party/cgltf.h"
#include "vec3.h"

#include <math.h>
#include <string.h>

#include "crew_internal.h"

#define LIFE_BREATH_S 3.4f       /* s: the shortest breath, */
#define LIFE_BREATH_MORE_S 1.2f  /* and up to this much longer (each man's) */
#define LIFE_CHEST_DEG 1.1f      /* deg: the chest's pitch over a breath (each man's 0.8 to 1.2 of it) */
#define LIFE_SHOULDER_DEG 1.0f   /* deg: each shoulder's rise */
#define LIFE_SWAY_DEG 0.7f       /* deg: the weight's sway over the hips (a roll ahead), */
#define LIFE_SWAY_S 7.0f         /* s: over about this long a sway */
#define LIFE_HEAD_YAW_DEG 2.2f   /* deg: the head's slow turn about up (the neck's), */
#define LIFE_HEAD_YAW_S 5.0f     /* s: over about this long a turn, */
#define LIFE_HEAD_PITCH_DEG 1.3f /* and its nod (the head's), */
#define LIFE_HEAD_PITCH_S 4.0f   /* s: over about this long a nod */
/* at work his eyes on what his hands do: his head's small quick turns over it (the clip's own look at the nut, the
   wheel, the piece or the glass), each man's own */
#define LIFE_WORK_YAW_DEG 1.6f
#define LIFE_WORK_PITCH_DEG 1.2f
#define LIFE_WORK_S 1.8f         /* s: about this long a turn */
/* his glance at a man of his crew coming by him (a wheel, a piece, a tool brought) or at his car coming in or
   leaving */
#define GLANCE_NEAR_M 1.8f       /* m: the man's hips this near his, */
/* and farther than this: nearer, he is his work's mate beside him, whose hands are by his head (turned to, his head
   went 2 to 3 cm into a carrier's hand on the wheel at its hub); his head turned the less the nearer the man is, not
   at all at GLANCE_CLOSE_M, all of it from GLANCE_CLOSE_M + GLANCE_ROOM_M */
#define GLANCE_CLOSE_M 1.0f
#define GLANCE_ROOM_M 0.6f
#define GLANCE_MOVING_MS 0.6f    /* m/s: and moving this fast at least */
#define GLANCE_CAR_M 15.0f       /* m: his car's middle this near him, */
#define GLANCE_CAR_MS 1.0f       /* m/s: moving this fast at least */
#define GLANCE_EASE_S 0.35f      /* s: his head turned to it and back over this */
#define GLANCE_HOLD_S 1.4f       /* s: a look held this long at most (the car: as long as it moves), */
#define GLANCE_REST_S 1.2f       /* then this long on his work at least before the next */
#define GLANCE_MAX_DEG 45.0f     /* deg: his neck turned that far at most from his hips' way */

/* A small integer hash of three numbers (the port's own named sequences: a man's life, his gestures' order at his work:
   crew_steps.c mend_next). */
unsigned crew_hash(unsigned a, unsigned b, unsigned c) {
    unsigned h = a * 2654435761u ^ b * 40503u ^ c * 2246822519u;
    h ^= h >> 15;
    h *= 2246822519u;
    h ^= h >> 13;
    h *= 3266489917u;
    h ^= h >> 16;
    return h;
}

/* The man's own number in [0, 1) for the key k (of his slot, his role and k). */
static float life_seed(int slot, int r, int k) {
    return (float)(crew_hash((unsigned)slot, (unsigned)(r + 1), (unsigned)(k + 7)) & 0xFFFFFFu) / 16777216.0f;
}

/* A slow wander in [-1, 1]: two sines of the man's own periods and phases (key k). */
static float life_wander(int slot, int r, int k, float t, float period) {
    float p1 = period * (0.8f + 0.4f * life_seed(slot, r, k)), p2 = p1 * 0.37f;
    float f1 = 6.2831853f * life_seed(slot, r, k + 1), f2 = 6.2831853f * life_seed(slot, r, k + 2);
    return 0.7f * sinf(6.2831853f * t / p1 + f1) + 0.3f * sinf(6.2831853f * t / p2 + f2);
}

/* Whether a step is one of a man's waits (his garage idle, his waits by the car, his look at the work done), where his
   weight sways and his head turns; at work or on his way he breathes alone (his head on his work: near another man's
   hands, a turn of it would take it into them). */
int crew_life_idle(int step) {
    static const int idle[] = {S_GARAGE, S_READY, S_STEADY, S_DONE, S_AWAIT, S_END, S_AFTER};
    int k;
    for (k = 0; k < (int)(sizeof(idle) / sizeof(idle[0])); k++) {
        if (step == idle[k]) return 1;
    }
    return 0;
}

/* Man r's life at now: his breath; idle (0 to 1: crew_life_idle, eased from one step to the next) of his sway and his
   head's slow turns, the rest of his head's quick small ones over his work; no glance (crew_life_glance). */
void crew_life_at(CrewLife *L, int slot, int r, float now, float idle) {
    float breath_s = LIFE_BREATH_S + LIFE_BREATH_MORE_S * life_seed(slot, r, 0);
    float b = 0.5f - 0.5f * cosf(6.2831853f * now / breath_s + 6.2831853f * life_seed(slot, r, 1));
    float size = 0.8f + 0.4f * life_seed(slot, r, 2);
    /* (a breath in faster than out: its rise eased) */
    b = smooth01(b);
    L->deg[LIFE_SWAY] = LIFE_SWAY_DEG * size * idle * life_wander(slot, r, 10, now, LIFE_SWAY_S);
    L->deg[LIFE_CHEST] = LIFE_CHEST_DEG * size * (b - 0.5f);
    L->deg[LIFE_SHOULDER_L] = LIFE_SHOULDER_DEG * size * b;
    L->deg[LIFE_SHOULDER_R] = -LIFE_SHOULDER_DEG * size * b;
    L->deg[LIFE_NECK] = size * (LIFE_HEAD_YAW_DEG * idle * life_wander(slot, r, 20, now, LIFE_HEAD_YAW_S) +
                                LIFE_WORK_YAW_DEG * (1.0f - idle) * life_wander(slot, r, 50, now, LIFE_WORK_S));
    L->deg[LIFE_HEAD] = size * (LIFE_HEAD_PITCH_DEG * idle * life_wander(slot, r, 30, now, LIFE_HEAD_PITCH_S) +
                                LIFE_WORK_PITCH_DEG * (1.0f - idle) * life_wander(slot, r, 60, now, LIFE_WORK_S));
    L->look_w = 0.0f;
}

/* Man m's hips posed (crew.c man_centre): his speed over the ground since the last frame. */
void crew_life_moved(Man *m, float now) {
    float dt = now - m->was_t;
    m->speed = dt > 1e-4f && dt < 0.5f ? hypotf(m->centre[0] - m->was[0], m->centre[2] - m->was[2]) / dt : 0.0f;
    v3_copy(m->was, m->centre);
    m->was_t = now;
}

/* What man r would glance at now, its place (world) in at: the nearest man of his crew coming by him, or his car
   moving near him; -2 nothing, -1 the car, else the man's role. */
static int glance_target(const Inst *in, int r, float at[3]) {
    const Man *m = &in->man[r];
    float best = GLANCE_NEAR_M;
    int o, who = -2;
    for (o = 0; o < g_set.nroles; o++) {
        const Man *q = &in->man[o];
        float d = hypotf(q->centre[0] - m->centre[0], q->centre[2] - m->centre[2]);
        if (o == r || !q->on || q->speed < GLANCE_MOVING_MS || d >= best || d < GLANCE_CLOSE_M) continue;
        best = d, who = o;
        v3_copy(at, q->centre);
    }
    if (who < 0 && in->car_ok && hypotf(in->car_v[0], in->car_v[1]) >= GLANCE_CAR_MS &&
        hypotf(in->car_p[0] - m->centre[0], in->car_p[1] - m->centre[2]) < GLANCE_CAR_M) {
        at[0] = in->car_p[0], at[1] = m->centre[1], at[2] = in->car_p[1];
        who = -1;
    }
    return who;
}

/* Man r's glance this frame (before his pose: his last frame's place and the others'): a look at one man coming by
   him or at his car moving, eased in and out, held GLANCE_HOLD_S at most (the car's while it moves), then
   GLANCE_REST_S on his work; its target into L (his data frame: his last frame's). */
void crew_life_glance(Inst *in, int r, float now, CrewLife *L) {
    Man *m = &in->man[r];
    float at[3] = {0.0f, 0.0f, 0.0f}, inv[16], dt = clampf(now - m->was_t, 0.0f, 0.1f), w;
    int who = glance_target(in, r, at);
    int held = m->glance_w > 0.0f && who == m->glance_who && (who == -1 || m->glance_held < GLANCE_HOLD_S);
    if (held || (m->glance_w <= 0.0f && who > -2 && m->glance_rest <= 0.0f)) {
        if (m->glance_w <= 0.0f) m->glance_who = who, m->glance_held = 0.0f;
        m->glance_held += dt;
        m->glance_w = minf(1.0f, m->glance_w + dt / GLANCE_EASE_S);
    } else {
        if (m->glance_w > 0.0f) m->glance_rest = GLANCE_REST_S;
        m->glance_w = maxf(0.0f, m->glance_w - dt / GLANCE_EASE_S);
        m->glance_rest -= dt;
        /* (his look comes back from where it was: the man or the car as they are now, if still there) */
        if (m->glance_w > 0.0f && who != m->glance_who) {
            if (m->glance_who >= 0) v3_copy(at, in->man[m->glance_who].centre);
            else at[0] = in->car_p[0], at[1] = m->centre[1], at[2] = in->car_p[1];
        }
    }
    if (!(m->glance_w > 0.0f)) return;
    w = smooth01(m->glance_w);
    if (m->glance_who >= 0) {
        float d = hypotf(at[0] - m->centre[0], at[2] - m->centre[2]);
        w *= clampf((d - GLANCE_CLOSE_M) / GLANCE_ROOM_M, 0.0f, 1.0f);
    }
    m_inv(inv, m->model);
    m_point(inv, at, L->look);
    L->look_w = w;
}

/* q (x y z w) turned by angle (radians) about the unit axis a, in the frame q is in: a q. */
static void quat_turn(float q[4], const float a[3], float angle) {
    float s = sinf(0.5f * angle), c = cosf(0.5f * angle), p[4] = {a[0] * s, a[1] * s, a[2] * s, c}, o[4];
    o[0] = p[3] * q[0] + p[0] * q[3] + p[1] * q[2] - p[2] * q[1];
    o[1] = p[3] * q[1] - p[0] * q[2] + p[1] * q[3] + p[2] * q[0];
    o[2] = p[3] * q[2] + p[0] * q[1] - p[1] * q[0] + p[2] * q[3];
    o[3] = p[3] * q[3] - p[0] * q[0] - p[1] * q[1] - p[2] * q[2];
    memcpy(q, o, sizeof(o));
}

/* The man's axis k (0 up, 1 ahead, 2 across: his left) in his skeleton's frame (glTF's: y up), level: his left from
   his right thigh's root to his left one's, turned as his hips are (posed before his spine), else his hips' z. */
static void life_axis(int k, float out[3]) {
    float left[3] = {1.0f, 0.0f, 0.0f};
    if (g_set.hips >= 0) {
        const float *H = g_world + g_set.hips * 16;
        float d[3] = {0.0f, 0.0f, 0.0f};
        int i;
        if (g_set.leg[0][0] >= 0 && g_set.leg[1][0] >= 0) {
            for (i = 0; i < 3; i++) d[i] = g_local[g_set.leg[0][0] * 10 + i] - g_local[g_set.leg[1][0] * 10 + i];
        } else {
            d[0] = 1.0f;
        }
        /* (d is in the hips' frame when both thighs hang from them, as the set's skeleton has it) */
        for (i = 0; i < 3; i++) left[i] = H[i] * d[0] + H[4 + i] * d[1] + H[8 + i] * d[2];
        left[1] = 0.0f;
        if (!(left[0] * left[0] + left[2] * left[2] > 1e-8f)) left[0] = 1.0f, left[2] = 0.0f;
    }
    v3_unit(left, 1e-6f);
    if (k == 0) out[0] = 0.0f, out[1] = 1.0f, out[2] = 0.0f;
    else if (k == 1) out[0] = -left[2], out[1] = 0.0f, out[2] = left[0];
    else memcpy(out, left, sizeof(left));
}

/* The neck's turn (degrees about up, his left +) that his glance asks: towards its target from his hips (posed: the
   neck's ancestors are), GLANCE_MAX_DEG at most, by its weight. */
static float glance_deg(const CrewLife *L) {
    float ahead[3], left[3], d[3], deg;
    int i;
    if (!(L->look_w > 0.0f) || g_set.hips < 0) return 0.0f;
    for (i = 0; i < 3; i++) d[i] = L->look[i] - g_world[g_set.hips * 16 + 12 + i];
    life_axis(1, ahead);
    life_axis(2, left);
    deg = atan2f(v3_dot(d, left), v3_dot(d, ahead)) * 57.29578f;
    return clampf(deg, -GLANCE_MAX_DEG, GLANCE_MAX_DEG) * L->look_w;
}

void crew_life_turn(const CrewLife *L, int node, float *local) {
    /* each joint's axis: the sway and the shoulders' rise ahead (a turn about ahead lifts his left side), the chest's
       breath and the head's nod across (about his left: a nod down), the neck's turn up */
    static const int axis[LIFE_JOINTS] = {1, 2, 1, 1, 0, 2};
    int k;
    for (k = 0; k < LIFE_JOINTS; k++) {
        float a[3], b[3], deg;
        int p;
        if (g_set.life[k] != node || node < 0) continue;
        deg = L->deg[k] + (k == LIFE_NECK ? glance_deg(L) : 0.0f);
        if (deg == 0.0f) continue;
        life_axis(axis[k], a);
        /* (into the joint's parent's frame: the turn of its local rotation that turns it so about a in the
           skeleton's) */
        p = g_set.node[node].parent;
        if (p >= 0) {
            const float *P = g_world + p * 16;
            float l0 = sqrtf(P[0] * P[0] + P[1] * P[1] + P[2] * P[2]);
            int i;
            for (i = 0; i < 3; i++) b[i] = (P[i * 4] * a[0] + P[i * 4 + 1] * a[1] + P[i * 4 + 2] * a[2]) / l0;
            v3_unit(b, 1e-6f);
        } else {
            memcpy(b, a, sizeof(b));
        }
        quat_turn(local + 3, b, deg * 0.017453293f);
    }
}

/* Each man's idles (his garage idle, his waits by the car, his look at the work done) played from his own place in
   their clips, so that two men waiting side by side never sway as one: a step's start in its loop moved by the man's
   own share of it (his slot's and his role's). A gesture, a walk or the work keeps its own start, and a man who carries
   the car's wheels his idles' (the wheel's spans in his hands are timed on them). */
void crew_life_phases(int slot, Seg segs[ROLES_MAX][SEGS], const int nseg[ROLES_MAX]) {
    int r, s;
    for (r = 0; r < g_set.nroles; r++) {
        if (g_set.role[r].ncarry) continue;
        for (s = 0; s < nseg[r]; s++) {
            Seg *g = &segs[r][s];
            if (g->off != 0.0f || g->trip || !crew_life_idle(g->step)) continue;
            g->off = life_seed(slot, r, 40 + g->step) * clip_dur(&g_set.role[r], g->step);
        }
    }
}
