/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The steps: a man's clips timed on the service (the segments of each side, the trips, the cuts), the minimum stop
   the clips give (crew_min_stop), a clip's pose at a time. */
#include "crew.h"

#include "ai.h"
#include "common.h"
#include "crewpack.h"
#include "crewtrolley.h"
#include "fsutil.h"
#include "glview.h"
#include "gmt.h"
#include "image.h"
#include "net.h"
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

/* ---- the steps: a man's clips timed on the service ---- */

/* A step's clips' length in a given set (crew_min_stop reads the sets from the simulation's step: never g_set there). */
float clip_dur_s(const Set *S, const Role *ro, int step) {
    int k;
    float s = 0;
    for (k = 0; ro && k < ro->nclip[step]; k++) s += S->clips[ro->clip[step][k]].dur;
    return s;
}

float clip_dur(const Role *ro, int step) {
    return clip_dur_s(&g_set, ro, step);
}

int seg_add(Seg *s, int n, const Role *ro, int step, float a, float b, float rate) {
    if (n >= SEGS || !ro->nclip[step]) return n;
    if (!(b > a) && b < INF) return n;
    memset(&s[n], 0, sizeof(s[n]));
    s[n].step = step;
    s[n].a = a;
    s[n].b = b;
    s[n].rate = rate > 0 ? rate : 1.0f;
    s[n].rb = a;
    s[n].lift = -1.0f;
    return n + 1;
}

/* A step that plays once: its end at rate. */
float once_end(const Role *ro, int step, float a, float rate) {
    return ro->nclip[step] ? a + clip_dur(ro, step) / (rate > 0 ? rate : 1.0f) : a;
}

/* The way back: from b0, Back then End (looping). */
int seg_back(Seg *s, int n, const Role *ro, float b0) {
    float e = once_end(ro, S_BACK, b0, 1.0f);
    n = seg_add(s, n, ro, S_BACK, b0, e, 1.0f);
    return seg_add(s, n, ro, S_END, e, INF, 1.0f);
}

/* When a man whose work ended at `last` walks home (his Back): once the car has gone (half a second after the release,
   not before it has left the stall: L), or soon after his work when that would leave him HOME_EARLY_S or more by a
   finished job and his way home stays clear of the car's place (HomeEarly: a long repair; the others' ways home cross
   the stall, made for it empty). */
float home_at(const Inst *in, const Role *ro, float last, float L) {
    float R = in->v.release;
    if (ro->home_early && R < INF && R - last >= HOME_EARLY_S) return last + HOME_EARLY_WAIT_S;
    return maxf(maxf(R + 0.5f, last), L);
}

/* The speed of an instance's service's gestures: with the minimum stop (Inst.paced: the stop waited for them,
   crew_min_stop) the set's pace for its car, else 1 (the clips' own speed, some squeezed into the game's windows). */
float inst_pace(const Inst *in) {
    return in->paced ? in->pace : 1.0f;
}

/* ~Pit Crew Open-Wheel Pace, ~Pit Crew Closed-Wheel Pace and ~Pit Crew Stock-Car Pace (port.h): the open-wheel set on an
   open-wheeler, the closed-wheel set on a closed car (a stock car too, when no stock-car set is installed), the stock-car
   set on a stock car, play their service's gestures that much faster (at least 1); a set on another kind of car (no set
   of its kind installed) at the clips' own speed. */
float set_pace(const Set *S, int car_kind) {
    float p = 1.0f;
    /* a set made at its gestures' own speed says so ([Set] Pace=: the GT set's own clips) */
    if (S->pace > 0) return S->pace;
    if (S->kind == CAR_OPEN && car_kind == CAR_OPEN) p = port_value(PORT_PIT_CREW_OPEN_PACE);
    else if (S->kind == CAR_CLOSED && (car_kind == CAR_CLOSED || car_kind == CAR_STOCK))
        p = port_value(PORT_PIT_CREW_CLOSED_PACE);
    else if (S->kind == CAR_STOCK && car_kind == CAR_STOCK) p = port_value(PORT_PIT_CREW_STOCK_PACE);
    return p > 1.0f ? p : 1.0f;
}

/* A role's release in his Release step (ReleaseAt, else its end) and his nozzle out in his Unplug step (UnplugAt, else
   its end), at the clips' speed. */
float release_at_s(const Set *S, const Role *ro) {
    return moment_s(S, ro, S_RELEASE, ro->release_at);
}

float moment_s(const Set *S, const Role *ro, int step, float at) {
    float d = clip_dur_s(S, ro, step);
    return at >= 0 && at < d ? at : d;
}

float unplug_at_s(const Set *S, const Role *ro) {
    return moment_s(S, ro, S_UNPLUG, ro->unplug_at);
}

/* The two men of a side (Gun, Carrier: Wheel=front,rear), timed together on the service: each wheel's work (the gun
   man's unscrewing and dismount, the carrier's mount, the gun man's screwing) inside its jacks' window, faster when it
   is shorter (three times at most); the carrier mounts once the old wheel is off and on its way (his FreeAt, into
   the gun man's Work), the gun man screws once the new one is on (the carrier's OnAt) and his own part of the
   dismount is over (his DoneAt); the rear wheel after the front one (the gun man walks there, the carrier picks the
   new rear wheel up and carries it there). A man without his partner does his part alone. With the minimum stop
   (paced), a gun man whose carrier comes later than his FreeAt waits at the wheel and starts his Work so late that the
   old wheel is off as the carrier comes (sync_work): the new one on at once, his own times after it unchanged. */
typedef struct SideTimes {
    int f1, f2;                 /* the front, the rear tyre changed */
    float g_out0, c_out0;       /* when each leaves the garage */
    float g_close0, g_close1, c_close0, c_close1;
    float u1, r1, gw1, cm0, cm1, gsc1, gs1, gsig1; /* gsc1: the gun man's screwing starts */
    float gmv1, put1, cp1, cmv1, u2, r2, gw2, cm20, cm21, gsc2, gs2, gsig2;
    float csig2; /* the carrier's Signal2 over (his way out of the car's: Clear), else his last wheel on */
} SideTimes;

/* What the side's times read of a service: its start, the crew's call, the wheels' lifted windows, the set mirrored, and
   pace > 0 (the minimum stop: every gesture at that speed, the windows made long enough by crew_min_stop) or 0 (each
   wheel's work squeezed into its window, one to three times faster), the gun man's way to his front wheel not
   before g_after (its corner man gone: jobs_corner_clear; -INF none), unless he would then come after its lift, and
   whether the stop repairs the car (repair: at_turn). */
typedef struct SideIn {
    float T, call, g_after;
    const float *up, *down;
    int mirror;
    float pace;
    int repair;
} SideIn;

static float dur_s(const Set *S, const Role *ro, int step) {
    return ro ? clip_dur_s(S, ro, step) : 0.0f;
}

/* A wheel's work at a side (k 0 the first wheel, 1 the second): when the carrier's Mount may start (free), the gun
   man's Work is over (done) and the new wheel is home (on, from the Mount's start), at the clips' speed; the length
   of the whole (len: the gun man's screwing over, the carrier's Mount over). Without the moments: one after the other,
   the Work, the Mount, the screwing. */
typedef struct WheelWork {
    float free, done, on, len;
} WheelWork;

static void wheel_work(const Set *S, const Role *g, const Role *c, int k, WheelWork *ww) {
    int work = k ? S_WORK2 : S_WORK, mount = k ? S_MOUNT2 : S_MOUNT;
    ww->free = g ? moment_s(S, g, work, c ? c->free_at[k] : -1.0f) : 0.0f;
    ww->done = g ? moment_s(S, g, work, g->done_at[k]) : 0.0f;
    ww->on = c ? moment_s(S, c, mount, c->on_at[k]) : 0.0f;
    ww->len = maxf(maxf(ww->free + ww->on, ww->done) + dur_s(S, g, k ? S_SCREW2 : S_SCREW),
                   ww->free + dur_s(S, c, mount));
}

/* When a man of a side leaves the garage to have his way out and his Close over as its first wheel goes up. */
static float out_at_turn(const Set *S, const Role *ro, float first_up, float sp) {
    return first_up - dur_s(S, ro, S_CLOSE) / sp - dur_s(S, ro, S_OUT);
}

/* A man who waits in the garage and comes out at his turn this stop: OutAtTurn in every stop, RepairOutAtTurn in a stop
   that repairs the car only (repair: a mod set's man whose way out at the call, or the new wheel he lays down on it,
   meets the pack's damage and corner men at work there; manual, "Pit crews from the Mods folder": places in a
   repair). */
static int at_turn(const Role *ro, int repair) {
    return ro->out_turn || (repair && ro->repair_out_turn);
}

/* When the side's men leave the garage: at the crew's call (STAGGER apart), or a man out at his turn (at_turn) so that
   his way out and his Close end as his side's first wheel goes up (first_up), never before the car stands; a carrier
   with an OutAfter that long after his gun man (their ways out made for one another). */
static void side_out(const Set *S, const SideIn *x, const Role *g, int gi, const Role *c, int ci, float first_up,
                     SideTimes *t) {
    float sp = x->pace > 0 ? x->pace : 1.0f;
    t->g_out0 = t->c_out0 = x->T;
    if (g) {
        t->g_out0 = x->call + STAGGER * (float)gi;
        if (at_turn(g, x->repair)) t->g_out0 = maxf(x->T, out_at_turn(S, g, first_up, sp));
    }
    if (c) {
        t->c_out0 = x->call + STAGGER * (float)ci;
        if (at_turn(c, x->repair)) {
            t->c_out0 = maxf(x->T, out_at_turn(S, c, first_up, sp));
            if (g && c->out_after >= 0.0f) t->c_out0 = t->g_out0 + c->out_after;
        }
    }
}

/* A two-wheel man (Gun, Carrier) out of the garage only at his turn this stop (side_out, at_turn). */
int crew_out_turn(const Inst *in, const Role *ro) {
    return (ro->kind == K_GUN || ro->kind == K_CARRIER) && at_turn(ro, in->job.level > 0);
}

/* A paced gun man's Work started no sooner than his carrier's Mount less the Work's FreeAt (ready, his carrier's
   coming); the carrier late: the old wheel off as he comes, never left off waiting for him. */
static float sync_work(const SideIn *x, const Role *c, float u, float free, float rate, float carrier_ready) {
    return c && x->pace > 0 ? maxf(u, carrier_ready - free / rate) : u;
}

static void side_times(const Set *S, const SideIn *x, const Role *g, int gi, const Role *c, int ci, SideTimes *t) {
    const Role *any = g ? g : c;
    int w1 = any->wheel < 0 ? 0 : any->wheel, w2 = any->wheel2 < 0 ? w1 : any->wheel2;
    int a1 = x->mirror ? (w1 ^ 1) : w1, a2 = x->mirror ? (w2 ^ 1) : w2;
    float T = x->T, end, sp = x->pace > 0 ? x->pace : 1.0f, go, co;
    WheelWork ww;
    memset(t, 0, sizeof(*t));
    t->f1 = x->down[a1] > x->up[a1];
    t->f2 = any->wheel2 >= 0 && x->down[a2] > x->up[a2];
    side_out(S, x, g, gi, c, ci, x->up[t->f1 ? a1 : a2], t);
    go = g ? t->g_out0 + dur_s(S, g, S_OUT) : T;
    co = c ? t->c_out0 + dur_s(S, c, S_OUT) : T;
    t->g_close0 = maxf(maxf(T, go), minf(x->g_after, x->up[t->f1 ? a1 : a2] - dur_s(S, g, S_CLOSE) / sp));
    t->g_close1 = t->g_close0 + dur_s(S, g, S_CLOSE) / sp;
    t->c_close0 = maxf(T, co);
    if (g && c && c->close_after >= 0) t->c_close0 = maxf(t->c_close0, t->g_close0 + c->close_after / sp);
    t->c_close1 = t->c_close0 + dur_s(S, c, S_CLOSE) / sp;
    t->r1 = t->r2 = sp;
    t->gsig1 = t->gs1 = t->g_close1;
    t->cm1 = t->c_close1;
    if (t->f1) {
        wheel_work(S, g, c, 0, &ww);
        t->u1 = maxf(x->up[a1], t->g_close1);
        end = x->down[a1] - 0.1f;
        t->r1 = x->pace > 0 ? x->pace : end > t->u1 ? clampf(ww.len / (end - t->u1), 1.0f, 3.0f) : 3.0f;
        if (g && !c && t->f2 && x->pace <= 0) {
            /* a gun man without a carrier who changes both his wheels: one pace over his two windows (his Move between
               them at the gestures' pace), not his first wheel at ease and his second one squeezed */
            WheelWork w2;
            float both = x->down[a2] - 0.1f - t->u1 - dur_s(S, g, S_MOVE) / sp;
            wheel_work(S, g, c, 1, &w2);
            t->r1 = both > 0.0f ? clampf((ww.len + w2.len) / both, 1.0f, 3.0f) : 3.0f;
        }
        t->u1 = sync_work(x, c, t->u1, ww.free, t->r1, t->c_close1);
        t->gw1 = t->u1 + ww.done / t->r1;
        t->cm0 = maxf(t->u1 + ww.free / t->r1, t->c_close1);
        t->cm1 = t->cm0 + dur_s(S, c, S_MOUNT) / t->r1;
        t->gsc1 = maxf(t->cm0 + ww.on / t->r1, t->gw1);
        t->gs1 = t->gsc1 + dur_s(S, g, S_SCREW) / t->r1;
        /* the front's signal only when the rear waits for no one */
        t->gsig1 = t->gs1 + (t->f2 ? 0.0f : dur_s(S, g, S_SIGNAL) / t->r1);
    }
    t->gsig2 = t->gsig1;
    t->cm21 = t->cm1;
    if (t->f2) {
        t->gmv1 = t->gsig1 + dur_s(S, g, S_MOVE) / sp;
        if (t->f1) {
            /* the front put on: from there he takes the new rear wheel and carries it to the rear (Move) */
            t->put1 = t->cp1 = t->cm1;
            t->cmv1 = t->cm1 + dur_s(S, c, S_MOVE) / sp;
        } else {
            /* the front not changed: he lays its new wheel down (Putaway), then takes the rear one from there (Pickup) */
            t->put1 = t->c_close1 + dur_s(S, c, S_PUTAWAY) / sp;
            t->cp1 = t->put1 + dur_s(S, c, S_PICKUP) / sp;
            t->cmv1 = t->cp1;
        }
        wheel_work(S, g, c, 1, &ww);
        t->u2 = maxf(x->up[a2], t->gmv1);
        end = x->down[a2] - 0.1f;
        t->r2 = x->pace > 0 ? x->pace : end > t->u2 ? clampf(ww.len / (end - t->u2), 1.0f, 3.0f) : 3.0f;
        t->u2 = sync_work(x, c, t->u2, ww.free, t->r2, t->cmv1);
        t->gw2 = t->u2 + ww.done / t->r2;
        t->cm20 = maxf(t->u2 + ww.free / t->r2, t->cmv1);
        t->cm21 = t->cm20 + dur_s(S, c, S_MOUNT2) / t->r2;
        t->gsc2 = maxf(t->cm20 + ww.on / t->r2, t->gw2);
        t->gs2 = t->gsc2 + dur_s(S, g, S_SCREW2) / t->r2;
        /* (a gun man whose Signal2 takes him out of the car's way: his walk at the gestures' pace, never squeezed) */
        t->gsig2 = t->gs2 + dur_s(S, g, S_SIGNAL2) / (g && g->clear ? sp : t->r2);
    }
    t->csig2 = t->cm21 + (t->f2 ? dur_s(S, c, S_SIGNAL2) / sp : 0.0f);
}

/* The gun man and the carrier of a role's side (either may be missing). */
static void side_pair(const Set *S, const Role *ro, int role, const Role **g, int *gi, const Role **c, int *ci) {
    const Role *pa = ro->partner >= 0 ? &S->role[ro->partner] : 0;
    *g = ro->kind == K_GUN ? ro : pa;
    *c = ro->kind == K_CARRIER ? ro : pa;
    *gi = ro->kind == K_GUN ? role : ro->partner;
    *ci = ro->kind == K_CARRIER ? role : ro->partner;
    if (*g && (*g)->kind != K_GUN) *g = 0;
    if (*c && (*c)->kind != K_CARRIER) *c = 0;
}

/* A GuideLead lollipop man's guide (the GT set's board man: the board lowered out over the car's stop before it comes
   in, so that its driver aims at it): started once the car's arrival foreseen (crew_feet.c feet_car_arrival) is no
   farther than his guide's length and his GuideLead, the same rule for every crew and track; never once the service
   has started (his guide then at its start, as without an approach seen). */
void crew_guide_start(Inst *in) {
    int r;
    if (in->t_lower > 0 || in->v.started) return;
    for (r = 0; r < g_set.nroles; r++) {
        const Role *ro = &g_set.role[r];
        float eta;
        if (ro->kind != K_LOLLIPOP || !(ro->guide_lead > 0)) continue;
        eta = feet_car_arrival(in);
        if (eta >= 0 && eta <= ro->guide_lead + clip_dur(ro, S_GUIDE) / inst_pace(in)) in->t_lower = in->v.now;
        return;
    }
}

/* The start of a lollipop man's guide: a GuideLead one's from the car's arrival foreseen, else the car's approach (0:
   not yet). */
static float lollipop_guide(const Inst *in, const Role *ro) {
    return ro->guide_lead > 0 ? in->t_lower : in->t_app;
}

/* When a man waiting at his place takes his ready pose as the car comes (Guide): at its approach (Inst.t_app), else
   his Guide's length before c0 (no approach seen); never before his Out is over nor after c0. */
static float guide_at(const Inst *in, const Role *ro, float out_end, float c0) {
    float g = in->t_app > 0 ? in->t_app : c0 - clip_dur(ro, S_GUIDE);
    return clampf(g, out_end, maxf(out_end, c0));
}

/* A two-wheel man's wait at his place until c0: his Ready, then his ready pose as the car comes (Guide: the GT set's,
   crouched with his gun, bent over his wheel; a set without one waits in his Ready). */
static int side_wait(const Inst *in, const Role *ro, Seg *s, int n, float out_end, float c0) {
    float g = ro->nclip[S_GUIDE] ? guide_at(in, ro, out_end, c0) : c0;
    n = seg_add(s, n, ro, S_READY, out_end, g, 1.0f);
    return seg_add(s, n, ro, S_GUIDE, g, c0, 1.0f);
}

/* Whether a two-wheel man's side has a tyre to change: the service's, else the plan's before it starts (unknown:
   yes). */
static int side_planned(const Inst *in, const Role *ro) {
    const CrewView *v = &in->v;
    int q, w;
    if (!v->plan_ok) return 1;
    for (q = 0; q < 2; q++) {
        w = q ? ro->wheel2 : ro->wheel;
        if (w >= 0 && (v->plan_mask >> (in->mirror ? (w ^ 1) : w)) & 1) return 1;
    }
    return 0;
}

/* The times of a two-wheel man's side in this stop (the service started). */
static void side_of(const Inst *in, const Role *ro, int role, SideTimes *t) {
    const Role *g, *c;
    int gi, ci;
    SideIn x;
    side_pair(&g_set, ro, role, &g, &gi, &c, &ci);
    x.T = in->v.t0;
    x.call = in->t_call;
    x.up = in->v.up;
    x.down = in->v.down;
    x.mirror = in->mirror;
    x.pace = in->paced ? in->pace : 0.0f;
    x.repair = in->job.level > 0; /* (at_turn) */
    /* (either of his wheels': the far side's gun man passes its front corner man on his way to his first, the rear) */
    x.g_after = g ? maxf(jobs_corner_clear(in, g->wheel), jobs_corner_clear(in, g->wheel2)) : -INF;
    side_times(&g_set, &x, g, gi, c, ci, t);
}

/* When the first of the wheel men who cross ahead of the car on their way out leaves the garage (OutAtTurn and an
   Ahead span in his Out: the GT set's far side), INF none (crew_jobs.c: the windscreen man home before, off their way;
   the service started). */
float crew_crossers_out(const Inst *in) {
    float first = INF;
    int r;
    for (r = 0; r < g_set.nroles; r++) {
        const Role *ro = &g_set.role[r];
        SideTimes t;
        if (!crew_out_turn(in, ro) || ro->ahead[S_OUT][0] < 0.0f) continue;
        side_of(in, ro, r, &t);
        if (t.f1 || t.f2) first = minf(first, ro->kind == K_GUN ? t.g_out0 : t.c_out0);
    }
    return first;
}

/* When the wheel man ro (the set's role r) is at his first wheel (his Out over), -INF when his side changes no tyre. */
static float wheel_man_out_end(const Inst *in, const Role *ro, int r) {
    SideTimes t;
    side_of(in, ro, r, &t);
    if (!t.f1 && !t.f2) return -INF;
    return (ro->kind == K_GUN ? t.g_out0 : t.c_out0) + clip_dur_s(&g_set, ro, S_OUT);
}

/* When the wheel men of the side of the set's wheel w (its gun man and carrier, either of whose wheels it is) are all
   out of the garage at their places (their Out over), -INF none works this stop (crew_jobs.c: the corner man's way
   home crosses their ways out). */
float crew_side_out_by(const Inst *in, int w) {
    float last = -INF;
    int r;
    for (r = 0; r < g_set.nroles; r++) {
        const Role *ro = &g_set.role[r];
        if ((ro->kind != K_GUN && ro->kind != K_CARRIER) || (ro->wheel != w && ro->wheel2 != w)) continue;
        last = maxf(last, wheel_man_out_end(in, ro, r));
    }
    return last;
}

/* When the last of the wheel men who cross ahead of the car (crew_crossers_out) is at his first wheel (his Out over:
   past the garage's side of the car), -INF none works (crew_jobs.c: the windscreen man's way home). */
float crew_crossers_by(const Inst *in) {
    float last = -INF;
    int r;
    for (r = 0; r < g_set.nroles; r++) {
        const Role *ro = &g_set.role[r];
        if (!crew_out_turn(in, ro) || ro->ahead[S_OUT][0] < 0.0f) continue;
        last = maxf(last, wheel_man_out_end(in, ro, r));
    }
    return last;
}

/* When the wheel men who cross ahead of the car (crew_crossers_out) have all done their last wheel and stepped out of
   its way (their Signal2 over: Clear), -INF none works (crew_jobs.c: the windscreen man's later window; the service
   started). */
float crew_far_clear(const Inst *in) {
    float last = -INF;
    int r;
    for (r = 0; r < g_set.nroles; r++) {
        const Role *ro = &g_set.role[r];
        SideTimes t;
        if (!crew_out_turn(in, ro) || ro->ahead[S_OUT][0] < 0.0f) continue;
        side_of(in, ro, r, &t);
        if (t.f1 || t.f2) last = maxf(last, ro->kind == K_GUN ? t.gsig2 : t.csig2);
    }
    return last;
}

/* A wheel man's steps from the end of his last wheel (last) to his way home (Done, then Back from home_at); a long
   repair (HOME_EARLY_S and more from then to the release) with his set's walks for it (Home, Rest, Fetch: no man
   standing by the car with nothing to do the whole repair long): home soon after (Home, round the car standing there,
   never through its box), his wait there (Rest), then out again once the car has gone (L) to where his wheels left
   him (Fetch) and his Back from there with his old wheel. */
static int wheel_home(const Inst *in, const Role *ro, Seg *s, int n, float last, float L) {
    float R = in->v.release, h, e, b0;
    if (ro->nclip[S_HOME] && ro->nclip[S_REST] && ro->nclip[S_FETCH] && R < INF && R - last >= HOME_EARLY_S) {
        h = last + HOME_EARLY_WAIT_S;
        n = seg_add(s, n, ro, S_DONE, last, h, 1.0f);
        e = once_end(ro, S_HOME, h, 1.0f);
        n = seg_add(s, n, ro, S_HOME, h, e, 1.0f);
        b0 = maxf(maxf(R + 0.5f, e), L);
        n = seg_add(s, n, ro, S_REST, e, b0, 1.0f);
        e = once_end(ro, S_FETCH, b0, 1.0f);
        n = seg_add(s, n, ro, S_FETCH, b0, e, 1.0f);
        return seg_back(s, n, ro, e);
    }
    b0 = home_at(in, ro, last, L);
    n = seg_add(s, n, ro, S_DONE, last, b0, 1.0f);
    return seg_back(s, n, ro, b0);
}

/* A two-wheel man's steps from his Ready on (the service started). */
static int side_segments(const Inst *in, const Role *ro, int role, Seg *s, int n, float out_end, float L) {
    float R = in->v.release, last, b0, sp = inst_pace(in);
    SideTimes t;
    side_of(in, ro, role, &t);
    if (!t.f1 && !t.f2) {
        b0 = maxf(maxf(R + 0.5f, out_end), L);
        n = seg_add(s, n, ro, S_READY, out_end, b0, 1.0f);
        return seg_back(s, n, ro, b0);
    }
    if (ro->kind == K_GUN) {
        float p;
        n = side_wait(in, ro, s, n, out_end, t.g_close0);
        n = seg_add(s, n, ro, S_CLOSE, t.g_close0, t.g_close1, sp);
        last = t.g_close1;
        if (t.f1) {
            n = seg_add(s, n, ro, S_STEADY, t.g_close1, t.u1, 1.0f);
            n = seg_add(s, n, ro, S_WORK, t.u1, t.gw1, t.r1);
            n = seg_add(s, n, ro, S_HOLD, t.gw1, t.gsc1, 1.0f);
            n = seg_add(s, n, ro, S_SCREW, t.gsc1, t.gs1, t.r1);
            last = t.gs1;
            if (!t.f2) {
                /* the front alone: his signal, its last pose held until he goes back */
                b0 = maxf(maxf(R + 0.5f, t.gsig1), L);
                n = seg_add(s, n, ro, S_SIGNAL, t.gs1, b0, t.r1);
                return seg_back(s, n, ro, b0);
            }
        }
        p = t.gsig1;
        n = seg_add(s, n, ro, S_MOVE, p, t.gmv1, sp);
        n = seg_add(s, n, ro, S_HOLD2, t.gmv1, t.u2, 1.0f);
        n = seg_add(s, n, ro, S_WORK2, t.u2, t.gw2, t.r2);
        n = seg_add(s, n, ro, S_HOLD2, t.gw2, t.gsc2, 1.0f);
        n = seg_add(s, n, ro, S_SCREW2, t.gsc2, t.gs2, t.r2);
        n = seg_add(s, n, ro, S_SIGNAL2, t.gs2, t.gsig2, ro->clear ? sp : t.r2);
        last = t.gsig2;
    } else {
        n = side_wait(in, ro, s, n, out_end, t.c_close0);
        n = seg_add(s, n, ro, S_CLOSE, t.c_close0, t.c_close1, sp);
        last = t.c_close1;
        if (t.f1) {
            n = seg_add(s, n, ro, S_STEADY, t.c_close1, t.cm0, 1.0f);
            n = seg_add(s, n, ro, S_MOUNT, t.cm0, t.cm1, t.r1);
            last = t.cm1;
            if (!t.f2) {
                b0 = maxf(maxf(R + 0.5f, last), L);
                n = seg_add(s, n, ro, S_AFTER, last, b0, 1.0f);
                return seg_back(s, n, ro, b0);
            }
        }
        if (t.f1) {
            n = seg_add(s, n, ro, S_MOVE, t.cm1, t.cmv1, sp);
        } else {
            n = seg_add(s, n, ro, S_PUTAWAY, t.c_close1, t.put1, sp);
            n = seg_add(s, n, ro, S_PICKUP, t.put1, t.cp1, sp);
        }
        n = seg_add(s, n, ro, S_STEADY2, t.cmv1, t.cm20, 1.0f);
        n = seg_add(s, n, ro, S_MOUNT2, t.cm20, t.cm21, t.r2);
        /* (the GT set's far side: out of the car's way before its release, Clear) */
        n = seg_add(s, n, ro, S_SIGNAL2, t.cm21, t.csig2, sp);
        last = t.csig2;
    }
    return wheel_home(in, ro, s, n, last, L);
}

/* When the car has left the stall (LEAVE_M): no man goes back before; the car's place unknown, the release; not known
   yet, INF. */
float crew_left_at(const Inst *in) {
    return in->t_left > 0 ? in->t_left : in->v.away < 0 ? in->v.release : INF;
}

/* A two-wheel man out at his turn (OutAtTurn: the GT set's wheel men): in the garage, his new wheel or his gun with
   him, while the car comes and stands; out when side_out says, his side's steps then; never out when his side has
   no tyre to change (in the garage until the car has left). */
static int turn_segments(const Inst *in, const Role *ro, int role, Seg *s) {
    float o, out_end, b0;
    SideTimes t;
    int n;
    if (!in->v.started) return seg_add(s, 0, ro, S_GARAGE, in->t_call - 1.0f, INF, 1.0f);
    side_of(in, ro, role, &t);
    if (!t.f1 && !t.f2) {
        b0 = maxf(in->v.release + 0.5f, crew_left_at(in));
        n = seg_add(s, 0, ro, S_GARAGE, in->t_call - 1.0f, b0, 1.0f);
        return seg_add(s, n, ro, S_END, b0, INF, 1.0f);
    }
    o = ro->kind == K_GUN ? t.g_out0 : t.c_out0;
    n = seg_add(s, 0, ro, S_GARAGE, in->t_call - 1.0f, o, 1.0f);
    out_end = once_end(ro, S_OUT, o, 1.0f);
    n = seg_add(s, n, ro, S_OUT, o, out_end, 1.0f);
    return side_segments(in, ro, role, s, n, out_end, crew_left_at(in));
}

/* The steps of a man of an instance as the stop goes (absolute times on the session's clock). */
static int segments_plan(const Inst *in, const Role *ro, int role, Seg *s) {
    const CrewView *v = &in->v;
    float tc = in->t_call + STAGGER * (float)role, out_end, T = v->t0, R = v->release, sp = inst_pace(in);
    float L = crew_left_at(in);
    int n = 0;
    /* a GT man whose job the stop has not (no piece to replace, no suspension to mend): he stays in the garage */
    if (ro->kind >= K_SCREEN && !jobs_role_on(in, ro)) return 0;
    if (crew_out_turn(in, ro)) return turn_segments(in, ro, role, s);
    if (ro->kind == K_BODY) return jobs_body_segments(in, ro, role, s, L);
    n = seg_add(s, n, ro, S_GARAGE, in->t_call - 1.0f, tc, 1.0f);
    out_end = once_end(ro, S_OUT, tc, 1.0f);
    n = seg_add(s, n, ro, S_OUT, tc, out_end, 1.0f);
    if (!v->started) {
        if (ro->kind == K_LOLLIPOP && lollipop_guide(in, ro) > 0) {
            float g = maxf(lollipop_guide(in, ro), out_end), ge = once_end(ro, S_GUIDE, g, sp);
            n = seg_add(s, n, ro, S_READY, out_end, g, 1.0f);
            n = seg_add(s, n, ro, S_GUIDE, g, ge, sp);
            return seg_add(s, n, ro, S_STEADY, ge, INF, 1.0f);
        }
        if ((ro->kind == K_GUN || ro->kind == K_CARRIER) && ro->nclip[S_GUIDE] && in->t_app > 0 &&
            side_planned(in, ro)) {
            /* a two-wheel man at his place: his ready pose as the car comes, held until it stands */
            float g = maxf(in->t_app, out_end);
            n = seg_add(s, n, ro, S_READY, out_end, g, 1.0f);
            return seg_add(s, n, ro, S_GUIDE, g, INF, 1.0f);
        }
        return seg_add(s, n, ro, S_READY, out_end, INF, 1.0f);
    }
    if (ro->kind == K_GUN || ro->kind == K_CARRIER) return side_segments(in, ro, role, s, n, out_end, L);
    if (ro->kind >= K_SCREEN) return jobs_segments(in, ro, s, n, out_end, L);
    if (ro->kind == K_WHEEL) {
        /* its wheel: the data's, or the other side's when the crew is mirrored */
        int w = ro->wheel < 0 ? 0 : ro->wheel, aw = in->mirror ? (w ^ 1) : w;
        float c0, c1, w0, w1, D, rate, e, d0, b0;
        if (!(v->down[aw] > v->up[aw]) || !ro->nclip[S_WORK]) {
            if (ro->nclip[S_RELEASE]) {
                /* the departure is his (the stock-car set's front-left man, ReleaseAt): given from his post all the same */
                float r0 = maxf(R - release_at_s(&g_set, ro) / sp, out_end), r1 = once_end(ro, S_RELEASE, r0, sp);
                n = seg_add(s, n, ro, S_READY, out_end, r0, 1.0f);
                n = seg_add(s, n, ro, S_RELEASE, r0, r1, sp);
                b0 = maxf(maxf(R + 0.5f, r1), L);
                n = seg_add(s, n, ro, S_DONE, r1, b0, 1.0f);
                return seg_back(s, n, ro, b0);
            }
            /* its tyre is not changed: it stays where it waits */
            b0 = R + 0.5f > out_end ? R + 0.5f : out_end;
            if (L > b0) b0 = L;
            n = seg_add(s, n, ro, S_READY, out_end, b0, 1.0f);
            return seg_back(s, n, ro, b0);
        }
        c0 = T > out_end ? T : out_end;
        n = seg_add(s, n, ro, S_READY, out_end, c0, 1.0f);
        c1 = once_end(ro, S_CLOSE, c0, sp);
        n = seg_add(s, n, ro, S_CLOSE, c0, c1, sp);
        w0 = v->up[aw] > c1 ? v->up[aw] : c1;
        w1 = v->down[aw] - 0.1f;
        D = clip_dur(ro, S_WORK);
        /* the tyre's work fills the jacks' time: faster when it is shorter than the clips (three times at most); with the
           minimum stop at the set's pace, the jacks held up for it (crew_min_stop) */
        rate = in->paced ? sp : w1 > w0 ? clampf(D / (w1 - w0), 1.0f, 3.0f) : 3.0f;
        n = seg_add(s, n, ro, S_STEADY, c1, w0, 1.0f);
        e = once_end(ro, S_WORK, w0, rate);
        n = seg_add(s, n, ro, S_WORK, w0, e, rate);
        d0 = once_end(ro, S_SIGNAL, e, sp);
        n = seg_add(s, n, ro, S_SIGNAL, e, d0, sp);
        if (ro->nclip[S_RELEASE]) {
            /* the departure is his (the stock-car set's front-left man): his arm up (Await) until his wave's moment
               (ReleaseAt) is the release */
            float r0 = maxf(R - release_at_s(&g_set, ro) / sp, d0);
            n = seg_add(s, n, ro, S_AWAIT, d0, r0, 1.0f);
            d0 = once_end(ro, S_RELEASE, r0, sp);
            n = seg_add(s, n, ro, S_RELEASE, r0, d0, sp);
        }
        b0 = R + 0.5f > d0 ? R + 0.5f : d0;
        if (L > b0) b0 = L;
        n = seg_add(s, n, ro, S_DONE, d0, b0, 1.0f);
        return seg_back(s, n, ro, b0);
    }
    if (ro->kind == K_FUEL) {
        float g, rate, p0, f0, f1, u, ur, b0;
        if (!(v->fuel1 > v->fuel0 + 0.05f) || !ro->nclip[S_FILL]) {
            /* no fuel: the fuel man stays at his post (on a long stop, home soon after its start: home_at) */
            b0 = home_at(in, ro, maxf(out_end, T), L);
            n = seg_add(s, n, ro, S_READY, out_end, b0, 1.0f);
            return seg_back(s, n, ro, b0);
        }
        g = T > out_end ? T : out_end;
        n = seg_add(s, n, ro, S_READY, out_end, g, 1.0f);
        /* to the filler and plugged when the fuel starts to flow (the minimum stop: at the set's pace, the flow waiting
           for the nozzle) */
        rate = in->paced ? sp : v->fuel0 > g + 0.05f ? clampf((clip_dur(ro, S_GO) + clip_dur(ro, S_PLUG)) / (v->fuel0 - g), 1.0f, 3.0f) : 3.0f;
        p0 = once_end(ro, S_GO, g, rate);
        n = seg_add(s, n, ro, S_GO, g, p0, rate);
        f0 = once_end(ro, S_PLUG, p0, rate);
        n = seg_add(s, n, ro, S_PLUG, p0, f0, rate);
        f1 = v->fuel1 > f0 ? v->fuel1 : f0;
        n = seg_add(s, n, ro, S_FILL, f0, f1, 1.0f);
        ur = in->paced ? sp : R > f1 + 0.3f ? clampf(unplug_at_s(&g_set, ro) / (R - f1), 1.0f, 3.0f) : 3.0f;
        u = once_end(ro, S_UNPLUG, f1, ur);
        n = seg_add(s, n, ro, S_UNPLUG, f1, u, ur);
        b0 = home_at(in, ro, u, L);
        n = seg_add(s, n, ro, S_DONE, u, b0, 1.0f);
        return seg_back(s, n, ro, b0);
    }
    {
        /* the lollipop man: waves the car in, holds it, lifts the lollipop when the service ends */
        float g = lollipop_guide(in, ro), ge, gr = sp, rel0, a, dd, aw;
        if (!(g > 0 && g < T)) g = T;
        if (g < out_end) g = out_end;
        if (!in->paced && g >= T && g + clip_dur(ro, S_GUIDE) > T + 1.5f) gr = clampf(clip_dur(ro, S_GUIDE) / 1.5f, 1.0f, 3.0f);
        n = seg_add(s, n, ro, S_READY, out_end, g, 1.0f);
        ge = once_end(ro, S_GUIDE, g, gr);
        n = seg_add(s, n, ro, S_GUIDE, g, ge, gr);
        rel0 = R - release_at_s(&g_set, ro) / sp;
        if (rel0 < ge) rel0 = ge;
        if (ro->nclip[S_MATCH]) {
            /* the stock-car set's chief: his pit board over the stall (Steady) until the car is on its mark, taken back
               then (Match), his idle (Await) through the release (a Release of his after it, if the set has one) */
            float m0 = maxf(T, ge), m1 = once_end(ro, S_MATCH, m0, 1.0f);
            n = seg_add(s, n, ro, S_STEADY, ge, m0, 1.0f);
            n = seg_add(s, n, ro, S_MATCH, m0, m1, 1.0f);
            if (rel0 < m1) rel0 = m1;
            if (ro->nclip[S_RELEASE]) n = seg_add(s, n, ro, S_AWAIT, m1, rel0, 1.0f);
            else rel0 = m1;
        } else {
            n = seg_add(s, n, ro, S_STEADY, ge, rel0, 1.0f);
        }
        a = once_end(ro, S_RELEASE, rel0, sp);
        n = seg_add(s, n, ro, S_RELEASE, rel0, a, sp);
        /* he waits for the car to leave, one second at least, then sees it off */
        aw = a + 1.0f > L ? a + 1.0f : L;
        n = seg_add(s, n, ro, S_AWAIT, a, aw, 1.0f);
        dd = once_end(ro, S_DEPARTED, aw, 1.0f);
        n = seg_add(s, n, ro, S_DEPARTED, aw, dd, 1.0f);
        return seg_back(s, n, ro, dd);
    }
}

/* A man's walks home with the car's wheels after a stop that ended early (Inst.trip, trips_plan), from t: each the step
   that picks the wheel up where it lies, if one (from its own time pick_off, until the wheel is up in his hands), and his
   walk home (Back, Cancel: from its start, where it picks the wheel up itself, or from its own carry time with the wheel
   already in his hands), at the clips' speed, moved as trips_plan found (Seg.d0, d1); between two walks he is in the
   garage a moment (End, not drawn), in his garage idle, then out again (Out); then End (gone once there). */
static int seg_trips(const Inst *in, const Role *ro, int r, Seg *s, int m, float t) {
    int k, j;
    float e;
    for (k = 0; k < in->ntrip[r]; k++) {
        const Trip *tp = &in->trip[r][k];
        if (k > 0) {
            m = seg_add(s, m, ro, S_END, t, t + TRIP_GAP, 1.0f);
            t += TRIP_GAP;
            m = seg_add(s, m, ro, S_GARAGE, t, t + TRIP_IDLE, 1.0f);
            t += TRIP_IDLE;
            e = once_end(ro, S_OUT, t, 1.0f);
            j = m;
            m = seg_add(s, m, ro, S_OUT, t, e, 1.0f);
            if (m > j) {
                /* out again: his walk out bent so that it ends where the step that takes the wheel begins */
                s[j].rb = e;
                memcpy(s[j].d1, tp->od, sizeof(tp->od));
                s[j].trip = k + 1;
                s[j].part = 3;
            }
            t = e;
        }
        if (tp->pick >= 0 && tp->pick_carry > tp->pick_off) {
            e = t + (tp->pick_carry - tp->pick_off);
            j = m;
            m = seg_add(s, m, ro, tp->pick, t, e, 1.0f);
            if (m > j) {
                s[j].off = tp->pick_off;
                s[j].lift = t + (tp->pick_lift - tp->pick_off);
                s[j].rb = s[j].lift;
                memcpy(s[j].d0, tp->pd0, sizeof(tp->pd0));
                memcpy(s[j].d1, tp->pd1, sizeof(tp->pd1));
                s[j].trip = k + 1;
                s[j].part = 1;
                t = e;
            }
        }
        e = t + (clip_dur(ro, tp->home) - tp->home_off);
        j = m;
        m = seg_add(s, m, ro, tp->home, t, e, 1.0f);
        if (m > j) {
            s[j].off = tp->home_off;
            s[j].lift = tp->home_lift >= 0 ? t + (tp->home_lift - tp->home_off) : -1.0f;
            s[j].rb = s[j].lift >= 0 ? s[j].lift : t;
            memcpy(s[j].d0, tp->hd0, sizeof(tp->hd0));
            memcpy(s[j].d1, tp->hd1, sizeof(tp->hd1));
            s[j].trip = k + 1;
            s[j].part = 2;
            t = e;
        }
    }
    return seg_add(s, m, ro, S_END, t, INF, 1.0f);
}

/* A stop that ends early (Inst.t_cut, crew_set): a man's steps up to the cut E, then his way to the garage, whatever
   the stop still had for him (the port's rule, as after a departure: "A stop that ends early"):
   - already on his way back (Back, End): as he goes;
   - still in his garage idle (not out yet, STAGGER): he stays in the garage, gone (End);
   - coming out (Out): his Out to its end, then back from his post (below);
   - with the car's wheels to bring home (trips_plan: one in his hands, others lying where his steps put them): his walks
     home with them, one at a time (seg_trips);
   - any other step (the lollipop man's guide or hold, a man at his wheel with nothing to carry, the fuel man at the
     filler, a man done): his Back from where he stands, blended from his pose at E (BLEND) like any step.
   Each then End (gone once there). A man in an idle (a looping step) keeps it for his wait (Inst.cut_wait) before his
   way home: the ways kept apart (trips_plan). out_end: the end of his Out. */
static int seg_cut(const Inst *in, const Role *ro, int r, Seg *s, int n, float E, float out_end) {
    int k, m = 0, cur = -1, step;
    float e;
    for (k = 0; k < n; k++) {
        if ((s[k].step == S_BACK || s[k].step == S_END) && s[k].a <= E) return n;
    }
    for (k = 0; k < n; k++) {
        if (s[k].a < E) cur = k;
    }
    if (cur < 0) return n;
    step = s[cur].step;
    if (step == S_GARAGE) {
        s[cur].b = E;
        return seg_add(s, cur + 1, ro, S_END, E, INF, 1.0f);
    }
    if (step == S_OUT) {
        m = cur + 1;
        E = out_end;
    } else {
        m = cur + 1;
        if (k_loop[step]) E += in->cut_wait[r];
        if (s[cur].b > E || k_loop[step]) s[cur].b = E;
    }
    if (in->ntrip[r] > 0) return seg_trips(in, ro, r, s, m, E);
    e = once_end(ro, S_BACK, E, 1.0f);
    m = seg_add(s, m, ro, S_BACK, E, e, 1.0f);
    return seg_add(s, m, ro, S_END, e, INF, 1.0f);
}

/* The steps of a man of an instance (absolute times on the session's clock): the stop's, cut where it ended early. */
int segments(const Inst *in, const Role *ro, int role, Seg *s) {
    int n = segments_plan(in, ro, role, s), k;
    float out_end = once_end(ro, S_OUT, in->t_call + STAGGER * (float)role, 1.0f);
    /* (a man out at his turn: his own way out's end) */
    for (k = 0; k < n; k++)
        if (s[k].step == S_OUT) out_end = s[k].b;
    if (in->t_cut > 0) n = seg_cut(in, ro, role, s, n, in->t_cut, out_end);
    return n;
}

/* Whether a role works in a stop: a stop/go shows its StopGo roles alone, ~Animated Pit Crew 1 its Lite ones, 2 all. */
int role_in_stop(const Role *ro, int stopgo, int mode) {
    return ro->nchunk && (stopgo ? ro->stopgo : (mode >= 2 || ro->lite));
}

int man_in_stop(const Inst *in, int r, int mode) {
    return ((in->roles_on >> r) & 1u) && role_in_stop(&g_set.role[r], in->stopgo, mode);
}

/* The minimum stop's fuel man: plugged (Go, Plug) before the flow starts (s->fuel_t0 moved later when he arrives after
   the game's start, the flow's length kept), out once his nozzle is out (UnplugAt: the stock-car set's fuel man walks
   his hose back after it). Returns that clock, -INF without a flow or a fuel man. Only set S's roles in roles (bit per
   role). */
static float min_stop_fuel_out(const Set *S, unsigned roles, CrewStop *s, int mode, float p) {
    float out = -INF;
    int r;
    if (!(s->fuel1 > s->fuel0 + 0.05f)) return out;
    for (r = 0; r < S->nroles; r++) {
        const Role *ro = &S->role[r];
        float call = s->call >= 0 ? s->call : s->t0 - 100.0f, f0, sh;
        if (!((roles >> r) & 1u) || ro->kind != K_FUEL || !role_in_stop(ro, s->stopgo, mode) || !ro->nclip[S_FILL])
            continue;
        f0 = maxf(s->t0, call + STAGGER * (float)r + clip_dur_s(S, ro, S_OUT));
        f0 += (clip_dur_s(S, ro, S_GO) + clip_dur_s(S, ro, S_PLUG)) / p;
        if (f0 > s->fuel_t0) s->fuel_t0 = f0;
        sh = s->fuel_t0 - s->fuel0;
        out = maxf(out, maxf(s->fuel1 + sh, f0) + unplug_at_s(S, ro) / p);
    }
    return out;
}

/* [Set] TyresAfterFuel (the GT stop: the car stays on its wheels while it is fuelled): the jacks' law starts once the
   fuel man's nozzle is out (fuel_out), its first ramp then. Every changed wheel's window, and its hold, moves that much
   later. Returns the delay: 0 when the set does not ask for it, without fuel or tyres, or when the nozzle is out before
   the first lift anyway. */
static float min_stop_lift_delay(const Set *S, CrewStop *s, float fuel_out) {
    float first = INF, delay;
    int w;
    if (!S->tyres_after_fuel) return 0.0f;
    for (w = 0; w < 4; w++) {
        if (s->down[w] > s->up[w]) first = minf(first, s->up[w] - JACK_RAMP_S);
    }
    if (!(fuel_out > first)) return 0.0f;
    delay = fuel_out - first;
    for (w = 0; w < 4; w++) {
        if (!(s->down[w] > s->up[w])) continue;
        s->up[w] += delay;
        s->down[w] += delay;
        s->hold[w] = s->down[w];
    }
    return delay;
}

/* The men a stop's length is made from (crew_min_stop): a set, those of its roles that are in the car's crew (bit per
   role), the speed they play their gestures at and whether that set is mirrored at this stall. */
typedef struct StopPart {
    const Set *S;
    unsigned roles;
    float pace;
    int mirror;
} StopPart;

/* A part has a man of this kind. */
static int part_has(const StopPart *pt, int kind) {
    int r;
    for (r = 0; r < pt->S->nroles; r++) {
        if (((pt->roles >> r) & 1u) && pt->S->role[r].kind == kind) return 1;
    }
    return 0;
}

/* The wheels' men of a part: each wheel's jacks held up until its man is done (down_need), their work's end (work) and
   the GT set's far side out of the car's way (clear). */
static void min_stop_wheels(const StopPart *pt, const CrewStop *s, int mode, const float up[4], const float dn[4],
                            float down_need[4], float *work, float *clear) {
    const Set *S = pt->S;
    float T = s->t0, p = pt->pace;
    int r, w;
    for (r = 0; r < S->nroles; r++) {
        const Role *ro = &S->role[r];
        float call = s->call >= 0 ? s->call : T - 100.0f, out_end = call + STAGGER * (float)r + clip_dur_s(S, ro, S_OUT);
        if (!((pt->roles >> r) & 1u) || !role_in_stop(ro, s->stopgo, mode)) continue;
        if (ro->kind == K_WHEEL) {
            int ww = ro->wheel < 0 ? 0 : ro->wheel, aw = pt->mirror ? (ww ^ 1) : ww;
            float c1, w0, e;
            if (!(dn[aw] > up[aw]) || !ro->nclip[S_WORK]) continue;
            c1 = maxf(T, out_end) + clip_dur_s(S, ro, S_CLOSE) / p;
            w0 = maxf(up[aw], c1);
            e = w0 + clip_dur_s(S, ro, S_WORK) / p;
            down_need[aw] = maxf(down_need[aw], e + 0.1f);
            *work = maxf(*work, e);
        } else if (ro->kind == K_GUN || (ro->kind == K_CARRIER && (ro->partner < 0 || S->role[ro->partner].kind != K_GUN))) {
            /* a side, once (by its gun man, or a carrier alone) */
            const Role *g, *c;
            int gi, ci, w1, w2, a1, a2;
            float big[4];
            SideTimes t;
            SideIn x;
            side_pair(S, ro, r, &g, &gi, &c, &ci);
            for (w = 0; w < 4; w++) big[w] = dn[w] > up[w] ? INF : dn[w];
            x.T = T;
            x.call = call;
            x.up = up;
            x.down = big;
            x.mirror = pt->mirror;
            x.pace = p;
            x.g_after = -INF;
            /* (in a stop that repairs the car, the RepairOutAtTurn men out at their turn: at_turn) */
            x.repair = s->repair_t > 0.0f;
            side_times(S, &x, g, gi, c, ci, &t);
            w1 = ro->wheel < 0 ? 0 : ro->wheel;
            w2 = ro->wheel2 < 0 ? w1 : ro->wheel2;
            a1 = pt->mirror ? (w1 ^ 1) : w1;
            a2 = pt->mirror ? (w2 ^ 1) : w2;
            if (t.f1) {
                down_need[a1] = maxf(down_need[a1], maxf(t.gs1, t.cm1) + 0.1f);
                *work = maxf(*work, maxf(t.gs1, t.cm1));
            }
            if (t.f2) {
                down_need[a2] = maxf(down_need[a2], maxf(t.gs2, t.cm21) + 0.1f);
                *work = maxf(*work, maxf(t.gs2, t.cm21));
                /* the GT set's far side out of the car's way (Clear), the jacks coming down meanwhile */
                if (g && g->clear) *clear = maxf(*clear, t.gsig2);
                if (c && c->clear) *clear = maxf(*clear, t.csig2);
            }
        }
    }
}

/* The release a part's men need once the work is done at `work`: the lollipop man's guide, then his lift; a wheel man
   with a Release (the stock-car set's front-left man): his work, his own signal, then his wave once every work is done
   (ReleaseAt in it). -INF without them. */
static float min_stop_release(const StopPart *pt, const CrewStop *s, int mode, const float up[4], const float dn[4],
                              float work) {
    const Set *S = pt->S;
    float T = s->t0, p = pt->pace, need = -INF;
    int r;
    for (r = 0; r < S->nroles; r++) {
        const Role *ro = &S->role[r];
        float call = s->call >= 0 ? s->call : T - 100.0f, out_end = call + STAGGER * (float)r + clip_dur_s(S, ro, S_OUT), g, ge;
        if (!((pt->roles >> r) & 1u) || !role_in_stop(ro, s->stopgo, mode)) continue;
        if (ro->kind == K_WHEEL && ro->nclip[S_RELEASE]) {
            int ww = ro->wheel < 0 ? 0 : ro->wheel, aw = pt->mirror ? (ww ^ 1) : ww;
            float ready = out_end;
            if (dn[aw] > up[aw] && ro->nclip[S_WORK]) {
                float c1 = maxf(T, out_end) + clip_dur_s(S, ro, S_CLOSE) / p, w0 = maxf(up[aw], c1);
                ready = w0 + (clip_dur_s(S, ro, S_WORK) + clip_dur_s(S, ro, S_SIGNAL)) / p;
            }
            need = maxf(need, maxf(ready, work) + release_at_s(S, ro) / p);
            continue;
        }
        if (ro->kind != K_LOLLIPOP) continue;
        g = s->app > 0 && s->app < T ? s->app : T;
        if (g < out_end) g = out_end;
        ge = g + clip_dur_s(S, ro, S_GUIDE) / p;
        if (ro->nclip[S_CLOSE]) ge = maxf(T, ge) + clip_dur_s(S, ro, S_CLOSE) / p;
        need = maxf(need, maxf(ge, work) + release_at_s(S, ro) / p);
    }
    return need;
}

/* ~Pit Crew Sets The Minimum Stop (crew.h): the times the men's gestures need, at the set's pace, from the service's
   own times; the steps above then play every gesture at that pace (Inst.paced). The rules are the steps' own:
   - a wheel man (one wheel): out of the garage at his call (STAGGER apart, his Out), his close from the service's start
     or his arrival, his work from his wheel lifted (its window's start) or his close's end; the jacks held up until his
     work's end + 0.1 s (the steps end the work 0.1 s before the drop);
   - the two men of a side (Gun, Carrier): side_times at the pace, the windows open-ended: the front's jacks until the
     gun man's screwing of it + 0.1 s, the rear's until his screwing of it + 0.1 s;
   - the fuel man: plugged (Go, Plug) before the flow starts (the flow waits for him, its length kept), unplugged before
     the release; with the set's TyresAfterFuel, the jacks' law itself after his unplugging (min_stop_lift_delay);
   - the lollipop man: his guide from the car's approach (or the service's start, or his arrival), then his release's
     lift once every wheel's work and the fuel man's unplugging are done: the release at its end.
   The set is ms (crew_min_stop_set's): the pack's, or a set of Mods/PitCrew with StopLength=Gestures, whose own men play
   at its pace and the pack's men lent to it (Complete=) at their own set's, each at his own set's place in it. Only the
   roles of the whole crew's stop (a stop/go: the StopGo roles), whatever crew is drawn (CREW_STOP_LEVEL). Nothing is
   read but the sets' clip lengths and roles, fixed since the track's load (the simulation's step calls this). 0, the
   times left as they are, with ms < 0. */
static int min_stop_from(CrewStop *s, int ms) {
    StopPart part[2];
    const Set *S;
    float R, work = -INF, need = -INF, clear = -INF, fuel_end = -INF, ready = -INF, down_need[4], up[4], dn[4];
    int r, w, k, np = 1, mate, mode = CREW_STOP_LEVEL;
    s->until = s->release;
    s->fuel_t0 = s->fuel0;
    s->lift_delay = 0.0f;
    s->one_lift = 0;
    s->pace = 1.0f;
    s->set[0] = 0;
    for (w = 0; w < 4; w++) {
        s->hold[w] = s->down[w] > s->up[w] ? s->down[w] : 0.0f;
        down_need[w] = -INF;
    }
    if (ms < 0) return 0;
    S = &g_crew_sets[ms];
    part[0].S = S;
    part[0].roles = ~0u;
    part[0].pace = set_pace(S, s->kind);
    /* (a set of Mods/PitCrew's: the pack's men that complete it, at their own set's pace) */
    mate = crew_stop_mate(ms, &part[1].roles);
    if (mate >= 0 && part[1].roles) {
        part[1].S = &g_crew_sets[mate];
        part[1].pace = set_pace(part[1].S, s->kind);
        np = 2;
    }
    for (k = 0; k < np; k++)
        part[k].mirror = (s->garage_left ? part[k].S->garage_right : !part[k].S->garage_right) ^ g_test_mirror;
    s->pace = part[0].pace;
    if (np > 1) snprintf(s->set, sizeof(s->set), "%s, %s's men lent", S->name, part[1].S->name);
    else str_copy(s->set, sizeof(s->set), S->name);
    R = s->release;
    for (k = 0; k < np; k++) {
        fuel_end = maxf(fuel_end, min_stop_fuel_out(part[k].S, part[k].roles, s, mode, part[k].pace));
        ready = maxf(ready, jobs_lift_ready(part[k].S, part[k].roles, s, mode, part[k].pace));
    }
    /* the jacks' law waits for the nozzle out and for the air-jack man's lance in (crew_jobs.c) */
    s->lift_delay = min_stop_lift_delay(S, s, maxf(fuel_end, ready));
    /* an air-jack man in the stop: the whole car up and down as one, each wheel's window the car's */
    for (k = 0; k < np; k++) {
        for (r = 0; r < part[k].S->nroles; r++) {
            const Role *ro = &part[k].S->role[r];
            if (((part[k].roles >> r) & 1u) && ro->kind == K_JACK && ro->nclip[S_PLUG] &&
                role_in_stop(ro, s->stopgo, mode))
                s->one_lift = 1;
        }
    }
    memcpy(up, s->up, sizeof(up));
    memcpy(dn, s->down, sizeof(dn));
    if (s->one_lift) jacks_one_window(up, dn);
    for (k = 0; k < np; k++) min_stop_wheels(&part[k], s, mode, up, dn, down_need, &work, &clear);
    work = maxf(work, fuel_end);
    /* the damage crew's new pieces fitted and screwed (crew_jobs.c): the set's own, or the pack's lent to it */
    for (k = 0; k < np; k++) {
        if (k == 0 || part_has(&part[k], K_BODY)) work = maxf(work, jobs_repair_need(part[k].S, s, mode, part[k].pace));
    }
    for (k = 0; k < np; k++) need = maxf(need, min_stop_release(&part[k], s, mode, up, dn, work));
    need = maxf(maxf(need, work), clear);
    for (w = 0; w < 4; w++) {
        if (!(s->down[w] > s->up[w])) continue;
        if (down_need[w] > s->hold[w]) s->hold[w] = down_need[w];
        need = maxf(need, s->hold[w]);
    }
    if (need > R) s->until = need;
    return 1;
}

/* ~Pit Crew Sets The Minimum Stop (crew.h): the stop made from the car's set (min_stop_from). Online a set of
   Mods/PitCrew's (StopLength=Gestures) never makes it shorter than the pack's set would: each machine serves its own
   cars' stops and sends their times (net_cars.c, NET_EV_STOP), so a set's own speed is its player's cost, never a gain
   over the others (the pack is the same in every copy of a version). */
int crew_min_stop(CrewStop *s) {
    CrewStop given = *s, floor;
    int ms = -1, pk;
    if (port_on(PORT_PIT_CREW_MIN_STOP) && crew_active()) ms = crew_min_stop_set(s->kind);
    if (!min_stop_from(s, ms)) return 0;
    pk = crew_pack_set(s->kind);
    if (net_active() && pk >= 0 && pk != ms) {
        floor = given;
        if (min_stop_from(&floor, pk) && floor.until > s->until) {
            /* the pack's set's whole result (its jacks, its flow, its release), named so in the journal */
            *s = floor;
            snprintf(s->set, sizeof(s->set), "%s: the online floor", floor.set);
        }
    }
    return 1;
}

/* The clip and its time at local time u of a step (a list: once in turn, or looping). */
static int step_clip(const Role *ro, int step, float u, float *t) {
    int k, n = ro->nclip[step];
    float total = clip_dur(ro, step);
    if (n <= 0) return -1;
    if (u < 0) u = 0;
    if (k_loop[step] && total > 0) u = fmodf(u, total);
    for (k = 0; k < n - 1; k++) {
        float dd = g_set.clips[ro->clip[step][k]].dur;
        if (u < dd) break;
        u -= dd;
    }
    *t = u;
    return ro->clip[step][k];
}

/* A damage crew's man's gestures at his work (Mend): the clip (its index in his Mend's list) after prev as the i-th of
   his order (a named sequence of the port's, apart from the game's draws: crew_hash), never prev again; n his
   gestures. */
int mend_next(unsigned order, int i, int prev, int n) {
    unsigned h = crew_hash(order, (unsigned)i, 0x4d656e64u);
    if (n <= 1) return 0;
    return i == 0 ? (int)(h % (unsigned)n) : (prev + 1 + (int)(h % (unsigned)(n - 1))) % n;
}

/* His order this stop (Seg.order, never 0): of his role and of the stop's call. */
unsigned mend_order(const Inst *in, const Role *ro) {
    return crew_hash((unsigned)(ro - g_set.role) + 1u, (unsigned)(in->t_call * 1000.0f), 0x6f726472u) | 1u;
}

/* His Mend at its time u (from its start) in his order: the clip and its own time (*t). */
static int mend_clip(const Role *ro, unsigned order, float u, float *t) {
    int n = ro->nclip[S_MEND], i, c = 0;
    if (u < 0) u = 0;
    for (i = 0; i < MEND_GESTURES_MAX; i++) {
        float d;
        c = mend_next(order, i, c, n);
        d = g_set.clips[ro->clip[S_MEND][c]].dur;
        if (u < d || !(d > 0)) break;
        u -= d;
    }
    *t = u;
    return ro->clip[S_MEND][c];
}

/* The clip a step plays at time t and its own time in it (*ct), -1 none. */
int seg_clip(const Role *ro, const Seg *sg, float t, float *ct) {
    float u = (t < sg->b ? t : (sg->b < INF ? sg->b : t)) - sg->a;
    int c = sg->step == S_MEND && sg->order && ro->nclip[S_MEND] > 0
                ? mend_clip(ro, sg->order, sg->off + u * sg->rate, ct)
                : step_clip(ro, sg->step, sg->off + u * sg->rate, ct);
    if (c >= 0 && !k_loop[sg->step] && *ct > g_set.clips[c].dur) *ct = g_set.clips[c].dur;
    return c;
}

/* Every node's local pose of a step at time t into out (t r s, 10 floats a node). */
void pose_at(const Role *ro, const Seg *sg, float t, float *out) {
    float ct = 0;
    int c = seg_clip(ro, sg, t, &ct), i;
    const Clip *cl = c >= 0 ? &g_set.clips[c] : 0;
    for (i = 0; i < g_set.nodes; i++) {
        float *o = out + i * 10;
        const Node *nd = &g_set.node[i];
        if (cl && cl->tra[i] >= 0) sample(&g_set.samp[cl->tra[i]], ct, o);
        else memcpy(o, nd->t, 3 * sizeof(float));
        if (cl && cl->rot[i] >= 0) sample(&g_set.samp[cl->rot[i]], ct, o + 3);
        else memcpy(o + 3, nd->r, 4 * sizeof(float));
        memcpy(o + 7, nd->s, 3 * sizeof(float));
    }
}
