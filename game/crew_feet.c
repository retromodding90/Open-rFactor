/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The men's feet and their way out of moving cars (the sets whose skeleton names the legs and their balls: the GT
   set's). A foot down on the ground stays where it came down while his place moves under him (his anchors' blends, his
   box, his step out of a car's way), his leg bent to it; it takes a step of its own, lifted, once the leg would reach
   too far (feet_keep). A man steps out of a moving car's way, his own car coming in or leaving or a neighbour's, from
   where it will be over the next moments (its speed and its turn now), and back once it has passed (feet_yields): what
   the eye sees only, nothing written to the simulation (the author's rule of 10 December 2026: a real crew's men step
   back from a car passing within their reach, the cars' ways are the game's). */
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

#define FOOT_DOWN_M 0.03f    /* m: a foot's ball this low over his ground is down on it (crew_bodies.c PLANT_UP_M) */
#define FOOT_STEP_M 0.10f    /* m: kept this far from where his clip puts it, it takes a step of its own */
#define FOOT_STEP_S 0.30f    /* s: that step's length */
#define FOOT_STEP_UP_M 0.07f /* m: its foot lifted this high halfway */
#define FOOT_AHEAD_M 0.70f   /* m: it comes down this far at most ahead of where his clip put it as it lifted (his
                                place moving: where the clip's will be, and half a step's more, the other foot then as
                                far behind as this one ahead: a walk's feet) */
#define FOOT_LEAD 1.5f       /* (that much: the step's length of time and half of it, at his place's speed) */
#define FOOT_FAR_M 0.45f     /* m: farther, it is let go at once (his place jumped) */
#define FOOT_FREE_S 0.15f    /* s: a foot let go (lifted by his clip) back to the clip's over this long */
#define FOOT_GAP_S 0.1f      /* s: a man not posed for this long comes down afresh */
#define FOOT_STILL_M 0.001f  /* m: a foot this near where his clip puts it is left as it is */

#define YIELD_AHEAD_S 1.5f    /* s: a car's way looked at this far ahead (its speed and its turn now) */
#define YIELD_STEPS 6         /* its places over that time, after the one now */
#define YIELD_BODY_M 0.25f    /* m: a man's half width round his hips */
#define YIELD_CLEAR_M 0.40f   /* m: the room he keeps from a moving car's box (the author's: 0.4 m) */
#define YIELD_BRAKE_MS2 15.0f /* m/s2: a car coming in is trusted to stop at its mark braking at most this hard (1.5 g,
                                 a car's grip at the pit lane's speed) */
#define YIELD_FAST_M 0.2f     /* m: the room kept from one coming in faster, wider by this much (the AI's late stops, up
                                 to 3.5 g: the car slides past its mark turning) */
#define YIELD_RUN_MS 3.0f     /* m/s: a man's step out of such a car's way: at a run */
#define YIELD_MOVING_MS 0.3f  /* m/s: a car slower than this stands */
#define YIELD_NEAR_M 15.0f    /* m: a car this near the stall's mark is looked at */
#define YIELD_OUT_MS 1.5f     /* m/s: his step out of its way */
#define YIELD_BACK_MS 0.7f    /* m/s: and back once it has passed */
#define YIELD_SAY_M 0.02f     /* m: a step this long is said (journal) */
#define YIELD_CARS 8          /* the moving cars looked at, at most */
#define YIELD_FAR_M 2.5f      /* m: the longest step out of the cars' ways looked for */
#define YIELD_RING_M 0.1f     /* m: between the rings of places looked at round him */
#define YIELD_DIRS 16         /* the places looked at on each ring */
#define YIELD_BEYOND_M 0.5f   /* m: his step out of a car's way may take him this far past his box's lane-side edge
                                 (never into the fast lane: the author's rule of 10 December 2026) */
#define KEEP_REACH_M 0.5f     /* m: a man's arms and what they hold, ahead of his middle (crew_keeps) */
#define BODY_APART_M 0.45f    /* m: two men's middles this far apart: their bodies apart (no APART_M room) */
#define YIELD_EASE_S 0.25f    /* s: a step out of a car's way slows down over its last this much (a foot's step of its
                                 own never far past where he stops: feet_keep's lead) */
#define WHEEL_KEEP_M 0.25f    /* m: past a wheel's radius on the ground, his middle (half his width and a step) */
#define KEEPS_MAX (2 * ROLES_MAX + OBJS) /* a man's middle and his way, each wheel on the ground */
#define YIELD_PATH 5          /* the parts of his way to a place out of a car's way looked at (way_clear) */
#define YIELD_FEET_M 0.45f    /* m: his feet's reach past his middle as he steps (half a stride and his toes, a step
                                 of their own's lead: crew_feet.c feet_keep): his middle that far short of the fast
                                 lane */
#define CAR_SMOOTH_S 0.15f    /* s: a car's speed and turn followed over about this long */

/* ---- the cars' motion ---- */

/* Instance in's car's motion this frame: its box's middle and heading (the world's x, z), their rates followed. */
void feet_car_motion(Inst *in) {
    const CrewView *v = &in->v;
    float c3[3], p[3], yaw, dt;
    if (!v->box_ok) {
        in->car_ok = 0;
        return;
    }
    v3_lerp(c3, v->box_lo, v->box_hi, 0.5f);
    m_point(v->car_m, c3, p);
    yaw = atan2f(v->car_m[8], v->car_m[10]);
    dt = v->now - in->car_t;
    if (in->car_ok && fabsf(dt) < 1e-4f) return;
    if (in->car_ok && dt > 0.0f && dt < 0.5f) {
        float k = minf(1.0f, dt / CAR_SMOOTH_S), was = hypotf(in->car_v[0], in->car_v[1]);
        in->car_v[0] += ((p[0] - in->car_p[0]) / dt - in->car_v[0]) * k;
        in->car_v[1] += ((p[2] - in->car_p[1]) / dt - in->car_v[1]) * k;
        in->car_w += (wrap_pi(yaw - in->car_yaw) / dt - in->car_w) * k;
        in->car_a += ((hypotf(in->car_v[0], in->car_v[1]) - was) / dt - in->car_a) * k;
    } else {
        in->car_v[0] = in->car_v[1] = in->car_w = in->car_a = 0.0f;
    }
    in->car_p[0] = p[0];
    in->car_p[1] = p[2];
    in->car_yaw = yaw;
    in->car_t = v->now;
    in->car_ok = 1;
}

/* The seconds until instance in's car stands on its stall's mark as it comes in: its approach at its speed now, kept
   until it brakes at YIELD_BRAKE_MS2 to stop there (or braking evenly from now when it is too near for that); -1
   unknown (not coming in, standing, or its motion not followed). The GT set's board man's guide starts from it
   (crew_steps.c crew_guide_start). */
float feet_car_arrival(const Inst *in) {
    const CrewView *v = &in->v;
    float speed = in->car_ok ? hypotf(in->car_v[0], in->car_v[1]) : 0.0f, brake;
    if (v->started || v->state != 2 || v->approach < 0.0f || speed < YIELD_MOVING_MS) return -1.0f;
    brake = speed * speed / (2.0f * YIELD_BRAKE_MS2);
    if (v->approach <= brake) return 2.0f * v->approach / speed;
    return (v->approach - brake) / speed + speed / YIELD_BRAKE_MS2;
}

/* A moving car's box at its places over the next moments, in a crew's set frame (x, z): each place's middle, its
   axes' directions (across, along) and its half sizes; fast: a car coming in too fast for its mark; why: 0 the crew's
   own car coming in, 1 leaving, 2 another's. */
typedef struct CarWay {
    float c[YIELD_STEPS + 1][2], ax[YIELD_STEPS + 1][2], az[YIELD_STEPS + 1][2], back[2];
    float hx, hz;
    int fast, why;
} CarWay;

/* A world point (x, z on the ground) in the crew's set frame (x, z). */
static void ground_to_set(const Inst *in, float x, float z, float out[2]) {
    float w[3] = {x, 0.0f, z}, q[3];
    crew_world_to_set(in, w, q);
    out[0] = q[0];
    out[1] = q[2];
}

/* Car o's way over the next moments in crew in's set frame (0: it stands, is in its service or is far). An arriving
   car is taken no farther than its own stall's mark (its approach), unless it is too fast to stop there braking at
   YIELD_BRAKE_MS2: then as far as that braking stops it, its box YIELD_FAST_M wider (Le Mans, 11 December 2026: an AI
   car came in at 16 m/s, braked at 35 m/s2 only once past its mark and slid 2.8 m beyond it, its nose turned 37
   degrees into the lollipop man waiting beside its box). */
static int car_way(const Inst *in, const Inst *o, CarWay *cw) {
    const CrewView *v = &o->v;
    float speed = hypotf(o->car_v[0], o->car_v[1]), reach = INF, half[3], mid[2];
    int k;
    if (!o->live || !o->car_ok || speed < YIELD_MOVING_MS) return 0;
    if (v->started && v->now < v->release) return 0;
    ground_to_set(in, o->car_p[0], o->car_p[1], mid);
    if (hypotf(mid[0], mid[1]) > YIELD_NEAR_M) return 0;
    cw->fast = 0;
    if (!v->started && v->approach >= 0.0f) {
        float stop = speed * speed / (2.0f * YIELD_BRAKE_MS2);
        reach = maxf(v->approach, stop);
        cw->fast = stop > v->approach;
    }
    v3_sub(half, v->box_hi, v->box_lo);
    cw->hx = 0.5f * half[0] + (cw->fast ? YIELD_FAST_M : 0.0f);
    cw->hz = 0.5f * half[2] + (cw->fast ? YIELD_FAST_M : 0.0f);
    cw->why = inst_car(o) != inst_car(in) ? 2 : v->started ? 1 : 0;
    for (k = 0; k <= YIELD_STEPS; k++) {
        float tau = YIELD_AHEAD_S * (float)k / (float)YIELD_STEPS, s, h, ca, sa, dx, dz, p[2], e[2], go;
        tau = minf(tau, reach / speed);
        /* (its heading turning at its rate, its middle along its speed turned half as much, gathering speed as it
           does: a car starting off from its box goes farther than its speed now says) */
        h = 0.5f * o->car_w * tau;
        ca = cosf(h);
        sa = sinf(h);
        go = tau * (1.0f + 0.5f * maxf(o->car_a, 0.0f) * tau / speed);
        dx = (o->car_v[0] * ca + o->car_v[1] * sa) * go;
        dz = (-o->car_v[0] * sa + o->car_v[1] * ca) * go;
        ground_to_set(in, o->car_p[0] + dx, o->car_p[1] + dz, cw->c[k]);
        s = o->car_yaw + o->car_w * tau;
        ground_to_set(in, o->car_p[0] + dx + cosf(s), o->car_p[1] + dz - sinf(s), p);
        cw->ax[k][0] = p[0] - cw->c[k][0];
        cw->ax[k][1] = p[1] - cw->c[k][1];
        ground_to_set(in, o->car_p[0] + dx + sinf(s), o->car_p[1] + dz + cosf(s), e);
        cw->az[k][0] = e[0] - cw->c[k][0];
        cw->az[k][1] = e[1] - cw->c[k][1];
    }
    /* (behind its way: against its speed) */
    ground_to_set(in, o->car_p[0] - o->car_v[0] / speed, o->car_p[1] - o->car_v[1] / speed, cw->back);
    cw->back[0] -= mid[0];
    cw->back[1] -= mid[1];
    return 1;
}

/* Whether a place (the set's x, z) keeps a man's middle inside his box (no box known: yes). */
static int in_box(const float lim[3], int has_lim, const float q[2]) {
    return !has_lim || (q[0] <= lim[0] - BOX_KEEP_M && q[1] <= lim[1] - BOX_KEEP_M && q[1] >= lim[2] + BOX_KEEP_M);
}

/* How far a man's place q must move along u (a unit direction) to be clear of a car's box at its place k. */
static float clear_along(const CarWay *cw, int k, const float q[2], const float u[2]) {
    float r[2] = {q[0] - cw->c[k][0], q[1] - cw->c[k][1]};
    float reach = cw->hx * fabsf(u[0] * cw->ax[k][0] + u[1] * cw->ax[k][1]) +
                  cw->hz * fabsf(u[0] * cw->az[k][0] + u[1] * cw->az[k][1]);
    return reach + YIELD_BODY_M + YIELD_CLEAR_M - (r[0] * u[0] + r[1] * u[1]);
}

/* Whether car way cw reaches a man standing at q (the set's x, z) at any of its places. */
static int reaches(const CarWay *cw, const float q[2]) {
    float e = YIELD_BODY_M + YIELD_CLEAR_M;
    int k;
    for (k = 0; k <= YIELD_STEPS; k++) {
        float r[2] = {q[0] - cw->c[k][0], q[1] - cw->c[k][1]};
        if (fabsf(r[0] * cw->ax[k][0] + r[1] * cw->ax[k][1]) < cw->hx + e &&
            fabsf(r[0] * cw->az[k][0] + r[1] * cw->az[k][1]) < cw->hz + e)
            return 1;
    }
    return 0;
}

/* Whether any of the n cars' ways reaches a man standing at q. */
static int any_reaches(const CarWay *ways, int n, const float q[2]) {
    int k;
    for (k = 0; k < n; k++)
        if (reaches(&ways[k], q)) return 1;
    return 0;
}

/* The farthest across a man's middle may step out of a car's way, towards the lane: YIELD_BEYOND_M past his box's
   lane-side edge (his body's half width inside it), his feet short of the fast lane. */
static float yield_lane_x(const Inst *in, const float lim[3], int has_lim) {
    float x = has_lim ? lim[0] + YIELD_BEYOND_M - YIELD_BODY_M : INF;
    if (in->v.lane_ok) x = minf(x, in->v.lane_edge - YIELD_FEET_M);
    return x;
}

/* What a man stepping out of a car's way keeps his middle from: each of his crew's other men (APART_M from his middle
   and from his reach ahead of it, KEEP_REACH_M: a gun man kneeling at a wheel has his arms and gun on its nut; and
   from his own way out of a car's way, where it takes him: two men never step to the same place; where there is no
   such room, BODY_APART_M from his middle: their bodies apart) and each wheel lying on the ground (its radius and
   WHEEL_KEEP_M from its centre: his feet off it). */
typedef struct Keep {
    float a[3], b[3]; /* the set's x, 0, z: from a to b (a wheel: b its centre too) */
    float room;       /* how far (a wheel's; a man's: Others.men_room) */
    int who;          /* the man's role, -1 a wheel */
    int reach;        /* 1: a man's middle (a) and his reach (b) */
} Keep;

/* The crew's men and wheels a man stepping out of a car's way keeps clear of, and where he stands now. */
typedef struct Others {
    const Keep *keeps;
    int n, self;    /* how many; his own role (his own keeps are not ones) */
    float men_room; /* m: kept from the other men (0: the wheels' keeps only) */
    int reach;      /* 1: and from their reach (Keep.reach) */
    float from[2];  /* his place now (the set's x, z) */
} Others;

/* The room o's man keeps from keep k (0: none). */
static float keep_room(const Others *o, const Keep *k) {
    return k->who == o->self ? 0.0f : k->who >= 0 ? o->men_room : k->room;
}

/* Place p's distance from keep k as o's man counts it (a man's reach or not). */
static float keep_dist(const Others *o, const Keep *k, const float p[3]) {
    return k->reach && !o->reach ? v3_dist(k->a, p) : seg_point_dist(k->a, k->b, p);
}

/* 1 when place c (the set's x, z) keeps the room of each of o's keeps. */
static int clear_of_keeps(const Others *o, const float c[2]) {
    float p[3] = {c[0], 0.0f, c[1]};
    int k;
    for (k = 0; k < o->n; k++) {
        const Keep *kp = &o->keeps[k];
        if (keep_dist(o, kp, p) < keep_room(o, kp)) return 0;
    }
    return 1;
}

/* 1 when his way from where he stands to place c keeps the room of each of o's keeps he is out of now (YIELD_PATH
   places along it: his step out of a car's way never through a wheel lying there or another man). */
static int way_clear(const Others *o, const float c[2]) {
    float from[3] = {o->from[0], 0.0f, o->from[1]}, p[3];
    int k, s;
    for (k = 0; k < o->n; k++) {
        const Keep *kp = &o->keeps[k];
        float room = keep_room(o, kp);
        if (room <= 0.0f || keep_dist(o, kp, from) < room) continue;
        for (s = 1; s < YIELD_PATH; s++) {
            float u = (float)s / (float)YIELD_PATH;
            p[0] = from[0] + (c[0] - from[0]) * u;
            p[1] = 0.0f;
            p[2] = from[2] + (c[1] - from[2]) * u;
            if (keep_dist(o, kp, p) < room) return 0;
        }
    }
    return 1;
}

/* Keep k from world places a and b (their x, z), room and who. */
static void keep_set(const Inst *in, Keep *k, const float a[3], const float b[3], float room, int who) {
    float q[2];
    ground_to_set(in, a[0], a[2], q);
    k->a[0] = q[0], k->a[1] = 0.0f, k->a[2] = q[1];
    ground_to_set(in, b[0], b[2], q);
    k->b[0] = q[0], k->b[1] = 0.0f, k->b[2] = q[1];
    k->room = room;
    k->who = who;
}

/* The keeps of crew in this frame (Keep): its men drawn, their ways out of the cars' ways (way: each one's keep of it,
   -1 none) and its wheels resting on the ground. Returns their count. */
static int crew_keeps(const Inst *in, Keep keeps[KEEPS_MAX], int way[ROLES_MAX]) {
    float reach[3];
    int r, o, n = 0;
    for (r = 0; r < g_set.nroles; r++) {
        const Man *m = &in->man[r];
        Keep *k;
        way[r] = -1;
        if (!m->on) continue;
        v3_scale(reach, m->face, KEEP_REACH_M);
        v3_add(reach, reach, m->centre);
        keeps[n].reach = 1;
        keep_set(in, &keeps[n++], m->centre, reach, APART_M, r);
        /* (from where he is to where his step takes him: Inst.yield_to) */
        way[r] = n;
        keeps[n].reach = 0;
        k = &keeps[n++];
        keep_set(in, k, m->centre, m->centre, APART_M, r);
        k->b[0] += in->yield_to[r][0] - in->yield[r][0];
        k->b[2] += in->yield_to[r][1] - in->yield[r][1];
    }
    for (o = 0; o < OBJS; o++) {
        int aw = in->mirror ? ((o & 3) ^ 1) : (o & 3);
        float rad = in->v.tyre_r[aw] > 0.0f ? in->v.tyre_r[aw] : g_set.has_tyre ? g_set.tyre[0] : 0.3f;
        if (in->ostate[o] != 1 || in->ohold[o] >= 0) continue;
        keeps[n].reach = 0;
        keep_set(in, &keeps[n++], in->oplace[o] + 12, in->oplace[o] + 12, rad + WHEEL_KEEP_M, -1);
    }
    return n;
}

/* The place on the ring rad round man place q (the set's x, z) farthest from car way first that none of the n cars'
   ways reaches, within his box's ends and short of lane_x (a place on the ring past it taken at lane_x: the strip
   along the fast lane looked at too, never missed between two of the ring's places), and with o (NULL: none) clear
   of his crew's other men and their ways and of its wheels on the ground, his way there too (clear_of_keeps,
   way_clear). 1 found (to). */
static int ring_place(const CarWay *ways, int n, int first, const float lim[3], int has_lim, float lane_x,
                      const Others *o, const float q[2], float rad, float to[2]) {
    float best = -INF, away[2] = {q[0] - ways[first].c[0][0], q[1] - ways[first].c[0][1]};
    float len = hypotf(away[0], away[1]);
    int j;
    for (j = 0; j < YIELD_DIRS; j++) {
        float a = 6.28318531f * (float)j / (float)YIELD_DIRS, c[2], score;
        c[0] = q[0] + rad * cosf(a);
        c[1] = q[1] + rad * sinf(a);
        c[0] = minf(c[0], lane_x);
        if (has_lim && (c[1] > lim[1] - BOX_KEEP_M || c[1] < lim[2] + BOX_KEEP_M)) continue;
        if (any_reaches(ways, n, c)) continue;
        if (o && (!clear_of_keeps(o, c) || !way_clear(o, c))) continue;
        score = len > 1e-4f ? (cosf(a) * away[0] + sinf(a) * away[1]) / len : 0.0f;
        if (score > best) {
            best = score;
            to[0] = c[0];
            to[1] = c[1];
        }
    }
    return best > -INF;
}

/* Man place q (the set's x, z) moved to the nearest place none of the n cars' ways reaches (rings of places round
   him, YIELD_FAR_M at most; on a ring the one farthest from the first car that reaches him: he steps back from it),
   within his box's ends, short of lane_x and clear of his crew's other men and its wheels on the ground, his way there
   too (o: ring_place), else with only BODY_APART_M from the men's middles, else clear of its wheels only, else the
   nearest of those places whatever they are. Returns the way that moved him (-1: none reaches him, or no such place
   near: he stays). */
static int clear_of_all(const CarWay *ways, int n, const float lim[3], int has_lim, float lane_x, const Others *o,
                        float q[2]) {
    static const float men_room[3] = {APART_M, BODY_APART_M, 0.0f};
    Others keep = *o;
    int k, first = -1, ring, pass;
    for (k = 0; k < n && first < 0; k++)
        if (reaches(&ways[k], q)) first = k;
    if (first < 0) return -1;
    for (pass = 0; pass < 4; pass++) {
        if (pass < 3) keep.men_room = men_room[pass];
        keep.reach = pass == 0;
        for (ring = 1; ring * YIELD_RING_M <= YIELD_FAR_M + 1e-4f; ring++) {
            float to[2];
            if (!ring_place(ways, n, first, lim, has_lim, lane_x, pass < 3 ? &keep : NULL, q, ring * YIELD_RING_M, to))
                continue;
            q[0] = to[0];
            q[1] = to[1];
            return ways[first].why;
        }
    }
    return -1;
}

/* Man place q (the set's x, z) moved to his place out of a car's way chosen last frame (to: from q), kept while the
   first way that reaches him at q is a car's coming in too fast for its mark (CarWay.fast) and none reaches that
   place, within his box's ends, short of lane_x and clear of his crew's other men's bodies (BODY_APART_M from their
   middles and their ways) and of its wheels on the ground: a man keeps to the place he chose, never turning back and
   forth as such a car's way swings about (its late braking, its slide). Returns its why (-1: not kept, q unchanged). */
static int kept_place(const CarWay *ways, int n, const float lim[3], int has_lim, float lane_x, const Others *o,
                      const float to[2], float q[2]) {
    float c[2] = {q[0] + to[0], q[1] + to[1]};
    Others keep = *o;
    int k = 0;
    while (k < n && !reaches(&ways[k], q)) k++;
    if (k == n || !ways[k].fast || hypotf(to[0], to[1]) < 1e-4f || c[0] > lane_x + 1e-4f) return -1;
    if (has_lim && (c[1] > lim[1] - BOX_KEEP_M || c[1] < lim[2] + BOX_KEEP_M)) return -1;
    keep.men_room = BODY_APART_M;
    keep.reach = 0;
    if (any_reaches(ways, n, c) || !clear_of_keeps(&keep, c)) return -1;
    q[0] = c[0];
    q[1] = c[1];
    return ways[k].why;
}

/* Man place q (the set's x, z) moved out of car way cw: at each of its places that reaches him, out of its side he is
   on (as it is now) or behind its way, the shorter that keeps him in his box and short of lane_x (no clear place near:
   clear_of_all). */
static void clear_of(const CarWay *cw, const float lim[3], int has_lim, float lane_x, float q[2]) {
    float r0[2] = {q[0] - cw->c[0][0], q[1] - cw->c[0][1]}, side, e = YIELD_BODY_M + YIELD_CLEAR_M;
    int k;
    side = r0[0] * cw->ax[0][0] + r0[1] * cw->ax[0][1] < 0.0f ? -1.0f : 1.0f;
    for (k = 0; k <= YIELD_STEPS; k++) {
        float r[2] = {q[0] - cw->c[k][0], q[1] - cw->c[k][1]}, u[2][2], amt[2], best = INF, to[2];
        int j, pick = -1;
        if (fabsf(r[0] * cw->ax[k][0] + r[1] * cw->ax[k][1]) >= cw->hx + e ||
            fabsf(r[0] * cw->az[k][0] + r[1] * cw->az[k][1]) >= cw->hz + e)
            continue;
        u[0][0] = side * cw->ax[k][0];
        u[0][1] = side * cw->ax[k][1];
        u[1][0] = cw->back[0];
        u[1][1] = cw->back[1];
        for (j = 0; j < 2; j++) {
            amt[j] = maxf(0.0f, clear_along(cw, k, q, u[j]));
            to[0] = q[0] + u[j][0] * amt[j];
            to[1] = q[1] + u[j][1] * amt[j];
            if (in_box(lim, has_lim, to) && to[0] <= lane_x && amt[j] < best) best = amt[j], pick = j;
        }
        if (pick < 0) pick = amt[0] <= amt[1] ? 0 : 1;
        q[0] += u[pick][0] * amt[pick];
        q[1] += u[pick][1] * amt[pick];
        q[0] = minf(q[0], lane_x);
        if (has_lim) {
            q[0] = minf(q[0], lim[0] - BOX_KEEP_M);
            q[1] = clampf(q[1], lim[2] + BOX_KEEP_M, lim[1] - BOX_KEEP_M);
        }
    }
}

/* The order the men choose their steps out of the cars' ways in this frame (order: their roles): the nearest the middle
   of a car whose way reaches him first, the men not reached last; a man farther from it keeps clear of where the
   nearer ones step (Others), so he makes room for them: the men down the car's side step back the farther, the man
   nearer its middle never past them. */
static void yield_order(const Inst *in, const CarWay *ways, int n, int order[ROLES_MAX]) {
    float key[ROLES_MAX];
    int r, i, k;
    for (r = 0; r < g_set.nroles; r++) {
        const Man *m = &in->man[r];
        float q[2];
        key[r] = INF;
        order[r] = r;
        if (!m->on) continue;
        ground_to_set(in, m->centre[0], m->centre[2], q);
        q[0] -= in->yield[r][0];
        q[1] -= in->yield[r][1];
        for (k = 0; k < n; k++)
            if (reaches(&ways[k], q)) key[r] = minf(key[r], hypotf(q[0] - ways[k].c[0][0], q[1] - ways[k].c[0][1]));
    }
    for (i = 1; i < g_set.nroles; i++) {
        for (k = i; k > 0 && key[order[k]] < key[order[k - 1]]; k--) {
            r = order[k];
            order[k] = order[k - 1];
            order[k - 1] = r;
        }
    }
}

/* Each man's step out of the moving cars' ways this frame (Inst.yield: towards where they will not reach him, and
   where none of his crew's other men or wheels on the ground is, at YIELD_OUT_MS; from a car too fast for its mark at
   YIELD_RUN_MS, to the place he chose kept while it stays so, kept_place; back at YIELD_BACK_MS once they have
   passed), from his place last frame less his last step. */
void feet_yields(Inst *in) {
    CarWay ways[YIELD_CARS];
    Keep keeps[KEEPS_MAX];
    Others oth;
    int way[ROLES_MAX], order[ROLES_MAX];
    float lim[3], ends[2], dt = clampf(in->v.now - in->yield_t, 0.0f, 0.1f), lane_x;
    int i, n = 0, has_lim = crew_box_limits(in, lim, ends);
    lane_x = yield_lane_x(in, lim, has_lim);
    /* (each car once: its own instance's motion; a mate's car is its owner's) */
    for (i = 0; i < g_ninst && n < YIELD_CARS; i++) {
        const Inst *o = inst_at(i, 0);
        if (o) n += car_way(in, o, &ways[n]);
    }
    in->yield_t = in->v.now;
    /* (the men's places now, their steps out of the cars' ways in: each steps where the others are not, in
       yield_order) */
    oth.keeps = keeps;
    oth.n = crew_keeps(in, keeps, way);
    oth.men_room = APART_M;
    oth.reach = 1;
    yield_order(in, ways, n, order);
    for (i = 0; i < g_set.nroles; i++) {
        const int r = order[i];
        const Man *m = &in->man[r];
        float q[2], base[2], tgt[2], d[2], len, cur, step, lx, out_ms = YIELD_OUT_MS;
        int k, why = -1;
        if (!m->on) {
            in->yield[r][0] = in->yield[r][1] = 0.0f;
            in->yield_to[r][0] = in->yield_to[r][1] = 0.0f;
            continue;
        }
        ground_to_set(in, m->centre[0], m->centre[2], q);
        oth.from[0] = q[0], oth.from[1] = q[1], oth.self = r;
        base[0] = q[0] - in->yield[r][0];
        base[1] = q[1] - in->yield[r][1];
        q[0] = base[0];
        q[1] = base[1];
        /* (never nearer the fast lane than lane_x, unless his clips have him nearer: then no nearer than they do) */
        lx = maxf(lane_x, base[0]);
        for (k = 0; k < n; k++)
            if (ways[k].fast && reaches(&ways[k], q)) out_ms = YIELD_RUN_MS;
        why = kept_place(ways, n, lim, has_lim, lx, &oth, in->yield_to[r], q);
        if (why < 0) why = clear_of_all(ways, n, lim, has_lim, lx, &oth, q);
        for (k = 0; why < 0 && k < n; k++) {
            float was[2] = {q[0], q[1]};
            if (!reaches(&ways[k], q)) continue;
            clear_of(&ways[k], lim, has_lim, lx, q);
            if (hypotf(q[0] - was[0], q[1] - was[1]) > 1e-3f) why = ways[k].why;
        }
        tgt[0] = q[0] - base[0];
        tgt[1] = q[1] - base[1];
        /* (where he steps to, for the men after him: his way's keep) */
        in->yield_to[r][0] = tgt[0];
        in->yield_to[r][1] = tgt[1];
        keeps[way[r]].b[0] = q[0];
        keeps[way[r]].b[2] = q[1];
        d[0] = tgt[0] - in->yield[r][0];
        d[1] = tgt[1] - in->yield[r][1];
        len = hypotf(d[0], d[1]);
        cur = hypotf(in->yield[r][0], in->yield[r][1]);
        step = minf((hypotf(tgt[0], tgt[1]) > cur ? out_ms : YIELD_BACK_MS) * dt, len * dt / YIELD_EASE_S);
        if (len > step && len > 1e-6f) {
            d[0] *= step / len;
            d[1] *= step / len;
        }
        in->yield[r][0] += d[0];
        in->yield[r][1] += d[1];
        cur = hypotf(in->yield[r][0], in->yield[r][1]);
        if (cur > in->yield_most[r] && why >= 0) {
            in->yield_most[r] = cur;
            in->yield_most_t[r] = in->v.now;
            in->yield_why[r] = why;
        }
    }
}

/* His step out of the cars' ways added to his anchor's move d (the set's frame) at the frame's clock. */
void feet_yield_apply(const Inst *in, int r, float t, float d[3]) {
    if (fabsf(t - in->v.now) > 1e-4f) return;
    d[0] += in->yield[r][0];
    d[2] += in->yield[r][1];
}

/* Port tool (journal): each man's longest step out of a car's way this stop. */
void feet_report(const Inst *in, int slot) {
    static const char *const why[3] = {"the car coming in", "the car leaving", "a neighbour's car"};
    int r, n = 0;
    for (r = 0; r < g_set.nroles; r++) {
        if (!(in->yield_most[r] > YIELD_SAY_M)) continue;
        n++;
        crew_say("pitcrew: crew %d bodies:   %s stepped out of %s's way %.0f mm at t=%.2f", slot, g_set.role[r].name,
                 why[in->yield_why[r]], in->yield_most[r] * 1000.0f, in->yield_most_t[r]);
    }
    if (!n) crew_say("pitcrew: crew %d bodies: no man stepped out of a car's way", slot);
}

/* ---- the feet ---- */

/* Where a kept foot's ball is to be now (world): where it came down, or on its step's way there (lifted halfway);
   height: its clip's (y, the world's). */
static void foot_target(const FootKeep *f, float now, float y, float out[3]) {
    if (f->step_t >= 0.0f) {
        float u = clampf((now - f->step_t) / FOOT_STEP_S, 0.0f, 1.0f);
        v3_lerp(out, f->from, f->w, smooth01(u));
        out[1] = y + FOOT_STEP_UP_M * sinf(3.14159265f * u);
        return;
    }
    v3_copy(out, f->w);
    out[1] = y;
}

/* Man m's feet kept where they came down (g_world just posed, his model placed): each foot's leg bent so its ball
   stays put on the ground while his clip has it down; a step of its own (the other foot down) once it would be more
   than FOOT_STEP_M from his clip's, coming down where his clip's is going; a foot lifted by his clip back to it. */
void feet_keep(const Inst *in, Man *m) {
    float now = in->v.now, inv[16], fwd[3], vel[3] = {0.0f, 0.0f, 0.0f}, dt;
    int i, a, first = m->foot_next & 1;
    if (g_set.hips < 0 || g_set.leg[0][0] < 0 || g_set.leg[1][0] < 0 || g_set.body_bone[BB_BALL_L] < 0 ||
        g_set.body_bone[BB_BALL_R] < 0)
        return;
    dt = now - m->foot_t;
    if (dt < 0.0f || dt > FOOT_GAP_S) {
        memset(m->foot, 0, sizeof(m->foot));
        m->foot[0].step_t = m->foot[1].step_t = m->foot[0].free_t = m->foot[1].free_t = -1.0f;
    } else if (dt > 1e-4f) {
        v3_sub(vel, m->model + 12, m->foot_o);
        v3_scale(vel, vel, 1.0f / dt);
    }
    m->foot_t = now;
    v3_copy(m->foot_o, m->model + 12);
    m_inv(inv, m->model);
    v3_copy(fwd, g_world + g_set.hips * 16 + 8);
    fwd[1] = 0.0f;
    if (!v3_made_unit(fwd, 1e-6f)) v3_set(fwd, 0.0f, 0.0f, 1.0f);
    /* (the foot that did not step last looked at first, the steps over this frame ended first: a foot left behind steps
       in its turn, never kept waiting while the other one steps again and again) */
    for (a = 0; a < 2; a++) {
        if (m->foot[a].step_t >= 0.0f && now - m->foot[a].step_t >= FOOT_STEP_S) m->foot[a].step_t = -1.0f;
    }
    for (i = 0; i < 2; i++) {
        FootKeep *f;
        const float *ball;
        a = i ^ first;
        f = &m->foot[a];
        ball = g_world + g_set.body_bone[BB_BALL_L + a] * 16 + 12;
        float wb[3], tgt[3], at[3], d[3], far;
        m_point(m->model, ball, wb);
        if (ball[1] > FOOT_DOWN_M) {
            if (f->down) {
                v3_copy(f->free_d, f->d);
                f->free_t = now;
                f->down = 0;
                f->step_t = -1.0f;
            }
            if (f->free_t >= 0.0f && now - f->free_t < FOOT_FREE_S) {
                v3_scale(d, f->free_d, 1.0f - (now - f->free_t) / FOOT_FREE_S);
                limb_reach(g_set.leg[a], d, fwd, KNEE_BEND_MAX);
            }
            continue;
        }
        if (!f->down) {
            f->down = 1;
            v3_copy(f->w, wb);
            f->step_t = f->free_t = -1.0f;
            v3_set(f->d, 0.0f, 0.0f, 0.0f);
            continue;
        }
        if (f->step_t >= 0.0f && now - f->step_t >= FOOT_STEP_S) f->step_t = -1.0f;
        foot_target(f, now, wb[1], tgt);
        far = hypotf(tgt[0] - wb[0], tgt[2] - wb[2]);
        if (f->step_t < 0.0f && far > FOOT_FAR_M) {
            /* (his place jumped: the foot where his clip has it) */
            v3_copy(f->w, wb);
            v3_copy(tgt, wb);
        } else if (f->step_t < 0.0f && far > FOOT_STEP_M && m->foot[a ^ 1].step_t < 0.0f) {
            /* a step of its own: from where it is down to where his clip's will be as it comes down */
            float ahead[3];
            v3_scale(ahead, vel, FOOT_LEAD * FOOT_STEP_S);
            ahead[1] = 0.0f;
            if (v3_len(ahead) > FOOT_AHEAD_M) v3_scale(ahead, ahead, FOOT_AHEAD_M / v3_len(ahead));
            v3_copy(f->from, f->w);
            v3_add(f->w, wb, ahead);
            f->step_t = now;
            m->foot_next = a ^ 1;
        }
        m_point(inv, tgt, at);
        v3_sub(d, at, ball);
        if (v3_len(d) > FOOT_STILL_M) limb_reach(g_set.leg[a], d, fwd, KNEE_BEND_MAX);
        v3_copy(f->d, d);
    }
}
