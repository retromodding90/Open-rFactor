/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* An instance's frame: the set's frame at the stall and on the car, the men's anchors, the clips walked, and the men
   on the real car (the port's rule: the clips were made around one car, crew.ini's), the tools and the objects. */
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

/* ---- an instance's frame ---- */

/* The four hubs of the car in the set's frame (glTF: x left, z front), each for the wheel of the data's side. */
void real_hubs(const Inst *in, float hub[4][3]) {
    int w;
    for (w = 0; w < 4; w++) {
        int aw = in->mirror ? (w ^ 1) : w;
        hub[w][0] = (in->mirror ? -1.0f : 1.0f) * in->v.wheel[aw][0];
        hub[w][1] = in->v.wheel[aw][1];
        hub[w][2] = -in->v.wheel[aw][2];
    }
}

static void anchor_point(const float hub[4][3], int a, float out[3]) {
    /* (Screen and Jack without the car's measure: as Front and Rear) */
    static const uint8_t k_set[A_NONE] = {1, 2, 4, 8, 3, 12, 15, 5, 10, 10, 3, 12};
    int w, n = 0, k;
    out[0] = out[1] = out[2] = 0;
    if (a < 0 || a >= A_NONE) return;
    for (w = 0; w < 4; w++) {
        if (!((k_set[a] >> w) & 1)) continue;
        for (k = 0; k < 3; k++) out[k] += hub[w][k];
        n++;
    }
    for (k = 0; k < 3 && n; k++) out[k] /= (float)n;
}

/* The frame the crew stands in: the stall before the service, the car once it began (the game re-poses its crew on the
   car then), blended over half a second. rows: x left, y up, z back. */
void base_frame(const Inst *in, float when, float rows[9], float place[3]) {
    const CrewView *v = &in->v;
    float k = v->started ? clampf((when - v->t0) / 0.5f, 0.0f, 1.0f) : 0.0f, ys, yc, fx, fz, l;
    int i;
    /* yaw only, on the stall's ground */
    fx = (1 - k) * v->stall[6] + k * v->car[6];
    fz = (1 - k) * v->stall[8] + k * v->car[8];
    l = sqrtf(fx * fx + fz * fz);
    if (l < 1e-6f) {
        fx = 0;
        fz = 1;
        l = 1;
    }
    fx /= l;
    fz /= l;
    ys = fx;
    yc = fz;
    rows[0] = yc;
    rows[1] = 0;
    rows[2] = -ys;
    rows[3] = 0;
    rows[4] = 1;
    rows[5] = 0;
    rows[6] = ys;
    rows[7] = 0;
    rows[8] = yc;
    for (i = 0; i < 3; i++) place[i] = (1 - k) * v->stall[9 + i] + k * v->car[9 + i];
    place[1] = v->stall[10];
}

/* A role's place on the real car for one anchor: the reference car's anchor on the real car's (the set's frame). Every
   place is the car's own (its physics' wheel centres from its point R, its model's measures), never where the car is in
   the world: before the service the crew stands in the stall's frame (manual "The animated crew's props, carried
   wheels, departure and filler", its paragraph "The men on the real car"). A man with a wheel gun: his gun's contact
   with the clips' car on the real nut; the fuel man: his nozzle's on the filler point; another wheel man: by his
   tyre's outer face. d[1]: the whole man lowered towards the real height, within his feet's
   room (Role.room), never raised; the height is known from the service's start. Journal once a stop. */
static void anchor_delta(Inst *in, const Role *ro, int anchor, const float hub[4][3], float d[3], int slot) {
    const CrewView *v = &in->v;
    float a_real[3], a_ref[3], want = 0;
    int nutted = 0;
    anchor_point(g_set.hub, anchor, a_ref);
    anchor_point(hub, anchor, a_real);
    /* the GT set's own anchors on the car's measures (crew_jobs.c) */
    jobs_anchor(in, ro, anchor, hub, a_ref, a_real);
    if (anchor <= A_RR && ro->tool_tip >= 0 && v->tyre_ok) {
        int k = anchor == ro->wheel ? 0 : anchor == ro->wheel2 ? 1 : -1;
        if (k >= 0 && ro->has_cref[k]) {
            /* the clips' gun at its contact on the real nut: across at the nut (out of the wheel's centre), along at the
               real hub as the clips' was at theirs */
            float s = g_set.hub[anchor][0] < 0 ? -1.0f : 1.0f;
            a_ref[0] = ro->cref[k][0];
            a_ref[2] = ro->cref[k][2];
            a_real[0] = hub[anchor][0] + s * v->tyre_nut[in->mirror ? (anchor ^ 1) : anchor];
            a_real[2] = hub[anchor][2] + ro->cref[k][2] - g_set.hub[anchor][2];
            if (in->rh_ok) want = in->rh[anchor][1] - g_set.hub[anchor][1];
            nutted = 1;
        }
    }
    if (!nutted && anchor <= A_RR && g_set.has_tyre && v->tyre_ok) {
        /* a wheel's man by its tyre's outer face: the clips' room from the face kept on a wider or narrower wheel */
        float s = g_set.hub[anchor][0] < 0 ? -1.0f : 1.0f;
        a_real[0] += s * v->tyre_hw[in->mirror ? (anchor ^ 1) : anchor];
        a_ref[0] += s * g_set.tyre[1];
    }
    if (anchor == A_FILLER && g_set.has_filler && v->filler_ok) {
        /* ~Pit Crew Car Kind: the filler point on the real car's body (race_capture.c crew_view_fill), from its front
           wheels: the clips' nozzle at the plug on it, on the side of the set's filler */
        float sd = g_set.filler[0] < 0 ? -1.0f : 1.0f;
        const float *c = ro->has_cref[0] ? ro->cref[0] : g_set.filler;
        a_ref[0] = c[0];
        a_ref[2] = c[2];
        a_real[0] = sd * v->filler_rel[0];
        a_real[2] = (hub[0][2] + hub[1][2]) * 0.5f - v->filler_rel[2];
        if (in->rfill_ok) want = in->rfill[1] - c[1];
        if (!in->filler_said && v->started && slot >= 0 && JOURNAL(slot)) {
            in->filler_said = 1;
            crew_say("pitcrew: crew %d %s: the filler %s: at %.2f, %.2f, %.2f m high (set frame, x left z front; the clips' %.2f, %.2f, %.2f m high), "
                "moved %.2f m along the car, %.2f m across, the nozzle %.2f m %s",
                slot, ro->name, v->kind == 1 ? "behind the driver (open wheels)" : "over the rear wheel (closed wheels)", a_real[0], a_real[2],
                in->rfill_ok ? in->rfill[1] : -1.0f, c[0], c[2], c[1], a_real[2] - a_ref[2], a_real[0] - a_ref[0],
                fabsf(want), want < 0 ? "lower" : "higher");
        }
    } else if (anchor == A_FILLER && g_set.has_filler) {
        /* without the car's measure: on the tank (FuelTankPos from the middle of the rear axle, car axes: z back), across
           as Right */
        a_ref[0] = g_set.filler[0];
        a_ref[2] = g_set.filler[2];
        if (v->tank[0] != 0 || v->tank[1] != 0 || v->tank[2] != 0) {
            a_real[0] = g_set.filler[0] + (a_real[0] - (g_set.hub[1][0] + g_set.hub[3][0]) * 0.5f);
            a_real[2] = (hub[2][2] + hub[3][2]) * 0.5f - v->tank[2];
        } else {
            a_ref[0] = a_real[0] = a_ref[2] = a_real[2] = 0;
        }
    }
    /* a man the pack lends a set of Mods/PitCrew: where that set places his family (LentPlace=); a man of the set in a
       stop that repairs the car: where the set places him then (RepairPlace=) */
    if (anchor < A_NONE) {
        crew_lent_shift(in, ro, a_ref, a_real);
        crew_repair_shift(in, ro, a_ref, a_real);
    }
    d[0] = anchor < A_NONE ? a_real[0] - a_ref[0] : 0;
    /* down within his feet's room only, never up */
    d[1] = clampf(want, -ro->room, 0.0f);
    d[2] = anchor < A_NONE ? a_real[2] - a_ref[2] : 0;
}

/* A walk home's move of the man at time t of its step (Seg.d0 to d1, reached at rb). */
float delta_one(const Seg *sg, float t, int k) {
    float u = sg->rb > sg->a ? smooth01((t - sg->a) / (sg->rb - sg->a)) : 1.0f;
    return sg->d0[k] + (sg->d1[k] - sg->d0[k]) * u;
}

/* The man moved whole at time t by his walks home (data frame x, z), blended from his last step's over BLEND as his
   pose is (so that where he stands does not jump when a walk begins). */
static void seg_delta(const Seg *seg, int n, float t, float D[2]) {
    int k, cur = -1;
    D[0] = D[1] = 0;
    for (k = 0; k < n; k++) {
        if (seg[k].a <= t) cur = k;
    }
    if (cur < 0) return;
    for (k = 0; k < 2; k++) D[k] = seg[cur].trip ? delta_one(&seg[cur], t, k) : 0.0f;
    if (cur > 0 && t - seg[cur].a < BLEND && (seg[cur].trip || seg[cur - 1].trip)) {
        float w = (t - seg[cur].a) / BLEND;
        w = w * w * (3 - 2 * w);
        for (k = 0; k < 2; k++) {
            float p = seg[cur - 1].trip ? delta_one(&seg[cur - 1], seg[cur].a, k) : 0.0f;
            D[k] = p + (D[k] - p) * w;
        }
    }
}

/* How much of his post's turn (Inst.turn, front_turns) a man has at time t of his steps: none in the garage (Garage,
   End, Rest), on his walks out (Out, Fetch) and back (Back, Cancel, Home) his share of his anchor's place (home:
   home_weight's, by his hips' place: none while he waits in the garage, whole once at the car), whole at his post.
   Turned about the mark, his clips' places in the garage would swing towards the car's front by metres, into the men
   waiting there. */
static float turn_weight(const Seg *seg, int n, float t, float home) {
    int k, cur = -1;
    for (k = 0; k < n; k++) {
        if (seg[k].a <= t) cur = k;
    }
    if (cur < 0) return 0.0f;
    switch (seg[cur].step) {
    case S_GARAGE:
    case S_END:
    case S_REST:
        return 0.0f;
    case S_OUT:
    case S_BACK:
    case S_CANCEL:
    case S_HOME:
    case S_FETCH:
        return home;
    default:
        return 1.0f;
    }
}

/* The old piece's man's share (piece_weight) in one of his steps, at time t: growing over his walk to the car's end
   in his Go and his Unplug (ReachAt), whole while he works there, shrinking as he carries the old piece from the car
   (OffAt) to where he lays it in the garage (LaidAt), and once the new one is screwed as he walks back to where he
   waits (from LeaveAt, else ScrewedAt); whole at his work on the dents (Mend), shrinking on his walk home from it
   (Home); none there and in the garage. */
static float old_weight(const Role *ro, const Seg *sg, float t) {
    float u = sg->off + (t - sg->a) * sg->rate, end = clip_dur(ro, sg->step);
    float in = ro->reach_at > 0 ? smoothstep(0.0f, ro->reach_at, u) : 1.0f;
    float leave = ro->leave_at >= 0 ? ro->leave_at : ro->screwed_at;
    switch (sg->step) {
    case S_GO:
        return in;
    case S_DENTS_GO:
        return end > 0 ? smoothstep(0.0f, end, u) : 1.0f;
    case S_PLUG:
        return ro->off_at >= 0 && ro->laid_at > ro->off_at ? 1.0f - smoothstep(ro->off_at, ro->laid_at, u) : 1.0f;
    case S_UNPLUG:
        return leave >= 0 && end > leave ? minf(in, 1.0f - smoothstep(leave, end, u)) : in;
    case S_MEND:
    case S_MEND_IN:
    case S_MEND_UP:
        return 1.0f;
    case S_HOME:
        return 1.0f - smoothstep(0.0f, end, u);
    default:
        return 0.0f;
    }
}

/* How much of his piece's place on the real car (anchor_delta: Front, Rear) a damage crew's man has at time t of his
   steps. A new piece's man: none where he waits for the car and in the garage (Garage, Out, Ready, End), growing over
   his walk to the car with it (Go: over all of it; grown over its second half only, on 12 December 2026, the nose's
   man came out on the clips' way for the GT car and, by an open-wheeler at the author's GTPC stall, walked into the
   lollipop man's board, 116 mm), shrinking over his walk home (Back), whole at the car; the old piece's man:
   old_weight. Their waits and ways round the stall stay the clips' whatever the car (the other men's are there), only
   their work goes where the real piece is. */
static float piece_weight(const Role *ro, const Seg *seg, int n, float t) {
    int k, cur = -1;
    for (k = 0; k < n; k++) {
        if (seg[k].a <= t) cur = k;
    }
    if (cur < 0) return 0.0f;
    if (!ro->job) return old_weight(ro, &seg[cur], t);
    switch (seg[cur].step) {
    case S_GARAGE:
    case S_OUT:
    case S_READY:
    case S_END:
        return 0.0f;
    case S_GO:
        return seg[cur].b > seg[cur].a ? smooth01((t - seg[cur].a) / (seg[cur].b - seg[cur].a)) : 1.0f;
    case S_BACK:
    case S_CANCEL:
        return seg[cur].b > seg[cur].a ? 1.0f - smooth01((t - seg[cur].a) / (seg[cur].b - seg[cur].a)) : 0.0f;
    default:
        return 1.0f;
    }
}

#define AHEAD_BLEND_S 1.0f /* s of a man's step: his walk between a place ahead of the car and his own anchor's */
#define HOME_IN_M 5.0f     /* m from the car's middle towards the garage: a man's hips past this are in the garage */
#define HOME_OUT_M 3.0f    /* m: and nearer than this at the car (home_weight) */
#define OUT_NEAR2_M 1.0f   /* m along the car from a two-wheel man's second hub: his anchor that wheel's (out_second) */
#define OUT_FAR2_M 1.9f    /* m: and farther, his first wheel's */
#define LANE_KEEP_M 0.10f  /* m: no joint of a man nearer the fast lane's edge than this (his limb's own half width) */
#define LANE_EASE_MS 0.05f /* m/s: his move in off the fast lane eased back out no faster than this (lane_in) */
#define LANE_RISE_MS 0.6f  /* m/s: and made no faster than this */

/* The step of a man's steps at time t (the last begun; -1 none). */
static int step_at(const Seg *seg, int n, float t) {
    int k, cur = -1;
    for (k = 0; k < n; k++) {
        if (seg[k].a <= t) cur = k;
    }
    return cur;
}

/* How much of his anchor's place on the real car a man has at time t: none in the garage, whose places are the clips'
   whatever the car (the other men's are there too: the damage crews' rule, piece_weight), all of it at the car, by his
   hips' place in his clip then between the two (HOME_IN_M, HOME_OUT_M from the car's middle towards the garage): it
   comes as he walks out and goes as he walks home. A man whose hose's other end is the garage's (Rope=: the fuel man's
   rig, the air-jack man's line) keeps his anchor's place throughout. */
static float home_weight(const Role *ro, const Seg *seg, int n, float t) {
    float ct = 0.0f, M[16], gx;
    int cur = step_at(seg, n, t), c;
    if (ro->nrope > 0 || ro->hips < 0 || cur < 0) return 1.0f;
    c = seg_clip(ro, &seg[cur], t, &ct);
    if (c < 0) return 1.0f;
    node_world(c, ct, ro->hips, M);
    gx = g_set.garage_right ? -M[12] : M[12];
    return smooth01(clampf((HOME_IN_M - gx) / (HOME_IN_M - HOME_OUT_M), 0.0f, 1.0f));
}

/* How much of his place ahead of the car (Role.ahead) a man has at time t: whole within a span of his step's clips
   ahead of the clips' car, growing and shrinking over the AHEAD_BLEND_S of his walk before and after it, in this step
   or from the next one's or the last one's span (from its start, to its end). */
static float ahead_weight(const Role *ro, const Seg *seg, int n, float t) {
    int cur = step_at(seg, n, t);
    const Seg *s;
    const float *h;
    float u, w = 0.0f;
    if (cur < 0) return 0.0f;
    s = &seg[cur];
    h = ro->ahead[s->step];
    u = s->off + (minf(t, s->b) - s->a) * s->rate;
    if (h[0] >= 0) {
        float h1 = h[1] < 0 ? INF : h[1];
        if (u >= h[0] && u <= h1) return 1.0f;
        w = 1.0f - (u < h[0] ? h[0] - u : u - h1) / AHEAD_BLEND_S;
    }
    if (cur > 0 && ro->ahead[seg[cur - 1].step][0] >= 0 && ro->ahead[seg[cur - 1].step][1] < 0)
        w = maxf(w, 1.0f - (u - s->off) / AHEAD_BLEND_S);
    if (cur + 1 < n && ro->ahead[seg[cur + 1].step][0] == 0.0f && seg[cur + 1].a < INF)
        w = maxf(w, 1.0f - (seg[cur + 1].a - t) * s->rate / AHEAD_BLEND_S);
    return smooth01(clampf(w, 0.0f, 1.0f));
}

/* How much shorter the room ahead of the real car is, in its box, than the men crossing ahead of the clips' car take
   (FrontRoom): 0 or less. The lollipop man stands that much farther back (beside the nose of a car in a short box),
   the men crossing are kept in the box (keep_in_box). */
static float front_short(const Inst *in) {
    float lim[3], ends[2];
    if (!(g_set.front_room > 0.0f) || !crew_box_limits(in, lim, ends)) return 0.0f;
    return minf(0.0f, lim[1] - (ends[0] + g_set.front_room));
}

/* How far a man crossing ahead of the car may be moved ahead of his clips' place (ahead_place) in step cur before his
   body comes within OTHER_CLEAR_M of a car standing by ahead (crew_others_ahead): the least, over his hips' places in
   the clips of that step's span ahead (Role.ahead, with its blends: ahead_weight; sampled every AHEAD_SAMPLE_S), of
   the room between them and the near side of each car's ground where he is across (crew_footprint_near, OTHER_CLEAR_M
   either side); one room for the steps his place ahead goes on through (never a jump from one to the next, his feet
   never sliding); made again when his plan or those cars change; 1e9 none.
   The lollipop man's turn pushes the men crossing ahead farther ahead (Inst.ahead_push); before (12 December 2026),
   at the author's GTPC stall, it took the far corner man 584 mm into the car parked 3.5 m ahead (and, kept short of
   that car's nearest corner in every step, the far wheel men walked out into the lollipop man by an open-wheeler). */
#define OTHER_CLEAR_M 0.55f  /* m: a man's half width with his arms swinging, and room */
#define AHEAD_SAMPLE_S 0.2f
#define AHEAD_SAMPLE_MAX_S 40.0f
#define OTHERS_KEY_M 0.05f   /* m: a standing car moved less than this keeps the rooms made */

/* Man r's room in his step k against the cars (pts, nc), alone. */
static float step_room(const Role *ro, const Seg *s, float pts[CREW_OTHERS][8][2], int nc) {
    const float *h = ro->ahead[s->step];
    float end, t, ct, u, M[16], room = 1e9f;
    int c, j;
    if (h[0] < 0 || !(s->a < INF)) return 1e9f;
    end = minf(s->b > s->a && s->b < INF ? s->b : INF, s->a + AHEAD_SAMPLE_MAX_S);
    for (t = s->a; t <= end; t += AHEAD_SAMPLE_S) {
        u = s->off + (t - s->a) * s->rate;
        if (u < h[0] - AHEAD_BLEND_S || (h[1] >= 0 && u > h[1] + AHEAD_BLEND_S)) continue;
        c = seg_clip(ro, s, t, &ct);
        if (c < 0) continue;
        node_world(c, ct, ro->hips, M);
        for (j = 0; j < nc && j < CREW_OTHERS; j++) {
            float near = crew_footprint_near(pts[j], M[12] - OTHER_CLEAR_M, M[12] + OTHER_CLEAR_M);
            room = minf(room, near - OTHER_CLEAR_M - M[14]);
        }
    }
    return room;
}

/* His place ahead goes on from step k into step k + 1 (ahead_weight: his span open to its step's end, or the next
   one's from its start). */
static int ahead_joined(const Role *ro, const Seg *seg, int k) {
    const float *a = ro->ahead[seg[k].step], *b = ro->ahead[seg[k + 1].step];
    return (a[0] >= 0 && a[1] < 0) || b[0] == 0.0f;
}

static float ahead_room(Inst *in, const Role *ro, int r, const Seg *seg, int n, int cur, float front, float lim0) {
    float pts[CREW_OTHERS][8][2], key = 0.0f, *room = in->ahead_rooms[r];
    int k, i, nc = crew_others_ahead(in, front, lim0, pts);
    if (!nc || ro->hips < 0 || cur < 0 || cur >= n) return 1e9f;
    for (k = 0; k < n; k++) {
        /* (a step not yet planned starts and ends at INF) */
        key += (float)seg[k].step + (seg[k].a < INF ? seg[k].a : 0.0f) + (seg[k].b < INF ? 0.37f * seg[k].b : 0.0f);
    }
    for (k = 0; k < nc; k++) {
        for (i = 0; i < 8; i++) {
            key += 0.11f * (float)(i + 1) * roundf((pts[k][i][0] + 2.0f * pts[k][i][1]) / OTHERS_KEY_M);
        }
    }
    if (in->ahead_rooms_n[r] != n + 1 || in->ahead_rooms_key[r] != key) {
        for (k = 0; k < n; k++) room[k] = step_room(ro, &seg[k], pts, nc);
        /* (the least of each run of steps joined: forwards, then backwards) */
        for (k = 1; k < n; k++) {
            if (ahead_joined(ro, seg, k - 1)) room[k] = minf(room[k], room[k - 1]);
        }
        for (k = n - 2; k >= 0; k--) {
            if (ahead_joined(ro, seg, k)) room[k] = minf(room[k], room[k + 1]);
        }
        in->ahead_rooms_n[r] = n + 1;
        in->ahead_rooms_key[r] = key;
    }
    return room[cur];
}

/* A man ahead of the car (ahead_weight w) placed by the real car's front, where the clips' car has its own (the set's
   origin), and the middle of its width, in front of the lollipop man wherever his turn took him (Inst.ahead_push), no
   farther than a car standing by ahead leaves room for in a box with no end ahead (ahead_room: beyond the last stall
   of its row; within a row the box's ends and the men's steps out of the cars' ways keep them clear of the
   neighbours' cars; never nearer than the real car's front); by its front wheels' middle without its measures. Never
   nearer its front wheels than the clips have him: the lollipop man stands by them (his anchor, Front: a car whose
   nose is shorter than the clips' car's would bring the men crossing ahead of it into him). d: his anchor's delta,
   moved there by w (his height kept). */
static void ahead_place(Inst *in, const Role *ro, int r, const Seg *seg, int n, float t, const float hub[4][3],
                        float w, float d[3]) {
    float lim[3], ends[2], a[3], f[3];
    if (!(w > 0.0f)) return;
    if (crew_box_limits(in, lim, ends)) {
        anchor_delta(in, ro, A_FRONT, hub, f, -1);
        a[0] = 0.0f;
        a[2] = maxf(ends[0], f[2] + front_short(in)) + in->ahead_push;
        if (lim[1] >= 1e8f) a[2] = maxf(ends[0], minf(a[2], ahead_room(in, ro, r, seg, n, step_at(seg, n, t), ends[0],
                                                                    lim[0])));
    } else {
        anchor_delta(in, ro, A_FRONT, hub, a, -1);
    }
    d[0] += (a[0] - d[0]) * w;
    d[2] += (a[2] - d[2]) * w;
}

/* How much of his second wheel's anchor (Anchor2) a two-wheel man has on his walk out (Out), by his hips' place along
   the car in his clip: whole within OUT_NEAR2_M of that wheel's hub, none OUT_FAR2_M and more from it (his walk's end
   at his first wheel, whose anchor he has then). What he does by his second wheel on his way (the new wheel he stands
   by its hub, gt_wheels.py) is by the real car's wheel, where he takes it again after his Move: by his first wheel's
   anchor, a real car's wheelbase other than the clips' car's would leave it that much nearer or farther along. Only a
   man whose Out ends a Carry of his second wheel's new one (the carrier): the gun man lets his first wheel's go by its
   hub on his way, his second's place on his way past it would move him against the wheel he has just let go. */
static float out_second(const Role *ro, const Seg *seg, int n, float t) {
    float ct = 0.0f, M[16], gap;
    int cur = step_at(seg, n, t), c, k, stands = 0;
    if (cur < 0 || seg[cur].step != S_OUT || ro->hips < 0 || ro->anchor2 > A_RR) return 0.0f;
    c = seg_clip(ro, &seg[cur], t, &ct);
    if (c < 0) return 0.0f;
    for (k = 0; k < ro->ncarry; k++) {
        if (ro->carry[k].obj == ro->anchor2 + 4 && ro->carry[k].cb == c) stands = 1;
    }
    if (!stands) return 0.0f;
    node_world(c, ct, ro->hips, M);
    gap = fabsf(M[14] - g_set.hub[ro->anchor2][2]);
    return 1.0f - smooth01(clampf((gap - OUT_NEAR2_M) / (OUT_FAR2_M - OUT_NEAR2_M), 0.0f, 1.0f));
}

/* The farthest towards the fast lane any of a man's joints is in clip c at its time ct (his hips, arms and legs), in
   the set's frame. */
static float body_far_x(int c, float ct, int hips) {
    float M[16], far = -INF;
    int nodes[13], n = 0, a, k;
    nodes[n++] = hips;
    for (a = 0; a < 2; a++) {
        for (k = 0; k < 3; k++) nodes[n++] = g_set.arm[a][k], nodes[n++] = g_set.leg[a][k];
    }
    for (k = 0; k < n; k++) {
        if (nodes[k] < 0) continue;
        node_world(c, ct, nodes[k], M);
        far = maxf(far, M[12]);
    }
    return far;
}

/* How far man r is moved in off the fast lane at time t (the author's rule of 10 December 2026: no man in it; the
   GTPC's Brianza GP, its edge 2.25 m from the car's middle: the far side's men, their hips 2.17 m out by their clips,
   had their hands 0.18 m in it): so that no joint of his is nearer its edge than LANE_KEEP_M, whatever his clip's
   place; not on his walks out and between his wheels (Out, Move: the new wheels lie there, by their hubs). Made no
   faster than LANE_RISE_MS, eased back no faster than LANE_EASE_MS (his feet not sliding with each swing of his arms);
   kept at the frame drawn. */
static float lane_in(Inst *in, int r, int c, float ct, int hips, int step, float t) {
    float need = 0.0f, held = in->lane_pull[r], dt;
    if (step != S_OUT && step != S_MOVE)
        need = maxf(0.0f, body_far_x(c, ct, hips) - (in->v.lane_edge - LANE_KEEP_M));
    if (fabsf(t - in->v.now) >= 1e-4f) return held;
    /* (a clock gone back, a new session's: afresh) */
    dt = t < in->lane_pull_t[r] ? 1e9f : t - in->lane_pull_t[r];
    held = need > held ? minf(need, held + LANE_RISE_MS * dt) : maxf(need, held - LANE_EASE_MS * dt);
    in->lane_pull[r] = held;
    in->lane_pull_t[r] = t;
    return held;
}

/* His box (crew_box_limits: the real car's in its row): his anchor's move never takes his middle (his hips at time t)
   past its lane-side edge or its ends, BOX_KEEP_M inside them, farther than his clips' own place already is (the
   author's rule of 10 December 2026: every man's places from the real car and the real box, whatever the car's
   length and width). */
static void keep_in_box(Inst *in, const Role *ro, int r, const Seg *seg, int n, float t, float d[3]) {
    float lim[3], ends[2], M[16], ct = 0.0f, x, z, was[3], moved[3];
    int cur = step_at(seg, n, t), c, k, most = 0;
    if (cur < 0 || ro->hips < 0 || !crew_box_limits(in, lim, ends)) return;
    c = seg_clip(ro, &seg[cur], t, &ct);
    if (c < 0) return;
    node_world(c, ct, ro->hips, M);
    x = M[12];
    z = M[14];
    v3_copy(was, d);
    d[0] = minf(d[0], maxf(lim[0] - BOX_KEEP_M, x) - x);
    if (in->v.lane_ok) d[0] = minf(d[0], -lane_in(in, r, c, ct, ro->hips, seg[cur].step, t));
    moved[0] = was[0] - d[0];
    d[2] = minf(d[2], maxf(lim[1] - BOX_KEEP_M, z) - z);
    moved[1] = was[2] - d[2];
    was[2] = d[2];
    d[2] = maxf(d[2], minf(lim[2] + BOX_KEEP_M, z) - z);
    moved[2] = d[2] - was[2];
    /* port tool (journal): the frames his box moved him, at the frame drawn (crew_bodies.c says them) */
    for (k = 1; k < 3; k++) {
        if (moved[k] > moved[most]) most = k;
    }
    if (fabsf(t - in->v.now) < 1e-4f) bodies_kept(in, r, moved[most], most, seg[cur].step);
}

/* How far ahead a lollipop man's post may be turned (front_turns): his TurnAheadMax past the real car's front and short
   of his box's front (the other men's way across ahead of the car, kept inside the box: keep_in_box). */
static float turn_ahead_max(const Inst *in, const Role *ro) {
    float lim[3], ends[2], out = ro->turn_ahead[0];
    if (crew_box_limits(in, lim, ends)) out = minf(out + ends[0], lim[1] - BOX_KEEP_M - ro->turn_ahead[1]);
    return out;
}

/* A man's model (the set's frame to the world) at time t: the stall's or the car's frame, his anchor's place; a two-wheel
   man goes from his first wheel's anchor to his second's (Anchor2) through his Move step (and by his place on his walk
   out: out_second); with walk, his walks home's moves
   (seg_delta: not in Inst.delta, which is his anchor's alone); a lollipop man turned about the mark at his post
   (Inst.turn: his clips' points turned about the set's origin, then on his anchor). */
void model_walk(Inst *in, const Role *ro, int r, float t, const Seg *seg, int n, const float hub[4][3], float out[16], int slot,
                int walk) {
    float rows[9], place[3], d[3], mx = in->mirror ? -1.0f : 1.0f, ph, pc = 1.0f, ps = 0, w;
    int i;
    base_frame(in, t, rows, place);
    anchor_delta(in, ro, ro->anchor, hub, d, slot);
    if (ro->anchor2 < A_NONE) {
        float d2[3], f = 0;
        int k;
        anchor_delta(in, ro, ro->anchor2, hub, d2, -1);
        for (k = 0; k < n; k++) {
            /* his walk from the front to the rear: Move, or Pickup (a carrier whose front was not changed) */
            if (seg[k].step != S_MOVE && seg[k].step != S_PICKUP) continue;
            f = t <= seg[k].a ? 0.0f : t >= seg[k].b ? 1.0f : (t - seg[k].a) / (seg[k].b - seg[k].a);
            break;
        }
        if (k == n) {
            /* no walk: at his second wheel when his first was not his (only it changed) and the service went on */
            for (k = 0; k < n; k++) {
                if (seg[k].step == S_WORK2 || seg[k].step == S_MOUNT2 || seg[k].step == S_STEADY2) {
                    if (t >= seg[k].a) f = 1.0f;
                    break;
                }
            }
        }
        f = maxf(f, out_second(ro, seg, n, t));
        for (i = 0; i < 3; i++) d[i] += (d2[i] - d[i]) * f;
    }
    w = ro->kind == K_BODY ? piece_weight(ro, seg, n, t) : home_weight(ro, seg, n, t);
    d[0] *= w;
    d[2] *= w;
    if (ro->kind != K_BODY && ro->has_ahead) {
        /* (in the garage the clips' places, whatever the car: his place ahead of it grows as he comes out) */
        ahead_place(in, ro, r, seg, n, t, hub, ahead_weight(ro, seg, n, t) * w, d);
    } else if (ro->kind == K_LOLLIPOP) {
        d[2] += front_short(in) * w;
    }
    keep_in_box(in, ro, r, seg, n, t, d);
    feet_yield_apply(in, r, t, d);
    in->delta[r][0] = d[0];
    in->delta[r][1] = d[1];
    in->delta[r][2] = d[2];
    if (walk) {
        float D[2];
        seg_delta(seg, n, t, D);
        d[0] += D[0];
        d[2] += D[1];
    }
    if (in->turn[r] != 0) {
        /* towards the car's front: the clips' garage side (Garage=Right: -X) turned towards +Z (about TurnAbout's
           point when he has one: it keeps its place) */
        ph = (g_set.garage_right ? 1.0f : -1.0f) * in->turn[r] * turn_weight(seg, n, t, w);
        pc = cosf(ph);
        ps = sinf(ph);
        if (ro->has_turn_about) {
            const float *P = ro->turn_about;
            d[0] += P[0] - (pc * P[0] + ps * P[1]);
            d[2] += P[1] - (pc * P[1] - ps * P[0]);
        }
    }
    for (i = 0; i < 3; i++) {
        /* a point p of the set at (pc px + ps pz, py, pc pz - ps px) + d: x across (mirrored: mx), z the car's front */
        out[i] = in->turn[r] != 0 ? mx * pc * rows[i] + ps * rows[6 + i] : mx * rows[i];
        out[4 + i] = rows[3 + i];
        out[8 + i] = in->turn[r] != 0 ? mx * ps * rows[i] - pc * rows[6 + i] : -rows[6 + i];
        out[12 + i] = place[i] + mx * d[0] * rows[i] + d[1] * rows[3 + i] - d[2] * rows[6 + i];
    }
    out[3] = out[7] = out[11] = 0;
    out[15] = 1;
}

void model_at(Inst *in, const Role *ro, int r, float t, const Seg *seg, int n, const float hub[4][3], float out[16], int slot) {
    model_walk(in, ro, r, t, seg, n, hub, out, slot, 1);
}

/* The garage's front at a place along the stall (the set's z: ahead of the mark > 0; CrewView.front): the nearest wall
   across among the rays within CLEAR_M of it; between two walls with no wall there (a door, the garage open between two
   pillars), the line from the last wall behind it to the first one ahead, when they are at most DOOR_M apart; -1 none
   (no wall there and none on one side within the rays, or a gap wider than a door: no garage's front). */
#define DOOR_M 8.0f /* m: the widest opening between two walls of a garage's front (the doors measured: 4.5 to 6 m) */
float front_near(const CrewView *v, float z) {
    float best = -1.0f, za, zb, wa = -1.0f, wb = -1.0f;
    int k, ka, kb, k0 = (int)ceilf((CREW_FRONT_FROM - (z + CLEAR_M)) / CREW_FRONT_STEP), k1 = (int)floorf((CREW_FRONT_FROM - (z - CLEAR_M)) / CREW_FRONT_STEP);
    if (k1 < 0 || k0 > CREW_FRONT_N - 1) return -1.0f;
    if (k0 < 0) k0 = 0;
    if (k1 > CREW_FRONT_N - 1) k1 = CREW_FRONT_N - 1;
    for (k = k0; k <= k1; k++) {
        if (v->front[k] >= 0.0f && (best < 0.0f || v->front[k] < best)) best = v->front[k];
    }
    if (best >= 0.0f) return best;
    for (ka = k0 - 1; ka >= 0 && v->front[ka] < 0.0f; ka--) {
    }
    for (kb = k1 + 1; kb < CREW_FRONT_N && v->front[kb] < 0.0f; kb++) {
    }
    if (ka < 0 || kb >= CREW_FRONT_N) return -1.0f;
    za = CREW_FRONT_FROM - (float)ka * CREW_FRONT_STEP;
    zb = CREW_FRONT_FROM - (float)kb * CREW_FRONT_STEP;
    wa = v->front[ka];
    wb = v->front[kb];
    if (za - zb > DOOR_M) return -1.0f;
    return wb + (wa - wb) * clampf((z - zb) / (za - zb), 0.0f, 1.0f);
}

/* A lollipop man's post in front of the garage's front (the port's rule: manual "Animated pit crew (a port feature)",
   "A lollipop man in front of the garage"). His board, or his lollipop, is shown over the stall's mark; the clips place
   him for their own stall (the stock-car set's chief 5.4 m from the centre line, behind a pit wall), and on a stall
   whose garage's front is nearer he would stand inside it, in its door or its pillar. From the stall's own geometry:
   his post's reach (Role.reach, reach_z: his body's farthest joint towards the garage, CLEAR_M more for his body) on his
   anchor, against the garage's front where that joint stands (front_near: its walls, or the line across a door between
   them); inside it, he is turned about the stall's mark (his anchor's place; a man with TurnAbout about that point of
   the set, the GT set's board man about his board over the car) towards the car's front, by the smallest whole degree
   that puts him in front of the garage's front there, his reach never nearer the centre line than the car's way out
   (the car's half width, CLEAR_M more): his board keeps its place over the mark, his pose its clips'.
   Every other kind of man, and a post with room, keeps the clips' place. Once a call, in the stall's frame (the men's
   until the service starts) and with his anchor then. */
void front_turns(Inst *in, const float hub[4][3], int slot) {
    const CrewView *v = &in->v;
    float side = g_set.garage_right ? -1.0f : 1.0f, hw = 0, ahead_max;
    int r, w;
    in->turn_ok = 1;
    in->ahead_push = 0.0f;
    for (r = 0; r < ROLES_MAX; r++) in->turn[r] = 0;
    if (!v->front_ok) return;
    /* the car's half width (its model's box, else its wheels' outer faces) */
    if (v->box_ok) {
        hw = maxf(fabsf(v->box_lo[0]), fabsf(v->box_hi[0]));
    } else {
        for (w = 0; w < 4; w++) hw = maxf(hw, fabsf(hub[w][0]) + (v->tyre_ok ? v->tyre_hw[w] : g_set.tyre[1]));
    }
    for (r = 0; r < g_set.nroles; r++) {
        const Role *ro = &g_set.role[r];
        float d[3], a0 = 0, wall0, a = 0, z = 0, wall = -1.0f;
        int deg, ok = 0, last = 0;
        if (ro->kind != K_LOLLIPOP || !(ro->reach > -INF) || !ro->nchunk) continue;
        anchor_delta(in, ro, ro->anchor, hub, d, -1);
        d[2] += front_short(in);
        ahead_max = turn_ahead_max(in, ro);
        for (deg = 0; deg <= 90; deg++) {
            /* (his reach turned about the set's origin, or about his TurnAbout point) */
            float ph = -side * (float)deg * 3.14159265f / 180.0f, x = side * ro->reach, za;
            float px = ro->has_turn_about ? ro->turn_about[0] : 0.0f;
            float pz = ro->has_turn_about ? ro->turn_about[1] : 0.0f;
            float xr = px + cosf(ph) * (x - px) + sinf(ph) * (ro->reach_z - pz) + d[0];
            za = pz + cosf(ph) * (ro->reach_z - pz) - sinf(ph) * (x - px) + d[2];
            if (deg && side * xr < hw + CLEAR_M) break; /* the car's way out: no farther */
            if (deg && za > ahead_max) break;           /* the other men's way ahead of the car, his box: no farther */
            a = side * xr;
            z = za;
            last = deg;
            if (!deg) a0 = a;
            wall = front_near(v, z);
            if (wall < 0.0f || a + CLEAR_M <= wall) {
                ok = 1;
                break;
            }
        }
        wall0 = front_near(v, ro->reach_z + d[2]);
        in->turn[r] = (float)last * 3.14159265f / 180.0f;
        if (last) in->ahead_push = maxf(in->ahead_push, z - (ro->reach_z + d[2]));
        if (JOURNAL(slot)) {
            /* port tool (journal): the garage's front at his post, and his turn */
            char at[48] = "none";
            if (wall0 >= 0.0f) snprintf(at, sizeof(at), "%.2f m across", wall0);
            if (!last) {
                crew_say("pitcrew: crew %d %s: the garage's front at his post %s, his reach %.2f m (+%.2f): %s", slot, ro->name, at, a0, CLEAR_M,
                    ok ? "in front of it, as the clips have him" : "no room to turn (the car's way out)");
            } else {
                crew_say("pitcrew: crew %d %s: the garage's front at his post %s, his reach %.2f m (+%.2f): turned %d degrees about the mark towards the "
                    "car's front: his reach %.2f m across, %.2f m ahead of the mark, the garage's front there %.2f m%s",
                    slot, ro->name, at, a0, CLEAR_M, last, a, z, wall, ok ? "" : " (no more room: the car's way out)");
            }
        }
    }
}

/* ---- the men on the real car (the port's rule: the clips were made around one car, crew.ini's) ----

   Every distance of the clips is the clips' car's: its hubs 0.50 m high on its jacks, its wheels (Tyre), its filler. On
   another car each man is moved WHOLE, his clips' pose kept (the user: no arm bent to reach):
   - along and across the car by his anchor (anchor_delta): a man with a wheel gun so that his gun's tip, where it met
     the clips' car (Role.cref), meets the real wheel's nut (the outermost point of its meshes near the axle,
     spin_wheel_shape); the fuel man so that his nozzle meets the filler point on the real car's body; another wheel
     man by his tyre's outer face. Those places are the car's own (its physics' wheel centres from its point R, its
     model's filler), so they hold in the stall's frame before the service as the game's crew does;
   - down only as far as his feet and knees stay on the ground (Role.room: the lowest joint of his clips above the
     stall's ground), never up (his feet would leave it), towards the real hub's or filler's height, known from the
     service's start on (the car on its box, its height frozen at the release): what is left of the height is left;
   - the clips' wheel in his hands is moved onto the real hub near it (within FIX_NEAR of the clips' hub, fading out at
     FIX_FAR), so that the car's own wheel leaves and lands on its hub; away from it, the wheel is where the clips
     carry it.
   Every value comes from the set and the player's car; FIX_NEAR and FIX_FAR are the port's own. */
#define FIX_NEAR 0.45f /* m: within this of a clips' hub (along the ground), its whole correction */
#define FIX_FAR 1.0f   /* m: none beyond */

/* 1 at a distance up to a, 0 from b on. */
static float near_w(float dd, float a, float b) {
    return smooth01((b - dd) / (b - a));
}

/* A world point in the set's frame of the instance (base_frame now, no man's anchor). */
void crew_world_to_set(const Inst *in, const float w[3], float out[3]) {
    float rows[9], place[3], q[3], mx = in->mirror ? -1.0f : 1.0f;
    int i;
    base_frame(in, in->v.now, rows, place);
    for (i = 0; i < 3; i++) q[i] = w[i] - place[i];
    out[0] = mx * (q[0] * rows[0] + q[1] * rows[1] + q[2] * rows[2]);
    out[1] = q[0] * rows[3] + q[1] * rows[4] + q[2] * rows[5];
    out[2] = -(q[0] * rows[6] + q[1] * rows[7] + q[2] * rows[8]);
}

/* The real car where the world gives it (its wheels as it draws them, its filler on its body), in the set's frame: only
   once the service has started (the crew on the car's frame, the car on its box), followed through the service (the
   jacks) and frozen at the release; nothing before (the car may be anywhere on the track: the regression, the fuel man
   drawn by the moving car). */
void real_frame(Inst *in) {
    int w;
    if (!in->v.started) {
        in->rh_ok = in->rfill_ok = 0;
        return;
    }
    /* frozen at the release, or where the stop ended early (the car taken off its stall: its wheels are no longer
       there, crew_set) */
    if (in->rh_ok && (in->v.now >= in->v.release || in->t_cut > 0)) return;
    in->rh_ok = in->v.hubw_ok;
    for (w = 0; w < 4 && in->rh_ok; w++) crew_world_to_set(in, &in->v.hubw[in->mirror ? (w ^ 1) : w][12], in->rh[w]);
    in->rfill_ok = 0;
    if (in->v.filler_ok && g_set.has_filler) {
        /* the set's filler on the clips' car's right (x < 0) is on the real car's right unless the crew is mirrored */
        crew_world_to_set(in, in->v.filler_w[(g_set.filler[0] < 0) ^ in->mirror], in->rfill);
        in->rfill_ok = 1;
    }
}

/* A wheel man's corrections at his hubs: the real hub (in his data frame: the anchor's d taken off) less the clips'. */
typedef struct Fix {
    int n, w[2], slot[2];
    float k[2][3];
} Fix;

static void man_fix(const Inst *in, const Role *ro, const float d[3], Fix *f) {
    int s, i;
    f->n = 0;
    if (!in->rh_ok || (ro->kind != K_WHEEL && ro->kind != K_GUN && ro->kind != K_CARRIER)) return;
    for (s = 0; s < 2; s++) {
        int w = s ? ro->wheel2 : ro->wheel;
        if (w < 0) continue;
        f->w[f->n] = w;
        f->slot[f->n] = s;
        for (i = 0; i < 3; i++) f->k[f->n][i] = in->rh[w][i] - d[i] - g_set.hub[w][i];
        f->n++;
    }
}

/* The correction at a point of his data frame, by its distance along the ground from a hub: the hub of the set's wheel
   w when it is one of his, else his nearest hub. */
static float fix_at(const Fix *f, int w, const float p[3], float out[3]) {
    int s, best = -1, i;
    float bd = 1e30f, wgt;
    out[0] = out[1] = out[2] = 0;
    for (s = 0; s < f->n; s++) {
        const float *h = g_set.hub[f->w[s]];
        float dd = sqrtf((p[0] - h[0]) * (p[0] - h[0]) + (p[2] - h[2]) * (p[2] - h[2]));
        if (f->w[s] == w) {
            bd = dd;
            best = s;
            break;
        }
        if (dd < bd) {
            bd = dd;
            best = s;
        }
    }
    if (best < 0) return 0.0f;
    wgt = near_w(bd, FIX_NEAR, FIX_FAR);
    for (i = 0; i < 3; i++) out[i] = f->k[best][i] * wgt;
    return wgt;
}

/* Port tool: the tool's tip at its nearest to its clips' contact this stop (journal once, when it moves away again);
   res: the tip's place against the real target then (across, up, along). */
static int tool_nearest(Inst *in, int r, int k, float dd, const float res[3]) {
    if (in->tool_said[r] & (1 << k)) return 0;
    if (dd < in->tool_best[r][k]) {
        in->tool_best[r][k] = dd;
        in->tool_best_t[r][k] = in->v.now;
        memcpy(in->tool_res[r][k], res, 3 * sizeof(float));
        return 0;
    }
    if (in->tool_best[r][k] < 0.05f && dd > in->tool_best[r][k] + 0.02f) {
        in->tool_said[r] |= 1 << k;
        return 1;
    }
    return 0;
}
/* Port tool (test word "crewposes"): the bones written, the anatomy's measures need (tools/pitcrew/anatomy.py). */
const char *const k_pose_bones[POSE_BONES] = {
    "pelvis", "spine_01", "spine_02", "spine_03", "head", "clavicle_l", "clavicle_r", "upperarm_l", "upperarm_r",
    "lowerarm_l", "lowerarm_r", "hand_l", "hand_r", "thigh_l", "thigh_r", "calf_l", "calf_r", "foot_l", "foot_r",
    "ball_l", "ball_r"};
int g_pose_dump;
static int g_pose_fd = -1;

/* Port tool (test word "crewposes"): man r's bones as the game draws them (g_world, the set's frame) appended to
   <port dir>/crew_poses.bin: once its header ("CRP1", the bones' count, each name ended by a zero), then each record
   (the role, the session's time, each bone's three axes and place, little-endian floats). */
void pose_dump(int r, float now) {
    float rec[2 + POSE_BONES * 12];
    int i, k;
    if (g_pose_fd < 0) {
        char path[PATH_CAP];
        int32_t n = POSE_BONES;
        snprintf(path, sizeof(path), "%s/crew_poses.bin", plat_port_dir());
        g_pose_fd = plat_open(path, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_TRUNC);
        if (g_pose_fd < 0) {
            g_pose_dump = 0;
            return;
        }
        plat_write(g_pose_fd, "CRP1", 4);
        plat_write(g_pose_fd, &n, sizeof(n));
        for (i = 0; i < POSE_BONES; i++) plat_write(g_pose_fd, k_pose_bones[i], strlen(k_pose_bones[i]) + 1);
    }
    rec[0] = (float)r;
    rec[1] = now;
    for (i = 0; i < POSE_BONES; i++) {
        int nd = g_set.pose_bone[i];
        float *o = rec + 2 + i * 12;
        for (k = 0; k < 3; k++) {
            if (nd < 0) {
                o[k * 3] = o[k * 3 + 1] = o[k * 3 + 2] = 0.0f;
                o[9 + k] = 0.0f;
            } else {
                memcpy(o + k * 3, g_world + nd * 16 + 4 * k, 3 * sizeof(float));
                o[9 + k] = g_world[nd * 16 + 12 + k];
            }
        }
    }
    plat_write(g_pose_fd, rec, sizeof(rec));
}

/* The wheels' names in the journal, by the set's wheel slot. */
const char *const k_wn[4] = {"FL", "FR", "RL", "RR"};

/* Port tool (journal): a man's tool at its contact on the real car, from his posed tip (g_world) and his delta. */
void tool_journal(Inst *in, const Role *ro, int r, const float hub[4][3], int slot) {
    int tipn = ro->nhose > 1 ? ro->hose[0] : ro->tool_tip, ts, i;
    float tip[3], d[3], res[3];
    if (tipn < 0 || !in->v.started || (!ro->has_cref[0] && !ro->has_cref[1])) return;
    for (i = 0; i < 3; i++) {
        tip[i] = g_world[tipn * 16 + 12 + i];
        d[i] = in->delta[r][i];
    }
    ts = !ro->has_cref[0] ? 1 : !ro->has_cref[1] ? 0 : v3_dist(tip, ro->cref[0]) <= v3_dist(tip, ro->cref[1]) ? 0 : 1;
    if (ro->nhose > 1) {
        if (!in->v.filler_ok) return;
        /* his anchor puts the clips' nozzle at its contact on the filler: along the ground, the tip from that contact */
        res[0] = tip[0] - ro->cref[0][0];
        res[2] = tip[2] - ro->cref[0][2];
        res[1] = in->rfill_ok ? tip[1] + d[1] - in->rfill[1] : 0.0f;
        /* (a set whose fuel man reaches the real filler, crew_jobs.c filler_reach: his nozzle measured from it) */
        if (tool_nearest(in, r, 0, g_set.leg[0][0] >= 0 && in->rfill_ok ? v3_len(res) : v3_dist(tip, ro->cref[0]), res))
            crew_say("pitcrew: crew %d %s: the nozzle on the filler at %.2f s: %.3f m from it along the ground, %.3f m %s it (the filler %.2f m high, "
                "the clips' %.2f; the man %.3f m lower, his feet's room %.3f)", slot, ro->name, in->tool_best_t[r][0],
                sqrtf(in->tool_res[r][0][0] * in->tool_res[r][0][0] + in->tool_res[r][0][2] * in->tool_res[r][0][2]), fabsf(in->tool_res[r][0][1]),
                in->tool_res[r][0][1] >= 0 ? "above" : "under", in->rfill_ok ? in->rfill[1] : -1.0f, ro->cref[0][1], -d[1], ro->room);
        return;
    }
    {
        int w = ts ? ro->wheel2 : ro->wheel, aw;
        float s, nut[3];
        if (w < 0 || !in->v.tyre_ok) return;
        aw = in->mirror ? (w ^ 1) : w;
        s = g_set.hub[w][0] < 0 ? -1.0f : 1.0f;
        nut[0] = hub[w][0] + s * in->v.tyre_nut[aw];
        nut[2] = hub[w][2] + ro->cref[ts][2] - g_set.hub[w][2];
        nut[1] = in->rh_ok ? in->rh[w][1] + ro->cref[ts][1] - g_set.hub[w][1] : tip[1];
        for (i = 0; i < 3; i++) res[i] = tip[i] + d[i] - nut[i];
        if (tool_nearest(in, r, ts, v3_dist(tip, ro->cref[ts]), res))
            crew_say("pitcrew: crew %d %s: the gun on the %s nut at %.2f s: %.3f m from it along the ground, %.3f m %s it (the hub %.3f m high, the "
                "clips' %.3f; the man %.3f m lower, his feet's room %.3f), the nut %.3f m out of its centre (wheel radius %.3f, half width %.3f)",
                slot, ro->name, k_wn[aw], in->tool_best_t[r][ts],
                sqrtf(in->tool_res[r][ts][0] * in->tool_res[r][ts][0] + in->tool_res[r][ts][2] * in->tool_res[r][ts][2]), fabsf(in->tool_res[r][ts][1]),
                in->tool_res[r][ts][1] >= 0 ? "above" : "under", in->rh_ok ? in->rh[w][1] : -1.0f, g_set.hub[w][1], -d[1], ro->room,
                in->v.tyre_nut[aw], in->v.tyre_r[aw], in->v.tyre_hw[aw]);
    }
}

/* The absolute time of clip@t in a man's steps (the first step that plays it), the step's segment in *at_seg; -1 when
   he does not play it in this stop. */
static float clip_abs_seg(const Role *ro, const Seg *seg, int n, int clip, float t, int *at_seg) {
    int k, j;
    for (k = 0; k < n; k++) {
        int st = seg[k].step;
        float off = 0;
        for (j = 0; j < ro->nclip[st]; j++) {
            if (ro->clip[st][j] == clip && off + t >= seg[k].off - 1e-4f) {
                float at = seg[k].a + (off + t - seg[k].off) / seg[k].rate;
                if (seg[k].b >= INF || at <= seg[k].b + 1e-3f) {
                    if (at_seg) *at_seg = k;
                    return at;
                }
            }
            off += g_set.clips[ro->clip[st][j]].dur;
        }
    }
    return -1.0f;
}

/* The same, its step in *step. */
float clip_abs(const Role *ro, const Seg *seg, int n, int clip, float t, int *step) {
    int k = -1;
    float at = clip_abs_seg(ro, seg, n, clip, t, &k);
    if (at >= 0 && step) *step = seg[k].step;
    return at;
}

/* A man's WheelNode in the world at time t as it carries the set's wheel w (o & 3), moved onto the real car near its hub
   when that is one of his hubs, else near his nearest hub (man_fix, fix_at: a wheel carried past his other hub is not
   moved by that hub's correction; before (12 December 2026) the far gun man's new rear wheel went 0.22 m out of his
   left hand at the author's stop, 0.37 m at Brianza, as he rolled it past the front hub, which those real cars have
   0.31 and 0.36 m nearer their rear hub than the clips' car); on the clip his step plays then, or on the clip given (clip >= 0,
   at its own time ct: a span's end on its own clip, never the next clip of the same step that starts at that very
   time); data (optional): the node in his data frame before that move. Returns the move's weight (1 at a hub). */
static float man_world_ex(Inst *in, int r, int w, float t, const Seg *seg, int n, const float hub[4][3], int clip,
                          float ct, float out[16], float data[16], int push);

static float man_world(Inst *in, int r, int w, float t, const Seg *seg, int n, const float hub[4][3], int clip,
                       float ct, float out[16], float data[16]) {
    return man_world_ex(in, r, w, t, seg, n, hub, clip, ct, out, data, 1);
}

/* The same without his move out of a parked car (man_clear): where his hands were at a span's start or end, which a
   later move must not carry along (the wheel he takes then goes with him; a wheel he left lying stays where it lies). */
static float man_world_still(Inst *in, int r, int w, float t, const Seg *seg, int n, const float hub[4][3], int clip,
                             float ct, float out[16], float data[16]) {
    return man_world_ex(in, r, w, t, seg, n, hub, clip, ct, out, data, 0);
}

static float man_world_ex(Inst *in, int r, int w, float t, const Seg *seg, int n, const float hub[4][3], int clip,
                          float ct, float out[16], float data[16], int push) {
    const Role *ro = &g_set.role[r];
    float M[16], N[16], d[3], fa[3], wgt;
    int k, cur = 0, c = clip;
    Fix f;
    if (c < 0) {
        for (k = 0; k < n; k++) {
            if (seg[k].a <= t) cur = k;
        }
        c = n > 0 ? seg_clip(ro, &seg[cur], t, &ct) : -1;
    }
    node_world(c, ct, role_wheel_node(ro, w), N);
    if (data) memcpy(data, N, sizeof(N));
    model_at(in, ro, r, t, seg, n, hub, M, -1);
    if (push && in->man[r].push > 0) {
        /* moved out of a parked car (man_clear) in the garage's steps: what he carries goes with him */
        for (k = 0, cur = 0; k < n; k++) {
            if (seg[k].a <= t) cur = k;
        }
        if (n > 0 && (seg[cur].step == S_GARAGE || seg[cur].step == S_BACK || seg[cur].step == S_CANCEL)) {
            M[12] += in->man[r].push_w[0];
            M[14] += in->man[r].push_w[1];
        }
    }
    d[0] = in->delta[r][0];
    d[1] = in->delta[r][1];
    d[2] = in->delta[r][2];
    man_fix(in, ro, d, &f);
    wgt = fix_at(&f, w, N + 12, fa);
    for (k = 0; k < 3; k++) N[12 + k] += fa[k];
    m_mul(out, M, N);
    return wgt;
}

/* The clips' wheel's lowest point above the stall's ground for the node's frame N (data frame: its axle its x). */
static float clip_lift(const float N[16]) {
    float l = sqrtf(N[0] * N[0] + N[1] * N[1] + N[2] * N[2]), ay = l > 1e-6f ? fabsf(N[1]) / l : 0.0f;
    if (!g_set.has_tyre) return N[13];
    return N[13] - (g_set.tyre[0] * sqrtf(maxf(0.0f, 1.0f - ay * ay)) + g_set.tyre[1] * ay);
}

/* A new wheel's own frame from its man's node in the world (P = the man's model x the node): the node's frame is the
   set's (glTF, right-handed), the man's model turns its z (and its x for a mirrored crew) into the game's frame, so P
   alone draws the car's tyre inside out on the clips' own garage side (a negative determinant: the user, half
   transparent new wheels) and turned by the node's own turn on the other side. The wheel's frame is the node's at the
   clips' hub (Set.hub_turn) taken off, then the car's axes as the model maps them: P x hub_turn^-1 x diag(mx, 1, -1),
   the car's wheel frame on the hub, the clips' motion mirrored for a mirrored crew. K: that turn after P. */
static void wheel_turn(const Inst *in, int w, float K[16]) {
    const float *R = g_set.hub_turn[w];
    float mx = in->mirror ? -1.0f : 1.0f, d[3] = {mx, 1.0f, -1.0f};
    int i, j;
    /* K = R^T diag(d): column j of K is d[j] x row j of R */
    memset(K, 0, 16 * sizeof(float));
    for (j = 0; j < 3; j++) {
        for (i = 0; i < 3; i++) K[j * 4 + i] = R[i * 3 + j] * d[j];
    }
    K[15] = 1.0f;
}

/* The wheel's frame: P x K. */
static void wheel_frame(const Inst *in, int w, const float P[16], float out[16]) {
    float K[16];
    wheel_turn(in, w, K);
    m_mul(out, P, K);
}

/* The node of a man's that would draw wheel w at its drawn place (wheel_frame's inverse: crew_hold.c, the hands on
   it). */
void wheel_node_of(const Inst *in, int w, const float place[16], float out[16]) {
    float K[16], Ki[16];
    wheel_turn(in, w, K);
    m_inv(Ki, K);
    m_mul(out, place, Ki);
}

/* a + (b - a) s for two placements, the turn's columns made square again (a turn of a few degrees at most here), a
   mirrored placement kept mirrored (a mirrored crew's wheels and pieces in the world). */
void m_blend(float out[16], const float a[16], const float b[16], float s) {
    float x[3], y[3], z[3], l, hand;
    int i;
    for (i = 0; i < 16; i++) out[i] = a[i] + (b[i] - a[i]) * s;
    for (i = 0; i < 3; i++) {
        x[i] = out[i];
        y[i] = out[4 + i];
    }
    hand = (x[1] * y[2] - x[2] * y[1]) * out[8] + (x[2] * y[0] - x[0] * y[2]) * out[9] +
           (x[0] * y[1] - x[1] * y[0]) * out[10];
    hand = hand < 0.0f ? -1.0f : 1.0f;
    l = sqrtf(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
    for (i = 0; i < 3 && l > 1e-9f; i++) x[i] /= l;
    z[0] = x[1] * y[2] - x[2] * y[1];
    z[1] = x[2] * y[0] - x[0] * y[2];
    z[2] = x[0] * y[1] - x[1] * y[0];
    l = sqrtf(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]);
    for (i = 0; i < 3 && l > 1e-9f; i++) z[i] /= l;
    y[0] = z[1] * x[2] - z[2] * x[1];
    y[1] = z[2] * x[0] - z[0] * x[2];
    y[2] = z[0] * x[1] - z[1] * x[0];
    for (i = 0; i < 3; i++) {
        out[i] = x[i];
        out[4 + i] = y[i];
        out[8 + i] = z[i] * hand;
    }
    out[3] = out[7] = out[11] = 0;
    out[15] = 1;
}

typedef struct Hold {
    int r;
    float a, b;
    int back, open;
    float own_rate; /* > 0: the span on its own clip at this rate from a, his steps left it (wheel_spans) */
    const CarryDef *d;
} Hold;

/* A wheel after a stop that ended early ("A stop that ends early", trips_plan): as it was then (Inst.omode 0: on its hub,
   put on it, taken away, or lying where it was); or brought home by its trip (2): lying where it was until the step of
   its trip takes it (then it follows his hands' motion from that moment: it leaves its place exactly), or, in his hands
   when his walk home begins (it was in them when the stop ended, or his pick-up step brought it up), from where it was
   to his hands over BLEND; taken into the garage with him at the walk's end. 0: its trip's walk not begun while it is
   in his hands (he finishes coming out with it): as his steps carry it (objects_frame). */
static int trip_object(Inst *in, int o, Seg segs[][SEGS], const int *nseg, const float hub[4][3], int *state, int *hold, float *lift, float *gw) {
    const CrewView *v = &in->v;
    int r, k, i, sp = -1, sh = -1, cur;
    float now = v->now, P[16], Nd[16], wh;
    const Seg *sg;
    const Trip *tp;
    *hold = -1;
    *lift = 0.0f;
    *gw = 1.0f;
    if (in->omode[o] == 0) {
        *state = in->cut_state[o];
        if (*state == 1) memcpy(in->oplace[o], in->orest[o], sizeof(in->orest[o]));
        return 1;
    }
    r = in->otrip[o] / TRIPS;
    k = in->otrip[o] % TRIPS;
    tp = &in->trip[r][k];
    sg = segs[r];
    for (i = 0; i < nseg[r]; i++) {
        if (sg[i].trip != k + 1) continue;
        if (sg[i].part == 1) sp = i;
        else sh = i;
    }
    *state = 1;
    if (sh < 0) {
        memcpy(in->oplace[o], in->orest[o], sizeof(in->orest[o]));
        return 1;
    }
    if (now > sg[sh].b) {
        *state = 2;
        return 1;
    }
    if (tp->held && now < sg[sh].a) return 0;
    if (now < sg[sp >= 0 ? sp : sh].a) {
        memcpy(in->oplace[o], in->orest[o], sizeof(in->orest[o]));
        return 1;
    }
    cur = sp >= 0 && now < sg[sh].a ? sp : sh;
    if (sg[cur].lift >= 0) {
        float PL[16], I[16], X[16];
        if (now < sg[cur].lift) {
            memcpy(in->oplace[o], in->orest[o], sizeof(in->orest[o]));
            return 1;
        }
        wh = man_world(in, r, o & 3, now, sg, nseg[r], hub, -1, 0, P, Nd);
        man_world_still(in, r, o & 3, sg[cur].lift, sg, nseg[r], hub, -1, 0, PL, 0);
        m_inv(I, PL);
        m_mul(X, P, I);
        m_mul(in->oplace[o], X, in->orest[o]);
    } else {
        float PW[16];
        wh = man_world(in, r, o & 3, now, sg, nseg[r], hub, -1, 0, P, Nd);
        wheel_frame(in, o & 3, P, PW);
        if (!in->olatch_ok[o] || in->olatch_seg[o] != cur) {
            /* from where it is (the frame before: in his hands, or where it was when the stop ended) */
            memcpy(in->olatch[o], in->ostate[o] == 1 ? in->oplace[o] : PW, sizeof(PW));
            in->olatch_ok[o] = 1;
            in->olatch_seg[o] = cur;
        }
        m_blend(in->oplace[o], in->olatch[o], PW, smooth01((now - sg[cur].a) / BLEND));
    }
    *hold = r;
    *lift = clip_lift(Nd);
    *gw = (1.0f - wh) * near_w(*lift, 0.02f, 0.30f);
    return 1;
}

/* 1 when wheel o lies where the span by left it (ground_keep): the hand that takes it next takes it from there. */
static int ground_from(const Inst *in, int o, const CarryDef *by, float now) {
    return in->oground_ok[o] && in->oground_by[o] == by && now >= in->oground_t[o];
}

/* A new wheel landing in a stop that repairs the car, with its set's RepairPlace= (crew_mods.c crew_repair_wheel):
   where it lies (Inst.oground) moved by that much in the crew's frame now (the stall's before the service), the move
   kept to slide it there from where it was let go (Inst.oslide); none for any other wheel. */
static void repair_lay(Inst *in, int o) {
    float move[2], rows[9], place[3], mx = in->mirror ? -1.0f : 1.0f;
    int i;
    memset(in->oslide[o], 0, sizeof(in->oslide[o]));
    if (!crew_repair_wheel(in, o, move)) return;
    base_frame(in, in->v.now, rows, place);
    for (i = 0; i < 3; i++) {
        /* (the set's x across, mirrored, and z towards the car's front: as model_walk places a man) */
        in->oslide[o][i] = mx * move[0] * rows[i] - move[1] * rows[6 + i];
        in->oground[o][12 + i] += in->oslide[o][i];
    }
}

/* A wheel let go on the ground keeps its place in the world, noted as it lands, until a hand takes it again, whatever the
   car does meanwhile: coming down off its jack moves its hubs, the men's delta and their fix (man_world_ex), so the
   clips' place of the wheel. by: the span that left it there. A new wheel with a RepairPlace= slides from where it was
   let go to its place over BLEND_MAX (repair_lay). Returns how far this frame's clips' place lies from it. */
static float ground_keep(Inst *in, int o, const CarryDef *by, float now) {
    float gap, rest;
    int i;
    if (!ground_from(in, o, by, now)) {
        memcpy(in->oground[o], in->oplace[o], sizeof(in->oground[o]));
        in->oground_ok[o] = 1;
        in->oground_by[o] = by;
        in->oground_t[o] = now;
        repair_lay(in, o);
    }
    gap = v3_dist(in->oplace[o] + 12, in->oground[o] + 12);
    memcpy(in->oplace[o], in->oground[o], sizeof(in->oground[o]));
    rest = 1.0f - smooth01((now - in->oground_t[o]) / BLEND_MAX);
    for (i = 0; i < 3; i++) in->oplace[o][12 + i] -= in->oslide[o][i] * rest;
    return gap;
}

/* A wheel the crew handles, this frame (objects_frame). */
typedef struct CrewWheel {
    int changed;          /* its tyre is changed: the service's jacks once it has started, before it the plan */
    int cut_out;          /* a span the stop's early end left out (the mount not made) */
    int state;            /* Inst.ostate's: 0 on its hub or not there, 1 drawn at its place, 2 taken away, 3 mounted */
    int hold;             /* the role whose hands hold it, -1 none */
    float lift, gw;       /* Inst.olift's and Inst.ogw's */
    const CarryDef *left; /* resting: the span that left it there (ground_keep) */
} CrewWheel;

/* The spans that carry wheel o this frame (objects_frame), in their order of start; cw notes a span the stop's early
   end left out. */
static int wheel_spans(const Inst *in, int o, Seg segs[][SEGS], const int *nseg, Hold h[8], CrewWheel *cw) {
    const CrewView *v = &in->v;
    int old = o < 4, nh = 0, changed = cw->changed, r, k;
    for (r = 0; r < g_set.nroles; r++) {
        const Role *ro = &g_set.role[r];
        int works = 0;
        if (!in->man[r].on) continue;
        if (!changed && !old) {
            /* a new wheel not put on: by its Unused spans, only if its man works on another wheel of his, or goes out
               all the same (his steps made at the call, the tyres taken off the pit menu after it: he carries his
               wheels out with him, puts them down and takes them back) */
            int q, ww;
            for (q = 0; q < 2; q++) {
                ww = q ? ro->wheel2 : ro->wheel;
                if (ww < 0) continue;
                ww = in->mirror ? (ww ^ 1) : ww;
                if (v->started ? in->down[ww] > in->up[ww] : (v->plan_ok ? (v->plan_mask >> ww) & 1 : 1)) works = 1;
            }
            for (q = 0; q < nseg[r] && !works; q++)
                if (segs[r][q].step == S_OUT && segs[r][q].a >= 0) works = 1;
        }
        for (k = 0; k < ro->ncarry && nh < 8; k++) {
            const CarryDef *d = &ro->carry[k];
            int sb = -1, ka = -1;
            float A, B;
            if (d->obj != o || d->unused != (!changed && !old)) continue;
            if (d->unused && !works) continue;
            if (old && !changed) continue;
            A = clip_abs_seg(ro, segs[r], nseg[r], d->ca, d->ta, &ka);
            B = clip_abs(ro, segs[r], nseg[r], d->cb, d->tb, &sb);
            if (A < 0) {
                /* a span the stop's early end left out (the mount not made): the last span kept is not the
                   mount */
                if (in->t_cut > 0) cw->cut_out = 1;
                continue;
            }
            h[nh].own_rate = 0.0f;
            if (B < 0 && d->ca == d->cb && d->tb > d->ta && !(in->t_cut > 0)) {
                /* a span on one clip that his steps leave before its end (the GT set's gun man: his Work over at its
                   DoneAt, the old wheel he pushed off rolling on to where it lies while he screws the new one): to its
                   end on that clip at its pace */
                h[nh].own_rate = segs[r][ka].rate;
                B = A + (d->tb - d->ta) / segs[r][ka].rate;
                sb = segs[r][ka].step;
            }
            h[nh].open = B < 0;
            if (B < 0) B = INF;
            if (B < A) continue;
            h[nh].r = r;
            h[nh].a = A;
            h[nh].b = B;
            h[nh].back = sb == S_BACK;
            h[nh].d = d;
            nh++;
        }
    }
    for (k = 1; k < nh; k++) {
        Hold x = h[k];
        int j = k - 1;
        while (j >= 0 && h[j].a > x.a) {
            h[j + 1] = h[j];
            j--;
        }
        h[j + 1] = x;
    }
    return nh;
}

/* An old wheel by its spans h (objects_frame): on its hub until the first one takes it, then its men's nodes'
   motion, resting where a span leaves it, taken away after a span that ends a Back step. */
static void old_wheel_frame(Inst *in, int o, const Hold *h, int nh, Seg segs[][SEGS], const int *nseg,
                            const float hub[4][3], CrewWheel *cw) {
    const CrewView *v = &in->v;
    int w = o & 3, aw = in->mirror ? (w ^ 1) : w;
    float T[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, now = v->now;
    if (now < h[0].a) {
        memcpy(in->ohub[o], v->hubw[aw], sizeof(in->ohub[o]));
    } else {
        int i;
        const float *base = in->ohub[o];
        if (in->ostate[o] == 0 && in->osaid[o] == 0) memcpy(in->ohub[o], v->hubw[aw], sizeof(in->ohub[o]));
        cw->state = 1;
        for (i = 0; i < nh; i++) {
            float PA[16], P[16], I[16], X[16], Nd[16], wh;
            const Hold *e = &h[i];
            if (now < e->a) break;
            if (i > 0 && ground_from(in, o, h[i - 1].d, now)) {
                /* taken from the ground: its motion from where it lies */
                memcpy(T, (const float[16]){1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, sizeof(T));
                base = in->oground[o];
            }
            man_world_still(in, e->r, w, e->a, segs[e->r], nseg[e->r], hub, e->d->ca, e->d->ta, PA, 0);
            m_inv(I, PA);
            if (now <= e->b && e->own_rate > 0)
                wh = man_world(in, e->r, w, now, segs[e->r], nseg[e->r], hub, e->d->ca,
                               e->d->ta + (now - e->a) * e->own_rate, P, Nd);
            else if (now <= e->b) wh = man_world(in, e->r, w, now, segs[e->r], nseg[e->r], hub, -1, 0, P, Nd);
            else wh = man_world_still(in, e->r, w, e->b, segs[e->r], nseg[e->r], hub, e->d->cb, e->d->tb, P, Nd);
            m_mul(X, P, I);
            m_mul(T, X, T);
            if (now <= e->b) {
                cw->hold = e->r;
                cw->lift = clip_lift(Nd);
                cw->gw = (1.0f - wh) * near_w(cw->lift, 0.02f, 0.30f);
                if (g_snap) in->omove[o] = v3_dist(P + 12, PA + 12);
                break;
            }
            if (e->back && i == nh - 1) cw->state = 2;
        }
        if (cw->hold < 0 && i > 0) cw->left = h[i - 1].d;
        m_mul(in->oplace[o], T, base);
    }
}

/* A new wheel by its spans h (objects_frame): in its man's hands during a span, resting where a span left it,
   blended onto the car's hub through the mount, on it after. */
static void new_wheel_frame(Inst *in, int o, const Hold *h, int nh, Seg segs[][SEGS], const int *nseg,
                            const float hub[4][3], CrewWheel *cw) {
    const CrewView *v = &in->v;
    int w = o & 3, aw = in->mirror ? (w ^ 1) : w, k;
    float now = v->now;
    int i = -1, last = nh - 1;
    for (k = 0; k < nh; k++) {
        if (h[k].a <= now) i = k;
    }
    if (i < 0) {
        cw->state = 0;
    } else if (now > h[i].b && i == last && h[i].back) {
        cw->state = 2;
    } else if (now > h[i].b && i == last && cw->changed && v->started && !cw->cut_out) {
        cw->state = 3;
    } else {
        const Hold *e = &h[i];
        float P[16], PW[16], Nd[16], wh;
        cw->state = 1;
        if (now <= e->b) {
            wh = man_world(in, e->r, w, now, segs[e->r], nseg[e->r], hub, -1, 0, P, Nd);
            cw->hold = e->r;
            cw->lift = clip_lift(Nd);
            cw->gw = (1.0f - wh) * near_w(cw->lift, 0.02f, 0.30f);
            if (g_snap) {
                /* (how far it has moved in his hands since the span took it) */
                float PA[16];
                man_world_still(in, e->r, w, e->a, segs[e->r], nseg[e->r], hub, e->d->ca, e->d->ta, PA, 0);
                in->omove[o] = v3_dist(P + 12, PA + 12);
            }
            wheel_frame(in, w, P, PW);
            if (i > 0 && ground_from(in, o, h[i - 1].d, now)) {
                /* taken from the ground: from where it lies to his hands over BLEND (the car may have come down
                   off its jack meanwhile), his node's motion from the span's start carrying it */
                float PA[16], I[16], X[16], R[16];
                man_world_still(in, e->r, w, e->a, segs[e->r], nseg[e->r], hub, e->d->ca, e->d->ta, PA, 0);
                m_inv(I, PA);
                m_mul(X, P, I);
                m_mul(R, X, in->oground[o]);
                m_blend(PW, R, PW, smooth01((now - e->a) / BLEND));
            }
            if (i == last && !e->open && cw->changed && v->started && v->hubw_ok) {
                /* the mount: from the node to the car's wheel on its hub (its frame: hubw, the node's motion to
                   the span's end taken off), so that it lands there exactly */
                float PB[16], I[16], X[16], R[16], s = (now - e->a) / maxf(e->b - e->a, 1e-3f);
                man_world(in, e->r, w, e->b, segs[e->r], nseg[e->r], hub, e->d->cb, e->d->tb, PB, 0);
                m_inv(I, PB);
                m_mul(X, P, I);
                m_mul(R, X, v->hubw[aw]);
                m_blend(PW, PW, R, smooth01(s));
            }
        } else {
            man_world_still(in, e->r, w, e->b, segs[e->r], nseg[e->r], hub, e->d->cb, e->d->tb, P, 0);
            wheel_frame(in, w, P, PW);
            cw->left = e->d;
        }
        memcpy(in->oplace[o], PW, sizeof(PW));
    }
}

/* A wheel in no hand keeps its place on the ground (ground_keep), with the ground's journal (port tool). */
static void wheel_ground(Inst *in, int slot, int o, const CrewWheel *cw) {
    const CrewView *v = &in->v;
    int w = o & 3, aw = in->mirror ? (w ^ 1) : w, old = o < 4, state = cw->state, hold = cw->hold;
    float now = v->now;
    if (state == 1 && hold < 0) {
        float moved = ground_keep(in, o, cw->left, now);
        if (g_ground_log && JOURNAL(slot))
            crew_say("pitcrew: crew %d: ground: the %s %s wheel at t=%.3f lies at %.4f %.4f %.4f, landed at t=%.3f; the clips' place "
                "%.1f mm from it, the car's %s hub at height %.4f", slot, old ? "old" : "new", k_wn[w], now, in->oplace[o][12],
                in->oplace[o][13], in->oplace[o][14], in->oground_t[o], 1000.0f * moved, k_wn[aw], v->hubw_ok ? v->hubw[aw][13] : 0.0f);
    } else if (state != 1) {
        in->oground_ok[o] = 0;
    } else if (g_ground_log && JOURNAL(slot) && in->ostate[o] == 1 && in->ohold[o] < 0 && in->oground_ok[o]) {
        crew_say("pitcrew: crew %d: ground: the %s %s wheel taken at t=%.3f by %s at %.4f %.4f %.4f, %.1f mm from where it lay", slot,
            old ? "old" : "new", k_wn[w], now, g_set.role[hold].name, in->oplace[o][12], in->oplace[o][13], in->oplace[o][14],
            1000.0f * v3_dist(in->oplace[o] + 12, in->oground[o] + 12));
    }
}

/* Port tool: each wheel's moments (journal). */
static void wheel_journal(Inst *in, int slot, int o, const CrewWheel *cw) {
    const CrewView *v = &in->v;
    int w = o & 3, aw = in->mirror ? (w ^ 1) : w, old = o < 4, state = cw->state, hold = cw->hold;
    float now = v->now;
    if (state != in->ostate[o] || (state == 1 && hold != in->ohold[o])) {
        /* port tool: each wheel's moments (journal) */
        const char *what = state == 0 ? "on its hub" : state == 2 ? "taken away" : state == 3 ? "on its hub (mounted)" : 0;
        float at[3] = {0, 0, 0};
        if (state == 1) crew_world_to_set(in, in->oplace[o] + 12, at);
        if ((what || state == 1) && JOURNAL(slot))
            crew_say("pitcrew: crew %d: the %s %s wheel (car's %s) %s%s at t=%.2f (set frame %.2f %.2f %.2f)", slot, old ? "old" : "new", k_wn[w],
                k_wn[aw], what ? (old || state != 0 ? what : "not shown") : hold >= 0 ? "in the hands of " : "resting",
                what || hold < 0 ? "" : g_set.role[hold].name, now, at[0], at[1], at[2]);
        in->osaid[o] = 1;
    }
}

/* The car's wheels the crew handles (crew.ini Carry, Unused), for this frame, from the clips' own wheel node (the clips
   carry the old wheel and the new one with the same node, one after the other; an open-wheel set's wheel man holds the
   new wheel in his garage idle, carries it out, holds it standing by his hand in Ready, lays it down by Close at its
   own place; the dismount lays the old one at another place; the mount takes the new one there):
   - which tyres are changed: the service's jacks once it has started, before it the plan (CrewView.plan_mask: the pit
     menu as the stop will serve it, for the player or for the AI driving his car);
   - an old wheel (a changed tyre, the service started) stays on its hub until the first span that takes it, then
     follows each span's man by his node's motion from that span's start (it leaves the hub exactly), rests where a span
     leaves it (ground_keep: there in the world until the next span takes it from there), and is gone after a span that
     ends a Back step (taken into the garage);
   - a new wheel follows its man's node itself (in the stall's frame before the service: the men carry it out before the
     car is there), from its first span's start (his garage idle) on: in his hands during a span, resting where a span
     left it (its end evaluated on its own clip), the last span's end (the mount's event) on its hub; through that last
     span it is blended from the node to the hub's frame of the car's wheel (it lands on the hub exactly). A span whose end
     the man has not reached yet (a step not timed yet, before the service) holds on. A tyre not changed: its new wheel is
     shown by its Unused spans (put away, carried back) when its man works on another wheel or goes out all the same (a
     tyre taken off the pit menu after the call), else not at all (the clips have no other way for it).
   Spans are only those the man plays in this stop (his steps timed, clip_abs). */
void objects_frame(Inst *in, int slot, Seg segs[][SEGS], const int *nseg, const float hub[4][3]) {
    const CrewView *v = &in->v;
    int o;
    for (o = 0; o < OBJS; o++) {
        int w = o & 3, aw = in->mirror ? (w ^ 1) : w, old = o < 4, nh = 0;
        /* resting on the ground, unless a hand holds it (below) */
        CrewWheel cw = {.state = 0, .hold = -1, .lift = 0.0f, .gw = 1.0f};
        Hold h[8];
        cw.changed = v->started ? in->down[aw] > in->up[aw] : (v->plan_ok ? (v->plan_mask >> aw) & 1 : 1);
        if (g_snap) in->omove[o] = 0;
        /* after a stop that ended early: as it was then, or brought home by its trip (trip_object) */
        int settled = in->t_cut > 0 && in->omode[o] != 1 &&
                      trip_object(in, o, segs, nseg, hub, &cw.state, &cw.hold, &cw.lift, &cw.gw);
        if (!settled && (!old || (v->started && v->hubw_ok))) nh = wheel_spans(in, o, segs, nseg, h, &cw);
        if (old && nh && in->t_cut > 0 && h[0].a >= in->t_cut) {
            /* the stop ended before any man took this old wheel off: it stays on its hub, with the car (the walk back's
               span that would carry it away is for a wheel taken off) */
            nh = 0;
        }
        if (!nh && (in->ostate[o] == 2 || in->ostate[o] == 3)) {
            /* taken away, or put on its hub, by a man now gone into the garage: as it was */
            cw.state = in->ostate[o];
        } else if (nh && old) {
            old_wheel_frame(in, o, h, nh, segs, nseg, hub, &cw);
        } else if (nh) {
            new_wheel_frame(in, o, h, nh, segs, nseg, hub, &cw);
        }
        wheel_ground(in, slot, o, &cw);
        wheel_journal(in, slot, o, &cw);
        in->ostate[o] = cw.state;
        in->ohold[o] = cw.hold;
        in->olift[o] = cw.hold >= 0 ? maxf(0.0f, cw.lift) : 0.0f;
        in->ogw[o] = cw.hold < 0 ? 1.0f : g_set.has_tyre ? cw.gw : 0.0f;
    }
}
