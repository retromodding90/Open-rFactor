/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* Port tool (journal): the animated crew's stop checked as it is drawn (docs/PORTING.md "The GT set's windscreen,
   air jack and damage crews", the author's review of the set). Every man's bones, the wheels he lays down and the
   damage crew's pieces against the pit lane's fast lane (never past its edge), against the car's way into its box
   (nothing in it until the service has started) and its way out (nothing in it from the release until the car has
   left its box); the windscreen man's hands, arms, head and cloth against the real glass (never through it), and
   how much of it his cloth covers. The journal says each check once a stop; nothing here changes what is drawn. */
#include "crew.h"

#include "common.h"
#include "crewpack.h"
#include "crewtrolley.h"
#include "glview.h"
#include "gmt.h"
#include "scalar.h"
#include "shaders.h"
#include "third_party/cgltf.h"
#include "vec3.h"

#include <math.h>
#include <string.h>

#include "crew_internal.h"

#define CHECK_SIDE_M 0.3f    /* m: the car's way in and out reaches this far beyond its near side */
#define CHECK_NOSE_M 0.8f    /* m: its way in reaches this far ahead of where its nose stops */
#define CHECK_BEHIND_M 4.0f  /* m: and the box this far behind where its tail stops (the car crosses it coming in) */
#define CHECK_PASS_M 0.5f    /* m: leaving, it sweeps this far beyond its far side as it turns out to the lane */
#define CHECK_NOSE_BACK_M 0.3f /* m: its way out ahead of its nose from this far behind it */
#define CHECK_LEFT_M 2.0f    /* m: the car has left its box once its nose is this far past its length from the mark */
#define CHECK_GLASS_ON_M 0.03f /* m: the cloth's face this near the glass: on it */
#define CHECK_REPORT_S 0.5f  /* s after the car has left its box (or the crew's end): the stop's checks said */
#define CHECK_REPORT_LATE_S 5.0f /* s after the release: said then even if the car has not left its box yet */

/* One check's tally: depth the deepest (m), when and whose point. */
static void check_hit(CheckHit *c, float depth, float t, int who, const char *what) {
    c->n++;
    if (depth <= c->depth) return;
    c->depth = depth;
    c->t = t;
    c->who = who;
    c->what = what;
}

/* The real car's half width and length (its model's box); 0 unknown. */
static int car_size(const CrewView *v, float *hw, float *len) {
    if (!v->box_ok) return 0;
    *hw = 0.5f * (v->box_hi[0] - v->box_lo[0]);
    *len = v->box_hi[2] - v->box_lo[2];
    return 1;
}

/* How deep a round thing of radius r at a point of the set's frame (x its far side, z front; the nose stops at 0) is in
   the car's way in: beside it from its near side outwards, from behind its box up to ahead of its nose (> 0 inside). */
static float way_in_depth(const float q[3], float r, float hw, float len) {
    if (q[2] + r < -(len + CHECK_BEHIND_M)) return 0.0f;
    return maxf(0.0f, minf(q[0] + r + hw + CHECK_SIDE_M, CHECK_NOSE_M - (q[2] - r)));
}

/* The same for its way out: ahead of its nose from its near side outwards, and beside its far side as it turns out,
   ahead of its back as it is now (back: what it left behind is out of its way). */
static float way_out_depth(const float q[3], float r, float hw, float back) {
    float ahead = minf(q[0] + r + hw + CHECK_SIDE_M, q[2] + r + CHECK_NOSE_BACK_M), beside = 0.0f;
    if (q[2] + r > back && q[2] - r < 0.0f && q[0] + r > 0.0f) beside = hw + CHECK_PASS_M - (q[0] - r);
    return maxf(0.0f, maxf(ahead, beside));
}

/* The real car's back now in the set's frame: its box's rear on the car as drawn (car_m), not the clips' nose less its
   length (a car whose nose stops ahead of the clips' had its way out reach that far behind its back: a man standing
   behind it as it went was counted in it). */
static float car_back_now(const Inst *in) {
    const CrewView *v = &in->v;
    float local[3], w[3], q[3];
    local[0] = 0.5f * (v->box_lo[0] + v->box_hi[0]);
    local[1] = v->box_lo[1];
    local[2] = v->box_hi[2];
    v3_point(w, v->car_m, local);
    crew_world_to_set(in, w, q);
    return q[2];
}

/* The phase of the stop now: 1 the car coming in, 2 the service, 3 the car leaving its box, 0 after. */
static int stop_phase(const Inst *in, float len) {
    const CrewView *v = &in->v;
    if (!v->started) return 1;
    if (v->now < v->release) return 2;
    if (v->away < 0 || v->away < len + CHECK_LEFT_M) return 3;
    return 0;
}

/* A point of the set's frame (a round thing of radius r there: a wheel lying) checked against the fast lane and the
   car's ways: the depths into each (deep[3], the deepest kept). */
static void check_set(const Inst *in, const float q[3], float r, int phase, float hw, float len, float deep[3]) {
    if (in->v.lane_ok) deep[0] = maxf(deep[0], q[0] + r - in->v.lane_edge);
    if (phase == 1) deep[1] = maxf(deep[1], way_in_depth(q, r, hw, len));
    if (phase == 3) deep[2] = maxf(deep[2], way_out_depth(q, r, hw, car_back_now(in)));
}

/* The same for a point of the world. */
static void check_point(const Inst *in, const float w[3], float r, int phase, float hw, float len, float deep[3]) {
    float q[3];
    crew_world_to_set(in, w, q);
    check_set(in, q, r, phase, hw, len, deep);
}

/* The deepest of a man's or an object's points this frame into each check. */
static void check_hits(CrewChecks *c, const float deep[3], float t, int who, const char *what) {
    if (deep[0] > 0.0f) check_hit(&c->lane, deep[0], t, who, what);
    if (deep[1] > 0.0f) check_hit(&c->way_in, deep[1], t, who, what);
    if (deep[2] > 0.0f) {
        check_hit(&c->way_out, deep[2], t, who, what);
        check_hit(&c->out_by[who >= 0 ? who : ROLES_MAX - 1 - who], deep[2], t, who, what);
    }
}

/* The windscreen man's points against the real glass: under it (through it) within its span, and his cloth's face
   on it (the span it covers). */
static void check_glass(Inst *in, const Role *ro, const Man *m, int r) {
    CrewChecks *c = &in->chk;
    const CrewView *v = &in->v;
    float deep = 0.0f, x, u, h, w[3], mid[3];
    const char *what = 0;
    int i;
    if (!v->scr_ok) return;
    for (i = 0; i < POSE_BONES + 2; i++) {
        int nd = i < POSE_BONES ? g_set.pose_bone[i] : ro->glass[0][0];
        const char *name = i < POSE_BONES ? k_pose_bones[i] : "cloth";
        if (nd < 0) continue;
        if (i == POSE_BONES + 1) {
            /* the middle between his hand and the cloth's face */
            if (ro->glass[0][3] < 0) continue;
            v3_lerp(mid, g_world + nd * 16 + 12, g_world + ro->glass[0][3] * 16 + 12, 0.5f);
            v3_point(w, m->model, mid);
            name = "cloth's middle";
        } else {
            v3_point(w, m->model, g_world + nd * 16 + 12);
        }
        if (!jobs_glass_at(v, w, &x, &u, &h)) return;
        if (x < v->scr_span[0] || x > v->scr_span[1] || u < v->scr_span[2] || u > v->scr_span[3]) continue;
        if (i == POSE_BONES && fabsf(h) < CHECK_GLASS_ON_M) {
            if (!c->on_glass++) {
                c->cov[0] = c->cov[1] = x;
                c->cov[2] = c->cov[3] = u;
            }
            c->cov[0] = minf(c->cov[0], x), c->cov[1] = maxf(c->cov[1], x);
            c->cov[2] = minf(c->cov[2], u), c->cov[3] = maxf(c->cov[3], u);
        }
        if (-h > deep) {
            deep = -h;
            what = name;
        }
    }
    c->glass_frames++;
    if (deep > CREW_CHECK_THROUGH_M) check_hit(&c->glass, deep, v->now, r, what);
}

void checks_man(Inst *in, const Role *ro, int r, const Man *m, int step) {
    CrewChecks *c = &in->chk;
    CheckHit *hit[3] = {&c->lane, &c->way_in, &c->way_out};
    float hw = 0.0f, len = 0.0f, deep[3] = {0.0f, 0.0f, 0.0f}, w[3];
    const char *what[3] = {0, 0, 0};
    int i, k, phase;
    if (step == S_GARAGE || step == S_END || !car_size(&in->v, &hw, &len)) return;
    phase = stop_phase(in, len);
    for (i = 0; i < POSE_BONES; i++) {
        float d[3] = {-1e9f, 0.0f, 0.0f};
        int nd = g_set.pose_bone[i];
        if (nd < 0) continue;
        v3_point(w, m->model, g_world + nd * 16 + 12);
        check_point(in, w, 0.0f, phase, hw, len, d);
        for (k = 0; k < 3; k++) {
            if (d[k] > deep[k]) deep[k] = d[k], what[k] = k_pose_bones[i];
        }
    }
    for (k = 0; k < 3; k++) {
        if (what[k]) check_hit(hit[k], deep[k], in->v.now, r, what[k]);
    }
    if (what[2]) check_hit(&c->out_by[r], deep[2], in->v.now, r, what[2]);
    if (ro->rig && in->trolley && in->trolley->shown) {
        /* his fuel trolley's boxes (the set's frame) */
        float corner[8][3], tdeep[3] = {-1e9f, 0.0f, 0.0f};
        int j;
        for (k = 0; k < ro->rig->nbox; k++) {
            crew_trolley_corners(ro->rig, k, corner);
            for (j = 0; j < 8; j++) check_set(in, corner[j], 0.0f, phase, hw, len, tdeep);
        }
        check_hits(c, tdeep, in->v.now, r, "fuel trolley");
    }
    if (ro->kind == K_SCREEN && ro->glass[0][0] >= 0 && phase == 2) check_glass(in, ro, m, r);
}

/* A wheel the crew handles (OBJS' index): the real car's wheel's radius, else the clips'. */
static float wheel_radius(const Inst *in, int o) {
    int w = o & 3, aw = in->mirror ? (w ^ 1) : w;
    return in->v.tyre_r[aw] > 0.0f ? in->v.tyre_r[aw] : g_set.has_tyre ? g_set.tyre[0] : 0.3f;
}

/* The wheels off their hubs and the damage crew's pieces this frame (their places; a wheel its radius across; a piece
   fitted on the car goes with it). */
void checks_objects(Inst *in) {
    CrewChecks *c = &in->chk;
    float hw = 0.0f, len = 0.0f;
    int q, phase, kind;
    if (!car_size(&in->v, &hw, &len)) return;
    phase = stop_phase(in, len);
    for (kind = 0; kind < 2; kind++) {
        int n = kind ? in->job.npiece : OBJS;
        for (q = 0; q < n; q++) {
            float deep[3] = {-1e9f, 0.0f, 0.0f}, r = 0.0f;
            const float *p;
            if (kind == 0) {
                if (in->ostate[q] != 1) continue;
                p = in->oplace[q] + 12;
                r = wheel_radius(in, q);
            } else {
                if ((in->job.on_car >> q) & 1u) continue;
                p = in->job.piece[q].pos;
            }
            check_point(in, p, r, phase, hw, len, deep);
            check_hits(c, deep, in->v.now, -1 - kind, kind ? "piece" : "wheel");
        }
    }
}

/* Whose point a check names. */
static const char *who_of(int who) {
    return who >= 0 ? g_set.role[who].name : who == -1 ? "a wheel" : "a piece";
}

/* One check's line. */
static void say_hit(int slot, const char *what, const CheckHit *h) {
    if (!h->n) {
        crew_say("pitcrew: crew %d checks: %s: none", slot, what);
        return;
    }
    crew_say("pitcrew: crew %d checks: %s: %d frames of a man or an object (deepest %.3f m: %s's %s at t=%.2f)", slot,
             what, h->n, h->depth, who_of(h->who), h->what ? h->what : "?", h->t);
}

void checks_report(Inst *in, int slot, int ended) {
    CrewChecks *c = &in->chk;
    const CrewView *v = &in->v;
    float hw, len;
    char line[160];
    if (c->said || !JOURNAL(slot) || !v->started || !car_size(v, &hw, &len)) return;
    if (!ended && v->now < v->release + CHECK_REPORT_LATE_S &&
        (stop_phase(in, len) != 0 || v->now < v->release + CHECK_REPORT_S))
        return;
    c->said = 1;
    if (v->lane_ok) {
        snprintf(line, sizeof(line), "the fast lane (its edge %.2f m from the car's middle)", v->lane_edge);
        say_hit(slot, line, &c->lane);
    } else {
        crew_say("pitcrew: crew %d checks: the fast lane: its edge unknown", slot);
    }
    snprintf(line, sizeof(line), "the car's way in (its half width %.2f m + %.1f, its length %.2f m)", hw, CHECK_SIDE_M,
             len);
    say_hit(slot, line, &c->way_in);
    say_hit(slot, "the car's way out (from the release until it has left its box)", &c->way_out);
    {
        int k;
        for (k = 0; k < ROLES_MAX + 2; k++) {
            if (c->out_by[k].n) say_hit(slot, "the car's way out, one by one", &c->out_by[k]);
        }
    }
    if (c->glass_frames) {
        float wx = v->scr_span[1] - v->scr_span[0], wu = v->scr_span[3] - v->scr_span[2];
        crew_say("pitcrew: crew %d checks: the windscreen: %d frames of its man by the car, his cloth's face on the "
                 "glass in %d, over %.0f %% of its width and %.0f %% of its height",
                 slot, c->glass_frames, c->on_glass, c->on_glass ? 100.0 * (c->cov[1] - c->cov[0]) / wx : 0.0,
                 c->on_glass ? 100.0 * (c->cov[3] - c->cov[2]) / wu : 0.0);
        say_hit(slot, "through the windscreen", &c->glass);
    }
    bodies_report(in, slot);
    feet_report(in, slot);
    hold_report(in, slot);
}
