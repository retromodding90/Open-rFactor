/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* A man's hose moved as a soft hose (crewhose.h) instead of the stiff line the clips bake: the air-jack man's air hose
   from his lance to the garage's air line, the fuel man's from his nozzle to the fuel rig's boom (the fuel trolley's
   hoses are the trolley's own). The clips give its two ends each frame; between them it falls, swings, settles and
   lies on the ground, keeps its length and stays out of the car and of the man's body (manual "Animated pit crew (a
   port feature)", "The crew's soft hoses"). Nothing of the simulation is read or written. */
#include "crew.h"

#include "common.h"
#include "crewhose.h"
#include "crewpack.h"
#include "crewtrolley.h"
#include "gfx.h"
#include "glview.h"
#include "scalar.h"
#include "shaders.h"
#include "third_party/cgltf.h"
#include "vec3.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "crew_internal.h"

#define ROPE_ITERS 8      /* the hose's constraints' passes a step */
#define ROPE_RADIUS 0.02f /* m: its surface kept that far from the ground and what it lies on */
#define ROPE_FREE 0.40f   /* m of hose at the man's tool that may touch the car (the valve, the filler) and his hands */
/* s: a longer gap of the clock (a new stop, a jump of the replay) starts it again from rest */
#define ROPE_JUMP 0.25f

typedef struct CrewRope {
    HoseSim h;
    HoseEnds last;      /* the ends at the last frame (the steps take them between that frame's and this one's) */
    float clock, last_now;
    int shown;
} CrewRope;

/* The chain's frames as the clips have them (the man's data frame) in the set's frame E: the hose's points from its
   fixed end (sim point 0) to the tool's end, and its two ends. */
static void baked_rope(const Role *ro, const float E[16], float (*pts)[3], HoseEnds *e) {
    int n = ro->nrope, i;
    float x[3];
    for (i = 0; i < n; i++) v3_point(pts[n - 1 - i], E, g_world + ro->rope[i] * 16 + 12);
    v3_copy(e->gun, pts[n - 1]);
    v3_copy(e->fix, pts[0]);
    /* each node's x runs along the hose from the tool's end towards the fixed end */
    v3_turn(e->gun_dir, E, g_world + ro->rope[0] * 16);
    v3_unit(e->gun_dir, 1e-9f);
    v3_turn(x, E, g_world + ro->rope[n - 1] * 16);
    v3_scale(e->fix_dir, x, -1.0f);
    v3_unit(e->fix_dir, 1e-9f);
}

static void ends_between(const HoseEnds *a, const HoseEnds *b, float k, HoseEnds *o) {
    v3_lerp(o->fix, a->fix, b->fix, k);
    v3_lerp(o->gun, a->gun, b->gun, k);
    v3_lerp(o->fix_dir, a->fix_dir, b->fix_dir, k);
    v3_lerp(o->gun_dir, a->gun_dir, b->gun_dir, k);
    v3_unit(o->fix_dir, 1e-9f);
    v3_unit(o->gun_dir, 1e-9f);
}

/* From rest: laid as the clips lay it, then let settle for HOSE_SETTLE steps between its ends of this frame. */
static void rope_calm(CrewRope *c, const Role *ro, const float (*pts)[3], const HoseEnds *e, const HoseWorld *w) {
    float len = 0.0f;
    int i, s;
    for (i = 1; i < ro->nrope; i++) len += v3_dist(pts[i - 1], pts[i]);
    hose_setup(&c->h, ro->nrope - 1, len, ROPE_RADIUS, ROPE_ITERS);
    hose_place(&c->h, pts);
    for (s = 0; s < HOSE_SETTLE; s++) {
        hose_step(&c->h, 1, e, w);
        hose_slow(&c->h);
    }
}

/* The hose's points as the chain's nodes (the man's data frame: Ei the set's frame to it): each node's x along the hose
   towards the fixed end, as the clips' (hose_frames' axis runs the other way). */
static void rope_bones(const CrewRope *c, const Role *ro, const HoseEnds *e, const float Ei[16]) {
    float fr[HOSE_NODES_MAX][16], side_fix[3], side_gun[3], up[3] = {0.0f, 1.0f, 0.0f};
    int n = ro->nrope, i, k;
    v3_cross(side_fix, up, e->fix_dir);
    if (!v3_made_unit(side_fix, 1e-6f)) v3_set(side_fix, 1.0f, 0.0f, 0.0f);
    v3_cross(side_gun, up, e->gun_dir);
    if (!v3_made_unit(side_gun, 1e-6f)) v3_copy(side_gun, side_fix);
    hose_frames(&c->h, e, side_fix, side_gun, fr);
    for (i = 0; i < n; i++) {
        const float *F = fr[n - 1 - i];
        float B[16];
        for (k = 0; k < 3; k++) {
            B[k] = -F[4 + k];
            B[4 + k] = F[k];
            B[8 + k] = F[8 + k];
            B[12 + k] = F[12 + k];
        }
        B[3] = B[7] = B[11] = 0.0f;
        B[15] = 1.0f;
        m_mul(g_world + ro->rope[i] * 16, Ei, B);
    }
}

void rope_pose(Inst *in, const Role *ro, Man *m) {
    CrewRope *c = m->rope;
    float S[16], Si[16], E[16], Ei[16], pts[HOSE_NODES_MAX][3];
    HoseEnds e;
    HoseWorld w;
    int restart;
    if (ro->nrope < 4 || ro->nrope > HOSE_NODES_MAX || !m->on) return;
    if (!c) {
        c = m->rope = xmalloc(sizeof(*c));
        memset(c, 0, sizeof(*c));
    }
    stall_model(in, S);
    m_inv(Si, S);
    m_mul(E, Si, m->model);
    m_inv(Ei, E);
    baked_rope(ro, E, pts, &e);
    hose_world_of(in, ro, Si, E, &w);
    w.free_len = ROPE_FREE;
    restart = !c->shown || in->v.now < c->clock - 1e-4f || in->v.now - c->clock > ROPE_JUMP;
    if (restart) {
        rope_calm(c, ro, (const float (*)[3])pts, &e, &w);
        c->clock = in->v.now;
    } else {
        /* fixed steps up to the clock, the ends taken between the last frame's and this one's at each */
        while (c->clock + HOSE_STEP <= in->v.now + 1e-6f) {
            float next = c->clock + HOSE_STEP, span = in->v.now - c->last_now;
            HoseEnds k;
            ends_between(&c->last, &e, span > 1e-6f ? clamp01((next - c->last_now) / span) : 1.0f, &k);
            hose_step(&c->h, 1, &k, &w);
            c->clock = next;
        }
    }
    c->shown = 1;
    c->last = e;
    c->last_now = in->v.now;
    rope_bones(c, ro, &e, Ei);
}

void rope_free(Man *m) {
    free(m->rope);
    m->rope = 0;
}
