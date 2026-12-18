/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* What the men's hands hold, kept in their hands as the game draws them (a port feature: docs/PORTING.md, "Animated
   pit crew"). The pack's clips have a man's tools, wheels and pieces in his hands (its generator puts them
   together: tools/pitcrew/holds.py) and say when each hand holds what (crew.ini HoldL=, HoldR=). The port then moves
   what the clips do not: a step blended from the last one (a tool's place drawn straight across while the arms turn),
   his life's turns of his chest and shoulders (crew_life.c), his jobs' reach to the real car (the gun on the real nut,
   the nozzle on the real filler, the lance in the real valve: crew_jobs.c), a wheel moved onto the real car's hub and a
   piece onto the real car (crew_frame.c, crew_jobs.c). Each hand that holds something is brought back onto it by its
   arm, where its clip has it on the thing as the thing is drawn: on a node of his own as he is posed (crew.c
   man_pose), on a wheel or a piece once they are drawn, after every man (jobs_frame), his arm's palettes turned
   with it then. */
#include "crew.h"

#include "common.h"
#include "crewtrolley.h"
#include "gmt.h"
#include "scalar.h"
#include "shaders.h"
#include "spin.h"
#include "third_party/cgltf.h"
#include "vec3.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "crew_internal.h"

#define HOLD_EASE_S 0.12f /* s of a clip: a hand comes onto what it holds over this before its span, leaves it after */
#define HOLD_FAR_M 0.20f  /* m: a hand this far from where it holds a thing as drawn is not brought there */
#define HOLD_FULL 0.999f  /* a hold this firm is measured (port tool) */
#define HOLD_OFF_M 0.01f  /* m: a fist this far from where its clip has it on the thing is off it (port tool) */
#define CAR_FAR_M 0.30f   /* m: a hand on the car's body brought onto the real car's nearest point this near */
#define CAR_PALM_M 0.03f  /* m: his fist's middle this far out of the car's surface (a flat palm on it) */
#define CAR_OFF_M 0.05f   /* m: a hand on the car farther than this from any surface of it is off it (port tool) */

/* Test word "crewholdoff" (port tool): the hands left as the clips and the port's other moves have them, measured. */
int g_hold_off;

void crew_test_hold(int off) {
    g_hold_off = off != 0;
}

/* ---- crew.ini ---- */

/* A role's thing by its node's name: its index in Role.hold_names, added when new; -1 when there is no room. */
static int hold_thing(Role *ro, const char *name) {
    int k;
    for (k = 0; k < ro->nthings; k++) {
        if (strcmp(ro->hold_names[k], name) == 0) return k;
    }
    if (ro->nthings >= HOLD_THINGS) return -1;
    str_copy(ro->hold_names[ro->nthings], sizeof(ro->hold_names[0]), name);
    ro->hold_node[ro->nthings] = -1;
    return ro->nthings++;
}

/* HoldL=, HoldR= (hand 0 the left, 1 the right): <node>,<clip>@<from>-<to>,... (each clip's own seconds). */
void hold_line(Role *ro, int hand, const char *val) {
    const char *p = val, *c = strchr(val, ',');
    char name[64];
    int thing;
    if (!c || (size_t)(c - p) >= sizeof(name)) return;
    memcpy(name, p, (size_t)(c - p));
    name[c - p] = 0;
    thing = hold_thing(ro, str_trim(name));
    if (thing < 0) return;
    for (p = c + 1; *p; p = c ? c + 1 : p + strlen(p)) {
        char item[96], *at;
        float a, b;
        size_t n;
        int clip;
        c = strchr(p, ',');
        n = c ? (size_t)(c - p) : strlen(p);
        if (n >= sizeof(item)) continue;
        memcpy(item, p, n);
        item[n] = 0;
        at = strchr(item, '@');
        if (!at || sscanf(at + 1, "%f-%f", &a, &b) != 2) continue;
        *at = 0;
        clip = clip_index(str_trim(item));
        if (clip < 0 || !LIST_ROOM(ro->hold, ro->hold_cap, ro->nhold + 1)) continue;
        ro->hold[ro->nhold].clip = (short)clip;
        ro->hold[ro->nhold].hand = (unsigned char)hand;
        ro->hold[ro->nhold].thing = (unsigned char)thing;
        ro->hold[ro->nhold].a = a;
        ro->hold[ro->nhold].b = b;
        ro->nhold++;
    }
}

/* The things' nodes in the model (a thing not there: its spans left out; "car", the car's own body: HOLD_CAR_NODE). */
void hold_nodes(const cgltf_data *d, Role *ro, const char *set) {
    int k;
    for (k = 0; k < ro->nthings; k++) {
        if (strcmp(ro->hold_names[k], "car") == 0) {
            ro->hold_node[k] = HOLD_CAR_NODE;
            continue;
        }
        ro->hold_node[k] = node_named(d, ro->hold_names[k]);
        if (ro->hold_node[k] < 0)
            crew_say("pitcrew: set %s: role %s: Hold: no node %s in the model", set, ro->name, ro->hold_names[k]);
    }
}

void hold_free(Role *ro) {
    free(ro->hold);
    ro->hold = 0;
    ro->nhold = ro->hold_cap = 0;
}

/* ---- what a hand holds now ---- */

/* Hand s's hold in clip c at its time ct: the thing (-1 none) and how firmly, eased in over HOLD_EASE_S before a span
   and out after it (a span from the clip's start or to its end holds there: the step before or after goes on with
   it); the firmest of its spans. */
static int clip_hold_at(const Role *ro, int s, int c, float ct, float *w) {
    int k, thing = -1;
    *w = 0.0f;
    for (k = 0; k < ro->nhold; k++) {
        const HoldSpan *h = &ro->hold[k];
        float in, out, f;
        if (h->hand != s || h->clip != c || ro->hold_node[h->thing] == -1) continue;
        in = ct >= h->a ? 1.0f : smooth01((ct - h->a + HOLD_EASE_S) / HOLD_EASE_S);
        out = ct <= h->b ? 1.0f : smooth01((h->b + HOLD_EASE_S - ct) / HOLD_EASE_S);
        f = minf(in, out);
        if (f > *w) {
            *w = f;
            thing = h->thing;
        }
    }
    return thing;
}

/* The hand (hand) in the frame of a node (node) as clip c has them at its time ct: node^-1 x hand (the car's body,
   no node: the hand's own frame, unused). */
static void hold_rel(int c, float ct, int node, int hand, float out[16]) {
    float N[16], Ni[16], H[16];
    if (node < 0) {
        memset(out, 0, 16 * sizeof(float));
        out[0] = out[5] = out[10] = out[15] = 1.0f;
        return;
    }
    node_world(c, ct, node, N);
    node_world(c, ct, hand, H);
    m_inv(Ni, N);
    m_mul(out, Ni, H);
}

/* Hand s's hold now: in his step's clip, and in his last step's while his pose is blended from it (bw: the blend's
   weight, crew.c man_pose; that step's clip as prev_pose plays it), the same thing's hold blended between the two, or
   the firmer one's. Returns the thing (-1 none), with how firmly and the hand in its node's frame. */
static int hold_now(const Role *ro, const Seg *seg, int cur, float now, float bw, int s, float *w, float rel[16]) {
    const int hand = g_set.arm[s][2];
    float ct = 0.0f, cp = 0.0f, wc = 0.0f, wp = 0.0f, rp[16];
    int c = seg_clip(ro, &seg[cur], now, &ct), pc = -1, tc = -1, tp = -1;
    if (c >= 0) tc = clip_hold_at(ro, s, c, ct, &wc);
    if (cur > 0 && bw < 1.0f) {
        Seg p = seg[cur - 1];
        float t = seg[cur].a;
        if (k_loop[p.step]) {
            p.b = INF;
            t = now;
        }
        pc = seg_clip(ro, &p, t, &cp);
        if (pc >= 0) tp = clip_hold_at(ro, s, pc, cp, &wp);
    } else {
        bw = 1.0f;
    }
    if (tc >= 0) hold_rel(c, ct, ro->hold_node[tc], hand, rel);
    if (tp >= 0) hold_rel(pc, cp, ro->hold_node[tp], hand, rp);
    if (tc >= 0 && tc == tp) {
        m_blend(rel, rp, rel, bw);
        *w = wp + (wc - wp) * bw;
        return tc;
    }
    if (tc >= 0 && wc * bw >= wp * (1.0f - bw)) {
        *w = wc * bw;
        return tc;
    }
    if (tp >= 0) {
        memcpy(rel, rp, sizeof(rp));
        *w = wp * (1.0f - bw);
        return tp;
    }
    *w = 0.0f;
    return -1;
}

/* ---- the hand brought onto it ---- */

/* The hand H's place as a hold of weight q takes it towards T (both his data frame): its turn from its own towards
   T's, its fist (fist: the fist's middle in the hand's frame) that far from its own towards T's. */
static void hold_goal(const float H[16], const float T[16], float q, const float fist[3], float goal[16]) {
    float a[3], b[3], f[3], d[3];
    m_blend(goal, H, T, q);
    v3_point(a, H, fist);
    v3_point(b, T, fist);
    v3_lerp(f, a, b, q);
    v3_turn(d, goal, fist);
    v3_sub(goal + 12, f, d);
}

/* Whether the hand H can be brought to T: its fist within HOLD_FAR_M of where T has it. */
static int hold_near(const float H[16], const float T[16], const float fist[3]) {
    float a[3], b[3];
    v3_point(a, H, fist);
    v3_point(b, T, fist);
    return v3_dist(a, b) <= HOLD_FAR_M;
}

/* How far a hand's fist is from T's (m) and how much its turn is off T's (degrees). */
static float hold_off(const float H[16], const float T[16], const float fist[3], float *turn) {
    float a[3], b[3], tr = 0.0f;
    int k;
    v3_point(a, H, fist);
    v3_point(b, T, fist);
    for (k = 0; k < 3; k++) tr += H[4 * k] * T[4 * k] + H[4 * k + 1] * T[4 * k + 1] + H[4 * k + 2] * T[4 * k + 2];
    *turn = acosf(clampf(0.5f * (tr - 1.0f), -1.0f, 1.0f)) * 57.29578f;
    return v3_dist(a, b);
}

/* Port tool (journal): hand s of man r on its thing (T: where its clip has the hand on it as drawn; H the hand as
   drawn), counted while it holds firmly. */
static void hold_tally(Inst *in, int r, int s, const float H[16], const float T[16], float w, int reached) {
    const Man *m = &in->man[r];
    HoldHit *h = &in->chk.hold[r][s][m->hold_thing[s]];
    float turn, d;
    if (w < HOLD_FULL) return;
    d = hold_off(H, T, g_set.fist[s], &turn);
    h->n++;
    h->far += !reached;
    if (d > HOLD_OFF_M) h->over++;
    if (turn > h->turn) h->turn = turn;
    if (d > h->most) {
        h->most = d;
        h->t = in->v.now;
        h->step = (short)m->hold_step;
    }
}

/* Man r's hands on what they hold as he is posed (g_world, after his jobs' reach; seg[cur] his step, bw the blend
   from the last one): each hand on a node of his own brought onto it now by its arm, his hand's turn then T's (the
   nodes under it placed again); on a wheel or a piece, later (crew_hold_frame): his arms kept for it. */
void hold_pose(Inst *in, const Role *ro, int r, Man *m, const Seg *seg, int cur, float bw, int slot) {
    int s, k;
    m->hold_step = seg[cur].step;
    for (s = 0; s < 2; s++) {
        const int *arm = g_set.arm[s];
        float w, T[16], goal[16], delta[3];
        int thing, nd, reached = 0;
        m->hold_kind[s] = HOLD_NONE;
        if (arm[0] < 0 || arm[1] < 0 || arm[2] < 0 || g_set.hips < 0 || !ro->nhold) continue;
        thing = hold_now(ro, seg, cur, in->v.now, bw, s, &w, m->hold_rel[s]);
        if (thing < 0 || !(w > 0.0f)) continue;
        nd = ro->hold_node[thing];
        m->hold_thing[s] = (unsigned char)thing;
        m->hold_w[s] = w;
        m->hold_kind[s] = nd == HOLD_CAR_NODE                             ? HOLD_CAR
                          : nd == ro->wheel_node || nd == ro->wheel_node2 ? HOLD_WHEEL
                          : nd == ro->piece_node                          ? HOLD_PIECE
                                                                          : HOLD_OWN;
        if (m->hold_kind[s] == HOLD_CAR) continue;
        if (m->hold_kind[s] != HOLD_OWN) {
            memcpy(m->hold_node[s], g_world + nd * 16, sizeof(m->hold_node[s]));
            continue;
        }
        m_mul(T, g_world + nd * 16, m->hold_rel[s]);
        if (!g_hold_off && hold_near(g_world + arm[2] * 16, T, g_set.fist[s])) {
            float *H = g_world + arm[2] * 16;
            hold_goal(H, T, w, g_set.fist[s], goal);
            v3_sub(delta, goal + 12, H + 12);
            arm_reach(arm, delta);
            for (k = 0; k < 3; k++) memcpy(H + 4 * k, goal + 4 * k, 3 * sizeof(float));
            under_place(arm[2]);
            reached = 1;
        }
        if (JOURNAL(slot)) hold_tally(in, r, s, g_world + arm[2] * 16, T, w, reached || g_hold_off);
    }
    for (s = 0; s < 2; s++) {
        for (k = 0; k < 3 && g_set.arm[s][k] >= 0; k++)
            memcpy(m->hold_arm[s][k], g_world + g_set.arm[s][k] * 16, sizeof(m->hold_arm[s][k]));
    }
    if (g_set.hips >= 0) v3_copy(m->hold_hips, g_world + g_set.hips * 16 + 12);
}

/* ---- the hands on the wheels and pieces as drawn ---- */

/* A wheel's node as drawn (D) turned about its axle (the node's x) as his clip has it (N): a wheel is round, and a hand
   on it is where his clip has it on it whatever the turn the drawn wheel stopped at (a car's wheel as it came in, one
   rolled off by another man). */
static void wheel_as_posed(const float D[16], const float N[16], float out[16]) {
    float a[3], b[3], c[3], Q[9], k, f;
    int i, j;
    v3_copy(a, N);
    v3_copy(b, D);
    memcpy(out, D, 16 * sizeof(float));
    if (!v3_made_unit(a, 1e-6f) || !v3_made_unit(b, 1e-6f)) return;
    k = v3_dot(a, b);
    if (k < -0.99f) return;
    /* Q: the least turn from N's axle to D's (Rodrigues, c = a x b): I + [c] + [c]^2 / (1 + k) */
    v3_cross(c, a, b);
    f = 1.0f / (1.0f + k);
    Q[0] = 1.0f - (c[1] * c[1] + c[2] * c[2]) * f;
    Q[1] = c[2] + c[0] * c[1] * f;
    Q[2] = -c[1] + c[0] * c[2] * f;
    Q[3] = -c[2] + c[0] * c[1] * f;
    Q[4] = 1.0f - (c[0] * c[0] + c[2] * c[2]) * f;
    Q[5] = c[0] + c[1] * c[2] * f;
    Q[6] = c[1] + c[0] * c[2] * f;
    Q[7] = -c[0] + c[1] * c[2] * f;
    Q[8] = 1.0f - (c[0] * c[0] + c[1] * c[1]) * f;
    /* (column-major: Q's column j is Q[3j..3j+2]; out's column j = Q x N's column j) */
    for (j = 0; j < 3; j++) {
        for (i = 0; i < 3; i++)
            out[4 * j + i] = Q[i] * N[4 * j] + Q[3 + i] * N[4 * j + 1] + Q[6 + i] * N[4 * j + 2];
    }
}

/* The frame of the node of man r's that holds a wheel, as the wheel his hand s is on is drawn (world): the wheel in
   his hands, else the wheel drawn nearest to where his hand would hold it (lying where a man left it, on its hub);
   *wheel: its wheel (LF RF LR RR as the car's). */
static int hold_wheel(const Inst *in, int r, int s, float P[16], int *wheel) {
    const Man *m = &in->man[r];
    float best = INF, Q[16], T[16], H[16], N[16];
    int o;
    for (o = 0; o < OBJS; o++) {
        if (in->ohold[o] == r && in->ostate[o] == 1) {
            wheel_node_of(in, o & 3, in->oplace[o], P);
            *wheel = o & 3;
            return 1;
        }
    }
    m_mul(H, m->model, m->hold_arm[s][2]);
    m_mul(N, m->model, m->hold_node[s]);
    for (o = 0; o < OBJS; o++) {
        int w = o & 3, aw = in->mirror ? (w ^ 1) : w, st = in->ostate[o];
        const float *place = st == 1 ? in->oplace[o]
                             : (st == 3 || (st == 0 && o < 4)) && in->v.hubw_ok ? in->v.hubw[aw]
                                                                              : NULL;
        float a[3], b[3], d;
        if (!place) continue;
        wheel_node_of(in, w, place, Q);
        wheel_as_posed(Q, N, T);
        m_mul(T, T, m->hold_rel[s]);
        v3_point(a, H, g_set.fist[s]);
        v3_point(b, T, g_set.fist[s]);
        d = v3_dist(a, b);
        if (d < best) {
            best = d;
            memcpy(P, Q, sizeof(Q));
            *wheel = w;
        }
    }
    return best < INF;
}

/* A hand on a wheel (rel: the hand in the wheel node's frame, its axle the frame's x) moved to the same place on the
   real wheel: its fist's way out from the axle scaled by the real tyre's radius over the set's (crew.ini Tyre=), on
   its tread when the clip has it on the set's tread. Before (the coordinator's review of 12 December 2026): the gun
   man's left hand held the set's tyre's tread, open in the air over a smaller real wheel (an Axian's at Brianza_JR). */
static void hold_on_real_wheel(const Inst *in, int w, int s, float rel[16]) {
    int aw = in->mirror ? (w ^ 1) : w;
    float f[3], k;
    if (!g_set.has_tyre || !(in->v.tyre_r[aw] > 0.0f)) return;
    k = in->v.tyre_r[aw] / g_set.tyre[0] - 1.0f;
    v3_point(f, rel, g_set.fist[s]);
    rel[13] += f[1] * k;
    rel[14] += f[2] * k;
}

/* Which part of arm s node nd moves with: 2 its hand (or a node under it), 1 its forearm, 0 its upper arm, -1 none. */
static int arm_part(int nd, const int arm[3]) {
    int k;
    for (k = 2; k >= 0; k--) {
        if (nd == arm[k] || node_under(nd, arm[k])) return k;
    }
    return -1;
}

/* A palette's rows (pal_rows) turned by D: D x M. */
static void rows_turn(float *o, const float D[16]) {
    float M[16], X[16];
    int k;
    memset(M, 0, sizeof(M));
    M[15] = 1.0f;
    for (k = 0; k < 3; k++) {
        M[k] = o[k * 4];
        M[4 + k] = o[k * 4 + 1];
        M[8 + k] = o[k * 4 + 2];
        M[12 + k] = o[k * 4 + 3];
    }
    m_mul(X, D, M);
    pal_rows(o, X);
}

/* Man r's palettes of arm s's bones moved with it: D[k] each part's move (crew.c man_palettes' order). */
static void arm_palettes(Man *m, const Role *ro, int s, const float D[3][16]) {
    int c, b, base = 0;
    for (c = 0; c < ro->nchunk; c++) {
        const Chunk *ch = &g_set.chunks[ro->chunk0 + c];
        for (b = 0; b < ch->nb && !ch->rig; b++) {
            int k = arm_part(ch->node[b], g_set.arm[s]);
            if (k >= 0) rows_turn(m->pal + base + b * 12, D[k]);
        }
        base += ch->nb * 12;
    }
}

/* Hand s of man r on the wheel or piece it holds as drawn (P: the frame of his node that holds it, world; round: a
   wheel, wheel_as_posed). */
static void hold_on_drawn(Inst *in, int r, int s, const float P[16], int wheel, int slot) {
    Man *m = &in->man[r];
    float Mi[16], Pd[16], T[16], X[3][16], goal[16], delta[3], rel[16];
    int k, reached = 0;
    m_inv(Mi, m->model);
    m_mul(Pd, Mi, P);
    memcpy(rel, m->hold_rel[s], sizeof(rel));
    if (wheel >= 0) {
        memcpy(T, Pd, sizeof(T));
        wheel_as_posed(T, m->hold_node[s], Pd);
        hold_on_real_wheel(in, wheel, s, rel);
    }
    m_mul(T, Pd, rel);
    memcpy(X, m->hold_arm[s], sizeof(X));
    if (!g_hold_off && hold_near(X[2], T, g_set.fist[s])) {
        float D[3][16], I[16];
        hold_goal(X[2], T, m->hold_w[s], g_set.fist[s], goal);
        v3_sub(delta, goal + 12, X[2] + 12);
        if (arm_solve(X[0], X[1], X[2], m->hold_hips, delta)) {
            for (k = 0; k < 3; k++) memcpy(X[2] + 4 * k, goal + 4 * k, 3 * sizeof(float));
            for (k = 0; k < 3; k++) {
                m_inv(I, m->hold_arm[s][k]);
                m_mul(D[k], X[k], I);
            }
            arm_palettes(m, &g_set.role[r], s, D);
            memcpy(m->hold_arm[s], X, sizeof(X));
            reached = 1;
        }
    }
    if (JOURNAL(slot)) hold_tally(in, r, s, X[2], T, m->hold_w[s], reached || g_hold_off);
}

/* How far a point of the world is from the car's body as drawn (spin_body_near, CAR_FAR_M at most): the nearest
   point there (q) and its face's normal (n), in the world. */
static float car_near(const Inst *in, const float p[3], float q[3], float n[3]) {
    float Ci[16], pl[3], ql[3], nl[3], d;
    m_inv(Ci, in->v.model_m);
    v3_point(pl, Ci, p);
    d = spin_body_near(in->v.body, in->v.dent_car, in->v.gone, pl, CAR_FAR_M, ql, nl);
    if (d < CAR_FAR_M) {
        v3_point(q, in->v.model_m, ql);
        v3_turn(n, in->v.model_m, nl);
    }
    return d;
}

/* Port tool (journal): a hand on the car's body at its full weight, how far it is left from it (d, m). */
static void car_tally(Inst *in, int r, int s, float d, int reached) {
    HoldHit *h = &in->chk.car[r][s];
    if (in->man[r].hold_w[s] < HOLD_FULL) return;
    h->n++;
    h->far += !reached;
    if (d > CAR_OFF_M) h->over++;
    if (d > h->most) {
        h->most = d;
        h->t = in->v.now;
        h->step = (short)in->man[r].hold_step;
    }
}

/* Hand s of man r lying on the car's body (crew.ini's thing "car": the old piece's man at his end's dents) brought
   onto the real car's nearest surface as it is drawn now, within CAR_FAR_M of his fist: his fist's middle CAR_PALM_M
   out of it along its face's normal, his hand turned as his clip has it. The set's car has its face there where the
   real one may have none (a panel knocked off, another shape): before (the coordinator's review of 12 December 2026)
   his palms pressed the air. */
static void hold_on_car(Inst *in, int r, int s, int slot) {
    Man *m = &in->man[r];
    float H[16], Mi[16], X[3][16], fist[3], q[3], n[3], goal[3], dw[3], delta[3], d;
    int k, reached = 0;
    m_mul(H, m->model, m->hold_arm[s][2]);
    v3_point(fist, H, g_set.fist[s]);
    d = car_near(in, fist, q, n);
    if (d < CAR_FAR_M && !g_hold_off) {
        v3_mad(goal, q, n, CAR_PALM_M);
        v3_sub(dw, goal, fist);
        v3_scale(dw, dw, m->hold_w[s]);
        m_inv(Mi, m->model);
        v3_turn(delta, Mi, dw);
        memcpy(X, m->hold_arm[s], sizeof(X));
        if (arm_solve(X[0], X[1], X[2], m->hold_hips, delta)) {
            float D[3][16], I[16];
            /* (his hand turned as his clip has it: moved, not turned) */
            for (k = 0; k < 3; k++) memcpy(X[2] + 4 * k, m->hold_arm[s][2] + 4 * k, 3 * sizeof(float));
            for (k = 0; k < 3; k++) {
                m_inv(I, m->hold_arm[s][k]);
                m_mul(D[k], X[k], I);
            }
            arm_palettes(m, &g_set.role[r], s, D);
            memcpy(m->hold_arm[s], X, sizeof(X));
            reached = 1;
        }
    }
    if (JOURNAL(slot)) {
        m_mul(H, m->model, m->hold_arm[s][2]);
        v3_point(fist, H, g_set.fist[s]);
        car_tally(in, r, s, car_near(in, fist, q, n), reached);
    }
}

/* The crew's hands on the wheels and pieces they hold, as those are drawn this frame (crew_jobs.c jobs_frame: after
   the wheels (objects_frame) and the pieces (end_pieces)), and on the car's own body (an end mended without a piece:
   its dents). */
void crew_hold_frame(Inst *in, int slot) {
    int r, s;
    for (r = 0; r < g_set.nroles; r++) {
        const Role *ro = &g_set.role[r];
        Man *m = &in->man[r];
        if (!m->on) continue;
        for (s = 0; s < 2; s++) {
            float P[16];
            int w = -1;
            if (m->hold_kind[s] == HOLD_WHEEL && hold_wheel(in, r, s, P, &w)) {
                hold_on_drawn(in, r, s, P, w, slot);
            } else if (m->hold_kind[s] == HOLD_PIECE && in->job.level > 0 && ro->piece_end >= 0 &&
                       ro->piece_end < 2 && ((in->job.ends >> ro->piece_end) & 1)) {
                hold_on_drawn(in, r, s, in->job.held_p[ro->piece_end][ro->job ? 1 : 0], -1, slot);
            } else if (m->hold_kind[s] == HOLD_CAR && in->v.model_m[15] != 0.0f) {
                hold_on_car(in, r, s, slot);
            }
        }
    }
}

/* ---- the report (port tool) ---- */

void hold_report(const Inst *in, int slot) {
    static const char *const k_hand[2] = {"left", "right"};
    int r, s, k, n = 0, over = 0, far = 0;
    crew_say("pitcrew: crew %d hands: each hand on what it holds, where its clip has it on the thing as drawn (frames "
             "holding fully; off: its fist's middle more than %.0f cm from there%s):", slot, HOLD_OFF_M * 100.0f,
             g_hold_off ? "; crewholdoff: the hands not brought there" : "");
    for (r = 0; r < g_set.nroles; r++) {
        const Role *ro = &g_set.role[r];
        for (s = 0; s < 2; s++) {
            for (k = 0; k < ro->nthings; k++) {
                const HoldHit *h = &in->chk.hold[r][s][k];
                if (!h->n) continue;
                n += h->n;
                over += h->over;
                far += h->far;
                crew_say("pitcrew: crew %d hands:   %s %s on %s: %d frames, %d off, %d too far to bring there; the "
                         "farthest %.1f mm at t=%.2f (%s), turned %.0f degrees at most", slot, ro->name, k_hand[s],
                         ro->hold_names[k], h->n, h->over, h->far, h->most * 1000.0f, h->t, step_name(h->step),
                         h->turn);
            }
        }
    }
    crew_say("pitcrew: crew %d hands: in all %d frames held, %d off, %d too far", slot, n, over, far);
    n = over = far = 0;
    for (r = 0; r < g_set.nroles; r++) {
        for (s = 0; s < 2; s++) {
            const HoldHit *h = &in->chk.car[r][s];
            if (!h->n) continue;
            n += h->n;
            over += h->over;
            far += h->far;
            crew_say("pitcrew: crew %d hands on the car:   %s %s: %d frames, %d more than %.0f cm from its body, %d "
                     "with none within %.0f cm; the farthest %.1f mm at t=%.2f (%s)", slot, g_set.role[r].name,
                     k_hand[s], h->n, h->over, CAR_OFF_M * 100.0f, h->far, CAR_FAR_M * 100.0f, h->most * 1000.0f,
                     h->t, step_name(h->step));
        }
    }
    crew_say("pitcrew: crew %d hands on the car: in all %d frames, %d more than %.0f cm from its body, %d too far", slot,
             n, over, CAR_OFF_M * 100.0f, far);
}
