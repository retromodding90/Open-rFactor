/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* A stop that ends early (docs/PORTING.md "A stop that ends early"): the car's wheels brought home, the trips
   planned and the wheels carried. */
#include "crew.h"

#include "common.h"
#include "crewpack.h"
#include "crewtrolley.h"
#include "fsutil.h"
#include "glview.h"
#include "gmt.h"
#include "image.h"
#include "plat.h"
#include "png.h"
#include "port.h"
#include "prof.h"
#include "scalar.h"
#include "settings.h"
#include "shaders.h"
#include "third_party/cgltf.h"
#include "third_party/monocypher/monocypher.h"
#include "vec3.h"

#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "crew_internal.h"

/* ---- A stop that ends early: the car's wheels brought home (docs/PORTING.md "A stop that ends early") ----

   The port's rule (the game has no animated crew): every wheel of the car a man had taken off its hub or carried out
   when the stop ended goes back to the garage in a man's hands, none left lying or vanishing where it is:
   - a wheel in his hands then: he walks home with it (his walk home from where it is up in his hands, the wheel taken
     from his hands' place to the clip's over BLEND), after his Out if he was coming out with it;
   - a wheel lying where a step of his put it: the man whose next step would have taken it fetches it, with the clips'
     own gesture for that place: his walk home when it picks the wheel up there itself (an old wheel: Back, from where
     the dismount laid it; a new wheel: Cancel, from where his Close put it down), else that next step of his (the GT
     set's carrier's Pickup or Move of the new rear wheel the gun man brought) until the wheel is up, then his walk home;
   - each man carries one wheel at a time: with two (or more), he walks home with the first, comes out again (his Out,
     his hands empty) and fetches the next; no other man takes it, the clips giving each man the gestures of his own
     wheels at their places only;
   - his walk home is the clip's, the man moved whole so that it starts where he stands (no slide) and his hands meet the
     wheel where it lies (the move growing over the clip's approach), then kept to the garage, where he is gone.
   Each value is read in the set's clips (where a step's wheel node lies, when it leaves that place, when it is up),
   but WHEEL_OFF, WHEEL_UP, PICK_NEAR, TRIP_GAP and TRIP_IDLE, the port's own. */
#define PICK_NEAR 0.30f /* m: a walk home whose wheel node lies this near a wheel picks it up itself */

/* The ways home kept apart (cut_waits), the port's own: a man waits at his post, in steps of CUT_WAIT_STEP_S up to
   CUT_WAIT_MAX_S, until his way keeps CUT_SPACE_M from the ways of the men before him (the roles in order), compared
   every CUT_SAMPLE_S over CUT_LOOK_S. */
#define CUT_WAIT_STEP_S 0.5f
#define CUT_WAIT_MAX_S 6.0f
#define CUT_SPACE_M 0.60f
#define CUT_SAMPLE_S 0.1f
#define CUT_LOOK_S 16.0f
#define CUT_SAMPLES 161

/* A node of the man (data frame) at time t of a step as it plays (its clip time, unblended). */
static void seg_node(const Role *ro, const Seg *sg, float t, int node, float out[3]) {
    float ct = 0, M[16];
    int c = seg_clip(ro, sg, t, &ct);
    node_world(c, ct, node, M);
    memcpy(out, M + 12, 3 * sizeof(float));
}

/* A node at a step's own time u (its clips in turn). */
static void step_node(const Role *ro, int step, float u, int node, float out[3]) {
    Seg sg;
    memset(&sg, 0, sizeof(sg));
    sg.step = step;
    sg.b = INF;
    sg.rate = 1.0f;
    sg.off = u;
    seg_node(ro, &sg, 0.0f, node, out);
}

/* A step's taking of the set's wheel w that lies at its wheel node (role_wheel_node) from its own time u0: where (data
   frame), when the node leaves that place (WHEEL_OFF: his hands have it) and when it is up in his hands (WHEEL_UP above
   where it lay; the step's end if never), sampled at 30 Hz. 0: the node never leaves. */
static int step_take(const Role *ro, int w, int step, float u0, float at[3], float *lift, float *carry) {
    float d = clip_dur(ro, step), u, p[3];
    int node = role_wheel_node(ro, w);
    *lift = *carry = -1.0f;
    if (node < 0 || !ro->nclip[step]) return 0;
    step_node(ro, step, u0, node, at);
    for (u = u0; u <= d; u += 1.0f / 30.0f) {
        step_node(ro, step, u, node, p);
        if (*lift < 0 && v3_dist(p, at) > WHEEL_OFF) *lift = u;
        if (*lift >= 0 && p[1] - at[1] >= WHEEL_UP) {
            *carry = u;
            return 1;
        }
    }
    if (*lift < 0) return 0;
    *carry = d;
    return 1;
}

/* The clip's own time where a clip starts in a step (the clips before it). */
static float clip_in_step(const Role *ro, int step, int clip) {
    int j;
    float off = 0;
    for (j = 0; j < ro->nclip[step] && ro->clip[step][j] != clip; j++) off += g_set.clips[ro->clip[step][j]].dur;
    return off;
}

/* The span of the stop's plan that takes a wheel next (the one it is in and has not moved yet, or the first after now),
   and its man, step and the step's own time it begins at; else the man whose span last left it (*step -1). -1 none. */
static int wheel_taker(const Inst *in, int o, Seg segs[][SEGS], const int *nseg, float now, const int *going, int *step, float *u0,
                       float *at) {
    const CrewView *v = &in->v;
    int r, k, best = -1, last = -1, aw = in->mirror ? ((o & 3) ^ 1) : (o & 3), changed;
    /* (a step timed only once the car has gone stands at INF: still a later span than none) */
    float bt = 3.0e38f, lt = -INF;
    changed = v->started ? in->down[aw] > in->up[aw] : (v->plan_ok ? (v->plan_mask >> aw) & 1 : 1);
    *step = -1;
    *u0 = 0;
    for (r = 0; r < g_set.nroles; r++) {
        const Role *ro = &g_set.role[r];
        if (!nseg[r] || going[r] != 0) continue;
        for (k = 0; k < ro->ncarry; k++) {
            const CarryDef *d = &ro->carry[k];
            int sa = -1;
            float A, B;
            if (d->obj != o || d->unused != (!changed && o >= 4)) continue;
            A = clip_abs(ro, segs[r], nseg[r], d->ca, d->ta, &sa);
            B = clip_abs(ro, segs[r], nseg[r], d->cb, d->tb, 0);
            if (A < 0) continue;
            if ((B < 0 || B >= now) && A < bt) {
                bt = A;
                best = r;
                *step = sa;
                *u0 = clip_in_step(ro, sa, d->ca) + d->ta;
                if (d->ta > 0) {
                    /* from its clip's start when the wheel node already lies there (he walks to it in that clip) */
                    float p0[3], p1[3];
                    step_node(ro, sa, *u0 - d->ta, role_wheel_node(ro, o & 3), p0);
                    step_node(ro, sa, *u0, role_wheel_node(ro, o & 3), p1);
                    if (v3_dist(p0, p1) <= WHEEL_OFF) *u0 -= d->ta;
                }
            }
            if (B >= 0 && B < now && B > lt) {
                lt = B;
                last = r;
            }
        }
    }
    *at = best >= 0 ? bt : now;
    if (best >= 0) return best;
    *step = -1;
    return last;
}

/* A wheel resting or carried when the stop ended early (trips_plan): who takes it home, and whether he picks it up
   first; its trip is added to his. */
static void plan_object_trip(Inst *in, int o, Seg segs[][SEGS], const int *nseg, const float hub[4][3],
                             const int *going, float now, float order[][TRIPS]) {
    int h = in->ohold[o], who, held = 0, pstep = -1;
    float u0 = 0, at = now, hp[3], hl, hc;
    const Role *ro;
    Trip *tp;
    in->cut_state[o] = in->ostate[o];
    memcpy(in->orest[o], in->oplace[o], sizeof(in->orest[o]));
    if (in->ostate[o] != 1) return;
    /* an old wheel not yet off its hub stays on it, with the car */
    if (o < 4 && v3_dist(in->oplace[o] + 12, in->ohub[o] + 12) < WHEEL_OFF) {
        in->cut_state[o] = 0;
        return;
    }
    /* in the hands of a man in his garage idle, or already on his way home with it: as his steps carry it */
    if (h >= 0 && going[h] >= 1) {
        in->omode[o] = 1;
        return;
    }
    if (h >= 0 && in->omove[o] > WHEEL_OFF) {
        who = h;
        held = 1;
        at = -INF;
    } else {
        who = wheel_taker(in, o, segs, nseg, now, going, &pstep, &u0, &at);
    }
    if (who < 0 || going[who] != 0 || in->ntrip[who] >= TRIPS) return;
    ro = &g_set.role[who];
    tp = &in->trip[who][in->ntrip[who]];
    memset(tp, 0, sizeof(*tp));
    tp->obj = o;
    tp->held = held;
    tp->pick = -1;
    tp->home = o >= 4 && ro->nclip[S_CANCEL] ? S_CANCEL : S_BACK;
    if (!ro->nclip[tp->home]) return;
    if (!step_take(ro, o & 3, tp->home, 0, hp, &hl, &hc)) hl = hc = 0;
    if (held) {
        tp->home_off = hc;
        tp->home_lift = -1.0f;
    } else {
        /* where it lies in his data frame (his model now): his walk home picks it up itself there, or the step that
           would have taken it does, then he walks home with it */
        float M[16], I[16], wd[3], pp[3], pl, pc;
        model_walk(in, ro, who, now, segs[who], nseg[who], hub, M, -1, 0);
        m_inv(I, M);
        m_point(I, in->orest[o] + 12, wd);
        if (pstep >= 0 && pstep != tp->home && sqrtf((wd[0] - hp[0]) * (wd[0] - hp[0]) + (wd[2] - hp[2]) * (wd[2] - hp[2])) > PICK_NEAR &&
            step_take(ro, o & 3, pstep, u0, pp, &pl, &pc)) {
            tp->pick = pstep;
            tp->pick_off = u0;
            tp->pick_lift = pl;
            tp->pick_carry = pc;
            tp->home_off = hc;
            tp->home_lift = -1.0f;
        } else {
            tp->home_off = 0;
            tp->home_lift = hl;
        }
    }
    order[who][in->ntrip[who]] = at;
    in->otrip[o] = who * TRIPS + in->ntrip[who];
    in->omode[o] = 2;
    in->ntrip[who]++;
}

/* A man's hips (the world's x and z) every CUT_SAMPLE_S from E on as his steps have them, x NAN while he is not out
   (gone home, or in his garage idle). */
static void cut_track(Inst *in, const Role *ro, int r, float E, const float hub[4][3], float (*p)[2]) {
    Seg sg[SEGS];
    int n = segments(in, ro, r, sg), k, s, cur;
    for (k = 0; k < CUT_SAMPLES; k++) {
        float t = E + (float)k * CUT_SAMPLE_S, M[16], h[3], w[3];
        for (cur = -1, s = 0; s < n; s++) {
            if (t >= sg[s].a && t < sg[s].b) cur = s;
        }
        if (cur < 0 || sg[cur].step == S_END || sg[cur].step == S_GARAGE) {
            p[k][0] = NAN;
            continue;
        }
        model_walk(in, ro, r, t, sg, n, hub, M, -1, 1);
        seg_node(ro, &sg[cur], t, ro->hips, h);
        m_point(M, h, w);
        p[k][0] = w[0];
        p[k][1] = w[2];
    }
}

/* The least distance between two men's tracks (cut_track) while both are out; INF never both. */
static float track_room(const float (*a)[2], const float (*b)[2]) {
    float least = INF;
    int k;
    for (k = 0; k < CUT_SAMPLES; k++) {
        if (isnan(a[k][0]) || isnan(b[k][0])) continue;
        least = minf(least, hypotf(a[k][0] - b[k][0], a[k][1] - b[k][1]));
    }
    return least;
}

/* A stop called off or cut (trips_plan, at E): each man in an idle at E (a looping step: at his post) waits there
   before his way home (Inst.cut_wait), the shortest wait whose way keeps CUT_SPACE_M from the ways of the men before
   him, else the one that keeps the most room; the others go at once (seg_cut). */
static void cut_waits(Inst *in, int mode, float E, const float hub[4][3]) {
    static float track[ROLES_MAX][CUT_SAMPLES][2], mine[CUT_SAMPLES][2];
    int out[ROLES_MAX], r, j, k;
    for (r = 0; r < g_set.nroles; r++) {
        const Role *ro = &g_set.role[r];
        Seg sg[SEGS];
        int n, cur = -1;
        float w, best = 0, best_room = -1;
        in->cut_wait[r] = 0;
        out[r] = man_in_stop(in, r, mode) && ro->hips >= 0;
        if (!out[r]) continue;
        n = segments(in, ro, r, sg);
        for (k = 0; k < n; k++) {
            if (sg[k].a < E) cur = k;
        }
        for (w = 0; w <= CUT_WAIT_MAX_S; w += CUT_WAIT_STEP_S) {
            float room = INF;
            in->cut_wait[r] = w;
            cut_track(in, ro, r, E, hub, mine);
            for (j = 0; j < r; j++) {
                if (out[j]) room = minf(room, track_room((const float (*)[2])mine, (const float (*)[2])track[j]));
            }
            if (room > best_room) {
                best_room = room;
                best = w;
            }
            /* (only a man at an idle waits: his step at E loops) */
            if (room >= CUT_SPACE_M || cur < 0 || !k_loop[sg[cur].step] || sg[cur].step == S_GARAGE) break;
        }
        in->cut_wait[r] = best;
        cut_track(in, ro, r, E, hub, track[r]);
    }
}

/* At the cut E: the wheels as they are (a snapshot, objects_frame at the last frame's clock on the stop's own steps),
   then each man's walks home with them (Inst.trip), then the moves that make each walk start where he stands and his
   hands meet the wheel (Seg.d0, d1), then each man's wait at his post (cut_waits). Sets Inst.t_cut. */
void trips_plan(Inst *in, int slot, int mode, float E) {
    /* (the drawing's thread only: its men's plans kept off the stack, large) */
    static Seg segs[ROLES_MAX][SEGS];
    int nseg[ROLES_MAX], on[ROLES_MAX], going[ROLES_MAX], r, o, k, i;
    float hub[4][3], now = in->v.now, order[ROLES_MAX][TRIPS];
    for (r = 0; r < ROLES_MAX; r++) {
        nseg[r] = 0;
        on[r] = in->man[r].on;
        going[r] = 3;
        in->ntrip[r] = 0;
        in->cut_wait[r] = 0;
    }
    for (o = 0; o < OBJS; o++) {
        in->omode[o] = 0;
        in->otrip[o] = -1;
        in->olatch_ok[o] = 0;
    }
    /* each man where the stop's plan has him: 0 at the car (or coming out), 1 in his garage idle, 2 on his way home */
    for (r = 0; r < g_set.nroles; r++) {
        const Role *ro = &g_set.role[r];
        int n, cur = -1, st;
        in->man[r].on = 0;
        if (!man_in_stop(in, r, mode)) continue;
        n = nseg[r] = segments(in, ro, r, segs[r]);
        for (k = 0; k < n; k++) {
            if (segs[r][k].a < E) cur = k;
        }
        if (cur < 0) continue;
        st = segs[r][cur].step;
        going[r] = st == S_GARAGE || (st == S_END && cur == 0) ? 1 : st == S_BACK || st == S_CANCEL || st == S_END ? 2 : 0;
        in->man[r].on = !(st == S_END && cur > 0);
    }
    real_hubs(in, hub);
    g_quiet = g_snap = 1;
    objects_frame(in, slot, segs, nseg, hub);
    g_quiet = g_snap = 0;
    for (r = 0; r < ROLES_MAX; r++) in->man[r].on = on[r];
    for (o = 0; o < OBJS; o++) {
        plan_object_trip(in, o, segs, nseg, hub, going, now, order);
    }
    /* each man's walks: the wheel in his hands first, then as his steps would have taken them */
    for (r = 0; r < g_set.nroles; r++) {
        for (k = 1; k < in->ntrip[r]; k++) {
            for (i = k; i > 0 && order[r][i] < order[r][i - 1]; i--) {
                Trip t = in->trip[r][i];
                float a = order[r][i];
                in->trip[r][i] = in->trip[r][i - 1];
                order[r][i] = order[r][i - 1];
                in->trip[r][i - 1] = t;
                order[r][i - 1] = a;
            }
        }
        for (k = 0; k < in->ntrip[r]; k++) in->otrip[in->trip[r][k].obj] = r * TRIPS + k;
    }
    /* the moves: each walk's step starts where he stands (his hips then, his last step's), and the step that picks a wheel
       up has his hands (its wheel node) where the wheel lies when it leaves its place */
    in->t_cut = E;
    for (r = 0; r < g_set.nroles; r++) {
        const Role *ro = &g_set.role[r];
        Seg sg[SEGS];
        int n;
        if (!in->ntrip[r]) continue;
        n = segments(in, ro, r, sg);
        for (i = 1; i < n; i++) {
            Trip *tp;
            float hp[3], hc[3], d0[2], d1[2];
            if (!sg[i].trip) continue;
            tp = &in->trip[r][sg[i].trip - 1];
            seg_node(ro, &sg[i - 1], sg[i].a, ro->hips, hp);
            if (sg[i - 1].trip) {
                hp[0] += delta_one(&sg[i - 1], sg[i].a, 0);
                hp[2] += delta_one(&sg[i - 1], sg[i].a, 1);
            }
            seg_node(ro, &sg[i], sg[i].a, ro->hips, hc);
            d0[0] = hp[0] - hc[0];
            d0[1] = hp[2] - hc[2];
            d1[0] = d0[0];
            d1[1] = d0[1];
            if (sg[i].part == 3 && i + 1 < n) {
                /* his walk out ends where the next step begins (its hips at its start) */
                float he[3], hn[3];
                seg_node(ro, &sg[i], sg[i].b, ro->hips, he);
                seg_node(ro, &sg[i + 1], sg[i + 1].a, ro->hips, hn);
                d1[0] = hn[0] - he[0];
                d1[1] = hn[2] - he[2];
            } else if (sg[i].lift >= 0) {
                float M[16], I[16], wd[3], np[3];
                model_walk(in, ro, r, sg[i].lift, sg, n, hub, M, -1, 0);
                m_inv(I, M);
                m_point(I, in->orest[tp->obj] + 12, wd);
                seg_node(ro, &sg[i], sg[i].lift, role_wheel_node(ro, tp->obj & 3), np);
                d1[0] = wd[0] - np[0];
                d1[1] = wd[2] - np[2];
            }
            memcpy(sg[i].d0, d0, sizeof(d0));
            memcpy(sg[i].d1, d1, sizeof(d1));
            if (sg[i].part == 3) {
                memcpy(tp->od, d1, sizeof(d1));
            } else if (sg[i].part == 1) {
                memcpy(tp->pd0, d0, sizeof(d0));
                memcpy(tp->pd1, d1, sizeof(d1));
            } else {
                memcpy(tp->hd0, d0, sizeof(d0));
                memcpy(tp->hd1, d1, sizeof(d1));
            }
        }
        /* port tool: the walks (journal) */
        if (JOURNAL(slot)) {
            char line[700];
            size_t len;
            snprintf(line, sizeof(line), "pitcrew: crew %d %s: brings home", slot, ro->name);
            for (k = 0; k < in->ntrip[r]; k++) {
                const Trip *tp = &in->trip[r][k];
                int w = tp->obj & 3, aw = in->mirror ? (w ^ 1) : w;
                float m0 = sqrtf(tp->hd0[0] * tp->hd0[0] + tp->hd0[1] * tp->hd0[1]);
                float m1 = tp->pick >= 0 ? sqrtf(tp->pd1[0] * tp->pd1[0] + tp->pd1[1] * tp->pd1[1]) : sqrtf(tp->hd1[0] * tp->hd1[0] + tp->hd1[1] * tp->hd1[1]);
                char out[48] = "";
                if (k) snprintf(out, sizeof(out), "out again (his Out bent %.2f m), ", sqrtf(tp->od[0] * tp->od[0] + tp->od[1] * tp->od[1]));
                len = strlen(line);
                snprintf(line + len, sizeof(line) - len, "%s the %s %s wheel (car's %s) %s: %s%s%s%s from its %.2f s, moved %.2f m, %.2f m at the wheel",
                         k ? ";" : "", tp->obj < 4 ? "old" : "new", k_wn[w], k_wn[aw], tp->held ? "in his hands" : "from the ground", out,
                         tp->pick >= 0 ? k_step[tp->pick] : "", tp->pick >= 0 ? " then " : "", k_step[tp->home],
                         tp->held || tp->pick >= 0 ? tp->home_off : 0.0f, tp->pick >= 0 ? sqrtf(tp->pd0[0] * tp->pd0[0] + tp->pd0[1] * tp->pd0[1]) : m0, m1);
            }
            glview_log(line);
        }
    }
    cut_waits(in, mode, E, hub);
}

/* The wheels of an instance's car in its men's hands (crew_wheel_carry). */
static int inst_wheel_carry(const Inst *in, int corner, float places[2][16], float ground[2][2], int *hidden) {
    unsigned lost;
    int w, n = 0, k;
    *hidden = 0;
    if (!in || !in->live || !in->posed || corner < 0 || corner > 3) return 0;
    w = in->mirror ? (corner ^ 1) : corner;
    /* a car no longer on its stall (gone after its release, or taken off it before: "A stop that ends early") has every
       wheel: the one its men carry away is the old one */
    *hidden = in->ostate[w] >= 1 && in->ostate[w + 4] != 3 && !in->t_cut && !in->t_left;
    /* A wheel the car lost (its tyre knocked off: PHYS_GONE bit corner, the drawing leaves every copy of it out until the
       repair with the suspension puts it back): no old one to carry, the new one drawn in his hands and on its hub
       from the moment it is on, until the car's own is back. Before (the coordinator's review of 12 December 2026):
       the men worked at an empty hub, the new wheel in their hands not drawn. */
    lost = (in->v.gone >> corner) & 1u;
    for (k = 0; k < 2; k++) {
        int o = w + 4 * k;
        if (in->ostate[o] == 3 && k == 1 && lost && in->v.hubw_ok) {
            memcpy(places[n], in->v.hubw[corner], sizeof(places[0]));
            ground[n][0] = ground[n][1] = 0.0f;
            n++;
            continue;
        }
        if (in->ostate[o] != 1 || (k == 0 && lost)) continue;
        memcpy(places[n], in->oplace[o], sizeof(places[0]));
        ground[n][0] = in->olift[o];
        ground[n][1] = in->ogw[o];
        n++;
    }
    return n;
}

int crew_wheel_carry(int slot, int corner, float places[2][16], float ground[2][2], int *hidden) {
    const Inst *in = inst_of(slot, 0);
    int n = inst_wheel_carry(in, corner, places, ground, hidden);
    /* (the wheels' men of the pack's set completing a set of Mods/PitCrew: its mate's) */
    if (!n && !*hidden && in && in->mate) n = inst_wheel_carry(in->mate, corner, places, ground, hidden);
    return n;
}

/* Port tool (the journal's wheels put down, race_capture.c): a wheel's centre w of the world in a crew's set frame (x
   towards its car's far side, z its front, the nose stopped at 0), the hub there of the car's corner (LF RF LR RR: the
   real one once the car is on its box, else the set's), and its axle's yaw (degrees from the set's x, axle the world's
   direction of the wheel's own x). */
int crew_wheel_place(int slot, int corner, const float w[3], const float axle[3], float at[3], float hub[3],
                     float *yaw) {
    const Inst *in = inst_of(slot, 0);
    float h[4][3], tip[3], q[3];
    if (!in || !in->live || corner < 0 || corner > 3) return 0;
    crew_world_to_set(in, w, at);
    v3_add(tip, w, axle);
    crew_world_to_set(in, tip, q);
    real_hubs(in, h);
    memcpy(hub, h[in->mirror ? (corner ^ 1) : corner], 3 * sizeof(float));
    *yaw = atan2f(q[2] - at[2], q[0] - at[0]) * 57.2958f;
    return 1;
}
