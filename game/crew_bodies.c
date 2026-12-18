/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* Port tool (journal): the crew's men against one another, against what the others hold or lay down, against the
   other crews and their cars, and inside their own box (docs/PORTING.md "The GT set's men apart"). Each man is a set of
   capsules round his bones as drawn (his head, trunk, arms, hands, legs and feet: the mechanic's own measures), each
   tool he holds its boxes (its mesh's, bone by bone), each wheel off its hub its tyre's cylinder. Every frame of the
   stop: two men of a crew into each other, a tool or a wheel into a man who does not hold it, a man into another crew's
   man or car, deeper than BODY_TOUCH_M; a man, a tool or a wheel out of its box (beyond its lane-side edge, or farther
   from its car's middle than half the stalls' spacing ahead or behind). Said once a stop by pair (frames, the
   deepest, the parts, when, their steps). Nothing here changes what is drawn. */
#include "crew.h"

#include "common.h"
#include "crewtrolley.h"
#include "gmt.h"
#include "scalar.h"
#include "shaders.h"
#include "third_party/cgltf.h"
#include "vec3.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "crew_internal.h"

#define BODY_TOUCH_M 0.01f  /* m: two bodies this deep into each other are a contact the eye sees (the author's rule) */
#define BOX_LANE_M 1.4f     /* m: the box's lane-side edge beyond the car's far side (the port's measure: a man kneeling
                               at the far wheels and the wheel he changes; never past the fast lane's edge) */
#define PLANT_UP_M 0.03f   /* m: a foot's ball this low over his ground is down on it (feet_slide) */
#define PLANT_GAP_S 0.1f   /* s: a man not measured for this long comes down afresh (feet_slide) */
#define BOX_SAMPLES 7       /* points along a capsule measured against a box or a wheel */
#define PIECE_R_M 0.05f     /* m: a piece's skin round the points it is measured at (piece_points) */

const char *const k_body_bones[BODY_BONES] = {
    "pelvis", "spine_02", "spine_03", "head", "upperarm_l", "upperarm_r", "lowerarm_l", "lowerarm_r", "hand_l",
    "hand_r", "middle_01_l", "middle_01_r", "thigh_l", "thigh_r", "calf_l", "calf_r", "foot_l", "foot_r", "ball_l",
    "ball_r"};

/* A man's parts, their names (the journal) and their radii at each end (m): the GT mechanic's skin and overalls
   measured round each bone's axis (tools/pitcrew/anatomy.py, the median of the bone's own vertices near each end; the
   trunk's half width and depth from its 5th to its 95th percentile, as two capsules side by side). */
enum {
    BP_HEAD, BP_LOW_L, BP_LOW_R, BP_HIGH_L, BP_HIGH_R, BP_UPPERARM_L, BP_UPPERARM_R, BP_FOREARM_L, BP_FOREARM_R,
    BP_HAND_L, BP_HAND_R, BP_THIGH_L, BP_THIGH_R, BP_SHIN_L, BP_SHIN_R, BP_FOOT_L, BP_FOOT_R, BP_TOES_L, BP_TOES_R
};
static const char *const k_part[BODY_PARTS] = {
    "head", "hips", "hips", "chest", "chest", "upper arm l", "upper arm r", "forearm l", "forearm r", "hand l",
    "hand r", "thigh l", "thigh r", "shin l", "shin r", "foot l", "foot r", "toes l", "toes r"};
#define HEAD_R 0.106f        /* the helmet round its middle */
#define HEAD_UP 0.05f        /* its middle above the head's bone, along the neck */
#define LOW_HALF_W 0.128f    /* the hips' and belly's half width and half depth */
#define LOW_HALF_D 0.117f
#define LOW_AHEAD 0.025f     /* their middle ahead of the spine's line */
#define HIGH_HALF_W 0.166f   /* the chest's */
#define HIGH_HALF_D 0.118f
#define HIGH_AHEAD 0.05f
#define HIGH_UP 0.24f        /* the chest's axis up from its bone to the shoulders' height */
#define TOES_M 0.08f         /* the shoe's toes ahead of its ball */
static const float k_limb_r[][2] = {
    {0.063f, 0.053f}, {0.050f, 0.027f}, {0.034f, 0.033f}, {0.075f, 0.089f}, {0.092f, 0.061f}, {0.061f, 0.061f},
    {0.040f, 0.040f}};

/* ---- shapes ---- */

/* The closest points of segments p0p1 and q0q1: their parameters along each (0..1). */
static void segments_closest(const float p0[3], const float p1[3], const float q0[3], const float q1[3], float *s,
                             float *t) {
    float d1[3], d2[3], r[3], a, e, f, c, b, den;
    v3_sub(d1, p1, p0);
    v3_sub(d2, q1, q0);
    v3_sub(r, p0, q0);
    a = v3_dot(d1, d1), e = v3_dot(d2, d2), f = v3_dot(d2, r);
    if (a < 1e-9f && e < 1e-9f) {
        *s = *t = 0.0f;
        return;
    }
    if (a < 1e-9f) {
        *s = 0.0f, *t = clampf(f / e, 0.0f, 1.0f);
        return;
    }
    c = v3_dot(d1, r);
    if (e < 1e-9f) {
        *t = 0.0f, *s = clampf(-c / a, 0.0f, 1.0f);
        return;
    }
    b = v3_dot(d1, d2);
    den = a * e - b * b;
    *s = den > 1e-9f ? clampf((b * f - c * e) / den, 0.0f, 1.0f) : 0.0f;
    *t = (b * *s + f) / e;
    if (*t < 0.0f) *t = 0.0f, *s = clampf(-c / a, 0.0f, 1.0f);
    else if (*t > 1.0f) *t = 1.0f, *s = clampf((b - c) / a, 0.0f, 1.0f);
}

/* How deep two capsules are into each other (> 0: into). */
static float capsules_depth(const Capsule *p, const Capsule *q) {
    float s, t, a[3], b[3];
    segments_closest(p->a, p->b, q->a, q->b, &s, &t);
    v3_lerp(a, p->a, p->b, s);
    v3_lerp(b, q->a, q->b, t);
    return p->ra + (p->rb - p->ra) * s + q->ra + (q->rb - q->ra) * t - v3_dist(a, b);
}

/* A point's distance from a box (m: its frame, column-major, and its half sizes; < 0 inside, how deep). */
static float box_distance(const float m[16], const float half[3], const float w[3]) {
    float d[3], out = 0.0f, in = -1e9f;
    int k;
    for (k = 0; k < 3; k++) {
        float l = (w[0] - m[12]) * m[k * 4] + (w[1] - m[13]) * m[k * 4 + 1] + (w[2] - m[14]) * m[k * 4 + 2];
        d[k] = fabsf(l) - half[k];
        if (d[k] > 0.0f) out += d[k] * d[k];
        in = maxf(in, d[k]);
    }
    return out > 0.0f ? sqrtf(out) : in;
}

/* A point's distance from a wheel's tyre (its centre and unit axle, radius, half width; < 0 inside). */
static float wheel_distance(const float c[3], const float axle[3], float r, float hw, const float w[3]) {
    float q[3], along, across;
    v3_sub(q, w, c);
    along = v3_dot(q, axle);
    across = sqrtf(maxf(0.0f, v3_dot(q, q) - along * along));
    along = fabsf(along) - hw;
    across -= r;
    if (along > 0.0f && across > 0.0f) return sqrtf(along * along + across * across);
    return maxf(along, across);
}

/* How deep a capsule goes into a shape measured by its distance function at points along it. */
typedef float (*ShapeDist)(const void *shape, const float w[3]);
static float capsule_into(const Capsule *p, ShapeDist dist, const void *shape) {
    float best = -1e9f, w[3];
    int k;
    for (k = 0; k < BOX_SAMPLES; k++) {
        float u = (float)k / (BOX_SAMPLES - 1);
        v3_lerp(w, p->a, p->b, u);
        best = maxf(best, p->ra + (p->rb - p->ra) * u - dist(shape, w));
    }
    return best;
}

typedef struct BoxShape {
    float m[16], half[3];
} BoxShape;
static float box_shape_distance(const void *s, const float w[3]) {
    const BoxShape *b = s;
    return box_distance(b->m, b->half, w);
}
typedef struct WheelShape {
    float c[3], axle[3], r, hw;
} WheelShape;
static float wheel_shape_distance(const void *s, const float w[3]) {
    const WheelShape *h = s;
    return wheel_distance(h->c, h->axle, h->r, h->hw, w);
}

/* ---- a man's parts ---- */

/* A bone's place as drawn (the man's model on this frame's bones, g_world). */
static void bone_at(const Man *m, int bb, float out[3]) {
    v3_point(out, m->model, g_world + g_set.body_bone[bb] * 16 + 12);
}

static void capsule_set(Capsule *c, const float a[3], const float b[3], float ra, float rb) {
    v3_copy(c->a, a);
    v3_copy(c->b, b);
    c->ra = ra;
    c->rb = rb;
}

/* The trunk's two capsules side by side from a to b along the spine (side: his left, level with it), their middle
   ahead of the spine's line. */
static void trunk_pair(Capsule *c, const float a[3], const float b[3], const float side[3], float half_w, float half_d,
                       float ahead) {
    float u[3], l[3], f[3], o[3], pa[3], pb[3];
    int k;
    v3_sub(u, b, a);
    v3_unit(u, 1e-6f);
    v3_mad(l, side, u, -v3_dot(side, u));
    v3_unit(l, 1e-6f);
    v3_cross(f, l, u);
    for (k = 0; k < 2; k++) {
        v3_scale(o, l, (k ? -1.0f : 1.0f) * (half_w - half_d));
        v3_mad(o, o, f, ahead);
        v3_add(pa, a, o);
        v3_add(pb, b, o);
        capsule_set(&c[k], pa, pb, half_d, half_d);
    }
}

/* Man m's parts this frame from his bones (g_world just posed). */
static void man_parts(Man *m) {
    float p[BODY_BONES][3], side[3], up[3], top[3], tip[3], d[3];
    int k, s;
    for (k = 0; k < BODY_BONES; k++) bone_at(m, k, p[k]);
    v3_sub(up, p[BB_HEAD], p[BB_SPINE3]);
    v3_unit(up, 1e-6f);
    v3_mad(top, p[BB_HEAD], up, HEAD_UP);
    capsule_set(&m->part[BP_HEAD], top, top, HEAD_R, HEAD_R);
    v3_sub(side, p[BB_THIGH_L], p[BB_THIGH_R]);
    trunk_pair(&m->part[BP_LOW_L], p[BB_PELVIS], p[BB_SPINE2], side, LOW_HALF_W, LOW_HALF_D, LOW_AHEAD);
    v3_sub(side, p[BB_UPPERARM_L], p[BB_UPPERARM_R]);
    v3_sub(d, p[BB_SPINE3], p[BB_SPINE2]);
    v3_unit(d, 1e-6f);
    v3_mad(top, p[BB_SPINE3], d, HIGH_UP);
    trunk_pair(&m->part[BP_HIGH_L], p[BB_SPINE2], top, side, HIGH_HALF_W, HIGH_HALF_D, HIGH_AHEAD);
    for (s = 0; s < 2; s++) {
        capsule_set(&m->part[BP_UPPERARM_L + s], p[BB_UPPERARM_L + s], p[BB_LOWERARM_L + s], k_limb_r[0][0],
                    k_limb_r[0][1]);
        capsule_set(&m->part[BP_FOREARM_L + s], p[BB_LOWERARM_L + s], p[BB_HAND_L + s], k_limb_r[1][0], k_limb_r[1][1]);
        capsule_set(&m->part[BP_HAND_L + s], p[BB_HAND_L + s], p[BB_FINGERS_L + s], k_limb_r[2][0], k_limb_r[2][1]);
        capsule_set(&m->part[BP_THIGH_L + s], p[BB_THIGH_L + s], p[BB_CALF_L + s], k_limb_r[3][0], k_limb_r[3][1]);
        capsule_set(&m->part[BP_SHIN_L + s], p[BB_CALF_L + s], p[BB_FOOT_L + s], k_limb_r[4][0], k_limb_r[4][1]);
        capsule_set(&m->part[BP_FOOT_L + s], p[BB_FOOT_L + s], p[BB_BALL_L + s], k_limb_r[5][0], k_limb_r[5][1]);
        v3_sub(d, p[BB_BALL_L + s], p[BB_FOOT_L + s]);
        v3_unit(d, 1e-6f);
        v3_mad(tip, p[BB_BALL_L + s], d, TOES_M);
        capsule_set(&m->part[BP_TOES_L + s], p[BB_BALL_L + s], tip, k_limb_r[6][0], k_limb_r[6][1]);
    }
    v3_copy(m->part_mid, p[BB_PELVIS]);
    m->part_r = 0.0f;
    for (k = 0; k < BODY_PARTS; k++) {
        m->part_r = maxf(m->part_r, v3_dist(m->part[k].a, m->part_mid) + m->part[k].ra);
        m->part_r = maxf(m->part_r, v3_dist(m->part[k].b, m->part_mid) + m->part[k].rb);
    }
}

/* A capsule's round bound: its middle and radius. */
static float capsule_bound(const Capsule *c, float mid[3]) {
    v3_lerp(mid, c->a, c->b, 0.5f);
    return 0.5f * v3_dist(c->a, c->b) + maxf(c->ra, c->rb);
}

/* The boxes of man r's tools as drawn (their bones on g_world): appended to the frame's list. */
static void man_tools(Inst *in, int r, const Man *m) {
    int k;
    for (k = 0; k < g_set.ntools; k++) {
        const ToolBox *t = &g_set.tools[k];
        BodyTool *o;
        float bone[16], local[16], mid[3];
        if (t->role != r || (t->prop && !m->props_on)) continue;
        if (!LIST_ROOM(in->tool_now, in->tool_cap, in->ntool_now + 1)) return;
        o = &in->tool_now[in->ntool_now++];
        o->box = k;
        o->role = r;
        m_mul(bone, m->model, g_world + t->node * 16);
        /* the box's middle in its bone's frame, its axes the bone's */
        v3_lerp(mid, t->lo, t->hi, 0.5f);
        memset(local, 0, sizeof(local));
        local[0] = local[5] = local[10] = local[15] = 1.0f;
        v3_copy(local + 12, mid);
        m_mul(o->m, bone, local);
        for (int i = 0; i < 3; i++) o->half[i] = 0.5f * (t->hi[i] - t->lo[i]) * v3_len(bone + i * 4);
        for (int i = 0; i < 3; i++) v3_unit(o->m + i * 4, 1e-9f);
    }
}

void bodies_man(Inst *in, int r, Man *m) {
    if (g_set.body_bone[0] < 0 || !g_set.body_ok) return;
    man_parts(m);
    man_tools(in, r, m);
    m->parts_on = 1;
}

float bodies_line_into(const Man *m, const float a[3], const float b[3], float r, int hand) {
    Capsule q;
    float most = -1e9f;
    int i;
    if (!m->parts_on) return most;
    v3_copy(q.a, a);
    v3_copy(q.b, b);
    q.ra = q.rb = r;
    for (i = 0; i < BODY_PARTS; i++) {
        if (hand >= 0 && (i == BP_FOREARM_L + hand || i == BP_HAND_L + hand)) continue;
        most = maxf(most, capsules_depth(&m->part[i], &q));
    }
    return most;
}

/* ---- the tallies ---- */

static void body_hit(BodyHit *h, float depth, float t, int pa, int pb, int sa, int sb) {
    h->n++;
    if (depth <= h->depth) return;
    h->depth = depth, h->t = t;
    h->pa = (short)pa, h->pb = (short)pb, h->sa = (short)sa, h->sb = (short)sb;
}

/* Where a hit's two things were (their middles a and b, the set's frame) when it was the deepest: this frame's. */
static void hit_place(const Inst *in, BodyHit *h, float now, const float a[3], const float b[3]) {
    float pa[3], pb[3];
    if (h->t != now) return;
    crew_world_to_set(in, a, pa);
    crew_world_to_set(in, b, pb);
    h->at_cm[0] = (short)lrintf(pa[0] * 100.0f), h->at_cm[1] = (short)lrintf(pa[2] * 100.0f);
    h->at_cm[2] = (short)lrintf(pb[0] * 100.0f), h->at_cm[3] = (short)lrintf(pb[2] * 100.0f);
}

/* The deepest of man a's parts into man b's (their part indices): -1e9 when their bounds are apart. */
static float men_depth(const Man *a, const Man *b, int *pa, int *pb) {
    float best = -1e9f, ca[BODY_PARTS][3], cb[BODY_PARTS][3], ra[BODY_PARTS], rb[BODY_PARTS];
    int i, k;
    if (v3_dist(a->part_mid, b->part_mid) > a->part_r + b->part_r) return best;
    for (i = 0; i < BODY_PARTS; i++) {
        ra[i] = capsule_bound(&a->part[i], ca[i]);
        rb[i] = capsule_bound(&b->part[i], cb[i]);
    }
    for (i = 0; i < BODY_PARTS; i++) {
        if (v3_dist(ca[i], b->part_mid) > ra[i] + b->part_r) continue;
        for (k = 0; k < BODY_PARTS; k++) {
            float d;
            if (v3_dist(ca[i], cb[k]) > ra[i] + rb[k]) continue;
            d = capsules_depth(&a->part[i], &b->part[k]);
            if (d > best) best = d, *pa = i, *pb = k;
        }
    }
    return best;
}

/* The deepest of man m's parts into a shape. */
static float man_into(const Man *m, ShapeDist dist, const void *shape, const float mid[3], float reach, int *pa) {
    float best = -1e9f, c[3];
    int i;
    if (v3_dist(m->part_mid, mid) > m->part_r + reach) return best;
    for (i = 0; i < BODY_PARTS; i++) {
        float d, r = capsule_bound(&m->part[i], c);
        if (v3_dist(c, mid) > r + reach) continue;
        d = capsule_into(&m->part[i], dist, shape);
        if (d > best) best = d, *pa = i;
    }
    return best;
}

/* A wheel off its hub this frame as a shape (0: none drawn). */
static int wheel_shape(const Inst *in, int o, WheelShape *w) {
    int aw = in->mirror ? ((o & 3) ^ 1) : (o & 3);
    if (in->ostate[o] != 1) return 0;
    v3_copy(w->c, in->oplace[o] + 12);
    v3_copy(w->axle, in->oplace[o]);
    v3_unit(w->axle, 1e-9f);
    w->r = in->v.tyre_r[aw] > 0.0f ? in->v.tyre_r[aw] : g_set.has_tyre ? g_set.tyre[0] : 0.3f;
    w->hw = in->v.tyre_hw[aw] > 0.0f ? in->v.tyre_hw[aw] : g_set.has_tyre ? g_set.tyre[1] : 0.15f;
    return 1;
}

/* The man's step now (-1 none). */
static int man_step(Seg segs[][SEGS], const int *nseg, int r, float now) {
    return step_now(segs[r], nseg[r], now);
}

/* Within the crew: each two men, each tool and each wheel against the men who do not hold it. */
static void crew_contacts(Inst *in, Seg segs[][SEGS], const int *nseg) {
    BodyChecks *c = &in->chk.body;
    float now = in->v.now;
    int a, b, o, k, pa, pb;
    for (a = 0; a < g_set.nroles; a++) {
        const Man *ma = &in->man[a];
        if (!ma->on || !ma->parts_on) continue;
        for (b = a + 1; b < g_set.nroles; b++) {
            const Man *mb = &in->man[b];
            float d;
            if (!mb->on || !mb->parts_on) continue;
            d = men_depth(ma, mb, &pa, &pb);
            if (d <= BODY_TOUCH_M) continue;
            body_hit(&c->men[a][b], d, now, pa, pb, man_step(segs, nseg, a, now), man_step(segs, nseg, b, now));
            hit_place(in, &c->men[a][b], now, ma->centre, mb->centre);
        }
        for (o = 0; o < OBJS; o++) {
            WheelShape w;
            float d;
            if (!wheel_shape(in, o, &w) || in->ohold[o] == a) continue;
            d = man_into(ma, wheel_shape_distance, &w, w.c, hypotf(w.r, w.hw), &pa);
            if (d <= BODY_TOUCH_M) continue;
            body_hit(&c->wheel[o][a], d, now, pa, in->ohold[o], man_step(segs, nseg, a, now), -1);
            hit_place(in, &c->wheel[o][a], now, w.c, ma->centre);
        }
        for (k = 0; k < in->ntool_now; k++) {
            const BodyTool *t = &in->tool_now[k];
            BoxShape s;
            float d;
            if (t->role == a) continue;
            memcpy(s.m, t->m, sizeof(s.m));
            v3_copy(s.half, t->half);
            d = man_into(ma, box_shape_distance, &s, t->m + 12, v3_len(s.half), &pa);
            if (d <= BODY_TOUCH_M) continue;
            body_hit(&c->tool[t->role][a], d, now, pa, t->box, man_step(segs, nseg, a, now), -1);
            hit_place(in, &c->tool[t->role][a], now, t->m + 12, ma->centre);
        }
    }
}

/* A car's model's box (lo, hi) placed by m as a shape, and its middle. */
static void box_of(const float m[16], const float lo[3], const float hi[3], BoxShape *car, float mid[3]) {
    float size[3], c3[3];
    v3_lerp(c3, lo, hi, 0.5f);
    v3_sub(size, hi, lo);
    v3_scale(car->half, size, 0.5f);
    memcpy(car->m, m, sizeof(car->m));
    v3_point(mid, m, c3);
    v3_copy(car->m + 12, mid);
}

/* A crew's car's box as drawn (0: unknown). */
static int car_shape(const Inst *o, BoxShape *car, float mid[3]) {
    if (!o->v.box_ok) return 0;
    box_of(o->v.car_m, o->v.box_lo, o->v.box_hi, car, mid);
    return 1;
}

/* The set's frame of the instance as an affine map of the world (crew_world_to_set, once a frame): its origin's place
   and each world axis's image. */
typedef struct SetMap {
    float o[3], ax[3][3];
} SetMap;
static void set_map(const Inst *in, SetMap *m) {
    float zero[3] = {0.0f, 0.0f, 0.0f}, e[3];
    int k;
    crew_world_to_set(in, zero, m->o);
    for (k = 0; k < 3; k++) {
        v3_set(e, k == 0, k == 1, k == 2);
        crew_world_to_set(in, e, m->ax[k]);
        v3_sub(m->ax[k], m->ax[k], m->o);
    }
}
static void to_set(const SetMap *m, const float w[3], float q[3]) {
    int k;
    v3_copy(q, m->o);
    for (k = 0; k < 3; k++) v3_mad(q, q, m->ax[k], w[k]);
}

/* Another crew's wheels off their hubs (o's: a mate's, or the crew it completes) into this crew's men: the wheel a set
   of Mods/PitCrew lays down before the car comes in is in the lent men's way as much as in its own men's. */
static void other_wheels(Inst *in, const Inst *o, Seg segs[][SEGS], const int *nseg) {
    BodyChecks *c = &in->chk.body;
    float now = in->v.now;
    int a, k, pa;
    for (k = 0; k < OBJS; k++) {
        WheelShape w;
        if (!wheel_shape(o, k, &w)) continue;
        for (a = 0; a < g_set.nroles; a++) {
            const Man *ma = &in->man[a];
            BodyHit *h = &c->other_wheel_by[a];
            float d;
            if (!ma->on || !ma->parts_on) continue;
            d = man_into(ma, wheel_shape_distance, &w, w.c, hypotf(w.r, w.hw), &pa);
            if (d <= BODY_TOUCH_M) continue;
            body_hit(h, d, now, pa, k, man_step(segs, nseg, a, now), o->ohold[k]);
            if (h->t != now || h->depth != d) continue;
            c->other_wheel_set[a] = (short)o->set;
            hit_place(in, h, now, w.c, ma->centre);
        }
    }
}

/* Against the other crews: each man of this one into a man of another, or into another crew's car (its box as
   drawn); a mate's men (crew.c crew_set: the pack's men completing a set of Mods/PitCrew) are another crew of the same
   car, their car this crew's own. */
static void other_contacts(Inst *in, Seg segs[][SEGS], const int *nseg) {
    BodyChecks *c = &in->chk.body;
    float now = in->v.now;
    int i, a, b, pa, pb;
    for (i = 0; i < 2 * g_ninst; i++) {
        const Inst *o = inst_at(i / 2, i % 2);
        BoxShape car;
        float mid[3];
        int has_car;
        if (!o || o == in || !o->live || !o->posed) continue;
        has_car = inst_car(o) != inst_car(in) && car_shape(o, &car, mid);
        for (a = 0; a < g_set.nroles; a++) {
            const Man *ma = &in->man[a];
            if (!ma->on || !ma->parts_on) continue;
            if (has_car) {
                float d = man_into(ma, box_shape_distance, &car, mid, v3_len(car.half), &pa);
                if (d > BODY_TOUCH_M && d > c->other_car.depth) {
                    SetMap map;
                    float q[3];
                    set_map(in, &map);
                    to_set(&map, mid, q);
                    c->other_car_at[0] = q[0];
                    c->other_car_at[1] = q[2];
                }
                if (d > BODY_TOUCH_M) body_hit(&c->other_car, d, now, pa, i / 2, man_step(segs, nseg, a, now), a);
            }
            for (b = 0; b < ROLES_MAX; b++) {
                const Man *mb = &o->man[b];
                float d;
                if (!mb->on || !mb->parts_on) continue;
                d = men_depth(ma, mb, &pa, &pb);
                if (d <= BODY_TOUCH_M) continue;
                body_hit(&c->other_men, d, now, pa, pb, a, b);
                body_hit(&c->other_by[a], d, now, pa, pb, man_step(segs, nseg, a, now), b);
                if (c->other_by[a].t != now || c->other_by[a].depth != d) continue;
                c->other_set[a] = (short)o->set;
                hit_place(in, &c->other_by[a], now, ma->centre, mb->centre);
            }
        }
        other_wheels(in, o, segs, nseg);
    }
}

/* A piece off the car as drawn (JobStop.piece i) at points across and along it in the world (its front, middle and
   back; across the car's middle: at its middle and towards each side of the car's body, its whole width): their count
   (0: not one of the car's pieces measured, CrewView.piece). */
static int piece_points(const Inst *in, int i, float out[9][3]) {
    const CrewPiece *p = &in->job.piece[i];
    const CrewView *v = &in->v;
    float hw, q[3];
    int k, a, b, j, n = 0;
    for (k = 0; k < v->npiece && v->piece[k].bit != p->bit; k++) {}
    if (k >= v->npiece) return 0;
    hw = v->piece[k].side || !v->box_ok ? 0.0f : 0.4f * (v->box_hi[0] - v->box_lo[0]);
    for (a = -1; a <= 1; a++) {
        for (b = 0; b < 3; b++) {
            q[0] = v->front_mid[0] + v->piece[k].mid[0] + (float)a * hw;
            q[1] = v->front_mid[1] + v->piece[k].mid[1];
            q[2] = v->front_mid[2] + (b == 0 ? v->piece[k].lo_z : b == 1 ? v->piece[k].mid[2] : v->piece[k].hi_z);
            for (j = 0; j < 3; j++)
                out[n][j] = p->pos[j] + p->rot[j] * q[0] + p->rot[3 + j] * q[1] + p->rot[6 + j] * q[2];
            n++;
        }
    }
    return n;
}

/* How deep a tool's box goes into a shape at its corners and middle (> 0 into it). */
static float tool_into(const BodyTool *t, const BoxShape *car) {
    float best = -1e9f, w[3];
    int c, k;
    for (c = 0; c < 9; c++) {
        v3_copy(w, t->m + 12);
        for (k = 0; c < 8 && k < 3; k++) v3_mad(w, w, t->m + k * 4, ((c >> k) & 1) ? t->half[k] : -t->half[k]);
        best = maxf(best, -box_shape_distance(car, w));
    }
    return best;
}

/* Against the cars standing by without a crew at work round them (CrewView.other: the safety car parked, a car whose
   crew is not out): each man's body, his tools as drawn and the pieces off the car into one of them (the author's rule:
   a man never touches another car than his own, nor does what he carries pass over it). */
/* Where a hit's car was (its span across and along this set: Body.by_span) when the hit was the deepest: this
   frame's. */
static void hit_span(BodyHit *h, float now, const float span[4]) {
    int i;
    if (h->t != now) return;
    for (i = 0; i < 4; i++) h->at_cm[i] = (short)lrintf(maxf(-32000.0f, minf(32000.0f, span[i] * 100.0f)));
}

static void standing_contacts(Inst *in, Seg segs[][SEGS], const int *nseg) {
    BodyChecks *c = &in->chk.body;
    float now = in->v.now, pts[9][3], q[3];
    int k, a, i, p, pa, n;
    SetMap map;
    set_map(in, &map);
    c->by_n = in->v.nother;
    for (k = 0; k < in->v.nother; k++) {
        BoxShape car;
        float mid[3], reach, *span = c->by_span[k];
        box_of(in->v.other_m[k], in->v.other_lo[k], in->v.other_hi[k], &car, mid);
        reach = v3_len(car.half);
        span[0] = span[2] = 1e9f;
        span[1] = span[3] = -1e9f;
        for (i = 0; i < 8; i++) {
            float w[3];
            v3_copy(w, mid);
            for (p = 0; p < 3; p++) v3_mad(w, w, car.m + p * 4, ((i >> p) & 1) ? car.half[p] : -car.half[p]);
            to_set(&map, w, q);
            span[0] = minf(span[0], q[0]), span[1] = maxf(span[1], q[0]);
            span[2] = minf(span[2], q[2]), span[3] = maxf(span[3], q[2]);
            if (!(i & 2)) {
                /* (the bottom's corners: its up axis the second) */
                c->by_corner[k][(i & 1) * 2 + (i >> 2) * 4] = q[0];
                c->by_corner[k][(i & 1) * 2 + (i >> 2) * 4 + 1] = q[2];
            }
        }
        for (a = 0; a < g_set.nroles; a++) {
            const Man *ma = &in->man[a];
            float d;
            if (!ma->on || !ma->parts_on) continue;
            d = man_into(ma, box_shape_distance, &car, mid, reach, &pa);
            if (d > BODY_TOUCH_M) {
                body_hit(&c->by_car[a], d, now, pa, k, man_step(segs, nseg, a, now), -1);
                hit_span(&c->by_car[a], now, span);
            }
        }
        for (i = 0; i < in->ntool_now; i++) {
            const BodyTool *t = &in->tool_now[i];
            float d = tool_into(t, &car);
            if (d > BODY_TOUCH_M) {
                body_hit(&c->by_car[t->role], d, now, BODY_PARTS + t->box, k, man_step(segs, nseg, t->role, now), -1);
                hit_span(&c->by_car[t->role], now, span);
            }
        }
        for (i = 0; i < in->job.npiece; i++) {
            float d = -1e9f;
            if ((in->job.on_car >> i) & 1u) continue;
            n = piece_points(in, i, pts);
            for (p = 0; p < n; p++) d = maxf(d, PIECE_R_M - box_shape_distance(&car, pts[p]));
            if (d > BODY_TOUCH_M) {
                body_hit(&c->by_piece, d, now, in->job.piece[i].bit, k, -1, -1);
                hit_span(&c->by_piece, now, span);
            }
        }
    }
}

/* The ground a car covers on its last metres into its stall (its box's footprint, in this crew's set frame): the
   places a man waiting for his car must keep out of (the AI's angled way in too). k 0: his own car (its last way in
   within SWEEP_OWN_M of the stall, started again each time it comes from farther), 1: a neighbour's within SWEEP_NB_M
   of its own stall and short of its mark, never one leaving forwards), 2: his own car leaving, from its release until
   SWEEP_OWN_M from the stall (the places his men keep out of then). */
#define SWEEP_OWN_M 12.0f
#define SWEEP_NB_M 8.0f
static float car_from_stall(const Inst *o, const BoxShape *car, float *along) {
    SetMap map;
    float q[3];
    set_map(o, &map);
    to_set(&map, car->m + 12, q);
    if (along) *along = q[2];
    return hypotf(q[0], q[2]);
}

static void car_sweep(Inst *in, const BoxShape *car, int k) {
    BodyChecks *c = &in->chk.body;
    SetMap map;
    float q[3];
    int i, j, b;
    set_map(in, &map);
    for (i = -4; i <= 4; i++) {
        for (j = -10; j <= 10; j++) {
            float l[3] = {car->half[0] * (float)i / 4.0f, 0.0f, car->half[2] * (float)j / 10.0f}, w[3];
            v3_point(w, car->m, l);
            to_set(&map, w, q);
            b = (int)floorf((q[2] - SWEEP_FROM_M) / SWEEP_STEP_M);
            if (b < 0 || b >= SWEEP_BINS || fabsf(q[0]) > SWEEP_OWN_M) continue;
            c->sweep[k][b][0] = c->sweep_n[k][b] ? minf(c->sweep[k][b][0], q[0]) : q[0];
            c->sweep[k][b][1] = c->sweep_n[k][b]++ ? maxf(c->sweep[k][b][1], q[0]) : q[0];
        }
    }
}

/* The neighbours' cars coming in to their own stalls, over this crew's ground. */
static void neighbour_sweeps(Inst *in) {
    int i;
    for (i = 0; i < g_ninst; i++) {
        const Inst *o = inst_at(i, 0);
        BoxShape car;
        float mid[3], along;
        if (!o || inst_car(o) == inst_car(in) || !o->live || o->v.started || !car_shape(o, &car, mid)) continue;
        if (car_from_stall(o, &car, &along) <= SWEEP_NB_M && along < 0.0f) car_sweep(in, &car, 1);
    }
}

/* Its own car as it comes in (before the service) and as it leaves (after the release): no man nor wheel in its way. */
static void own_car_contacts(Inst *in, Seg segs[][SEGS], const int *nseg) {
    BodyChecks *c = &in->chk.body;
    const CrewView *v = &in->v;
    BoxShape car;
    float mid[3], now = v->now;
    int a, o, pa, coming = !v->started;
    if ((v->started && now < v->release) || !car_shape(in, &car, mid)) return;
    if (coming && car_from_stall(in, &car, NULL) > SWEEP_OWN_M) memset(c->sweep_n[0], 0, sizeof(c->sweep_n[0]));
    else if (coming) car_sweep(in, &car, 0);
    else if (car_from_stall(in, &car, NULL) <= SWEEP_OWN_M) car_sweep(in, &car, 2);
    neighbour_sweeps(in);
    for (a = 0; a < g_set.nroles; a++) {
        const Man *m = &in->man[a];
        float d;
        if (!m->on || !m->parts_on) continue;
        d = man_into(m, box_shape_distance, &car, mid, v3_len(car.half), &pa);
        if (d > BODY_TOUCH_M)
            body_hit(coming ? &c->car_in[a] : &c->car_out[a], d, now, pa, 0, man_step(segs, nseg, a, now), -1);
    }
    for (o = 0; o < OBJS; o++) {
        WheelShape w;
        float d = -1e9f, p[3];
        int k;
        if (!wheel_shape(in, o, &w)) continue;
        for (k = -1; k <= 1; k++) {
            /* its centre and its tread's ends along the ground across its axle */
            float across[3] = {-w.axle[2], 0.0f, w.axle[0]};
            v3_unit(across, 1e-9f);
            v3_mad(p, w.c, across, (float)k * w.r);
            d = maxf(d, (k ? 0.0f : w.r) - box_distance(car.m, car.half, p));
        }
        if (d > BODY_TOUCH_M) body_hit(coming ? &c->car_in[ROLES_MAX] : &c->car_out[ROLES_MAX], d, now, o, 0, -1, -1);
    }
}

/* How far a point of the set's frame is out of the box (> 0 out): beyond its lane-side edge, or past half-way to the
   next stall ahead or behind (lim: the edge across, the box's ends along). */
static float beyond_box_edge(const float q[3], float r, const float lim[3], int *side) {
    float out = q[0] + r - lim[0], d;
    *side = 0;
    d = q[2] + r - lim[1];
    if (d > out) out = d, *side = 1;
    d = lim[2] - (q[2] - r);
    if (d > out) out = d, *side = 2;
    return out;
}

/* The box's limits in the set's frame: its lane-side edge across, its ends ahead and behind (none: far away). The
   cars of a row stop the same way on their marks (their point R there): the box reaches half the way to the next car's
   middle on each side, from the middle of this car parked on its mark (the model's z backwards: the set's forwards).
   car_ends: the car's front and back there. 0 without the car's measures. */
int crew_box_limits(const Inst *in, float lim[3], float car_ends[2]) {
    const CrewView *v = &in->v;
    float origin = 0.0f, mid, hw;
    int w;
    if (!v->box_ok || !v->hubw_ok) return 0;
    hw = 0.5f * (v->box_hi[0] - v->box_lo[0]);
    lim[0] = hw + BOX_LANE_M;
    if (v->lane_ok) lim[0] = minf(lim[0], v->lane_edge);
    /* the model's origin along the set's z with the car parked on its mark: each drawn wheel's centre in the model
       (its frame in the world against the car's) where the crew has that wheel's hub in the set (the model's z
       backwards: the set's forwards) */
    for (w = 0; w < 4; w++) {
        float d[3];
        v3_sub(d, v->hubw[w] + 12, v->car_m + 12);
        origin += 0.25f * (v3_dot(d, v->car_m + 8) - v->wheel[w][2]);
    }
    mid = origin - 0.5f * (v->box_lo[2] + v->box_hi[2]);
    lim[1] = v->box_ahead > 0.0f ? mid + v->box_ahead : 1e9f;
    lim[2] = v->box_behind > 0.0f ? mid - v->box_behind : -1e9f;
    car_ends[0] = mid + 0.5f * (v->box_hi[2] - v->box_lo[2]);
    car_ends[1] = mid - 0.5f * (v->box_hi[2] - v->box_lo[2]);
    return 1;
}

/* The cars standing by ahead of this crew's car (CrewView.other: a car whose box lies wholly ahead of this car's
   front, front, and reaches across within the box's lane-side edge lim0): each one's box's 8 corners on the ground
   of the set (x, z); their count. */
int crew_others_ahead(const Inst *in, float front, float lim0, float pts[CREW_OTHERS][8][2]) {
    int k, i, p, n = 0;
    SetMap map;
    set_map(in, &map);
    for (k = 0; k < in->v.nother && k < CREW_OTHERS; k++) {
        BoxShape car;
        float mid[3], q[3], zmin = 1e9f, xmin = 1e9f;
        box_of(in->v.other_m[k], in->v.other_lo[k], in->v.other_hi[k], &car, mid);
        for (i = 0; i < 8; i++) {
            float w[3];
            v3_copy(w, mid);
            for (p = 0; p < 3; p++) v3_mad(w, w, car.m + p * 4, ((i >> p) & 1) ? car.half[p] : -car.half[p]);
            to_set(&map, w, q);
            pts[n][i][0] = q[0];
            pts[n][i][1] = q[2];
            zmin = minf(zmin, q[2]), xmin = minf(xmin, q[0]);
        }
        if (zmin > front && xmin < lim0) n++;
    }
    return n;
}

/* The nearest along the set's z a car's ground (its corners, crew_others_ahead) comes over x0..x1 across: its outline's
   near side there (the lowest of the lines between any two of its corners, those lines filling it); 1e9 none. */
float crew_footprint_near(const float pts[8][2], float x0, float x1) {
    float best = 1e9f;
    int i, j;
    for (i = 0; i < 8; i++) {
        for (j = i; j < 8; j++) {
            float xa = pts[i][0], za = pts[i][1], xb = pts[j][0], zb = pts[j][1];
            float lo = maxf(x0, minf(xa, xb)), hi = minf(x1, maxf(xa, xb));
            if (lo > hi) continue;
            if (fabsf(xb - xa) < 1e-4f) {
                best = minf(best, minf(za, zb));
                continue;
            }
            best = minf(best, minf(za + (zb - za) * (lo - xa) / (xb - xa), za + (zb - za) * (hi - xa) / (xb - xa)));
        }
    }
    return best;
}

/* Port tool (journal): man r's anchor moved by his box's limits this frame (keep_in_box), that far (m), by limit side
   (0 the lane-side edge, 1 the front, 2 the back), in that step; once a frame. */
void bodies_kept(Inst *in, int r, float moved, int side, int step) {
    BodyChecks *c = &in->chk.body;
    if (!(moved > BODY_TOUCH_M) || c->kept_at[r] == in->v.now) return;
    c->kept_at[r] = in->v.now;
    body_hit(&c->kept[r], moved, in->v.now, side, -1, step, -1);
}

/* Every man's parts, tool and wheel against the box. */
static void box_contacts(Inst *in, Seg segs[][SEGS], const int *nseg) {
    BodyChecks *c = &in->chk.body;
    float lim[3], q[3], now = in->v.now;
    int a, i, o;
    SetMap map;
    if (!crew_box_limits(in, lim, c->car_end)) return;
    set_map(in, &map);
    c->box_edge = lim[0];
    c->box_end[0] = lim[1];
    c->box_end[1] = lim[2];
    for (a = 0; a < g_set.nroles; a++) {
        const Man *m = &in->man[a];
        int step, part = 0, side = 0, sd;
        float best = -1e9f;
        if (!m->on || !m->parts_on) continue;
        step = man_step(segs, nseg, a, now);
        if (step == S_GARAGE) continue;
        for (i = 0; i < BODY_PARTS; i++) {
            float d;
            to_set(&map, m->part[i].a, q);
            d = beyond_box_edge(q, m->part[i].ra, lim, &sd);
            if (d > best) best = d, part = i, side = sd;
            to_set(&map, m->part[i].b, q);
            d = beyond_box_edge(q, m->part[i].rb, lim, &sd);
            if (d > best) best = d, part = i, side = sd;
        }
        if (best > BODY_TOUCH_M) body_hit(&c->out_man[a], best, now, part, side, step, -1);
    }
    for (o = 0; o < OBJS; o++) {
        WheelShape w;
        float d;
        int sd;
        if (!wheel_shape(in, o, &w)) continue;
        to_set(&map, w.c, q);
        d = beyond_box_edge(q, w.r, lim, &sd);
        if (d > BODY_TOUCH_M) body_hit(&c->out_wheel[o], d, now, sd, in->ohold[o], -1, -1);
    }
    for (i = 0; i < in->job.npiece; i++) {
        float d;
        int sd;
        if ((in->job.on_car >> i) & 1u) continue;
        to_set(&map, in->job.piece[i].pos, q);
        d = beyond_box_edge(q, 0.0f, lim, &sd);
        if (d > BODY_TOUCH_M) body_hit(&c->out_piece, d, now, i, sd, -1, -1);
    }
}

/* Each man's feet: a foot's ball down on his ground stays where it came down until it lifts; how far along the ground
   it has moved since is its slide (a clip's step planted, or his place moved under him: keep_in_box, a blend). */
static void feet_slide(Inst *in, Seg segs[][SEGS], const int *nseg) {
    BodyChecks *c = &in->chk.body;
    float now = in->v.now;
    int a, s;
    for (a = 0; a < g_set.nroles; a++) {
        const Man *m = &in->man[a];
        float most = 0.0f;
        int foot = 0;
        if (now - c->plant_t[a] > PLANT_GAP_S) c->planted[a][0] = c->planted[a][1] = 0;
        c->plant_t[a] = now;
        for (s = 0; s < 2; s++) {
            const float *ball = m->part[BP_FOOT_L + s].b;
            float *p = c->plant[a][s];
            if (!m->on || !m->parts_on || ball[1] - m->model[13] > PLANT_UP_M) {
                c->planted[a][s] = 0;
            } else if (!c->planted[a][s]) {
                v3_copy(p, ball);
                c->planted[a][s] = 1;
            } else if (hypotf(ball[0] - p[0], ball[2] - p[2]) > most) {
                most = hypotf(ball[0] - p[0], ball[2] - p[2]);
                foot = s;
            }
        }
        if (!(most > BODY_TOUCH_M)) continue;
        body_hit(&c->slide[a], most, now, foot, -1, man_step(segs, nseg, a, now), -1);
        if (c->kept_at[a] == now) body_hit(&c->kept_slide[a], most, now, foot, -1, man_step(segs, nseg, a, now), -1);
    }
}

void bodies_frame(Inst *in, int slot, Seg segs[][SEGS], const int *nseg) {
    if (!JOURNAL(slot) || !g_set.body_ok) return;
    crew_contacts(in, segs, nseg);
    other_contacts(in, segs, nseg);
    standing_contacts(in, segs, nseg);
    own_car_contacts(in, segs, nseg);
    box_contacts(in, segs, nseg);
    feet_slide(in, segs, nseg);
    in->ntool_now = 0;
}

/* ---- the journal ---- */

const char *step_name(int s) {
    return s >= 0 && s < S_STEPS ? k_step[s] : "-";
}

/* One kind's pairs: their number and frames, the deepest, then each pair's line (the deepest first, at most
   BODY_LINES). */
#define BODY_LINES 24
typedef struct PairLine {
    const BodyHit *h;
    int a, b;
} PairLine;
static int pair_deeper(const void *x, const void *y) {
    float a = ((const PairLine *)x)->h->depth, b = ((const PairLine *)y)->h->depth;
    return (a < b) - (a > b);
}

static void say_men(int slot, const BodyChecks *c) {
    PairLine l[ROLES_MAX * ROLES_MAX];
    int a, b, n = 0, frames = 0, k;
    for (a = 0; a < g_set.nroles; a++) {
        for (b = a + 1; b < g_set.nroles; b++) {
            if (!c->men[a][b].n) continue;
            l[n].h = &c->men[a][b], l[n].a = a, l[n].b = b, n++;
            frames += c->men[a][b].n;
        }
    }
    qsort(l, (size_t)n, sizeof(l[0]), pair_deeper);
    crew_say("pitcrew: crew %d bodies: men into each other deeper than %.0f mm: %d pairs, %d frames%s", slot,
             BODY_TOUCH_M * 1000.0f, n, frames, n ? "" : " (none)");
    for (k = 0; k < n && k < BODY_LINES; k++) {
        const BodyHit *h = l[k].h;
        crew_say("pitcrew: crew %d bodies:   %s (%s, %s) into %s (%s, %s) %.0f mm at t=%.2f, %d frames (set frame "
                 "%.2f,%.2f and %.2f,%.2f)", slot, g_set.role[l[k].a].name, k_part[h->pa], step_name(h->sa),
                 g_set.role[l[k].b].name, k_part[h->pb], step_name(h->sb), h->depth * 1000.0f, h->t, h->n,
                 h->at_cm[0] * 0.01f, h->at_cm[1] * 0.01f, h->at_cm[2] * 0.01f, h->at_cm[3] * 0.01f);
    }
}

static void say_objects(int slot, const BodyChecks *c) {
    PairLine l[ROLES_MAX * (ROLES_MAX + OBJS)];
    int a, o, n = 0, frames = 0, k;
    for (a = 0; a < g_set.nroles; a++) {
        for (o = 0; o < OBJS; o++) {
            if (c->wheel[o][a].n) l[n].h = &c->wheel[o][a], l[n].a = a, l[n].b = o, frames += l[n].h->n, n++;
        }
        for (o = 0; o < g_set.nroles; o++) {
            if (c->tool[o][a].n) l[n].h = &c->tool[o][a], l[n].a = a, l[n].b = OBJS + o, frames += l[n].h->n, n++;
        }
    }
    qsort(l, (size_t)n, sizeof(l[0]), pair_deeper);
    crew_say("pitcrew: crew %d bodies: a wheel or a tool into a man who does not hold it: %d pairs, %d frames%s", slot,
             n, frames, n ? "" : " (none)");
    for (k = 0; k < n && k < BODY_LINES; k++) {
        const BodyHit *h = l[k].h;
        char what[96];
        if (l[k].b < OBJS) {
            snprintf(what, sizeof(what), "the %s %s wheel%s%s", l[k].b < 4 ? "old" : "new", k_wn[l[k].b & 3],
                     h->pb >= 0 ? " in the hands of " : " resting", h->pb >= 0 ? g_set.role[h->pb].name : "");
        } else {
            snprintf(what, sizeof(what), "%s's %s", g_set.role[l[k].b - OBJS].name, g_set.tools[h->pb].mesh);
        }
        crew_say("pitcrew: crew %d bodies:   %s into %s (%s, %s) %.0f mm at t=%.2f, %d frames (set frame %.2f,%.2f "
                 "and %.2f,%.2f)", slot, what, g_set.role[l[k].a].name, k_part[h->pa], step_name(h->sa),
                 h->depth * 1000.0f, h->t, h->n, h->at_cm[0] * 0.01f, h->at_cm[1] * 0.01f, h->at_cm[2] * 0.01f,
                 h->at_cm[3] * 0.01f);
    }
}

/* Into the cars standing by (standing_contacts): their places, then each man's frames and the pieces'. */
static void say_standing(int slot, const BodyChecks *c) {
    int a, k, n = 0;
    for (a = 0; a < g_set.nroles; a++) n += c->by_car[a].n;
    crew_say("pitcrew: crew %d bodies: into a car standing by without a crew of its own: %d frames of a man, %d of a "
             "piece (cars by the stall at the last frame: %d)", slot, n, c->by_piece.n, c->by_n);
    for (k = 0; k < c->by_n; k++) {
        const float *q = c->by_corner[k];
        crew_say("pitcrew: crew %d bodies:   car %d: %.2f to %.2f m across, %.2f to %.2f m along this set (its corners "
                 "%.2f,%.2f %.2f,%.2f %.2f,%.2f %.2f,%.2f)", slot, k, c->by_span[k][0], c->by_span[k][1],
                 c->by_span[k][2], c->by_span[k][3], q[0], q[1], q[2], q[3], q[4], q[5], q[6], q[7]);
    }
    for (a = 0; a < g_set.nroles; a++) {
        const BodyHit *h = &c->by_car[a];
        if (!h->n) continue;
        crew_say("pitcrew: crew %d bodies:   %s (%s%s, %s) %.0f mm into car %d at t=%.2f, %d frames (the car then "
                 "%.2f to %.2f across, %.2f to %.2f along)", slot, g_set.role[a].name,
                 h->pa < BODY_PARTS ? k_part[h->pa] : "tool ",
                 h->pa < BODY_PARTS ? "" : g_set.tools[h->pa - BODY_PARTS].mesh,
                 step_name(h->sa), h->depth * 1000.0f, h->pb, h->t, h->n, h->at_cm[0] * 0.01f, h->at_cm[1] * 0.01f,
                 h->at_cm[2] * 0.01f, h->at_cm[3] * 0.01f);
    }
    if (c->by_piece.n) {
        const BodyHit *h = &c->by_piece;
        crew_say("pitcrew: crew %d bodies:   piece (part %d) %.0f mm into car %d at t=%.2f, %d frames (the car then "
                 "%.2f to %.2f across, %.2f to %.2f along)", slot, h->pa, h->depth * 1000.0f, h->pb, h->t, h->n,
                 h->at_cm[0] * 0.01f, h->at_cm[1] * 0.01f, h->at_cm[2] * 0.01f, h->at_cm[3] * 0.01f);
    }
}

static void say_box(int slot, const Inst *in, const BodyChecks *c) {
    static const char *const k_side[3] = {"beyond its lane-side edge", "ahead", "behind"};
    int a, o, n = 0;
    crew_say("pitcrew: crew %d bodies: out of the box (its lane-side edge %.2f m from the car's middle, its ends "
             "half-way to the next cars' middles: %.2f m ahead and %.2f m behind its car's, the set's z %.2f to %.2f, "
             "the car's %.2f to %.2f; 0 none):", slot, c->box_edge, in->v.box_ahead, in->v.box_behind, c->box_end[1],
             c->box_end[0], c->car_end[1], c->car_end[0]);
    for (a = 0; a < g_set.nroles; a++) {
        const BodyHit *h = &c->out_man[a];
        if (!h->n) continue;
        n++;
        crew_say("pitcrew: crew %d bodies:   %s (%s, %s) %.0f mm %s at t=%.2f, %d frames", slot, g_set.role[a].name,
                 k_part[h->pa], step_name(h->sa), h->depth * 1000.0f, k_side[h->pb], h->t, h->n);
    }
    for (o = 0; o < OBJS; o++) {
        const BodyHit *h = &c->out_wheel[o];
        if (!h->n) continue;
        n++;
        crew_say("pitcrew: crew %d bodies:   the %s %s wheel %.0f mm %s at t=%.2f, %d frames", slot,
                 o < 4 ? "old" : "new", k_wn[o & 3], h->depth * 1000.0f, k_side[h->pa], h->t, h->n);
    }
    if (c->out_piece.n) {
        n++;
        crew_say("pitcrew: crew %d bodies:   piece %d %.0f mm %s at t=%.2f, %d frames", slot, c->out_piece.pa,
                 c->out_piece.depth * 1000.0f, k_side[c->out_piece.pb], c->out_piece.t, c->out_piece.n);
    }
    if (!n) crew_say("pitcrew: crew %d bodies:   none", slot);
    crew_say("pitcrew: crew %d bodies: kept inside the box (his place moved by its limits, the most; 0 none):", slot);
    for (a = 0, n = 0; a < g_set.nroles; a++) {
        const BodyHit *h = &c->kept[a];
        if (!h->n) continue;
        n++;
        crew_say("pitcrew: crew %d bodies:   %s (%s) moved %.0f mm in from %s at t=%.2f, %d frames", slot,
                 g_set.role[a].name, step_name(h->sa), h->depth * 1000.0f, k_side[h->pa], h->t, h->n);
    }
    if (!n) crew_say("pitcrew: crew %d bodies:   none", slot);
}

/* Each man's feet sliding on the ground: the most, and the most while his place was kept inside the box. */
static void say_slide(int slot, const BodyChecks *c) {
    static const char *const k_foot[2] = {"left", "right"};
    int a, n = 0;
    crew_say("pitcrew: crew %d bodies: feet sliding (a foot down on the ground moved from where it came down, the "
             "most; 0 none):", slot);
    for (a = 0; a < g_set.nroles; a++) {
        const BodyHit *h = &c->slide[a], *k = &c->kept_slide[a];
        if (!h->n) continue;
        n++;
        crew_say("pitcrew: crew %d bodies:   %s (%s foot, %s) %.0f mm at t=%.2f, %d frames; his place kept inside the "
                 "box: %.0f mm, %d frames", slot, g_set.role[a].name, k_foot[h->pa], step_name(h->sa),
                 h->depth * 1000.0f, h->t, h->n, k->depth * 1000.0f, k->n);
    }
    if (!n) crew_say("pitcrew: crew %d bodies:   none", slot);
}

/* Into its own car as it came in and as it left: each man's line (and the wheels'). */
static void say_own_car(int slot, const BodyChecks *c) {
    int k, a, n = 0;
    for (k = 0; k < 2; k++) {
        const BodyHit *h = k ? c->car_out : c->car_in;
        const char *when = k ? "leaving" : "coming in";
        for (a = 0; a <= ROLES_MAX; a++) {
            if (!h[a].n) continue;
            n++;
            if (a == ROLES_MAX) {
                crew_say("pitcrew: crew %d bodies: the car %s: into the %s %s wheel %.0f mm at t=%.2f, %d frames", slot,
                         when, h[a].pa < 4 ? "old" : "new", k_wn[h[a].pa & 3], h[a].depth * 1000.0f, h[a].t, h[a].n);
            } else {
                crew_say("pitcrew: crew %d bodies: the car %s: into %s (%s, %s) %.0f mm at t=%.2f, %d frames", slot,
                         when, g_set.role[a].name, k_part[h[a].pa], step_name(h[a].sa), h[a].depth * 1000.0f, h[a].t,
                         h[a].n);
            }
        }
    }
    if (!n) crew_say("pitcrew: crew %d bodies: the car coming in and leaving: into none of its men or wheels", slot);
}

/* The ground the cars covered coming in (his own, the neighbours' to theirs) and his own leaving: their lowest and
   highest x by bin along the set's z, two lines each (behind and ahead of the set's z -2). */
static void say_sweep(int slot, const BodyChecks *c) {
    static const char *const whose[3] = {"the car coming in", "the neighbours' cars coming in", "the car leaving"};
    char line[2][300];
    int k, b, h, m[2];
    for (k = 0; k < 3; k++) {
        m[0] = m[1] = 0;
        line[0][0] = line[1][0] = 0;
        for (b = 0; b < SWEEP_BINS; b++) {
            float z = SWEEP_FROM_M + SWEEP_STEP_M * (float)b;
            h = z >= -2.0f;
            if (!c->sweep_n[k][b] || m[h] > (int)sizeof(line[h]) - 24) continue;
            m[h] += snprintf(line[h] + m[h], sizeof(line[h]) - (size_t)m[h], " %.1f:%.2f..%.2f", z, c->sweep[k][b][0],
                             c->sweep[k][b][1]);
        }
        if (!m[0] && !m[1]) continue;
        crew_say("pitcrew: crew %d bodies: %s covered (z: x across), behind:%s", slot, whose[k], line[0]);
        crew_say("pitcrew: crew %d bodies: %s covered (z: x across), ahead:%s", slot, whose[k], line[1]);
    }
}

/* Each man of this crew into another crew's men: his frames and the deepest (with a mate's men, crew.c crew_set: whose
   place troubles whom). */
static void say_other_men(int slot, const BodyChecks *c) {
    int a;
    for (a = 0; a < g_set.nroles; a++) {
        const BodyHit *h = &c->other_by[a];
        if (!h->n) continue;
        crew_say("pitcrew: crew %d bodies:   %s (%s, %s) into another crew's %s (%s) %.0f mm at t=%.2f, %d frames "
                 "(set frame %.2f,%.2f and %.2f,%.2f)", slot, g_set.role[a].name, k_part[h->pa], step_name(h->sa),
                 g_crew_sets[c->other_set[a]].role[h->sb].name, k_part[h->pb], h->depth * 1000.0f, h->t, h->n,
                 h->at_cm[0] * 0.01f, h->at_cm[1] * 0.01f, h->at_cm[2] * 0.01f, h->at_cm[3] * 0.01f);
    }
}

/* Another crew's wheels into this crew's men, man by man: said only when one did (a stop without any keeps its
   journal as it was). */
static void say_other_wheels(int slot, const BodyChecks *c) {
    int a, frames = 0;
    for (a = 0; a < g_set.nroles; a++) frames += c->other_wheel_by[a].n;
    if (!frames) return;
    crew_say("pitcrew: crew %d bodies: another crew's wheel into a man: %d frames", slot, frames);
    for (a = 0; a < g_set.nroles; a++) {
        const BodyHit *h = &c->other_wheel_by[a];
        char what[96];
        if (!h->n) continue;
        snprintf(what, sizeof(what), "another crew's %s %s wheel%s%s", h->pb < 4 ? "old" : "new", k_wn[h->pb & 3],
                 h->sb >= 0 ? " in the hands of its " : " resting",
                 h->sb >= 0 ? g_crew_sets[c->other_wheel_set[a]].role[h->sb].name : "");
        crew_say("pitcrew: crew %d bodies:   %s into %s (%s, %s) %.0f mm at t=%.2f, %d frames "
                 "(set frame %.2f,%.2f and %.2f,%.2f)", slot, what, g_set.role[a].name, k_part[h->pa], step_name(h->sa),
                 h->depth * 1000.0f, h->t, h->n, h->at_cm[0] * 0.01f, h->at_cm[1] * 0.01f, h->at_cm[2] * 0.01f,
                 h->at_cm[3] * 0.01f);
    }
}

void bodies_report(Inst *in, int slot) {
    const BodyChecks *c = &in->chk.body;
    if (!g_set.body_ok) {
        crew_say("pitcrew: crew %d bodies: not measured (the set's skeleton lacks a bone of k_body_bones)", slot);
        return;
    }
    say_men(slot, c);
    say_objects(slot, c);
    if (c->other_men.n) {
        crew_say("pitcrew: crew %d bodies: into another crew's man: %d frames (deepest %.0f mm: %s's %s at t=%.2f)",
                 slot, c->other_men.n, c->other_men.depth * 1000.0f, g_set.role[c->other_men.sa].name,
                 k_part[c->other_men.pa], c->other_men.t);
        say_other_men(slot, c);
    } else {
        crew_say("pitcrew: crew %d bodies: into another crew's man: none", slot);
    }
    say_other_wheels(slot, c);
    if (c->other_car.n) {
        const Inst *o = inst_of(c->other_car.pb, 0);
        float t = c->other_car.t;
        const char *how = !o || !o->v.started ? ""
                          : t < o->v.t0       ? ", coming in"
                          : t > o->v.release  ? ", leaving"
                                              : ", standing";
        crew_say("pitcrew: crew %d bodies: into another crew's car: %d frames (deepest %.0f mm: %s's %s at t=%.2f, "
                 "crew %d's car%s, its middle %.2f m across and %.2f m along this set)", slot, c->other_car.n,
                 c->other_car.depth * 1000.0f, g_set.role[c->other_car.sb].name, k_part[c->other_car.pa], t,
                 c->other_car.pb, how, c->other_car_at[0], c->other_car_at[1]);
    } else {
        crew_say("pitcrew: crew %d bodies: into another crew's car: none", slot);
    }
    say_standing(slot, c);
    say_box(slot, in, c);
    say_slide(slot, c);
    say_own_car(slot, c);
    say_sweep(slot, c);
}

/* ---- the set's tools ---- */

/* A mesh of the pack's tools (its name starts with prop_ and none of its vertices bends with more than
   TOOL_BONES_MAX bones: a hose is left out). */
#define TOOL_BONES_MAX 2
static int is_tool_mesh(const cgltf_node *nd) {
    const char *n = nd->mesh->name ? nd->mesh->name : nd->name;
    return n && strncmp(n, "prop_", 5) == 0;
}

/* The bone-by-bone boxes of a tool's primitive (its vertices in each of their main bone's frame). */
static void tool_boxes(const cgltf_data *d, const cgltf_node *nd, const cgltf_primitive *pr, int role, int prop) {
    const cgltf_accessor *pos = 0, *jnt = 0, *wgt = 0;
    const cgltf_skin *sk = nd->skin;
    cgltf_size a, i;
    int first = g_set.ntools, bones = 0;
    for (a = 0; a < pr->attributes_count; a++) {
        const cgltf_attribute *at = &pr->attributes[a];
        if (at->type == cgltf_attribute_type_position) pos = at->data;
        else if (at->type == cgltf_attribute_type_joints && at->index == 0) jnt = at->data;
        else if (at->type == cgltf_attribute_type_weights && at->index == 0) wgt = at->data;
    }
    if (!pos || !jnt || !wgt || !sk || !sk->inverse_bind_matrices) return;
    for (i = 0; i < pos->count; i++) {
        float p[3], w[4], ibm[16], q[3], best = -1.0f;
        cgltf_uint j[4];
        int c, top = -1, node, k;
        ToolBox *t = 0;
        cgltf_accessor_read_float(pos, i, p, 3);
        cgltf_accessor_read_uint(jnt, i, j, 4);
        cgltf_accessor_read_float(wgt, i, w, 4);
        for (c = 0; c < 4; c++) {
            if (j[c] < sk->joints_count && w[c] > best) best = w[c], top = (int)j[c];
        }
        if (top < 0) continue;
        node = node_index(d, sk->joints[top]);
        for (k = first; k < g_set.ntools; k++) {
            if (g_set.tools[k].node == node) t = &g_set.tools[k];
        }
        if (!t) {
            if (++bones > TOOL_BONES_MAX || !LIST_ROOM(g_set.tools, g_set.tools_cap, g_set.ntools + 1)) {
                g_set.ntools = first;
                return;
            }
            t = &g_set.tools[g_set.ntools++];
            memset(t, 0, sizeof(*t));
            t->role = role, t->node = node, t->prop = prop;
            str_copy(t->mesh, sizeof(t->mesh), nd->mesh->name ? nd->mesh->name : nd->name);
            v3_set(t->lo, 1e9f, 1e9f, 1e9f);
            v3_set(t->hi, -1e9f, -1e9f, -1e9f);
        }
        cgltf_accessor_read_float(sk->inverse_bind_matrices, (cgltf_size)top, ibm, 16);
        v3_point(q, ibm, p);
        for (c = 0; c < 3; c++) t->lo[c] = minf(t->lo[c], q[c]), t->hi[c] = maxf(t->hi[c], q[c]);
    }
}

void bodies_load(const cgltf_data *d, int role, int prop, const cgltf_node *nd) {
    cgltf_size p;
    if (!is_tool_mesh(nd)) return;
    for (p = 0; p < nd->mesh->primitives_count; p++) tool_boxes(d, nd, &nd->mesh->primitives[p], role, prop);
}

void bodies_bones(const cgltf_data *d) {
    int k;
    g_set.body_ok = 1;
    for (k = 0; k < BODY_BONES; k++) {
        g_set.body_bone[k] = node_named(d, k_body_bones[k]);
        if (g_set.body_bone[k] < 0) g_set.body_ok = 0;
    }
}
