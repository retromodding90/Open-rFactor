/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The GT set's own men (crew_internal.h K_SCREEN, K_JACK, K_BODY, K_CORNER; docs/PORTING.md "Animated pit crew (a port
   feature)", its part "The GT set's windscreen, air jack and damage crews"): their steps on the service, their places
   on the real car, the windscreen man's cloth and hand on the real glass, and the damage crew's pieces: the car's
   own, carried out of the garage, the old one taken off and home, the new one fitted. The crew writes nothing to the
   simulation: the game's repair puts the pieces back on the car as it does; the crew shows the men doing it within its
   time, and draws the car's pieces where their hands have them. */
#include "crew.h"

#include "common.h"
#include "crewpack.h"
#include "crewtrolley.h"
#include "glview.h"
#include "gmt.h"
#include "port.h"
#include "scalar.h"
#include "shaders.h"
#include "third_party/cgltf.h"
#include "vec3.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

#include "crew_internal.h"

#define BODY_RATE_MAX 1.5f /* the damage crew's gestures at most this much faster to end within the repair's time */
#define BODY_RATE_PASSES 4 /* the damage crew's rate raised at most this many times to end in time (body_times) */
/* s: a damage crew's man (or the windscreen man) done this long before the release goes home at once */
#define BODY_HOME_MARGIN_S 1.0f
#define PIECE_SETTLE_S 0.3f /* s of the fit's clip: the new piece goes from the men's hands onto its place on the car */
#define JACK_EARLY_S 1.0f  /* s: the air-jack man at the car's back this long before the lift (at his post till then) */
#define JACK_PASS_S 1.0f   /* s: the rear's damage crew's walks behind the car this long before his, else after it */
#define GLASS_NEAR_M 0.03f /* m over the glass: a point laid on it (the clips'), fully moved onto the real glass */
#define GLASS_FAR_M 0.12f  /* m: farther, the clips' own (his hands off the glass) */
#define GLASS_REACH_M 0.25f /* m: an arm moved this much at most onto the real glass (either hand) */
#define GLASS_SIDE_M 0.05f /* m: glass_target's measure of a point beyond the glass's span and under its plane */
#define GLASS_SKIN_M 0.006f /* m: a point the clips have on or under their glass this far out of the real one */
#define GLASS_WRIST_M 0.02f /* m: the cloth's hand's wrist at least this far out of the real glass (his palm over it) */
#define WIPE_OUT_ROUNDS 3 /* wipe_out's rounds (each its arm, then its wrist) */
/* rad: the cloth turned in his hand at most this much from where the clips have it, onto the real glass's slant
   (wipe_onto), and at each of wipe_out's rounds: his wrist kept within its ranges (a turn the whole slant of a
   steeper glass bent it back past them), the rest left to the folded cloth's lie on the glass */
#define WIPE_TURN_MAX 0.30f
#define WIPE_OUT_TURN_MAX 0.10f
#define WRIST_TURN_MAX 0.25f /* rad: his hand turned at most this much on its forearm from where his clip holds it */
#define FILL_NEAR_M 0.10f   /* m: the clips' nozzle this near their plug, the whole reach to the real filler */
#define FILL_FAR_M 0.60f    /* m: this far from it, none (his walks with it in his hands) */
#define FILL_MOVE_MAX_M 0.50f /* m: the nozzle moved this much at most from the clips' plug to the real filler */
#define FILL_HIPS_SHARE 0.45f /* of a drop to the real filler taken by his knees */
#define REACH_HIPS_MAX_M 0.16f /* m: a man's hips lowered this much at most towards a lower target (the filler) */
#define REACH_LEAN_MAX 0.45f /* rad: his trunk leant this much at most towards it */
#define REACH_LEAN_FULL_M 0.35f /* m: at a drop of this much */
#define REACH_ARM_MAX_M 0.35f /* m: a hand moved this much at most by his arm */
#define REACH_BEND_MIN 0.05f /* rad: a limb's middle joint (elbow, knee) never quite straight: its side kept */
#define REACH_STRAIGHT 0.14f /* rad: a clip's limb bent less than this is about straight (its side: the pole's) */
/* rad (148 degrees): an elbow bent this much at most (the manual, "The GT set's windscreen, air jack and damage
   crews": the men's anatomy) */
#define ELBOW_BEND_MAX 2.58f
#define REACH_HOLD_NEAR_M 0.15f /* m: a hand this near the tool's bar holds it (moved with it) */
#define REACH_HOLD_FAR_M 0.30f  /* m: this far, it does not */
#define GUN_NEAR_M 0.05f /* m: the clips' gun this near their contact on the nut, the whole reach to the real nut */
#define GUN_FAR_M 0.30f  /* m: this far from it, none (his walks, the gun drawn back) */
#define GUN_MOVE_MAX_M 0.15f /* m: the gun moved this much at most up or down to the real nut */
#define NEAR_LOG_M 0.8f     /* m: two men's hips nearer than this said in the journal (port tool) */
#define NEAR_STEP_CM 5      /* cm: and said again each time they come that much nearer */
#define APART_AGAIN_M 0.62f /* m: and said once they are this far apart again */

/* ---- the car's measures in the instance's frame ---- */

/* A point of the car's model given from the middle of its front wheels (model axes: x left, z back) in the instance's
   set frame (x as the clips' car's left, the other side for a mirrored crew; z front), on the real front wheels. */
static void model_to_set(const Inst *in, const float hub[4][3], const float rel[3], float out[3]) {
    int k;
    for (k = 0; k < 3; k++) out[k] = 0.5f * (hub[0][k] + hub[1][k]);
    out[0] += (in->mirror ? -1.0f : 1.0f) * rel[0];
    out[1] += rel[1];
    out[2] -= rel[2];
}

/* The pieces of the stop's end (0 the front, 1 the rear) its damage crew replaces: the view's pieces knocked off or
   hanging since the call (JobStop.gone, semi). */
static unsigned end_parts(const Inst *in, int end) {
    const CrewView *v = &in->v;
    unsigned parts = in->job.gone | in->job.semi, out = 0;
    int k;
    for (k = 0; k < v->npiece; k++) {
        /* (a piece off the car's middle only hanging: one lost whole is not the end crew's) */
        unsigned of = v->piece[k].side ? in->job.semi : parts;
        if (v->piece[k].end == end && ((of >> v->piece[k].bit) & 1u)) out |= 1u << v->piece[k].bit;
    }
    return out;
}

int crew_job_rounds(const CrewView *v, unsigned parts, int end, unsigned *bits) {
    int k, n = 0;
    if (bits) memset(bits, 0, CREW_BODY_ROUNDS * sizeof(*bits));
    for (k = 0; k < v->npiece; k++) {
        int t;
        if (v->piece[k].end != end || !((parts >> v->piece[k].bit) & 1u)) continue;
        t = n < CREW_BODY_ROUNDS ? n++ : CREW_BODY_ROUNDS - 1;
        if (bits) bits[t] |= 1u << v->piece[k].bit;
    }
    return n;
}

int crew_job_ends(const CrewView *v, unsigned parts) {
    int k, ends = 0;
    for (k = 0; k < v->npiece; k++) {
        if ((parts >> v->piece[k].bit) & 1u) ends |= 1 << v->piece[k].end;
    }
    return ends;
}

/* Where along the car (model axes, z back) end e's crew works on its pieces (parts): their middle (mid_z), but never
   farther in from the car's end than the clips' piece's middle is from the clips' car's end (a long piece held by its
   end, as the clips' men hold theirs: their places by the car's end, beside the board man's and the crossing men's);
   the clips' car's front at the set's origin, its back the set's Back. */
static float end_work_z(const CrewView *v, int e, unsigned parts, float mid_z) {
    float edge = e ? -INF : INF;
    int k;
    if (!g_set.has_piece[e] || (e && !g_set.has_back)) return mid_z;
    for (k = 0; k < v->npiece; k++) {
        if (v->piece[k].end != e || !((parts >> v->piece[k].bit) & 1u)) continue;
        edge = e ? maxf(edge, v->piece[k].hi_z) : minf(edge, v->piece[k].lo_z);
    }
    if (!(fabsf(edge) < INF)) return mid_z;
    return e ? maxf(mid_z, edge - (g_set.piece_c[1][2] - g_set.back)) : minf(mid_z, edge - g_set.piece_c[0][2]);
}

/* The stop's damage as the crew keeps it (crew_set, after the view is taken): the pieces knocked off and hanging from
   the call until the service starts (an AI car is mended at its service's start: what it lost is known before), the
   repair as the service's start gives it, the ends whose pieces are replaced and each end's pieces' middle (from the
   middle of the front wheels, model axes; along the car where its crew works on them: end_work_z). A new call empties
   it (crew.c crew_call). */
void jobs_view(Inst *in) {
    const CrewView *v = &in->v;
    JobStop *j = &in->job;
    int e, k;
    if (!v->started || !j->ends_ok) {
        /* (the wheels are the wheel men's: bits 0..3) */
        j->gone |= v->gone & ~0xFu;
        j->semi |= v->semi & ~0xFu;
        j->cut |= v->cut;
        j->level = v->repair_level;
        j->susp_job = v->repair_level >= 2 && v->susp > 0;
        j->repair_t = v->repair_t;
        j->ends_ok = v->started;
    }
    if (!v->started) {
        j->dent_ends = v->dent_ends;
        memcpy(j->dent_mid, v->dent_mid, sizeof(j->dent_mid));
    }
    j->ends = j->level > 0 ? crew_job_ends(v, end_parts(in, 0) | end_parts(in, 1)) : 0;
    /* a repair with no piece to replace at an end: its old piece's man mends the dents there (the front's when the
       repair has neither pieces nor dents the drawing knows: a model without the deformation) */
    j->dents = j->level > 0 ? j->dent_ends & ~j->ends : 0;
    if (j->level > 0 && !j->ends && !j->dents) j->dents = 1;
    for (e = 0; e < 2; e++) {
        unsigned parts = end_parts(in, e);
        float n = 0;
        j->rounds[e] = crew_job_rounds(v, parts, e, j->round_bits[e]);
        memset(j->end_c[e], 0, sizeof(j->end_c[e]));
        for (k = 0; k < v->npiece; k++) {
            /* (an end mended without a piece: its own pieces' middle, where the set's piece is, else its dents') */
            int at_end = (j->dents >> e & 1) ? v->piece[k].end == e && !v->piece[k].side
                                              : (int)((parts >> v->piece[k].bit) & 1u);
            if (!at_end) continue;
            v3_add(j->end_c[e], j->end_c[e], v->piece[k].mid);
            n += 1.0f;
        }
        if (n > 0) v3_scale(j->end_c[e], j->end_c[e], 1.0f / n);
        /* (an end whose dents alone are mended: at their middle when it has no piece, or when the set has its own
           place for them (DentsFront, DentsRear) and the drawing knows them; at its pieces' middle the rear's man of
           a Group C car with an open tail pressed on the air behind its gearbox, the author's stop of 11 December
           2026) */
        if ((j->dents >> e & 1) && (n == 0 || (g_set.has_dents[e] && (j->dent_ends >> e & 1))))
            memcpy(j->end_c[e], j->dent_mid[e], sizeof(j->end_c[e]));
        else if (n > 0 && !(j->dents >> e & 1)) j->end_c[e][2] = end_work_z(v, e, parts, j->end_c[e][2]);
    }
}

/* Whether an old piece's man mends his end's dents alone this stop (no piece of it to replace, its dents mended: his
   set has the steps for it). */
static int dents_alone(const Inst *in, const Role *ro) {
    return !ro->job && ((in->job.dents >> ro->piece_end) & 1) && ro->nclip[S_MEND] && ro->nclip[S_HOME];
}

/* His walk out to them: DentsGo, or his Go (his piece's fasteners undone) in a set made before it. */
static int dents_go_step(const Role *ro) {
    return ro->nclip[S_DENTS_GO] ? S_DENTS_GO : S_GO;
}

/* Whether a man of the GT set's own works this stop: the windscreen man and the air-jack man at every service, the
   damage crew of an end when the repair has pieces of it, the corner men when it mends the suspension. */
int jobs_role_on(const Inst *in, const Role *ro) {
    if (ro->kind == K_BODY)
        return ((in->job.ends >> ro->piece_end) & 1) || dents_alone(in, ro);
    if (ro->kind == K_CORNER) return in->job.susp_job;
    /* (the windscreen man only on a windscreen measured beyond doubt: none, he stays in the garage rather than wipe the
       wrong place, a Group C car's roof) */
    if (ro->kind == K_SCREEN) return in->v.scr_ok;
    return 1;
}

/* The real glass's height over its plane at (x, u) on it (CrewView.scr_h over its span). */
static float glass_height(const CrewView *v, float x, float u) {
    float fx = (x - v->scr_span[0]) / (v->scr_span[1] - v->scr_span[0]) * (float)(CREW_SCR_N - 1);
    float fu = (u - v->scr_span[2]) / (v->scr_span[3] - v->scr_span[2]) * (float)(CREW_SCR_N - 1), tx, tu;
    const float *h = v->scr_h;
    int ix, iu;
    fx = clampf(fx, 0.0f, (float)(CREW_SCR_N - 1));
    fu = clampf(fu, 0.0f, (float)(CREW_SCR_N - 1));
    ix = fx > (float)(CREW_SCR_N - 2) ? CREW_SCR_N - 2 : (int)fx;
    iu = fu > (float)(CREW_SCR_N - 2) ? CREW_SCR_N - 2 : (int)fu;
    tx = fx - (float)ix;
    tu = fu - (float)iu;
    return (h[iu * CREW_SCR_N + ix] * (1.0f - tx) + h[iu * CREW_SCR_N + ix + 1] * tx) * (1.0f - tu) +
           (h[(iu + 1) * CREW_SCR_N + ix] * (1.0f - tx) + h[(iu + 1) * CREW_SCR_N + ix + 1] * tx) * tu;
}

int jobs_glass_at(const CrewView *v, const float w[3], float *x, float *u, float *h) {
    float Minv[16], p[3], d[3];
    int k;
    if (!v->scr_ok) return 0;
    m_inv(Minv, v->model_m);
    v3_point(p, Minv, w);
    for (k = 0; k < 3; k++) d[k] = p[k] - v->front_mid[k] - v->scr[k];
    *x = v3_dot(d, v->scr + 3);
    *u = v3_dot(d, v->scr + 6);
    *h = v3_dot(d, v->scr + 9) - glass_height(v, *x, *u);
    return 1;
}

/* A role's place on the real car for the GT set's anchors (crew_frame.c anchor_delta): beside the body by the
   windscreen's low corner on the man's side (Screen), the air jack's coupling at the car's back (Jack), the middle of
   the pieces of his end a damage crew's man replaces or whose dents he works on (Front, Rear: jobs_view's end_c; the
   set's own place for the dents, DentsFront or DentsRear, at their middle); a_ref the clips' place, a_real the real
   car's, the set's frame. 0: not one of them (or the car's measure unknown: the set's own anchors). */
int jobs_anchor(const Inst *in, const Role *ro, int anchor, const float hub[4][3], float a_ref[3], float a_real[3]) {
    const CrewView *v = &in->v;
    if (anchor == A_SCREEN && g_set.has_screen && v->scr_ok) {
        /* along the car: the glass's low corner on his side (the clips': its car's left, the other side for a mirrored
           crew), wherever the real glass sits on its car; across: the body's side there, as far out of it as the
           clips' man stands out of their car's (its side by its front wheel: the hub and the tyre's half width), so
           that he stays outside a wider body and reaches over it */
        const float *c = g_set.screen, *nr = g_set.screen + 3;
        static const float X[3] = {1.0f, 0.0f, 0.0f};
        float corner[3], Uc[3];
        float x = in->mirror ? v->scr_span[0] : v->scr_span[1], u = v->scr_span[2], h = glass_height(v, x, u);
        int k;
        for (k = 0; k < 3; k++) corner[k] = v->scr[k] + v->scr[3 + k] * x + v->scr[6 + k] * u + v->scr[9 + k] * h;
        model_to_set(in, hub, corner, a_real);
        v3_cross(Uc, nr, X);
        v3_unit(Uc, 1e-9f);
        v3_mad(a_ref, c, X, 0.5f * c[6]);
        v3_mad(a_ref, a_ref, Uc, -0.5f * c[7]);
        if (v->scr_side > 0 && g_set.has_tyre) {
            a_ref[0] = g_set.hub[0][0] + g_set.tyre[1];
            a_real[0] = 0.5f * (hub[0][0] + hub[1][0]) + v->scr_side;
        }
        return 1;
    }
    if (anchor == A_JACK && g_set.has_jack && g_set.has_back && v->back_ok) {
        float back[3] = {0, 0, 0};
        back[2] = v->back_rel;
        memcpy(a_ref, g_set.jack, 3 * sizeof(float));
        /* (as far from the car's middle across, and inside its back, as on the clips' car) */
        model_to_set(in, hub, back, a_real);
        a_real[0] += a_ref[0];
        a_real[2] += g_set.jack[2] - g_set.back;
        return 1;
    }
    if (ro->kind == K_BODY && (anchor == A_FRONT || anchor == A_REAR) && g_set.has_piece[ro->piece_end] &&
        (((in->job.ends | in->job.dents) >> ro->piece_end) & 1)) {
        /* (an end mended with no piece to replace: where the set's old piece's man mends its dents, if it says) */
        int dents = ((in->job.dents >> ro->piece_end) & 1) && g_set.has_dents[ro->piece_end];
        memcpy(a_ref, dents ? g_set.dents_c[ro->piece_end] : g_set.piece_c[ro->piece_end], 3 * sizeof(float));
        model_to_set(in, hub, in->job.end_c[ro->piece_end], a_real);
        if (dents && ro->piece_end == 1 && g_set.has_back && v->back_ok) {
            /* (the rear's dents: never farther in from the real car's back than the set's are from its car's, his
               place behind it kept; an open-wheeler's dents by its engine, before (the coordinator's review of 14
               December 2026), had its rear wing, behind and over them, through him as he got up) */
            float back[3] = {0, 0, 0}, b[3];
            back[2] = v->back_rel;
            model_to_set(in, hub, back, b);
            a_real[2] = minf(a_real[2], b[2] + (g_set.dents_c[1][2] - g_set.back));
        }
        return 1;
    }
    return 0;
}

/* ---- the steps ---- */

static float moment(const Role *ro, int step, float at) {
    return moment_s(&g_set, ro, step, at);
}

/* The game's jacks' law of the stop: the first wheel's lift (its ramp's start) and the last one's drop; first INF when
   no tyre is changed. */
static void jacks_span(const CrewView *v, float *first, float *last) {
    int w;
    *first = INF;
    *last = -INF;
    for (w = 0; w < 4; w++) {
        if (!(v->down[w] > v->up[w])) continue;
        *first = minf(*first, v->up[w] - JACK_RAMP_S);
        *last = maxf(*last, v->down[w]);
    }
}

/* The air-jack man's times on a service with a tyre changed: his Go from g to *ge at rate *rate, his lance in from *p0
   to *p1 (then aside), back to it and out from *u0 to *u1. */
static void jack_times(const Inst *in, const Role *ro, float g, float *rate, float *ge, float *p0, float *p1,
                       float *u0, float *u1) {
    const CrewView *v = &in->v;
    float first, last, at = moment(ro, S_PLUG, ro->plug_at);
    jacks_span(v, &first, &last);
    *rate = in->paced                ? inst_pace(in)
            : first > g + 0.05f ? clampf((clip_dur(ro, S_GO) + at) / (first - g), 1.0f, 3.0f)
                                : 3.0f;
    *ge = once_end(ro, S_GO, g, *rate);
    *p0 = maxf(*ge, first - at / *rate);
    *p1 = once_end(ro, S_PLUG, *p0, *rate);
    *u0 = maxf(*p1, last - unplug_at_s(&g_set, ro) / *rate);
    *u1 = once_end(ro, S_UNPLUG, *u0, *rate);
}

/* When the air-jack man leaves his post for the car's back (his Go): once the car stands and he is out (out_end),
   and no sooner than his walk there and his lance's aim need before the lift, JACK_EARLY_S to spare: till then he
   waits at his post, out of the damage crew's way behind the car. */
static float jack_go_at(const Inst *in, const Role *ro, float out_end) {
    float first, last;
    jacks_span(&in->v, &first, &last);
    return maxf(maxf(in->v.t0, out_end), first - clip_dur(ro, S_GO) - moment(ro, S_PLUG, ro->plug_at) - JACK_EARLY_S);
}

/* The clocks other men are on a damage crew's ways this stop (w: each from and to), which its walks there wait for
   (clear_of_walks): behind the car the air-jack man's (jack_walks: by what he does, JW_*), ahead of it the men who
   cross the stall there (front_walks). */
enum { JW_GO, JW_STEADY, JW_PLUG, JW_UNPLUG, JW_BACK, JW_N };
#define WALKS_MAX 24
typedef struct Walks {
    int n;
    float w[WALKS_MAX][2];
} Walks;

/* The air-jack man's times behind the car this stop (none when he does not go there): his walk to its back (Go), his
   wait there with his lance aimed (Steady), his Plug (the lance in, then aside), his Unplug (back to it and away as the
   car drops) and his way home once the car has left (Back, as jack_segments times it). */

static void jack_walks(const Inst *in, Walks *jw) {
    int r;
    jw->n = 0;
    for (r = 0; r < g_set.nroles; r++) {
        const Role *ro = &g_set.role[r];
        float first, last, rate, ge, p0, p1, u0, u1, g, out_end, b0;
        if (ro->kind != K_JACK || !ro->nclip[S_PLUG] || !jobs_role_on(in, ro)) continue;
        jacks_span(&in->v, &first, &last);
        if (!(first < INF)) return;
        out_end = once_end(ro, S_OUT, in->t_call + STAGGER * (float)r, 1.0f);
        g = jack_go_at(in, ro, out_end);
        jack_times(in, ro, g, &rate, &ge, &p0, &p1, &u0, &u1);
        b0 = maxf(maxf(maxf(in->v.release + 0.5f, out_end), crew_left_at(in)), u1);
        jw->w[JW_GO][0] = g, jw->w[JW_GO][1] = ge;
        jw->w[JW_STEADY][0] = ge, jw->w[JW_STEADY][1] = p0;
        jw->w[JW_PLUG][0] = p0, jw->w[JW_PLUG][1] = p1;
        jw->w[JW_UNPLUG][0] = u0, jw->w[JW_UNPLUG][1] = u1;
        jw->w[JW_BACK][0] = b0, jw->w[JW_BACK][1] = once_end(ro, S_BACK, b0, 1.0f);
        jw->n = JW_N;
        return;
    }
}

/* The earliest clock from t for a walk of dur that meets none of the others' that cross it (jw, the bits of cross:
   walks_crossed; NULL none): JACK_PASS_S before theirs, else once they are over (one waits for the other, as a crew
   does). */
static float clear_of_walks(const Walks *jw, float t, float dur, int cross) {
    int k, moved = 1;
    while (moved && jw) {
        moved = 0;
        for (k = 0; k < jw->n; k++) {
            if (!((cross >> k) & 1)) continue;
            if (t < jw->w[k][1] && t + dur > jw->w[k][0] - JACK_PASS_S) {
                t = jw->w[k][1];
                moved = 1;
            }
        }
    }
    return t;
}

/* The air-jack man: to the car's back once it is in (Go), his lance aimed (Steady), in as the jacks' law lifts the car
   (Plug: PlugAt the lance in, then he lets go of it), aside while it is up (Fill), back and out as it drops (Unplug:
   UnplugAt the lance out); without a tyre changed he stays at his post. */
static int jack_segments(const Inst *in, const Role *ro, Seg *s, int n, float out_end, float L) {
    const CrewView *v = &in->v;
    float R = v->release, first, last, g, rate, ge, p0, p1, u0, u1, b0;
    jacks_span(v, &first, &last);
    b0 = maxf(maxf(R + 0.5f, out_end), L);
    if (!(first < INF) || !ro->nclip[S_PLUG]) {
        n = seg_add(s, n, ro, S_READY, out_end, b0, 1.0f);
        return seg_back(s, n, ro, b0);
    }
    g = jack_go_at(in, ro, out_end);
    jack_times(in, ro, g, &rate, &ge, &p0, &p1, &u0, &u1);
    n = seg_add(s, n, ro, S_READY, out_end, g, 1.0f);
    n = seg_add(s, n, ro, S_GO, g, ge, rate);
    n = seg_add(s, n, ro, S_STEADY, ge, p0, 1.0f);
    n = seg_add(s, n, ro, S_PLUG, p0, p1, rate);
    n = seg_add(s, n, ro, S_FILL, p1, u0, 1.0f);
    n = seg_add(s, n, ro, S_UNPLUG, u0, u1, rate);
    b0 = home_at(in, ro, u1, L);
    n = seg_add(s, n, ro, S_DONE, u1, b0, 1.0f);
    return seg_back(s, n, ro, b0);
}

/* The windscreen man home from his post at b0 (Back), and out again for the glass when the stop leaves him a later
   window (a long repair): once the wheel men who cross ahead of the car are out of its way (crew_far_clear), the car
   down from its jacks and the front corner man clear of its wheel, none of the front's damage crew at work there
   (their places and ways are at the nose), he comes out again (Out), cleans it (Go, then Fill: one pass of his loop at
   least) and is back home before the release (Unplug, Back: his post is on the car's way out). */
static int screen_later(const Inst *in, const Role *ro, Seg *s, int n, float b0) {
    const CrewView *v = &in->v;
    float R = v->release, sp = inst_pace(in), first, last, e, o, g, ge, c, u;
    const JobStop *j = &in->job;
    jacks_span(v, &first, &last);
    e = once_end(ro, S_BACK, b0, 1.0f);
    o = maxf(maxf(crew_far_clear(in), last < INF ? last : -INF), jobs_corner_clear(in, 0)) + 0.5f;
    o = maxf(o, e);
    g = once_end(ro, S_OUT, o, 1.0f);
    ge = once_end(ro, S_GO, g, sp);
    c = R - (clip_dur(ro, S_UNPLUG) + clip_dur(ro, S_BACK)) / sp - BODY_HOME_MARGIN_S;
    if (!(R < INF) || ((j->ends | j->dents) & 1) || !ro->nclip[S_OUT] || !ro->nclip[S_FILL] ||
        ge + clip_dur(ro, S_FILL) > c)
        return seg_back(s, n, ro, b0);
    n = seg_add(s, n, ro, S_BACK, b0, e, 1.0f);
    n = seg_add(s, n, ro, S_END, e, o, 1.0f);
    n = seg_add(s, n, ro, S_OUT, o, g, 1.0f);
    n = seg_add(s, n, ro, S_GO, g, ge, sp);
    n = seg_add(s, n, ro, S_FILL, ge, c, 1.0f);
    u = once_end(ro, S_UNPLUG, c, sp);
    n = seg_add(s, n, ro, S_UNPLUG, c, u, sp);
    return seg_back(s, n, ro, u);
}

/* The windscreen man: to the glass once the car is in (Go; not before the corner man of the front wheel on his side,
   the clips' car's left, is clear of it: his way down the car's side passes there), cleaning it while the fuel flows
   (Fill, one pass of his loop at least), away from it (Unplug: OffAt his tools off the glass) before the car goes up on
   its jacks, and back to his post (the end of his Unplug) before the release; home from there at once (the GT set's
   post is ahead of the car: on its way out). A stop without fuel leaves no time for the glass before the wheel men
   come, nor one too short for a pass of his loop before the car goes up (his way to the glass waits for the far side's
   men to cross ahead of the car first: a splash of fuel is over before he is there): home once the car stands, and
   out again if a long repair leaves him a later window (screen_later). */
static int screen_segments(const Inst *in, const Role *ro, Seg *s, int n, float out_end, float L) {
    const CrewView *v = &in->v;
    float T = v->t0, R = v->release, sp = inst_pace(in), first, last, g, ge, c1, off, u1, b0;
    jacks_span(v, &first, &last);
    b0 = maxf(maxf(R + 0.5f, out_end), L);
    g = maxf(maxf(T, out_end), jobs_corner_clear(in, 0));
    ge = once_end(ro, S_GO, g, sp);
    off = moment(ro, S_UNPLUG, ro->off_at) / sp;
    /* the last he may stay at the glass: off it before the car goes up, back at his post before the release, and at
       his post before the far side's wheel men leave the garage (they cross his way back ahead of the car's nose and
       come down its far side: never the two there at once) */
    c1 = minf(first - off, R - clip_dur(ro, S_UNPLUG) / sp - BODY_HOME_MARGIN_S);
    c1 = minf(c1, crew_crossers_out(in) - clip_dur(ro, S_UNPLUG) / sp);
    if (!ro->nclip[S_FILL] || !(v->fuel1 > v->fuel0 + 0.05f) || ge + clip_dur(ro, S_FILL) > c1) {
        g = maxf(T, out_end);
        /* (his way home clear of the far side's wheel men's way out: at his post till they are by, when the two would
           meet by the garage) */
        if (g + clip_dur(ro, S_BACK) > crew_crossers_out(in)) g = maxf(g, crew_crossers_by(in));
        n = seg_add(s, n, ro, S_READY, out_end, g, 1.0f);
        return screen_later(in, ro, s, n, g);
    }
    c1 = minf(maxf(ge + clip_dur(ro, S_FILL), v->fuel1), c1);
    u1 = once_end(ro, S_UNPLUG, c1, sp);
    n = seg_add(s, n, ro, S_READY, out_end, g, 1.0f);
    n = seg_add(s, n, ro, S_GO, g, ge, sp);
    n = seg_add(s, n, ro, S_FILL, ge, c1, 1.0f);
    n = seg_add(s, n, ro, S_UNPLUG, c1, u1, sp);
    if (u1 > R - BODY_HOME_MARGIN_S) {
        /* (a release too soon after the glass: at his post until the car has gone) */
        b0 = maxf(b0, u1);
        n = seg_add(s, n, ro, S_DONE, u1, b0, 1.0f);
        return seg_back(s, n, ro, b0);
    }
    return seg_back(s, n, ro, u1);
}

/* The seconds a corner man of set S takes on his way back to clear his wheel (crew.ini ClearAt in his Unplug; else all
   of it). */
static float corner_clear_s(const Set *S, const Role *ro) {
    float d = clip_dur_s(S, ro, S_UNPLUG);
    return ro->clear_at >= 0 && ro->clear_at < d ? ro->clear_at : d;
}

/* The seconds the gun man of set S's wheel w (either of his two) takes to come to his first wheel (his Close), 0
   without one. */
static float gun_close_s(const Set *S, int w) {
    int r;
    for (r = 0; r < S->nroles; r++) {
        const Role *ro = &S->role[r];
        if (ro->kind == K_GUN && (ro->wheel == w || ro->wheel2 == w)) return clip_dur_s(S, ro, S_CLOSE);
    }
    return 0.0f;
}

/* The corner man's times on a service: his Go from *g to *ge, at work on the arm to *w1, away from it by *u1. He leaves
   it in time for his wheel's gun man to come to it before the jacks lift the car (jobs_corner_clear). */
static void corner_times(const Inst *in, const Role *ro, float out_end, float *g, float *ge, float *w1, float *u1) {
    const CrewView *v = &in->v;
    float sp = inst_pace(in), first, last, u;
    jacks_span(v, &first, &last);
    *g = maxf(v->t0, out_end);
    *ge = once_end(ro, S_GO, *g, sp);
    u = (corner_clear_s(&g_set, ro) + gun_close_s(&g_set, ro->anchor)) / sp;
    *w1 = in->job.repair_t > 0 ? v->t0 + in->job.repair_t : v->release;
    *w1 = minf(*w1, minf(first, v->release) - u);
    *w1 = maxf(*w1, *ge + clip_dur(ro, S_FILL));
    *u1 = once_end(ro, S_UNPLUG, *w1, sp);
}

/* When the corner man of a front wheel (the set's wheel w) is clear of it this stop (ClearAt in his way back), -INF
   when he does not work: that wheel's gun man comes to it only then (crew_steps.c side_times), as real crews take
   turns. */
float jobs_corner_clear(const Inst *in, int w) {
    int r;
    for (r = 0; r < g_set.nroles; r++) {
        const Role *ro = &g_set.role[r];
        float g, ge, w1, u1;
        if (ro->kind != K_CORNER || ro->anchor != w || !jobs_role_on(in, ro)) continue;
        corner_times(in, ro, once_end(ro, S_OUT, in->t_call + STAGGER * (float)r, 1.0f), &g, &ge, &w1, &u1);
        return w1 + corner_clear_s(&g_set, ro) / inst_pace(in);
    }
    return -INF;
}

/* The corner man (the repair of the suspension): to his front wheel once the car is in (Go), at work on its arm (Fill)
   through the repair's time, before the tyres' men come (the jacks' first lift) and the release, away then (Unplug,
   ending at *u1). */
static int corner_work(const Inst *in, const Role *ro, Seg *s, int n, float out_end, float *u1) {
    float g, ge, w1, sp = inst_pace(in);
    corner_times(in, ro, out_end, &g, &ge, &w1, u1);
    n = seg_add(s, n, ro, S_READY, out_end, g, 1.0f);
    n = seg_add(s, n, ro, S_GO, g, ge, sp);
    n = seg_add(s, n, ro, S_FILL, ge, w1, 1.0f);
    return seg_add(s, n, ro, S_UNPLUG, w1, *u1, sp);
}

/* The corner man's stop: his work, then home once the car has left (or soon after his work on a long stop:
   HomeEarly, home_at), never before his side's wheel men are out at their places (his way home is theirs out:
   crew_side_out_by); at once when the nose's crew comes back for another piece (it is laid where he would wait),
   unless his way home crosses the stall ahead of the car (Ahead in his Back: the nose's crew's way). */
static int corner_segments(const Inst *in, const Role *ro, Seg *s, int n, float out_end, float L) {
    float u1, b0;
    n = corner_work(in, ro, s, n, out_end, &u1);
    if (ro->ahead[S_BACK][0] < 0 && jobs_rounds(in, 0) > 1 && u1 < in->v.release - BODY_HOME_MARGIN_S)
        b0 = u1;
    else
        b0 = home_at(in, ro, u1, L);
    b0 = maxf(b0, crew_side_out_by(in, ro->anchor));
    if (b0 > u1) n = seg_add(s, n, ro, S_DONE, u1, b0, 1.0f);
    return seg_back(s, n, ro, b0);
}

/* The damage crew of an end on a service, timed together, one round a piece (the author's rule of 9 December 2026:
   an end's pieces one after the other, each round whole; crew_job_rounds): its old piece's man (Job=Old) undoes its
   fasteners (Go), takes it off and carries it into the garage (Plug: ClearAt him and the piece clear of the car), comes
   back and waits (Fill), screws the new one (Unplug: ScrewedAt done); the new piece's two men (Job=New) lift it from
   where they laid it once the old one is clear (Go: LiftAt), carry it and fit it (FitAt), hold it (Fill) until it is
   screwed, step back (Unplug), and for the next round go home (Back) and come out again with its piece (Out); then
   each goes home at once (back: the last one in the garage; clear: all of them out of the car's way out, the front's
   once home, the rear's once stepped back behind the car). A round whose piece was knocked off has nothing to take off
   (removal 0): its old piece's man waits by the car's end while the new one's men fit it, then fastens it. The first
   round's men from their out of the garage (call + STAGGER x his role + his Out), the next's from the last's; every
   gesture at rate, at least
   min_rate, faster (at most BODY_RATE_MAX) to be screwed within the game's repair time and the old piece's man done
   at the car before the release (body_late). Behind the car (the rear's crew: jw, the air-jack man's walks) and ahead
   of it (the front's: the walks of the men who cross the stall there, front_walks), each walk of theirs there waits
   for the others' to be over (clear_of_walks): the old piece's man's to the car (his Go, his Unplug) and away from it
   (his wait at it held: leave), the new piece's men's with it (their Go) and home (back_go: the lead's, the mate's),
   each around the walks that cross his own (walks_crossed).
   0 when the set has no such men. */
typedef struct BodyTimes {
    int old, lead, mate, removal;
    float rate;
    float go, take, take_end, screw, screwed, leave, screw_end;
    float out_go, fit_go, fit, fit_end, u_new, back_go[2], back, clear;
} BodyTimes;

/* A man's step sg on the clock while he is on the nose's crew's way (Role.ahead: from and to in the step's own
   seconds) into fw. */
static void ahead_add(Walks *fw, const Role *ro, const Seg *sg) {
    const float *h = ro->ahead[sg->step];
    float a, b;
    if (h[0] < 0 || fw->n >= WALKS_MAX || !(sg->rate > 0)) return;
    a = sg->a + maxf(h[0] - sg->off, 0.0f) / sg->rate;
    b = h[1] < 0 ? sg->b : minf(sg->b, sg->a + (h[1] - sg->off) / sg->rate);
    if (!(b > a)) return;
    fw->w[fw->n][0] = a;
    fw->w[fw->n][1] = b;
    fw->n++;
}

/* The clocks the men who cross the stall ahead of the car this stop (the far side's wheel men, the windscreen man, the
   far corner man: Role.ahead) are on the nose's crew's way there; the corner men's from their work alone (their way
   home waits for the car's departure when it crosses it: corner_segments). */
static void front_walks(const Inst *in, Walks *fw) {
    Seg s[SEGS];
    int r, k, n;
    fw->n = 0;
    for (r = 0; r < g_set.nroles; r++) {
        const Role *ro = &g_set.role[r];
        float u1;
        if (!ro->has_ahead || ro->kind == K_BODY) continue;
        if (ro->kind == K_CORNER) {
            if (!jobs_role_on(in, ro)) continue;
            n = corner_work(in, ro, s, 0, once_end(ro, S_OUT, in->t_call + STAGGER * (float)r, 1.0f), &u1);
        } else {
            n = segments(in, ro, r, s);
        }
        for (k = 0; k < n; k++) ahead_add(fw, ro, &s[k]);
    }
}

/* The others' walks a damage crew's man's walks wait for (their bits in Walks): the rear's those of the air-jack man
   that cross his (JackCross), the front's all of the men's who cross the stall ahead of the car (front_walks). */
static int walks_crossed(const Role *ro) {
    return ro->piece_end ? ro->jack_cross : ~0;
}

/* The old piece's man's Unplug of a round from bt->screw at bt->rate: when he walks away from the car's end (*leave:
   LeaveAt, later when a walk of the air-jack man's crosses his, his wait there held till then) and the step's end. */
static float old_leave(const Set *S, const Role *o, const BodyTimes *bt, const Walks *jw, float *leave) {
    float d = clip_dur_s(S, o, S_UNPLUG), w = moment_s(S, o, S_UNPLUG, o->wait_at);
    float l = moment_s(S, o, S_UNPLUG, o->leave_at);
    *leave = bt->screw + l / bt->rate;
    if (o->wait_at >= 0 && l > w) *leave = clear_of_walks(jw, *leave, (d - l) / bt->rate, walks_crossed(o));
    return *leave + (d - l) / bt->rate;
}

/* When a round's new piece's man ro goes home (its old piece's man screwed it): once he has stepped back, the old
   piece's man (when out of the garage) back where he waits when their ways cross (AfterOld), and his walk clear of the
   air-jack man's that cross it. */
static float new_home_at(const Set *S, const BodyTimes *bt, const Role *ro, const Walks *jw) {
    float t = bt->u_new + clip_dur_s(S, ro, S_UNPLUG) / bt->rate;
    if (ro->after_old) t = maxf(t, bt->screw_end);
    return clear_of_walks(jw, t, clip_dur_s(S, ro, S_BACK), walks_crossed(ro));
}

/* When a round's new piece's men are both home (from back_go). */
static float new_home_end(const Set *S, const BodyTimes *bt) {
    const Role *a = &S->role[bt->lead], *b = bt->mate >= 0 ? &S->role[bt->mate] : a;
    return maxf(bt->back_go[0] + clip_dur_s(S, a, S_BACK), bt->back_go[1] + clip_dur_s(S, b, S_BACK));
}

/* One round's times from when its old piece's man is ready at the car (old_ready) and its new piece's men with their
   piece (new_ready); his walks clear of the others' that cross them (jw). */
static void body_at(const Set *S, BodyTimes *bt, float old_ready, float new_ready, float T, float r,
                    const Walks *jw) {
    const Role *o = &S->role[bt->old], *a = &S->role[bt->lead], *b = bt->mate >= 0 ? &S->role[bt->mate] : a;
    float clear, lift, d_take = clip_dur_s(S, o, S_PLUG), d_fit = clip_dur_s(S, a, S_GO);
    float fit_at = moment_s(S, a, S_GO, a->fit_at);
    clear = o->clear_at >= 0 && o->clear_at < d_take ? o->clear_at : d_take;
    lift = a->lift_at >= 0 && a->lift_at < d_fit ? a->lift_at : 0.0f;
    bt->rate = r;
    if (bt->removal) {
        bt->go = clear_of_walks(jw, maxf(T, old_ready), moment_s(S, o, S_GO, o->reach_at) / r, walks_crossed(o));
        /* (his way into the garage with it clear of the others' that cross it: its fasteners undone, he waits at the
           car's end while they go by, a far wheel man home round the nose) */
        bt->take = clear_of_walks(jw, bt->go + clip_dur_s(S, o, S_GO) / r, moment_s(S, o, S_PLUG, o->laid_at) / r,
                                  walks_crossed(o));
        bt->take_end = bt->take + d_take / r;
        bt->fit_go = maxf(new_ready, maxf(T, bt->take + (clear - lift) / r));
    } else {
        bt->go = bt->take = bt->take_end = maxf(T, old_ready);
        bt->fit_go = maxf(new_ready, T);
    }
    bt->fit_go = clear_of_walks(jw, bt->fit_go, fit_at / r, walks_crossed(a) | walks_crossed(b));
    bt->fit = bt->fit_go + fit_at / r;
    bt->fit_end = bt->fit_go + d_fit / r;
    bt->screw = clear_of_walks(jw, maxf(bt->fit, bt->take_end), moment_s(S, o, S_UNPLUG, o->reach_at) / r,
                              walks_crossed(o));
    bt->screwed = bt->screw + (o->screwed_at >= 0 ? o->screwed_at : clip_dur_s(S, o, S_UNPLUG)) / r;
    bt->screw_end = old_leave(S, o, bt, jw, &bt->leave);
    /* home: the new piece's men once stepped back, the old one's once he has screwed it (the car's way out clear) */
    bt->u_new = maxf(bt->screwed, bt->fit_end);
    bt->back_go[0] = new_home_at(S, bt, a, jw);
    bt->back_go[1] = new_home_at(S, bt, b, jw);
    bt->back = new_home_end(S, bt);
    if (bt->removal) bt->back = maxf(bt->back, bt->screw_end + clip_dur_s(S, o, S_BACK));
    bt->clear = a->piece_end == 0 ? bt->back
                                  : maxf(bt->u_new + clip_dur_s(S, a, S_UNPLUG) / r,
                                         bt->removal ? bt->screw_end : -INF);
}

/* When a man is out of the garage from start (his Out played from there). */
static float out_from(const Set *S, int r, float start) {
    return start + clip_dur_s(S, &S->role[r], S_OUT);
}

/* When a new piece's man who went home at back_go is past his old piece's man's way to the car (ClearAt in his Back;
   none: at once). */
static float body_past(const Set *S, const Role *ro, float back_go) {
    float d = clip_dur_s(S, ro, S_BACK);
    return back_go + (ro->clear_at >= 0 && ro->clear_at < d ? ro->clear_at : 0.0f);
}

/* An end's n rounds at rate r: the first from the car's stop (its old piece's man out of the garage with the new
   piece's men once the car stands, never before the call: he takes the old one off when it hangs, and fastens the new
   one; jobs_body_segments: each out at his turn), each next one from the last: its old piece's man once he has screwed
   the last piece and the new piece's men are past his way to the car on their way home (body_past: he waits for them,
   as a crew does), its new piece's men once both are back home from it (their Unplug, then Back from back_go) and out
   again with the next one (out_go, their Out). */
static void body_rounds(const Set *S, BodyTimes *bt, int n, float call, float T, float r, const Walks *jw) {
    int i;
    for (i = 0; i < n; i++) {
        BodyTimes *b = &bt[i];
        int mate = b->mate >= 0 ? b->mate : b->lead;
        float old_ready, new_ready;
        if (i == 0) {
            b->out_go = -INF;
            old_ready = out_from(S, b->old, maxf(call + STAGGER * (float)b->old, T));
            new_ready = maxf(out_from(S, b->lead, maxf(call + STAGGER * (float)b->lead, T)),
                             out_from(S, mate, maxf(call + STAGGER * (float)mate, T)));
        } else {
            const BodyTimes *p = &bt[i - 1];
            const Role *a = &S->role[b->lead], *m = &S->role[mate];
            b->out_go = new_home_end(S, p);
            old_ready = maxf(body_past(S, a, p->back_go[0]), body_past(S, m, p->back_go[1]));
            old_ready = maxf(p->screw_end, old_ready);
            new_ready = maxf(out_from(S, b->lead, b->out_go), out_from(S, mate, b->out_go));
        }
        body_at(S, b, old_ready, new_ready, T, r, jw);
    }
}

/* How much faster than its rate an end's last round b has to go for its new piece to be screwed by limit and its old
   piece's man to be done at the car (his Unplug) by home: 1 when it is in time (or a bound is too close to the car's
   stop T to say). */
static float body_late(const BodyTimes *b, float T, float limit, float home) {
    float k = 1.0f;
    if (limit > T + 1.0f && b->screwed > limit) k = maxf(k, (b->screwed - T) / (limit - T));
    if (home > T + 1.0f && b->screw_end > home) k = maxf(k, (b->screw_end - T) / (home - T));
    return k;
}

/* An end's rounds (removal: bit t, round t has a piece to take off), timed to be screwed by limit and its old piece's
   man done at the car by home: as many as end within them, the last of them taking the rest of the pieces in one trip
   (the stop's time stays the game's: the author's rule of 9 December 2026); their number (0: no such men). */
static int body_times(const Set *S, int end, unsigned removal, int rounds, float call, float T, const float bound[2],
                      float min_rate, const Walks *jw, BodyTimes *bt) {
    int r, t, c, old = -1, lead = -1, mate = -1;
    for (r = 0; r < S->nroles; r++) {
        const Role *ro = &S->role[r];
        if (ro->kind != K_BODY || ro->piece_end != end) continue;
        if (!ro->job) old = r;
        else if (ro->lead) lead = r;
        else mate = r;
    }
    if (old < 0 || lead < 0) return 0;
    rounds = rounds < 1 ? 1 : rounds > CREW_BODY_ROUNDS ? CREW_BODY_ROUNDS : rounds;
    if (min_rate < 1.0f) min_rate = 1.0f;
    for (c = rounds; c >= 1; c--) {
        for (t = 0; t < c; t++) {
            bt[t].old = old;
            bt[t].lead = lead;
            bt[t].mate = mate;
            bt[t].removal = t < c - 1 ? (removal >> t) & 1u : (removal >> t) != 0;
        }
        float rate = min_rate, k;
        int pass;
        body_rounds(S, bt, c, call, T, rate, jw);
        /* (faster until in time: what does not go at the gestures' rate, the walks home, needs a pass or two more) */
        for (pass = 0; pass < BODY_RATE_PASSES; pass++) {
            k = body_late(&bt[c - 1], T, bound[0], bound[1]);
            if (k <= 1.0f || rate >= BODY_RATE_MAX) break;
            rate = minf(rate * k, BODY_RATE_MAX);
            body_rounds(S, bt, c, call, T, rate, jw);
        }
        if (c == 1 || body_late(&bt[c - 1], T, bound[0], bound[1]) <= 1.0f) return c;
    }
    return 1;
}

/* Both ends' damage crews of a stop (ends: bit 0 the front, 1 the rear; removal[e] and rounds[e]: end e's, as
   body_times reads them): each end's crew from the call, the front's and the rear's at the same time (the author's
   rule of 9 December 2026: a repair at the front and one at the rear go together), each done within bound (body_times:
   the game's repair time, then the release less the men's margin; INF: no bound); end e's around the others' walks
   on its ways (w[e]: the front's front_walks, the rear's jack_walks; NULL: none known). n[e]: end e's rounds timed (0
   none). */
static void body_stop(const Set *S, int ends, const unsigned removal[2], const int rounds[2], float call, float T,
                      const float bound[2], float p, const Walks *const w[2], BodyTimes bt[2][CREW_BODY_ROUNDS],
                      int n[2]) {
    int e;
    for (e = 0; e < 2; e++) {
        n[e] = ((ends >> e) & 1) ? body_times(S, e, removal[e], rounds[e], call, T, bound, p, w[e], bt[e]) : 0;
    }
}

/* An instance's damage crews, timed on its service (its repair's time from the start, else the release): each round's
   piece to take off when it hangs on the car. */
static void body_plan(const Inst *in, BodyTimes bt[2][CREW_BODY_ROUNDS], int n[2]) {
    const CrewView *v = &in->v;
    const JobStop *j = &in->job;
    float bound[2] = {j->repair_t > 0 ? v->t0 + j->repair_t : v->release - 0.5f, v->release - BODY_HOME_MARGIN_S};
    unsigned removal[2] = {0, 0};
    int e, t;
    for (e = 0; e < 2; e++) {
        for (t = 0; t < j->rounds[e] && t < CREW_BODY_ROUNDS; t++) {
            if (j->round_bits[e][t] & j->semi) removal[e] |= 1u << t;
        }
    }
    Walks fw, jw;
    const Walks *w[2] = {&fw, &jw};
    front_walks(in, &fw);
    jack_walks(in, &jw);
    body_stop(&g_set, j->ends, removal, j->rounds, in->t_call, v->t0, bound, inst_pace(in), w, bt, n);
}

int jobs_rounds(const Inst *in, int end) {
    BodyTimes bt[2][CREW_BODY_ROUNDS];
    int n[2];
    if (!in->v.started) return 0;
    body_plan(in, bt, n);
    return n[end & 1];
}

/* The old piece's man's steps of a round from u1 (his last step's end): waiting at the car, then his piece undone,
   taken off and into the garage, the new one screwed. Returns the steps; *u1 their end. */
/* seg_add with the step's clip played from its own time off at a (Seg.off). */
static int seg_from(Seg *s, int n, const Role *ro, int step, float a, float b, float rate, float off) {
    int m = seg_add(s, n, ro, step, a, b, rate);
    if (m > n) s[n].off = off;
    return m;
}

/* The old piece's man's Unplug of a round (bt): the new piece screwed and him up from his work, his wait at the car's
   end (from WaitAt) held till bt->leave, played slower over it, then his walk away from LeaveAt. */
static int old_unplug(const Role *ro, Seg *s, int n, const BodyTimes *bt) {
    float w = moment(ro, S_UNPLUG, ro->wait_at), l = moment(ro, S_UNPLUG, ro->leave_at);
    float tw = bt->screw + w / bt->rate, tl = bt->leave, held = tl - (bt->screw + l / bt->rate);
    if (ro->wait_at < 0 || !(l > w) || !(held > 1e-3f))
        return seg_add(s, n, ro, S_UNPLUG, bt->screw, bt->screw_end, bt->rate);
    n = seg_add(s, n, ro, S_UNPLUG, bt->screw, tw, bt->rate);
    n = seg_from(s, n, ro, S_UNPLUG, tw, tl, (l - w) / (tl - tw), w);
    return seg_from(s, n, ro, S_UNPLUG, tl, bt->screw_end, bt->rate, l);
}

static int body_old_round(const Role *ro, Seg *s, int n, const BodyTimes *bt, int first, float *u1) {
    n = seg_add(s, n, ro, first ? S_READY : S_FILL, *u1, bt->go, 1.0f);
    n = seg_add(s, n, ro, S_GO, bt->go, bt->take, bt->rate);
    n = seg_add(s, n, ro, S_PLUG, bt->take, bt->take_end, bt->rate);
    n = seg_add(s, n, ro, S_FILL, bt->take_end, bt->screw, 1.0f);
    n = old_unplug(ro, s, n, bt);
    *u1 = bt->screw_end;
    return n;
}

/* A new piece's man's steps of a round from u1: for a round after the first (the last one: prev), home from the last
   one once it lets him (prev->back_go, his: his Done till then) and waiting in the garage for his mate, out with this
   round's piece; then the piece lifted, carried and fitted, held until it is screwed, a step back. */
static int body_new_round(const Role *ro, Seg *s, int n, const BodyTimes *bt, const BodyTimes *prev, float *u1) {
    float e;
    if (prev) {
        float go = prev->back_go[ro->lead ? 0 : 1];
        n = seg_add(s, n, ro, S_DONE, *u1, go, 1.0f);
        *u1 = maxf(*u1, go);
        e = once_end(ro, S_BACK, *u1, 1.0f);
        n = seg_add(s, n, ro, S_BACK, *u1, e, 1.0f);
        n = seg_add(s, n, ro, S_GARAGE, e, bt->out_go, 1.0f);
        *u1 = once_end(ro, S_OUT, bt->out_go, 1.0f);
        n = seg_add(s, n, ro, S_OUT, bt->out_go, *u1, 1.0f);
    }
    n = seg_add(s, n, ro, S_READY, *u1, bt->fit_go, 1.0f);
    n = seg_add(s, n, ro, S_GO, bt->fit_go, bt->fit_end, bt->rate);
    n = seg_add(s, n, ro, S_FILL, bt->fit_end, bt->screwed, 1.0f);
    *u1 = once_end(ro, S_UNPLUG, bt->u_new, bt->rate);
    return seg_add(s, n, ro, S_UNPLUG, bt->u_new, *u1, bt->rate);
}

/* A damage crew's man's work on the car from a, up by b at the latest: down at it once (MendIn), his gestures there in
   his own order (Mend, Seg.order: crew_steps.c mend_next; each starts and ends where he works, whole, never cut), as
   many as fit with his way up after them (MendUp), up once; *end when he is up (a when not one gesture fits). The
   author (11 December 2026): before, a round of it stood up and went down again, the same gesture over and over. */
static int mend_add(const Inst *in, Seg *s, int n, const Role *ro, float a, float b, float *end) {
    float din = once_end(ro, S_MEND_IN, 0.0f, 1.0f), dup = once_end(ro, S_MEND_UP, 0.0f, 1.0f), t = a + din;
    unsigned order = mend_order(in, ro);
    int k = 0, c = 0, n0;
    *end = a;
    if (!ro->nclip[S_MEND]) return n;
    for (;;) {
        float d;
        c = mend_next(order, k, c, ro->nclip[S_MEND]);
        d = g_set.clips[ro->clip[S_MEND][c]].dur;
        if (!(d > 0) || t + d + dup > b) break;
        t += d;
        k++;
    }
    if (!k) return n;
    n = seg_add(s, n, ro, S_MEND_IN, a, a + din, 1.0f);
    n0 = n;
    n = seg_add(s, n, ro, S_MEND, a + din, t, 1.0f);
    if (n > n0) s[n0].order = order;
    n = seg_add(s, n, ro, S_MEND_UP, t, t + dup, 1.0f);
    *end = t + dup;
    return n;
}

/* A new piece's man's work on it once his last round has fitted it, through the rest of a long repair (Mend from u1):
   until he must walk home to be there by the release less the men's margin (the nose's men: off the car's way out),
   the rear's until that margin (they go home once the car has left: body_segments). The rest, standing back from the
   piece looking at it (Done). His new u1 and *home (when he walks home, the rear's after the release). */
static int body_mend(const Inst *in, const Role *ro, Seg *s, int n, float *u1, float *home) {
    float R = in->v.release, b, m1;
    if (!ro->job || !ro->nclip[S_MEND]) return n;
    b = R - BODY_HOME_MARGIN_S - (ro->piece_end ? 0.0f : clip_dur(ro, S_BACK));
    if (!(b > maxf(*u1, *home))) return n;
    n = mend_add(in, s, n, ro, *u1, b, &m1);
    if (m1 > *u1) {
        n = seg_add(s, n, ro, S_DONE, m1, b, 1.0f);
        *u1 = maxf(m1, b);
        *home = ro->piece_end ? R : *u1;
    }
    return n;
}

/* An old piece's man's steps on a repair of his end's dents alone (JobStop.dents): out to the car's end as the service
   starts (DentsGo: nothing to undo, no tool drawn for it; his walk clear of the others' that cross it, as a round's:
   the men crossing ahead of the car for the front's, the air-jack man's for the rear's), his work there (Mend) until
   he must walk home (Home) to be there by the release less the men's margin, then gone in the garage. His walk's
   start, his way out over by out_end. Before (the coordinator's review of 12 December 2026): he played his Go there,
   the drill drawn and his piece's fasteners undone in the air where the clips' rear wing is, a Group C car's open tail
   having none, then put back unused. */
static float dents_go(const Inst *in, const Role *ro, float out_end) {
    Walks w;
    if (ro->piece_end) jack_walks(in, &w);
    else front_walks(in, &w);
    return clear_of_walks(&w, maxf(out_end, in->v.t0), clip_dur(ro, dents_go_step(ro)), walks_crossed(ro));
}

static int body_dents(const Inst *in, const Role *ro, Seg *s, int n, float out_end) {
    int go_step = dents_go_step(ro);
    float R = in->v.release, go = dents_go(in, ro, out_end), g1 = once_end(ro, go_step, go, 1.0f), m1;
    float b = R - BODY_HOME_MARGIN_S - clip_dur(ro, S_HOME), up = once_end(ro, S_MEND_UP, g1, 1.0f);
    n = seg_add(s, n, ro, S_READY, out_end, go, 1.0f);
    if (!(b > up)) return seg_back(s, n, ro, maxf(R + 0.5f, go));
    n = seg_add(s, n, ro, go_step, go, g1, 1.0f);
    n = mend_add(in, s, n, ro, g1, b, &m1);
    if (!(m1 > g1)) {
        /* (no gesture fits: up from where he came to, then home) */
        n = seg_add(s, n, ro, S_MEND_UP, g1, up, 1.0f);
        m1 = up;
    }
    n = seg_add(s, n, ro, S_HOME, m1, once_end(ro, S_HOME, m1, 1.0f), 1.0f);
    return seg_add(s, n, ro, S_END, once_end(ro, S_HOME, m1, 1.0f), INF, 1.0f);
}

static int body_segments(const Inst *in, const Role *ro, Seg *s, int n, float out_end, float L) {
    const CrewView *v = &in->v;
    float R = v->release, u1 = out_end;
    BodyTimes all[2][CREW_BODY_ROUNDS];
    int rounds[2], t, e = ro->piece_end;
    body_plan(in, all, rounds);
    if (!rounds[e] && !ro->job && ((in->job.dents >> e) & 1)) return body_dents(in, ro, s, n, out_end);
    if (!rounds[e]) {
        float b0 = maxf(maxf(R + 0.5f, out_end), L);
        n = seg_add(s, n, ro, S_READY, out_end, b0, 1.0f);
        return seg_back(s, n, ro, b0);
    }
    for (t = 0; t < rounds[e]; t++) {
        int n0 = n, i;
        if (!ro->job) n = body_old_round(ro, s, n, &all[e][t], t == 0, &u1);
        else n = body_new_round(ro, s, n, &all[e][t], t ? &all[e][t - 1] : NULL, &u1);
        for (i = n0; i < n; i++) s[i].round = t;
    }
    /* home while the car stands (a new piece's man once his last round lets him: back_go, and once his work on the
       fitted piece fills the game's repair time: body_mend); his job ending after the release: once the car has left
       the stall (never across its way), the rear's clear of the air-jack man's way home */
    {
        int n0 = n, i;
        float home = ro->job ? maxf(u1, all[e][rounds[e] - 1].back_go[ro->lead ? 0 : 1]) : u1;
        n = body_mend(in, ro, s, n, &u1, &home);
        if (home > R - BODY_HOME_MARGIN_S) {
            Walks jw;
            float b0 = maxf(maxf(R + 0.5f, u1), L);
            jack_walks(in, &jw);
            b0 = maxf(b0, home);
            if (e == 1 && ro->job) b0 = clear_of_walks(&jw, b0, clip_dur_s(&g_set, ro, S_BACK), ro->jack_cross);
            n = seg_add(s, n, ro, S_DONE, u1, b0, 1.0f);
            n = seg_back(s, n, ro, b0);
        } else {
            n = seg_add(s, n, ro, S_DONE, u1, home, 1.0f);
            n = seg_back(s, n, ro, home);
        }
        for (i = n0; i < n; i++) s[i].round = rounds[e] - 1;
    }
    return n;
}

/* When a damage crew's man first walks to the car's end this stop (his first round's Go, the old piece's man's wait
   for it as the new one comes when there is none to take off, or his Go to its dents: body_dents), his way out over
   by out_end at the earliest; INF none. */
static float body_first_walk(const Inst *in, const Role *ro, float out_end) {
    BodyTimes all[2][CREW_BODY_ROUNDS];
    int rounds[2], e = ro->piece_end;
    body_plan(in, all, rounds);
    if (rounds[e]) return ro->job ? all[e][0].fit_go : all[e][0].go;
    if (dents_alone(in, ro)) return dents_go(in, ro, out_end);
    return INF;
}

int jobs_body_segments(const Inst *in, const Role *ro, int role, Seg *s, float L) {
    float out0 = maxf(in->t_call + STAGGER * (float)role, in->v.t0), need, out_end;
    int n;
    if (!in->v.started) return seg_add(s, 0, ro, S_GARAGE, in->t_call - 1.0f, INF, 1.0f);
    need = body_first_walk(in, ro, once_end(ro, S_OUT, out0, 1.0f));
    if (!(need < INF)) return seg_add(s, 0, ro, S_GARAGE, in->t_call - 1.0f, INF, 1.0f);
    out0 = maxf(out0, need - clip_dur(ro, S_OUT));
    out_end = once_end(ro, S_OUT, out0, 1.0f);
    n = seg_add(s, 0, ro, S_GARAGE, in->t_call - 1.0f, out0, 1.0f);
    n = seg_add(s, n, ro, S_OUT, out0, out_end, 1.0f);
    return body_segments(in, ro, s, n, out_end, L);
}

/* A GT man's steps once the service has started (crew_steps.c segments_plan: his Garage and Out before; a damage
   crew's man's: jobs_body_segments). */
int jobs_segments(const Inst *in, const Role *ro, Seg *s, int n, float out_end, float L) {
    if (ro->kind == K_JACK) return jack_segments(in, ro, s, n, out_end, L);
    if (ro->kind == K_SCREEN) return screen_segments(in, ro, s, n, out_end, L);
    return corner_segments(in, ro, s, n, out_end, L);
}

/* ~Pit Crew Sets The Minimum Stop (crew_steps.c crew_min_stop): the air-jack man's lance in at the earliest (his walk
   to the car's back from the service's start or his arrival, at the set's pace) and, when the repair mends the
   suspension, each corner man's work done (one round of it) and his wheel's gun man come to it once he is clear of
   it (the two never in one place); -INF without them. Only set S's roles in roles (bit per role: a set's lent men). */
float jobs_lift_ready(const Set *S, unsigned roles, const CrewStop *s, int mode, float p) {
    float ready = -INF;
    int r, w, tyres = 0;
    for (w = 0; w < 4; w++) tyres |= s->down[w] > s->up[w];
    for (r = 0; r < S->nroles && tyres; r++) {
        const Role *ro = &S->role[r];
        float call = s->call >= 0 ? s->call : s->t0 - 100.0f, out_end, at, d;
        if (!((roles >> r) & 1u) || !role_in_stop(ro, s->stopgo, mode)) continue;
        out_end = call + STAGGER * (float)r + clip_dur_s(S, ro, S_OUT);
        if (ro->kind == K_CORNER && s->susp_job) {
            /* (his work, one round of it at least, then away and clear of his wheel before its gun man comes to it) */
            ready = maxf(ready, maxf(s->t0, out_end) + (clip_dur_s(S, ro, S_GO) + clip_dur_s(S, ro, S_FILL) +
                                                        corner_clear_s(S, ro) + gun_close_s(S, ro->anchor)) / p);
            continue;
        }
        if (ro->kind != K_JACK || !ro->nclip[S_PLUG]) continue;
        d = clip_dur_s(S, ro, S_PLUG);
        at = ro->plug_at >= 0 && ro->plug_at < d ? ro->plug_at : d;
        ready = maxf(ready, maxf(s->t0, out_end) + (clip_dur_s(S, ro, S_GO) + at) / p);
    }
    return ready;
}

/* The same: the damage crews done (each new piece screwed, their men out of the car's way out: body_at) by then;
   -INF without. */
float jobs_repair_need(const Set *S, const CrewStop *s, int mode, float p) {
    float need = -INF, call = s->call >= 0 ? s->call : s->t0 - 100.0f;
    /* (the release is what this sets: no bound of its own) */
    float bound[2] = {s->repair_t > 0 ? s->t0 + s->repair_t : s->release - 0.5f, INF};
    BodyTimes bt[2][CREW_BODY_ROUNDS];
    const Walks *none[2] = {NULL, NULL};
    unsigned removal[2];
    int e, rounds[2], n[2];
    for (e = 0; e < 2; e++) {
        /* (each round with a piece to take off when one hangs at that end: the longest) */
        removal[e] = ((s->repair_ends >> (2 + e)) & 1) ? ~0u : 0u;
        rounds[e] = (s->repair_ends >> (4 + 4 * e)) & 15;
    }
    body_stop(S, s->repair_ends & 3, removal, rounds, call, s->t0, bound, p, none, bt, n);
    for (e = 0; e < 2; e++) {
        if (!n[e] || !role_in_stop(&S->role[bt[e][0].lead], s->stopgo, mode)) continue;
        need = maxf(need, bt[e][n[e] - 1].clear);
    }
    return need;
}

/* ---- the windscreen man's hands on the real glass ---- */

/* The turn of angle about a unit axis (3 x 3, columns). */
static void turn_about(float m[9], const float ax[3], float angle) {
    float c = cosf(angle), s = sinf(angle), t = 1.0f - c;
    m[0] = t * ax[0] * ax[0] + c;
    m[1] = t * ax[0] * ax[1] + s * ax[2];
    m[2] = t * ax[0] * ax[2] - s * ax[1];
    m[3] = t * ax[0] * ax[1] - s * ax[2];
    m[4] = t * ax[1] * ax[1] + c;
    m[5] = t * ax[1] * ax[2] + s * ax[0];
    m[6] = t * ax[0] * ax[2] + s * ax[1];
    m[7] = t * ax[1] * ax[2] - s * ax[0];
    m[8] = t * ax[2] * ax[2] + c;
}

/* A node's frame (g_world, column-major) turned by m about the point o. */
static void frame_turn(float *F, const float m[9], const float o[3]) {
    float c[3], p[3];
    int j;
    for (j = 0; j < 3; j++) {
        v3_rotate(c, m, F + 4 * j);
        memcpy(F + 4 * j, c, sizeof(c));
    }
    v3_sub(p, F + 12, o);
    v3_rotate(c, m, p);
    v3_add(F + 12, o, c);
}

/* Whether node n is under node top (not top itself). */
int node_under(int n, int top) {
    for (n = g_set.node[n].parent; n >= 0; n = g_set.node[n].parent) {
        if (n == top) return 1;
    }
    return 0;
}

/* The turn (column-major) taking the square frame built on the unit directions a and n (n square to a) onto the one
   built on b and m: a onto b, n onto m. */
static void frame_onto(float out[9], const float a[3], const float n[3], const float b[3], const float m[3]) {
    float c0[3], c1[3];
    int i, j;
    v3_cross(c0, a, n);
    v3_cross(c1, b, m);
    for (j = 0; j < 3; j++) {
        for (i = 0; i < 3; i++) out[3 * j + i] = b[i] * a[j] + m[i] * n[j] + c1[i] * c0[j];
    }
}

/* How far a two-bone limb (bones a and b long) reaches with its middle joint bent by bend (radians, 0 straight). */
static float limb_span(float a, float b, float bend) {
    return sqrtf(maxf(a * a + b * b + 2.0f * a * b * cosf(bend), 0.0f));
}

/* Every node under top (not top itself) placed again on its parent's frame from its own pose (g_local). */
void under_place(int top) {
    int i;
    for (i = 0; i < g_set.nodes; i++) {
        int nd = g_set.order[i];
        float L[16];
        if (nd < 0 || !node_under(nd, top)) continue;
        m_trs(L, g_local + nd * 10, g_local + nd * 10 + 3, g_local + nd * 10 + 7);
        m_mul(g_world + nd * 16, g_world + g_set.node[nd].parent * 16, L);
    }
}

/* A limb's three frames (U its top bone, F its middle, H its end: upper arm, forearm, hand; or thigh, shin, foot; the
   man's data frame, column-major) moved by a two-bone reach so that its end moves by delta, the end's own turn kept:
   its middle joint (elbow, knee) on the side its clip bends it, or towards pole (out and down for an elbow, forward
   for a knee) when the clip holds it about straight; its bend a hinge's only (the top bone turned with its hinge, the
   lower one about that hinge: no twist at the joint) and within REACH_BEND_MIN to bend_max (the joint's range: the
   manual, "The GT set's windscreen, air jack and damage crews", the men's anatomy); a target out of that reach stops
   the end short on the line to it (the callers bend his trunk first: reach_lean). Returns 0 when it cannot move. */
static int limb_solve(float *U, float *F, float *H, const float delta[3], const float pole[3], float bend_max) {
    float S[3], x0[3], f0[3], u[3], side[3], n0[3], n1[3], x1[3], f1[3], e1[3], w1[3], m[9], hrot[12], a, b, d, ca;
    int i;
    v3_copy(S, U + 12);
    v3_sub(x0, F + 12, S);
    v3_sub(f0, H + 12, F + 12);
    v3_add(u, H + 12, delta);
    v3_sub(u, u, S);
    a = v3_unit(x0, 1e-9f);
    b = v3_len(f0);
    d = v3_unit(u, 1e-9f);
    if (a < 1e-4f || b < 1e-4f || d < 1e-4f) return 0;
    d = clampf(d, limb_span(a, b, bend_max), limb_span(a, b, REACH_BEND_MIN));
    /* the joint's side and its hinge now: the clip's bend, or pole's for a limb about straight */
    v3_cross(n0, x0, f0);
    if (v3_len(n0) > sinf(REACH_STRAIGHT) * b) {
        v3_copy(side, x0);
    } else {
        v3_copy(side, pole);
        v3_mad(n0, side, x0, -v3_dot(side, x0));
        v3_cross(n0, x0, n0);
    }
    if (!v3_made_unit(n0, 1e-9f)) return 0;
    v3_mad(side, side, u, -v3_dot(side, u));
    if (!v3_made_unit(side, 1e-9f)) return 0;
    /* the joint's new place (its bones' lengths kept) and the end's */
    ca = clampf((a * a + d * d - b * b) / (2.0f * a * d), -1.0f, 1.0f);
    v3_scale(x1, u, ca);
    v3_mad(x1, x1, side, sqrtf(1.0f - ca * ca));
    v3_mad(e1, S, x1, a);
    v3_mad(w1, S, u, d);
    v3_sub(f1, w1, e1);
    v3_cross(n1, x1, f1);
    if (!v3_made_unit(n1, 1e-9f)) return 0;
    for (i = 0; i < 3; i++) memcpy(hrot + 4 * i, H + 4 * i, 3 * sizeof(float));
    /* the top bone onto the joint's new place, its hinge onto the new one; the lower bone about that hinge */
    frame_onto(m, x0, n0, x1, n1);
    frame_turn(U, m, S);
    frame_turn(F, m, S);
    frame_turn(H, m, S);
    {
        float p[3], c[3];
        v3_sub(p, H + 12, F + 12);
        v3_cross(c, p, f1);
        turn_about(m, n1, atan2f(v3_dot(c, n1), v3_dot(p, f1)));
        frame_turn(F, m, F + 12);
        frame_turn(H, m, F + 12);
    }
    for (i = 0; i < 3; i++) memcpy(H + 4 * i, hrot + 4 * i, 3 * sizeof(float));
    v3_copy(H + 12, w1);
    return 1;
}

/* The same reach on a limb's nodes in g_world, then every node under them (and the limb's top's others) placed again
   on their new frames. */
void limb_reach(const int limb[3], const float delta[3], const float pole[3], float bend_max) {
    int i;
    if (!limb_solve(g_world + limb[0] * 16, g_world + limb[1] * 16, g_world + limb[2] * 16, delta, pole, bend_max))
        return;
    for (i = 0; i < g_set.nodes; i++) {
        int nd = g_set.order[i];
        float L[16];
        if (nd < 0 || nd == limb[1] || nd == limb[2] || !node_under(nd, limb[0])) continue;
        m_trs(L, g_local + nd * 10, g_local + nd * 10 + 3, g_local + nd * 10 + 7);
        m_mul(g_world + nd * 16, g_world + g_set.node[nd].parent * 16, L);
    }
}

/* A turn (3 x 3, columns) brought down to max radians about its own axis (a half turn left as it is). */
static void turn_clamp(float m[9], float max) {
    float ax[3] = {m[5] - m[7], m[6] - m[2], m[1] - m[3]};
    if (acosf(clampf(0.5f * (m[0] + m[4] + m[8] - 1.0f), -1.0f, 1.0f)) <= max || !v3_made_unit(ax, 1e-9f)) return;
    turn_about(m, ax, max);
}

/* A hand (arm[2]) turned back towards where its clip holds it on its forearm when it is turned more than max from
   there (limb_reach keeps the hand's own turn: a long reach with the cloth laid on a glass unlike the clips' took
   the wrist past its ranges), every node under it placed again on it. */
static void wrist_keep(const int arm[3], float max) {
    float *H = g_world + arm[2] * 16, L[16], W[16], d[9];
    int i, j, k;
    m_trs(L, g_local + arm[2] * 10, g_local + arm[2] * 10 + 3, g_local + arm[2] * 10 + 7);
    m_mul(W, g_world + g_set.node[arm[2]].parent * 16, L);
    /* (its turn from there in that frame's axes: W's turn transposed times its own) */
    for (j = 0; j < 3; j++) {
        for (i = 0; i < 3; i++) {
            d[j * 3 + i] = 0.0f;
            for (k = 0; k < 3; k++) d[j * 3 + i] += W[i * 4 + k] * H[j * 4 + k];
        }
    }
    if (acosf(clampf(0.5f * (d[0] + d[4] + d[8] - 1.0f), -1.0f, 1.0f)) <= max) return;
    turn_clamp(d, max);
    for (j = 0; j < 3; j++) {
        for (k = 0; k < 3; k++) {
            H[j * 4 + k] = 0.0f;
            for (i = 0; i < 3; i++) H[j * 4 + k] += W[i * 4 + k] * d[j * 3 + i];
        }
    }
    under_place(arm[2]);
}

/* An elbow's way when its arm is about straight: out from his hips (shoulder and hips: their places) and down. */
static void elbow_pole(const float shoulder[3], const float hips[3], float pole[3]) {
    v3_sub(pole, shoulder, hips);
    pole[1] = 0.0f;
    v3_unit(pole, 1e-9f);
    pole[1] = -1.0f;
}

/* An arm (upper arm, forearm, hand) moved so that its hand moves by delta (limb_reach): its elbow out and down when
   it is about straight, its bend within the elbow's range. */
void arm_reach(const int arm[3], const float delta[3]) {
    float pole[3];
    elbow_pole(g_world + arm[0] * 16 + 12, g_world + g_set.hips * 16 + 12, pole);
    limb_reach(arm, delta, pole, ELBOW_BEND_MAX);
}

/* The same on an arm's three frames kept apart from g_world (U, F, H) and his hips' place: crew_hold.c, his hands on
   a wheel or a piece once they are drawn. */
int arm_solve(float *U, float *F, float *H, const float hips[3], const float delta[3]) {
    float pole[3];
    elbow_pole(U + 12, hips, pole);
    return limb_solve(U, F, H, delta, pole, ELBOW_BEND_MAX);
}

/* ---- the fuel man's nozzle on the real filler ---- */

/* A node and every node under it (g_world) turned by m about o (m none: not turned), then moved by t (none: not
   moved). */
static void subtree_move(int top, const float m[9], const float o[3], const float t[3]) {
    int i;
    for (i = 0; i < g_set.nodes; i++) {
        float *F = g_world + i * 16;
        if (i != top && !node_under(i, top)) continue;
        if (m) frame_turn(F, m, o);
        if (t) v3_add(F + 12, F + 12, t);
    }
}

/* His trunk bent at the spine's node towards targets out of his arms' reach (data frame; n of them, arm k's at
   target[k], none: NULL), as much as the farthest needs, at most REACH_LEAN_MAX (a man bends at the hips rather than
   stretch an arm past its reach). */
static void reach_lean(const float *const target[2]) {
    static const float up[3] = {0.0f, 1.0f, 0.0f};
    float o[3], ax[3], m[9], best = 0.0f, dir[3] = {0.0f, 0.0f, 0.0f};
    int k;
    if (g_set.spine < 0) return;
    v3_copy(o, g_world + g_set.spine * 16 + 12);
    for (k = 0; k < 2; k++) {
        const int *arm = g_set.arm[k];
        const float *S = g_world + arm[0] * 16 + 12;
        float a, b, over, h[3], r;
        if (!target[k]) continue;
        a = v3_dist(S, g_world + arm[1] * 16 + 12);
        b = v3_dist(g_world + arm[1] * 16 + 12, g_world + arm[2] * 16 + 12);
        /* (beyond his reach, or beyond where the clips have his hand when their arm is straighter: the clips'
           own stretch is no reason to bend) */
        over = v3_dist(S, target[k]) - maxf(limb_span(a, b, REACH_BEND_MIN), v3_dist(S, g_world + arm[2] * 16 + 12));
        v3_sub(h, target[k], o);
        h[1] = 0.0f;
        r = v3_dist(S, o);
        if (over > 0 && r > 1e-3f && v3_made_unit(h, 1e-3f) && over / r > best) {
            best = over / r;
            v3_copy(dir, h);
        }
    }
    if (!(best > 0)) return;
    v3_cross(ax, up, dir);
    turn_about(m, ax, minf(best, REACH_LEAN_MAX));
    subtree_move(g_set.spine, m, o, NULL);
}

/* A point of the clips' (data frame, on the set's windscreen) at the same place of the real windscreen: its place
   across and up the clips' glass scaled to the real one's, its height over the clips' glass kept over the real one,
   never under it (the clips' glass bulging across, its middle out of its side edges' line by Screen='s last value:
   car.py glass_y). Returns that height (m), and more for a point beyond the clips' glass. */
static float glass_target(const CrewView *v, const float Minv[16], const float p[3], float out[3]) {
    const float *c = g_set.screen, *nr = g_set.screen + 3;
    float X[3] = {1.0f, 0.0f, 0.0f}, Uc[3], q[3], a, bu, h, ua, href, x, u, w = c[6], len = c[7], mw[3], gw[3], k;
    float mid_x = 0.5f * (v->scr_span[0] + v->scr_span[1]), mid_u = 0.5f * (v->scr_span[2] + v->scr_span[3]);
    float wr = v->scr_span[1] - v->scr_span[0], lr = v->scr_span[3] - v->scr_span[2], flip;
    int i;
    /* the clips' glass: across +X (its car's left), up its slope (the set's frame is the model's turned: N x X) */
    v3_cross(Uc, nr, X);
    v3_unit(Uc, 1e-9f);
    v3_sub(q, p, c);
    a = v3_dot(q, X);
    bu = v3_dot(q, Uc);
    h = v3_dot(q, nr);
    ua = clampf(a / (0.5f * w), -1.0f, 1.0f);
    href = -c[8] * ua * ua;
    /* across on the real glass: the man's data frame is the model's mirrored for a mirrored crew (its car's left then
       his right) */
    {
        float axw[3], axd[3];
        v3_turn(axw, v->model_m, v->scr + 3);
        v3_turn(axd, Minv, axw);
        flip = axd[0] < 0 ? -1.0f : 1.0f;
    }
    x = mid_x + flip * a * wr / w;
    u = mid_u + bu * lr / len;
    k = glass_height(v, x, u) + maxf(h - href, GLASS_SKIN_M);
    for (i = 0; i < 3; i++)
        mw[i] = v->front_mid[i] + v->scr[i] + v->scr[3 + i] * x + v->scr[6 + i] * u + v->scr[9 + i] * k;
    v3_point(gw, v->model_m, mw);
    v3_point(out, Minv, gw);
    /* (a point beyond the clips' glass, across or along it, is that much farther from it: his hands at his post are
       level with the glass's plane, not on the glass; under its plane, as far as over it once GLASS_SIDE_M beyond:
       the cloth in his hand at his side as he walks down the car is not on the glass) */
    k = hypotf(maxf(fabsf(a) - 0.5f * w, 0.0f), maxf(fabsf(bu) - 0.5f * len, 0.0f));
    h -= href;
    return h >= 0 ? h + k : h * (1.0f - 2.0f * minf(k / GLASS_SIDE_M, 1.0f)) + k;
}

/* How much a windscreen man's Glass= point (g: the point, then its arm) moves towards its place t on the real glass
   (out): w of the way, at most GLASS_REACH_M. */
static void glass_move(const int g[4], const float t[3], float w, float out[3]) {
    float l;
    v3_sub(out, t, g_world + g[0] * 16 + 12);
    v3_scale(out, out, w);
    l = v3_len(out);
    if (l > GLASS_REACH_M) v3_scale(out, out, GLASS_REACH_M / l);
}

/* The real glass's normal in the man's data frame (its plane's; the glass's curve left out). */
static void glass_normal(const CrewView *v, const float Minv[16], float n[3]) {
    float w[3];
    v3_turn(w, v->model_m, v->scr + 9);
    v3_turn(n, Minv, w);
    v3_unit(n, 1e-9f);
}

/* The cloth (Glass= point g: its face, then its arm) carried from the clips' glass onto the real one, w of the way:
   its face at e (data frame), the cloth turned w of the way as the real glass (normal n) is turned from the clips'
   (flat under his palm as the clips' wrist holds it, within its ranges: gt_screen.py cloth_onto), m the turn about its
   hand; hand: where his hand then holds it. */
static void wipe_onto(const int g[4], const float e[3], const float n[3], float w, float m[9], float hand[3]) {
    const float *P = g_world + g[0] * 16 + 12, *H = g_world + g[3] * 16 + 12, *nc = g_set.screen + 3;
    float xc[3] = {1.0f, 0.0f, 0.0f}, xr[3] = {1.0f, 0.0f, 0.0f}, nw[3], xw[3], r[3];
    /* the across directions square to each glass's normal */
    v3_mad(xc, xc, nc, -v3_dot(xc, nc));
    v3_unit(xc, 1e-9f);
    v3_mad(xr, xr, n, -v3_dot(xr, n));
    v3_unit(xr, 1e-9f);
    /* w of the way from the clips' glass to the real one */
    v3_lerp(nw, nc, n, w);
    v3_unit(nw, 1e-9f);
    v3_lerp(xw, xc, xr, w);
    v3_mad(xw, xw, nw, -v3_dot(xw, nw));
    v3_unit(xw, 1e-9f);
    frame_onto(m, nc, xc, nw, xw);
    turn_clamp(m, WIPE_TURN_MAX);
    v3_sub(r, H, P);
    v3_rotate(hand, m, r);
    v3_add(hand, hand, e);
}

/* Whether the cloth (Glass= point g: its face, then its arm) as the clips hold it has its face or the middle between
   it and his hand under the real glass, within its span. */
static int under_real_glass(const CrewView *v, const Man *m, const int g[4]) {
    int k;
    for (k = 0; k < 2; k++) {
        float p[3], w[3], x, u, h;
        v3_lerp(p, g_world + g[0] * 16 + 12, g_world + g[3] * 16 + 12, 0.5f * (float)k);
        v3_point(w, m->model, p);
        if (!jobs_glass_at(v, w, &x, &u, &h)) return 0;
        if (x >= v->scr_span[0] && x <= v->scr_span[1] && u >= v->scr_span[2] && u <= v->scr_span[3] &&
            h < GLASS_SKIN_M)
            return 1;
    }
    return 0;
}

/* How far the cloth's face (node e, the man's data frame) is out of the real glass (m, < 0 in it); 1 when it is
   over the glass's span. */
static int face_height(const CrewView *v, const Man *m, int e, float *h) {
    float w[3], x, u;
    v3_point(w, m->model, g_world + e * 16 + 12);
    if (!jobs_glass_at(v, w, &x, &u, h)) return 0;
    return x >= v->scr_span[0] && x <= v->scr_span[1] && u >= v->scr_span[2] && u <= v->scr_span[3];
}

/* The cloth hand's move d (Glass= point g: its face, then its arm) kept to GLASS_REACH_M, his hand never raised
   above his shoulder (gt_screen.py's rule) nor drawn nearer it than his clip holds it: a real glass higher, steeper
   or longer than the clips' reached only that far (his arm up past his head, or folded into his chest, before). */
static void wipe_cap(const int g[4], float d[3]) {
    const float *S = g_world + g[1] * 16 + 12, *H = g_world + g[3] * 16 + 12;
    float l, r0 = v3_dist(H, S), r1, to[3];
    if (d[1] > 0) d[1] = minf(d[1], maxf(S[1] - H[1], 0.0f));
    l = v3_len(d);
    if (l > GLASS_REACH_M) v3_scale(d, d, GLASS_REACH_M / l);
    v3_add(to, H, d);
    v3_sub(to, to, S);
    r1 = v3_len(to);
    if (r1 >= r0 || r1 < 1e-4f) return;
    v3_scale(to, to, r0 / r1);
    v3_add(to, to, S);
    v3_sub(d, to, H);
}

/* The cloth (Glass= point g: its face, then its arm) put GLASS_SKIN_M out of the real glass (normal n, data frame)
   where his arm fell short of the hand's place and left its face in it, and his wrist GLASS_WRIST_M out of it (a
   glass curved or steeper than the clips' under his hand): his hand moved out along n by his arm (wipe_cap's bounds,
   but his wrist out of the glass whatever they leave), then, for what his arm could not, the cloth turned in his hand
   (his wrist): its face out of the glass, or back down to the height it had over it before his hand was lifted for
   his wrist; WIPE_OUT_ROUNDS times at most. */
static void wipe_out(const CrewView *v, const Man *m, const int g[4], const float n[3]) {
    const float *P = g_world + g[0] * 16 + 12, *H = g_world + g[3] * 16 + 12;
    float h0 = 0.0f, h, hw, need, wrist, target, d[3], r[3], q[3], ax[3], turn[9], l;
    int k, face;
    for (k = 0; k < WIPE_OUT_ROUNDS; k++) {
        need = wrist = 0.0f;
        face = face_height(v, m, g[0], &h0);
        if (face && h0 < GLASS_SKIN_M) need = GLASS_SKIN_M - h0;
        if (face_height(v, m, g[3], &hw) && hw < GLASS_WRIST_M) wrist = GLASS_WRIST_M - hw;
        need = maxf(need, wrist);
        if (!(need > 0.0f)) return;
        v3_scale(d, n, need);
        wipe_cap(g, d);
        if (v3_dot(d, n) < wrist) v3_mad(d, d, n, wrist - v3_dot(d, n));
        arm_reach(g + 1, d);
        if (!face_height(v, m, g[0], &h)) return;
        target = face ? maxf(h0, GLASS_SKIN_M) : GLASS_SKIN_M;
        if (fabsf(h - target) < 1e-3f) continue;
        v3_sub(r, P, H);
        l = v3_len(r);
        v3_mad(q, r, n, target - h);
        v3_cross(ax, r, q);
        if (l < 1e-3f || !v3_made_unit(ax, 1e-9f)) return;
        turn_about(turn, ax, minf(acosf(clampf(v3_dot(r, q) / (l * v3_len(q)), -1.0f, 1.0f)), WIPE_OUT_TURN_MAX));
        subtree_move(g[3], turn, H, NULL);
    }
}

/* The windscreen man's Glass= points laid on the real glass this frame (~Rain Windscreen's measure: none, the clips'
   own), fully while the clips have them on their glass, not at all once off it: the cloth (the first) turned onto
   the real glass at its place there, his hand taking it there; his left hand (the second) moved with its arm, at
   most GLASS_REACH_M. His trunk bends first towards what is out of his arms' reach. */
static void glass_reach(const Inst *in, const Role *ro, const Man *m) {
    const CrewView *v = &in->v;
    float Minv[16], t[2][3], w[2], hand[2][3], n[3], turn[9];
    const float *aim[2] = {NULL, NULL};
    int k;
    if (!v->scr_ok || !g_set.has_screen) return;
    m_inv(Minv, m->model);
    glass_normal(v, Minv, n);
    for (k = 0; k < 2; k++) {
        const int *g = ro->glass[k];
        float h;
        w[k] = 0.0f;
        if (g[0] < 0) continue;
        h = glass_target(v, Minv, g_world + g[0] * 16 + 12, t[k]);
        w[k] = 1.0f - smoothstep(GLASS_NEAR_M, GLASS_FAR_M, h);
        /* (the cloth off the clips' glass but under the real one, a glass higher or steeper than theirs: laid
           over the real one as the clips have it over theirs) */
        if (k == 0 && g[0] != g[3] && under_real_glass(v, m, g)) w[k] = 1.0f;
        if (!(w[k] > 0)) continue;
        if (k == 0 && g[0] != g[3]) {
            /* its face's place: the clips' carried w of the way to t, kept there whatever his trunk does next */
            v3_lerp(t[k], g_world + g[0] * 16 + 12, t[k], w[k]);
            wipe_onto(g, t[k], n, w[k], turn, hand[k]);
        } else {
            glass_move(g, t[k], w[k], hand[k]);
            v3_add(hand[k], hand[k], g_world + g[3] * 16 + 12);
        }
        aim[k] = hand[k];
    }
    /* (his trunk bent towards the cloth's place only: his free hand stops short of a glass farther than the
       clips', his head kept clear of the cloth's hand) */
    {
        const float *lean[2] = {aim[0], NULL};
        reach_lean(lean);
    }
    {
        /* (the lean may have taken the cloth off the glass under the real one: laid over it then) */
        const int *g = ro->glass[0];
        if (!aim[0] && g[0] >= 0 && g[0] != g[3] && under_real_glass(v, m, g)) {
            w[0] = 1.0f;
            aim[0] = hand[0];
        }
    }
    for (k = 0; k < 2; k++) {
        const int *g = ro->glass[k];
        float d[3];
        if (!aim[k]) continue;
        if (k == 0 && g[0] != g[3]) {
            /* (the lean moved his shoulder: the cloth laid again from there) */
            wipe_onto(g, t[k], n, w[k], turn, hand[k]);
            v3_sub(d, hand[k], g_world + g[3] * 16 + 12);
            wipe_cap(g, d);
            arm_reach(g + 1, d);
            subtree_move(g[3], turn, g_world + g[3] * 16 + 12, NULL);
            /* (his wrist kept within its turn first: the cloth's face then put out of the glass, the last word) */
            wrist_keep(g + 1, WRIST_TURN_MAX);
            wipe_out(v, m, g, n);
        } else {
            glass_move(g, t[k], w[k], d);
            arm_reach(g + 1, d);
        }
    }
}

/* His body brought down towards a target lower than the clips' (data frame): his hips lowered by h, his feet kept
   where they stand (his knees bent forward, towards fwd), his trunk leant by lean towards fwd. */
static void reach_body(float h, float lean, const float fwd[3]) {
    static const float up[3] = {0.0f, 1.0f, 0.0f};
    float foot[2][3];
    int a;
    if (h > 0) {
        float t[3] = {0.0f, -h, 0.0f}, d[3];
        for (a = 0; a < 2; a++) v3_copy(foot[a], g_world + g_set.leg[a][2] * 16 + 12);
        subtree_move(g_set.hips, NULL, NULL, t);
        for (a = 0; a < 2; a++) {
            v3_sub(d, foot[a], g_world + g_set.leg[a][2] * 16 + 12);
            limb_reach(g_set.leg[a], d, fwd, KNEE_BEND_MAX);
        }
    }
    if (lean > 0 && g_set.spine >= 0) {
        float ax[3], o[3], m[9];
        v3_cross(ax, up, fwd);
        v3_copy(o, g_world + g_set.spine * 16 + 12);
        turn_about(m, ax, lean);
        subtree_move(g_set.spine, m, o, NULL);
    }
}

/* Whether the set names what a man's reach moves (its legs, arms, hips: the GT set's). */
static int reach_ready(void) {
    return g_set.hips >= 0 && g_set.leg[0][0] >= 0 && g_set.leg[1][0] >= 0 && g_set.arm[0][0] >= 0 &&
           g_set.arm[1][0] >= 0;
}

/* A point's distance to the segment from a to b. */
float seg_point_dist(const float a[3], const float b[3], const float p[3]) {
    float ab[3], ap[3], l2, u, q[3];
    v3_sub(ab, b, a);
    v3_sub(ap, p, a);
    l2 = v3_dot(ab, ab);
    u = l2 > 1e-12f ? clampf(v3_dot(ap, ab) / l2, 0.0f, 1.0f) : 0.0f;
    v3_scale(q, ab, u);
    v3_add(q, q, a);
    return v3_dist(q, p);
}

/* A man's tool moved by O (data frame, the tool itself moved by the caller): his hands that hold it (each as near its
   bar from a to b as REACH_HOLD_NEAR_M, less and less to REACH_HOLD_FAR_M) moved with it by his arms, their turns the
   clips'; for a drop, his trunk leant towards the tool and his hips lowered by hips_share of it (his feet kept). */
static void hands_with_tool(const float O[3], const float a[3], const float b[3], float hips_share) {
    float fwd[3], hand[2][3], goal[2][3], hrot[2][12], hold[2], drop, l;
    const float *aim[2];
    int k, i;
    for (k = 0; k < 2; k++) {
        const float *H = g_world + g_set.arm[k][2] * 16;
        v3_copy(hand[k], H + 12);
        for (i = 0; i < 3; i++) memcpy(hrot[k] + 4 * i, H + 4 * i, 3 * sizeof(float));
        hold[k] = 1.0f - smoothstep(REACH_HOLD_NEAR_M, REACH_HOLD_FAR_M, seg_point_dist(a, b, hand[k]));
    }
    drop = maxf(0.0f, -O[1]);
    v3_sub(fwd, b, g_world + g_set.hips * 16 + 12);
    fwd[1] = 0;
    if (drop > 0 && v3_len(fwd) > 1e-3f) {
        float h = minf(drop * hips_share, REACH_HIPS_MAX_M);
        float lean = REACH_LEAN_MAX * minf(1.0f, drop / REACH_LEAN_FULL_M);
        v3_unit(fwd, 1e-9f);
        reach_body(h, lean, fwd);
    }
    /* his trunk bent towards a tool out of his arms' reach, then each hand that holds it with it */
    for (k = 0; k < 2; k++) {
        v3_add(goal[k], hand[k], O);
        aim[k] = hold[k] > 0 ? goal[k] : NULL;
    }
    reach_lean(aim);
    for (k = 0; k < 2; k++) {
        float *H = g_world + g_set.arm[k][2] * 16, d[3];
        if (!aim[k]) continue;
        for (i = 0; i < 3; i++) memcpy(H + 4 * i, hrot[k] + 4 * i, 3 * sizeof(float));
        v3_sub(d, goal[k], H + 12);
        v3_scale(d, d, hold[k]);
        l = v3_len(d);
        if (l > REACH_ARM_MAX_M) v3_scale(d, d, REACH_ARM_MAX_M / l);
        arm_reach(g_set.arm[k], d);
    }
}

/* The fuel man of a set with its legs named (LegL, LegR: the GT set's) on the real car's filler (its nozzle's place
   on the car, CrewView.filler_w): his anchor puts the clips' plug on it along the ground; at a height other than the
   clips' plug's, the nozzle and the hose's end near it go there too, his hands holding it with them by his arms, his
   knees and trunk taking part of a lower one; fully while the clips have the nozzle at their plug, not at all once it
   is FILL_FAR_M from it (his walks). */
static void filler_reach(const Inst *in, const Role *ro, const Man *m) {
    const CrewView *v = &in->v;
    float Minv[16], O[3], tip[3], w, l;
    int q;
    if (ro->nhose < 2 || !ro->has_cref[0] || !g_set.has_filler || !in->rfill_ok || !reach_ready()) return;
    v3_copy(tip, g_world + ro->hose[0] * 16 + 12);
    w = 1.0f - smoothstep(FILL_NEAR_M, FILL_FAR_M, v3_dist(tip, ro->cref[0]));
    if (!(w > 0)) return;
    m_inv(Minv, m->model);
    v3_point(O, Minv, v->filler_w[(g_set.filler[0] < 0) ^ in->mirror]);
    v3_sub(O, O, ro->cref[0]);
    l = v3_len(O);
    if (l > FILL_MOVE_MAX_M) v3_scale(O, O, FILL_MOVE_MAX_M / l);
    v3_scale(O, O, w);
    hands_with_tool(O, tip, tip, FILL_HIPS_SHARE);
    /* the nozzle and its hose, less and less of it towards its fixed end */
    for (q = 0; q < ro->nhose; q++) {
        float t[3];
        v3_scale(t, O, 1.0f - (float)q / (float)(ro->nhose - 1));
        v3_add(g_world + ro->hose[q] * 16 + 12, g_world + ro->hose[q] * 16 + 12, t);
    }
}

/* A gun man of a set with its legs named (the GT set's) on the real car's nut: his anchor puts the clips' gun at its
   contact along the ground and lowers him within his feet's room (crew_frame.c anchor_delta); the rest of a hub's
   height other than the clips' taken by his arms and trunk (kneeling: his hips stay), the gun with them; fully while
   the clips have the gun at their contact, not at all once it is GUN_FAR_M from it. */
static void gun_reach(const Inst *in, const Role *ro, int r) {
    float tip[3], O[3] = {0.0f, 0.0f, 0.0f}, w;
    int ts, wh;
    if (ro->tool_node < 0 || ro->tool_tip < 0 || !in->rh_ok || !reach_ready()) return;
    v3_copy(tip, g_world + ro->tool_tip * 16 + 12);
    ts = !ro->has_cref[0] ? 1 : !ro->has_cref[1] ? 0 : v3_dist(tip, ro->cref[0]) <= v3_dist(tip, ro->cref[1]) ? 0 : 1;
    wh = ts ? ro->wheel2 : ro->wheel;
    if (!ro->has_cref[ts] || wh < 0) return;
    w = 1.0f - smoothstep(GUN_NEAR_M, GUN_FAR_M, v3_dist(tip, ro->cref[ts]));
    if (!(w > 0)) return;
    /* the real nut's height against the clips' contact, less what his anchor took (crew_frame.c tool_journal) */
    O[1] = w * clampf(in->rh[wh][1] - g_set.hub[wh][1] - in->delta[r][1], -GUN_MOVE_MAX_M, GUN_MOVE_MAX_M);
    hands_with_tool(O, g_world + ro->tool_node * 16 + 12, tip, 0.0f);
    subtree_move(ro->tool_node, NULL, NULL, O);
}

/* A GT man's frame this frame (crew.c man_pose, his skeleton posed in g_world, his place known): the fuel man's nozzle
   on the real filler, a gun man's gun on the real nut, the windscreen man's points on the real glass; a damage crew's
   man's piece node in the world and the step and clip's time of it. */
/* The air-jack man's lance in the car's valve, from PlugAt in his Plug to UnplugAt in his Unplug: fixed to the car as
   it is drawn (CrewView.car_m), where the clips had it on the car at PlugAt, so that it rises and comes down with the
   car on its jacks; its children with it, and his hands on it with them (manual "Animated pit crew (a port feature)",
   "The air lance on the car"). */
static void lance_on_car(Inst *in, const Role *ro, Man *m, const Seg *sg) {
    const CrewView *v = &in->v;
    float ct = 0.0f, W[16], Ci[16], Mi[16], G[16], O[3], grip[3], tip[3];
    int plugged, nd;
    if (ro->lance_node < 0 || !v->box_ok) return;
    seg_clip(ro, sg, v->now, &ct);
    plugged = (sg->step == S_PLUG && ct >= ro->plug_at) || sg->step == S_FILL ||
              (sg->step == S_UNPLUG && ct < unplug_at_s(&g_set, ro));
    if (!plugged) {
        m->lance_in = 0;
        return;
    }
    m_mul(W, m->model, g_world + ro->lance_node * 16);
    if (!m->lance_in) {
        m_inv(Ci, v->car_m);
        m_mul(m->lance_car, Ci, W);
        m->lance_in = 1;
    }
    m_mul(W, v->car_m, m->lance_car);
    m_inv(Mi, m->model);
    m_mul(G, Mi, W);
    if (ro->nrope > 0) {
        /* his hose's end at the lance's back goes with the lance */
        float Li[16], D[16], H[16];
        m_inv(Li, g_world + ro->lance_node * 16);
        m_mul(D, G, Li);
        m_mul(H, D, g_world + ro->rope[0] * 16);
        memcpy(g_world + ro->rope[0] * 16, H, sizeof(H));
    }
    v3_copy(grip, g_world + ro->lance_node * 16 + 12);
    v3_mad(tip, grip, g_world + ro->lance_node * 16 + 8, 0.6f);
    memcpy(g_world + ro->lance_node * 16, G, sizeof(G));
    for (nd = 0; nd < g_set.nodes; nd++) {
        float L[16];
        if (g_set.node[nd].parent != ro->lance_node) continue;
        m_trs(L, g_local + nd * 10, g_local + nd * 10 + 3, g_local + nd * 10 + 7);
        m_mul(g_world + nd * 16, G, L);
    }
    v3_sub(O, G + 12, grip);
    hands_with_tool(O, grip, tip, 0.0f);
}

void jobs_reach(Inst *in, const Role *ro, int r, Man *m, const Seg *sg) {
    if (ro->kind == K_JACK) lance_on_car(in, ro, m, sg);
    if (ro->kind == K_FUEL) filler_reach(in, ro, m);
    if (ro->kind == K_GUN) gun_reach(in, ro, r);
    if (ro->kind == K_SCREEN) glass_reach(in, ro, m);
    /* his hose soft between its ends (the fuel trolley's hoses are its own) */
    if (ro->nrope > 0 && !(ro->rig && in->trolley)) rope_pose(in, ro, m);
    if (ro->piece_node >= 0) {
        float ct = 0;
        m_mul(m->piece_w, m->model, g_world + ro->piece_node * 16);
        seg_clip(ro, sg, in->v.now, &ct);
        m->piece_step = sg->step;
        m->piece_t = ct;
    }
}

/* ---- the damage crew's pieces ---- */

/* A piece's place in the world (out: column-major 4 x 4) from a node P of a man's (in the world): the piece's middle
   offset from the end's middle (o, model axes) as the clips' piece is about the node, the model's axes as the man's
   model maps them (crew_frame.c wheel_frame). */
static void piece_on_node(const Inst *in, const float P[16], const float o[3], float out[16]) {
    float mx = in->mirror ? -1.0f : 1.0f, K[16];
    memset(K, 0, sizeof(K));
    K[0] = mx;
    K[5] = 1.0f;
    K[10] = -1.0f;
    K[12] = mx * o[0];
    K[13] = o[1];
    K[14] = -o[2];
    K[15] = 1.0f;
    m_mul(out, P, K);
}

/* The same piece on the car as it is drawn now. */
static void piece_on_car(const CrewView *v, const float pivot[3], float out[16]) {
    memcpy(out, v->model_m, 16 * sizeof(float));
    v3_point(out + 12, v->model_m, pivot);
}

/* The frame of an end's piece node with its pieces on the car as it is drawn (mid: the end's middle, model axes):
   where piece_on_node's node is when the pieces it places are on the car (crew_hold.c: the hands on them). */
static void piece_node_on_car(const Inst *in, const float mid[3], float out[16]) {
    float C[16], mx = in->mirror ? -1.0f : 1.0f;
    const float D[16] = {mx, 0, 0, 0, 0, 1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1};
    piece_on_car(&in->v, mid, C);
    m_mul(out, C, D);
}

/* One more of the job's pieces drawn (JobStop.piece): its part's bit, the parts knocked off with it, its frame M. */
static void drawn_piece_add(Inst *in, int slot, int bit, unsigned gone, const float M[16]) {
    JobStop *j = &in->job;
    CrewPiece *p;
    int i;
    if (j->npiece >= JOB_PIECES) return;
    p = &j->piece[j->npiece++];
    p->slot = slot;
    p->bit = bit;
    p->half = 0;
    p->gone = gone & ~(1u << bit);
    for (i = 0; i < 3; i++) {
        memcpy(p->rot + 3 * i, M + 4 * i, 3 * sizeof(float));
        p->pos[i] = M[12 + i];
    }
}

/* The clock a man reaches a moment of a step of his plan in a round of it (its clip's time at; a step played in
   pieces, Seg.off: the piece that plays it): INF when the plan has no such step. */
static float plan_at(const Seg *seg, int n, int step, float at, int round) {
    int k, first = -1;
    for (k = 0; k < n; k++) {
        if (seg[k].step != step || seg[k].round != round) continue;
        if (first < 0) first = k;
        if (at >= seg[k].off && at <= seg[k].off + (seg[k].b - seg[k].a) * seg[k].rate)
            return seg[k].a + (at - seg[k].off) / seg[k].rate;
    }
    return first < 0 ? INF : seg[first].a + maxf(0.0f, at - seg[first].off) / seg[first].rate;
}

/* The round of a man's plan now (Seg.round of his step at the clock). */
static int round_now(const Seg *seg, int n, float now) {
    int k;
    for (k = 0; k < n; k++) {
        if (now >= seg[k].a && now < seg[k].b) return seg[k].round;
    }
    return n > 0 ? seg[n - 1].round : 0;
}

/* The round of an end whose piece bit is (crew_job_rounds, the last of the timed ones taking the rest: body_times),
   0 when none has it. */
static int piece_round(const JobStop *j, int end, int bit, int timed) {
    int t;
    for (t = 0; t < j->rounds[end] && t < CREW_BODY_ROUNDS; t++) {
        if ((j->round_bits[end][t] >> bit) & 1u) return t < timed ? t : timed - 1;
    }
    return 0;
}

/* The rounds a man's plan has (Seg.round). */
static int plan_rounds(const Seg *seg, int n) {
    int k, most = 0;
    for (k = 0; k < n; k++) most = seg[k].round > most ? seg[k].round : most;
    return most + 1;
}

/* The damage crew's man of an end (job 0 old, 1 the new piece's lead), -1 none. */
static int body_role(int end, int job) {
    int r;
    for (r = 0; r < g_set.nroles; r++) {
        const Role *ro = &g_set.role[r];
        if (ro->kind == K_BODY && ro->piece_end == end && ro->job == job && (job == 0 || ro->lead)) return r;
    }
    return -1;
}

/* One end's pieces this frame, each in its round: the new ones in the lead's hands (from the garage's trestle until
   fitted: FitAt in his Go, onto their place on the car over PIECE_SETTLE_S), then on the car until the car shows them
   itself; the old ones hanging on the car taken off by the old piece's man (GrabAt in his Plug), laid down beside the
   garage, where they stay (JobStop.laid: while he undoes and takes off the next round's, and once he walks home beside
   them and waits there: his Back, his End); the car's own drawing of them left out while the men have them. Before
   (the coordinator's review of 15 December 2026): he picked them up again on his way home and stood there with
   nothing drawn in his arms, the pieces left out in his End, and he did as much when his end's piece had come off on
   the track, nothing laid. */
static void end_pieces(Inst *in, int slot, int end, Seg segs[][SEGS], const int *nseg) {
    const CrewView *v = &in->v;
    JobStop *j = &in->job;
    unsigned parts = end_parts(in, end), live = v->gone | v->semi, all = live | parts;
    int lead = body_role(end, 1), old = body_role(end, 0), k;
    int round_l = lead >= 0 ? round_now(segs[lead], nseg[lead], v->now) : 0;
    int round_o = old >= 0 ? round_now(segs[old], nseg[old], v->now) : 0;
    int timed = lead >= 0 ? plan_rounds(segs[lead], nseg[lead]) : 1;
    float mid[3];
    const Man *ml = lead >= 0 ? &in->man[lead] : 0, *mo = old >= 0 ? &in->man[old] : 0;
    /* (his node lies on the ground with the old pieces once he has laid one, while he waits or is done: crew_frame.c
       piece_weight, nothing of the car's place in him then) */
    if (mo && mo->on &&
        ((mo->piece_step == S_PLUG && mo->piece_t >= g_set.role[old].laid_at) || mo->piece_step == S_FILL ||
         mo->piece_step == S_DONE)) {
        memcpy(j->laid[end], mo->piece_w, sizeof(j->laid[end]));
        j->laid_ok |= 1 << end;
    }
    for (k = 0; k < 3; k++) mid[k] = v->front_mid[k] + j->end_c[end][k];
    for (k = 0; k < v->npiece; k++) {
        int bit = v->piece[k].bit, missing = (live >> bit) & 1u, t;
        float o[3], M[16], C[16], fit, grab;
        if (v->piece[k].end != end || !((parts >> bit) & 1u)) continue;
        t = piece_round(j, end, bit, timed);
        fit = lead >= 0 ? plan_at(segs[lead], nseg[lead], S_GO, g_set.role[lead].fit_at, t) : INF;
        grab = old >= 0 ? plan_at(segs[old], nseg[old], S_PLUG, g_set.role[old].grab_at, t) : INF;
        v3_sub(o, v->piece[k].pivot, mid);
        piece_on_car(v, v->piece[k].pivot, C);
        if (v->now < fit) {
            /* the new piece in the lead's hands (his steps of its round from the garage to the fit) */
            int st = ml ? ml->piece_step : -1;
            if (ml && ml->on && round_l == t && (st == S_GARAGE || st == S_OUT || st == S_READY || st == S_GO)) {
                piece_on_node(in, ml->piece_w, o, M);
                if (st == S_GO) {
                    float at = g_set.role[lead].fit_at, s = smoothstep(at - PIECE_SETTLE_S, at, ml->piece_t);
                    m_blend(M, M, C, s);
                    m_blend(j->held_p[end][1], ml->piece_w, j->held_p[end][1], s);
                } else {
                    memcpy(j->held_p[end][1], ml->piece_w, sizeof(j->held_p[end][1]));
                }
                drawn_piece_add(in, slot, bit, all, M);
            }
            /* the car mended at its service's start (an AI's): its piece not on it before the men fit it */
            if (v->started && !missing) j->hide |= 1u << bit;
        } else if (missing) {
            /* fitted: on the car until the game's repair puts it back there */
            int at = j->npiece;
            drawn_piece_add(in, slot, bit, all, C);
            if (j->npiece > at) j->on_car |= 1u << at;
            j->hide |= 1u << bit;
        }
        if (!((j->semi >> bit) & 1u) || !mo) continue;
        if (v->now >= grab) {
            /* the old one: off the car in his hands, laid down, left there; the car's own hanging one left out until
               the game's repair mends it */
            if (mo->on) {
                /* (laid while he takes the next one off, screws a new one on, walks home and waits there) */
                int st = mo->piece_step;
                int away = (round_o > t && (st == S_GO || st == S_PLUG)) || st == S_UNPLUG || st == S_BACK ||
                           st == S_END;
                int cut = (int)(j->cut >> (2 * (bit - 4)) & 3u), at = j->npiece;
                const float *P = away && ((j->laid_ok >> end) & 1) ? j->laid[end] : mo->piece_w;
                piece_on_node(in, P, o, M);
                memcpy(j->held_p[end][0], P, sizeof(j->held_p[end][0]));
                drawn_piece_add(in, slot, bit, all, M);
                /* (a piece the air tore a half off: the half left on the car) */
                if (cut && j->npiece > at) j->piece[at].half = 3 - cut;
            }
            if (missing) j->hide |= 1u << bit;
        } else if (v->started && !missing) {
            /* still on the car for the men (an AI's car mended at its service's start shows it as it was) */
            drawn_piece_add(in, slot, bit, all, C);
        }
    }
}

/* A man's step now (his plan's segment at the clock), -1 none. */
int step_now(const Seg *seg, int n, float now) {
    int k;
    for (k = 0; k < n; k++) {
        if (now >= seg[k].a && now < seg[k].b) return seg[k].step;
    }
    return n > 0 ? seg[n - 1].step : -1;
}

/* Port tool (journal): two men (roles a, b, their steps sa, sb) d apart now, one of them out (out): each time
   they come nearer than APART_M, said once they are APART_AGAIN_M apart again or both are at home, with
   their nearest then, when, their steps and places, and how long they were that near. */
static void near_episode(Inst *in, int slot, int a, int b, int out, float d, int sa, int sb) {
    JobStop *j = &in->job;
    NearEp *e = NULL;
    int k;
    for (k = 0; k < j->near_n; k++) {
        if (j->near_ep[k].a == a && j->near_ep[k].b == b) e = &j->near_ep[k];
    }
    if (out && d < APART_M) {
        float pa[3], pb[3];
        if (!e) {
            if (j->near_n >= NEAR_EPS) return;
            e = &j->near_ep[j->near_n++];
            e->a = (unsigned char)a, e->b = (unsigned char)b, e->t0 = in->v.now, e->d = INF;
        }
        if (d >= e->d) return;
        crew_world_to_set(in, in->man[a].centre, pa);
        crew_world_to_set(in, in->man[b].centre, pb);
        e->sa = (unsigned char)sa, e->sb = (unsigned char)sb, e->d = d, e->t = in->v.now;
        e->pa[0] = pa[0], e->pa[1] = pa[2], e->pb[0] = pb[0], e->pb[1] = pb[2];
        return;
    }
    if (!e || (out && d < APART_AGAIN_M)) return;
    crew_say("pitcrew: crew %d men too near: %s (%s) and %s (%s) %.2f m apart at t=%.2f (set frame %.2f,%.2f and "
             "%.2f,%.2f), nearer than %.2f m from t=%.2f to %.2f", slot, g_set.role[a].name, k_step[e->sa],
             g_set.role[b].name, k_step[e->sb], e->d, e->t, e->pa[0], e->pa[1], e->pb[0], e->pb[1], APART_M, e->t0,
             in->v.now);
    *e = j->near_ep[--j->near_n];
}

/* Port tool (journal): two men (their hips on the ground), one of them out of his place in the garage (a man walking
   past another at home counts), nearer each other than NEAR_LOG_M, each time those two come NEAR_STEP_CM nearer than
   they were said to be this stop; and each time two men come nearer than APART_M (near_episode). */
static void near_journal(Inst *in, int slot, Seg segs[][SEGS], const int *nseg) {
    int a, b;
    for (a = 0; a < g_set.nroles; a++) {
        const Man *ma = &in->man[a];
        int sa = step_now(segs[a], nseg[a], in->v.now), home_a = sa < 0 || sa == S_GARAGE || sa == S_END;
        for (b = a + 1; b < g_set.nroles; b++) {
            const Man *mb = &in->man[b];
            int sb = step_now(segs[b], nseg[b], in->v.now), cm;
            unsigned char *said = &in->job.near_cm[a][b];
            float d = hypotf(ma->centre[0] - mb->centre[0], ma->centre[2] - mb->centre[2]), pa[3], pb[3];
            int out = ma->on && mb->on && !(home_a && (sb < 0 || sb == S_GARAGE || sb == S_END));
            near_episode(in, slot, a, b, out, d, sa, sb);
            if (!out || d >= NEAR_LOG_M) continue;
            cm = (int)(d * 100.0f) + 1;
            if (*said && cm > *said - NEAR_STEP_CM) continue;
            *said = (unsigned char)cm;
            crew_world_to_set(in, ma->centre, pa);
            crew_world_to_set(in, mb->centre, pb);
            crew_say("pitcrew: crew %d nearest men %s (%s) and %s (%s) %.2f m apart at t=%.2f (set frame %.2f,%.2f and "
                     "%.2f,%.2f)", slot, g_set.role[a].name, k_step[sa], g_set.role[b].name, k_step[sb], d, in->v.now,
                     pa[0], pa[2], pb[0], pb[2]);
        }
    }
}

/* Whether the men have mended an end in the drawing by now: its new pieces all on (the lead's FitAt in his Go of the
   last round), or its dents beaten out (the old piece's man's Mend over: his Home begun). From then the car's soft
   panels at that end are drawn at rest (crew_mended_ends); the game's repair is still the service's. */
static int end_mended(const Inst *in, int end, Seg segs[][SEGS], const int *nseg) {
    const JobStop *j = &in->job;
    int lead = body_role(end, 1), old = body_role(end, 0);
    float at = INF;
    if (((j->ends >> end) & 1) && lead >= 0)
        at = plan_at(segs[lead], nseg[lead], S_GO, g_set.role[lead].fit_at, plan_rounds(segs[lead], nseg[lead]) - 1);
    else if (((j->dents >> end) & 1) && old >= 0)
        at = plan_at(segs[old], nseg[old], S_HOME, 0.0f, 0);
    return in->v.now >= at;
}

/* The damage crew's pieces and the car's pieces left out this frame (crew_set, its men posed). */
void jobs_frame(Inst *in, int slot, Seg segs[][SEGS], const int *nseg) {
    int e;
    if (JOURNAL(slot)) near_journal(in, slot, segs, nseg);
    in->job.npiece = 0;
    in->job.on_car = 0;
    in->job.hide = 0;
    in->job.mended = 0;
    for (e = 0; e < 2 && in->job.level > 0; e++) {
        float mid[3];
        int k;
        /* (the pieces' node for the hands on them: on the car unless a man has them, end_pieces) */
        for (k = 0; k < 3; k++) mid[k] = in->v.front_mid[k] + in->job.end_c[e][k];
        piece_node_on_car(in, mid, in->job.held_p[e][0]);
        memcpy(in->job.held_p[e][1], in->job.held_p[e][0], sizeof(in->job.held_p[e][1]));
        if (end_mended(in, e, segs, nseg)) in->job.mended |= 1u << e;
        if ((in->job.ends >> e) & 1) end_pieces(in, slot, e, segs, nseg);
    }
    /* the men's hands on the wheels and the pieces as they are drawn */
    crew_hold_frame(in, slot);
    if (JOURNAL(slot)) {
        checks_objects(in);
        bodies_frame(in, slot, segs, nseg);
        checks_report(in, slot, 0);
    }
}

int crew_pieces(CrewPiece *out, int cap) {
    int i, k, n = 0;
    for (i = 0; i < 2 * g_ninst; i++) {
        /* (each slot's instance, then its mate: the pack's damage crews completing a set of Mods/PitCrew) */
        const Inst *in = inst_at(i / 2, i % 2);
        if (!in || !in->live || !in->posed) continue;
        for (k = 0; k < in->job.npiece && n < cap; k++) out[n++] = in->job.piece[k];
    }
    return n;
}

static unsigned inst_hidden_parts(const Inst *in) {
    return in && in->live && in->posed ? in->job.hide : 0;
}

unsigned crew_hidden_parts(int slot) {
    const Inst *in = inst_of(slot, 0);
    return inst_hidden_parts(in) | (in ? inst_hidden_parts(in->mate) : 0);
}

static unsigned inst_mended_ends(const Inst *in, float *mid_z) {
    if (!in || !in->live || !in->posed) return 0;
    *mid_z = in->v.mid_z;
    return in->job.mended;
}

unsigned crew_mended_ends(int slot, float *mid_z) {
    const Inst *in = inst_of(slot, 0);
    return inst_mended_ends(in, mid_z) | (in ? inst_mended_ends(in->mate, mid_z) : 0);
}
