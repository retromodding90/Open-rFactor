/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The damage of a car: the aero hits (spec_degats_ia 1), the dents of the hulls (spec_deformation), the hubs a hit
   moves (~Hub Damage), the parts torn off or half torn off (port choices) and launched as objects, the impacts' damage
   and the repairs. */
#include "physics.h"
#include "gamerand.h"

#include "common.h"
#include "deform.h"
#include "mbody.h"
#include "fsutil.h"
#include "garage.h"
#include "port.h"
#include "settings.h"
#include "spin.h"
#include "track.h"
#include "upfile.h"
#include "vehrefs.h"
#include "water.h"

#ifndef PHYS_HARNESS
#include "prof.h"
#endif

#include <float.h>
#include <math.h>
#include <stdarg.h>
#include <strings.h>

#include "simmath.h" /* last: the C library's transcendental functions are poisoned after it */
#include "simreal.h"

/* The simulation's evaluation at 53 bits on the PC, its exact and transcendental functions on the value as evaluated
   (simeval.h, PORT_AI_FLOAT_EVAL). */
#include "simeval.h"
#include "simvec.h"

#include "physics_internal.h"

/* The object's aero hit of size a (spec_degats_ia 1), every car's, the player's own object too: the drag ai_cd rises by
   0.225 a, held within 0.45 of its reference; past 0.15 over it, the mechanical state goes from 0 to 1 and the
   downforce halfway down to the damaged one (each such hit again), past 0.30 the damaged one; then the tables. */
void ai_aero_hit(Car *c, float a, float j, const float local[3], int surface) {
    float h;
    c->ai_cd += 0.225f * a;
    if (c->ai_cd > c->ai_cd0 + 0.45f) c->ai_cd = c->ai_cd0 + 0.45f;
    if (c->ai_cd > c->ai_cd0 + 0.15f) {
        if (c->ai_body && c->ai_mech == 0) {
            c->ai_mech = 1;
            mech_why(c, PHYS_MECH_DRAG, j, local, surface);
        }
        h = 0.5f * (c->ai_dfd + c->ai_df);
        if (h < c->ai_df) c->ai_df = h;
    }
    if (c->ai_cd > c->ai_cd0 + 0.30f) c->ai_df = c->ai_dfd;
    c->ai_redo = 1;
}

/* Bodywork share of aero damage: the constant lift and drag terms rise, each up to a fixed cap. */
static void aero_damage(Damage *d, int element, float a) {
    d->lift_add[element] = sim_fminf(0.25f, d->lift_add[element] + 0.23f * a);
    d->drag_add[element] = sim_fminf(0.20f, d->drag_add[element] + 0.18f * a);
}

/* The car's velocity and spin (world) as its 40 Hz state has them (the player's: coll_vel40, coll_avel40). */
static void car_vel_spin(const Car *c, float v[3], float w[3]) {
    if (v) {
        if (!c->ai_body) coll_vel40(c, v);
        else memcpy(v, c->vel, 3 * sizeof(float));
    }
    if (w) {
        if (!c->ai_body) coll_avel40(c, w);
        else memcpy(w, c->avel, 3 * sizeof(float));
    }
}

/* A piece comes off: its origin at the car's point local (car space) plus 0.2 x three draws of [-1, 1] (the game reads
   its table nu there; the port's damage draws stay its own: 2 u - 1); the car's axes; its velocity base + scale x three
   draws; its spin the car's (world; a wheel's with its own spin about the car's x) plus 2 x three draws. vel gets its
   velocity. The objects take it at once, with the car's grid key. */
static void part_launch(const Car *c, int type, int index, const float local[3], const float coll[7], const float base[3], float scale,
                        int wheel, float vel[3]) {
    float pos[3], spin[3];
    int k;
    sim_to_world(c->rot, local, pos);
    for (k = 0; k < 3; k++) pos[k] += c->pos[k] + 0.2f * tab_nu();
    for (k = 0; k < 3; k++) vel[k] = base[k] + scale * tab_nu();
    car_vel_spin(c, 0, spin);
    if (wheel >= 0) {
        for (k = 0; k < 3; k++) spin[k] -= c->w[wheel].omega * c->rot[k];
    }
    for (k = 0; k < 3; k++) spin[k] += 2.0f * tab_nu();
    if (g_objects && g_objects->launch && g_dmg_grid >= 0) g_objects->launch(g_dmg_grid, type, index, coll, pos, c->rot, vel, spin);
}

/* ---- The dents of the cars' hulls (spec_deformation; deform.h) ---- The game dents a car's body (for each deformable
   instance): the root instance's meshes, its CollTarget hull among them, whose moved vertices the other cars' segments
   meet (the game reads the mesh's vertices; the plane's normal and the spheres the test starts from are those of the
   load). Each car with a grid key keeps here its list of operations and, once a dent moved it, its hull's vertices and
   the port's grid over them; the operations go to the caller (phys_take_dent). Only the steps' thread runs the damage:
   the AI's passes on the workers never come here (tools/simscan.py). */
typedef struct DentHull {
    unsigned serial; /* the hull it dents (VehDef.hull_serial), 0 none */
    DeformList list;
    float *v;        /* its vertices, 0 while at rest */
    HullGrid g;
} DentHull;
static DentHull *g_dent;
static int g_dent_n;
float g_dent_clock;
#define DENT_Q 256
static PhysDent g_dent_q[DENT_Q];
static int g_dent_qn;

static const VehDef *def_at(int def) {
    return def > 0 && def < g_def_n && g_defs[def] ? g_defs[def] : &g_def0;
}

static void dent_hull_rest(DentHull *h) {
    free(h->v);
    h->v = 0;
    hull_grid_free(&h->g);
}

/* The hull's vertices of the car whose grid key is grid, when it is dented (and its grid in *g); else the rest's. */
const float *dent_hull_of(int grid, const VehDef *hd, const HullGrid **g) {
    if (grid >= 0 && grid < g_dent_n && g_dent[grid].v && g_dent[grid].serial == hd->hull_serial && g_dent[grid].g.start) {
        *g = &g_dent[grid].g;
        return g_dent[grid].v;
    }
    return hd->hull_v;
}

/* The plan of the hull's list done on its vertices: from the rest places if it goes back, then each operation; the grid
   made again over them; at rest again, the copy is given back. */
static void dent_hull_run(DentHull *h, const VehDef *hd, const DeformPlan *plan) {
    DeformSet set;
    int k, any = 0;
    if (!deform_plan_any(&h->list, plan)) return;
    if (!h->v) {
        h->v = malloc((size_t)hd->hull_vn * 3 * sizeof(float));
        if (!h->v) return;
        memcpy(h->v, hd->hull_v, (size_t)hd->hull_vn * 3 * sizeof(float));
    }
    set.n = hd->hull_vn;
    set.pos = h->v;
    set.stride = 3;
    set.rest = hd->hull_v;
    set.rest_stride = 3;
    set.lim2 = hd->hull_lim2;
    set.field_at = hd->hull_fat;
    set.field_v = hd->hull_fv;
    if (plan->reset) deform_reset(&set);
    for (k = plan->from; k < h->list.n; k++) {
        if (plan->t >= h->list.op[k].time) any += deform_apply(&hd->dset, 0, &set, &h->list.op[k]);
    }
    if (memcmp(h->v, hd->hull_v, (size_t)hd->hull_vn * 3 * sizeof(float)) == 0) {
        dent_hull_rest(h);
        return;
    }
    if (any || plan->reset || !h->g.start) {
        if (hull_grid_build(&h->g, h->v, hd->hull_vn, hd->hull_i, hd->hull_n) < 0) dent_hull_rest(h);
    }
}

/* An operation on the car c's body: its hull's list and vertices (the dent's point in the hull's frame, which sits at
   the CG plus R d, hull_o), and the caller's queue (the point as the model is drawn: car space). */
void dent_car(const Car *c, int type, const float local[3], const float vec[3]) {
    const VehDef *hd = def_at(c->def);
    int grid = c->grid_key, k;
    DeformOp op;
    memset(&op, 0, sizeof(op));
    op.type = type;
    op.time = g_dent_clock;
    if (grid < 0) return;
    if (type == DEFORM_DENT) {
        float o[3];
        for (k = 0; k < 3; k++) o[k] = c->cg[k] + c->pf_d[k];
        for (k = 0; k < 3; k++) {
            op.p[k] = local[k] - o[k];
            op.v[k] = vec[k];
        }
        /* |v| as the game measures it; a vector of length 0 makes no operation. */
        op.len = sqrtf(op.v[2] * op.v[2] + op.v[1] * op.v[1] + op.v[0] * op.v[0]);
        if (!(op.len > 0.0f)) return;
    }
    if (g_dent_qn < DENT_Q) {
        PhysDent *q = &g_dent_q[g_dent_qn++];
        q->grid = grid;
        q->type = type;
        q->time = op.time;
        for (k = 0; k < 3; k++) {
            q->p[k] = type == DEFORM_DENT ? local[k] : 0.0f;
            q->v[k] = op.v[k];
        }
    }
    if (hd->hull_n <= 0 || !hd->hull_lim2) return;
    if (grid >= g_dent_n) {
        int n = grid + 1 > 2 * g_dent_n ? grid + 1 : 2 * g_dent_n;
        DentHull *grown = realloc(g_dent, (size_t)n * sizeof(DentHull));
        if (!grown) return;
        memset(grown + g_dent_n, 0, (size_t)(n - g_dent_n) * sizeof(DentHull));
        g_dent = grown;
        g_dent_n = n;
    }
    {
        DentHull *h = &g_dent[grid];
        DeformPlan plan;
        if (h->serial != hd->hull_serial) {
            /* Another vehicle at that key: its own hull, from rest. */
            dent_hull_rest(h);
            deform_list_clear(&h->list);
            h->serial = hd->hull_serial;
        }
        deform_list_put(&h->list, &op, &plan);
        dent_hull_run(h, hd, &plan);
    }
}

void phys_dent_clock(float t) {
    g_dent_clock = t;
}

int phys_take_dent(PhysDent *out) {
    if (g_dent_qn <= 0) return 0;
    *out = g_dent_q[0];
    g_dent_qn--;
    memmove(g_dent_q, g_dent_q + 1, (size_t)g_dent_qn * sizeof(PhysDent));
    return 1;
}

void phys_dent_clear(void) {
    int i;
    for (i = 0; i < g_dent_n; i++) {
        dent_hull_rest(&g_dent[i]);
        deform_list_clear(&g_dent[i].list);
        g_dent[i].serial = 0;
    }
    g_dent_qn = 0;
}

void phys_dent_time(float t) {
    int i, d;
    for (i = 0; i < g_dent_n; i++) {
        DentHull *h = &g_dent[i];
        const VehDef *hd = 0;
        DeformPlan plan;
        if (!h->serial) continue;
        for (d = 0; d < g_def_n && !hd; d++) {
            if (g_defs[d] && g_defs[d]->hull_serial == h->serial) hd = g_defs[d];
        }
        if (!hd || hd->hull_n <= 0 || !hd->hull_lim2) continue;
        deform_list_to(&h->list, t, -1, &plan);
        dent_hull_run(h, hd, &plan);
    }
}

void phys_body_reset(void) {
    dent_car(&g_car, DEFORM_REPAIR, 0, 0);
}

int phys_dent_off(void) {
    const Car *c = &g_car;
    const VehDef *hd = def_at(c->def);
    const DentHull *h;
    int i, n = 0;
    if (c->grid_key < 0 || c->grid_key >= g_dent_n) return 0;
    h = &g_dent[c->grid_key];
    if (!h->v || h->serial != hd->hull_serial) return 0;
    for (i = 0; i < hd->hull_vn; i++) {
        const float *a = h->v + 3 * i, *b = hd->hull_v + 3 * i;
        n += a[0] != b[0] || a[1] != b[1] || a[2] != b[2];
    }
    return n;
}

void phys_dent_stats(int *cars, int *ops, unsigned *bytes) {
    int i;
    *cars = *ops = 0;
    *bytes = 0;
    for (i = 0; i < g_dent_n; i++) {
        const DentHull *h = &g_dent[i];
        const VehDef *hd = 0;
        int d;
        if (!h->serial) continue;
        *ops += h->list.n;
        if (!h->v) continue;
        for (d = 0; d < g_def_n && !hd; d++) {
            if (g_defs[d] && g_defs[d]->hull_serial == h->serial) hd = g_defs[d];
        }
        (*cars)++;
        if (!hd) continue;
        *bytes += (unsigned)hd->hull_vn * 12u;
        if (h->g.start) *bytes += (unsigned)(h->g.dim[0] * h->g.dim[1] * h->g.dim[2] + 1 + h->g.start[h->g.dim[0] * h->g.dim[1] * h->g.dim[2]]) * 4u;
    }
}

/* The radiator cover lost (after each DEBRIS piece that comes off, alone or with its wheel): on the player's car, once
   its cover piece is off, the radiator takes the last notch of its RadiatorRange (the value the preparation keeps at
   car +0x2264): the body's lift and drag and the water's cooling with that value. A setting given again (garage, pit
   menu) puts back the notch chosen, as the game's. */
static void cover_check(Car *c) {
    Damage *d = &c->dmg;
    PhysSetting *rs;
    if (c->ai_body || d->cover < 0 || !(d->present & (1u << (6 + d->cover))) || !d->part_off[2 + d->cover]) return;
    rs = phys_setting_find("BODYAERO.Radiator");
    c->radiator = rs && rs->count > 0 ? rs->base + rs->step * (float)(rs->count - 1)
                                       : hdv_f("BODYAERO", "RadiatorRange", 0, 0) + hdv_f("BODYAERO", "RadiatorRange", 1, 1) * (hdv_f("BODYAERO", "RadiatorRange", 2, 1) - 1.0f);
#if !PR_FLOAT
    if (rs && rs->count > 0) {
        c->pl_radiator = (float)rs->dbase == rs->base && (float)rs->dstep == rs->step ? rs->dbase + rs->dstep * (double)(rs->count - 1) : (double)c->radiator;
    } else {
        c->pl_radiator = hdv_pr("BODYAERO", "RadiatorRange", 0, 0) +
                         hdv_pr("BODYAERO", "RadiatorRange", 1, PR(1.0)) * (hdv_pr("BODYAERO", "RadiatorRange", 2, PR(1.0)) - PR(1.0));
    }
#endif
    body_aero_set(c);
}

/* ---- ~Hub Damage (port.h; PORTING "The deformation's suspension and hub (port choice)") ---- Not the game's: in
   rFactor a hit moves no hub; it bends the player's wheels only (toe and camber turned on the carrier) or tears a wheel
   off, and nothing changes a link, a spring, the rack or a brake. The port's rule for a wheel that stays on, the
   player's car's and the AI's: of the hit's x (the bend's measure, unbounded), the part a past ~Hub Damage From moves
   the hub for good. Its shift is ~Hub Shift a along the push across the car's floor (a wheel pushed back shortens that
   side's wheelbase, pushed in narrows the track), its length held to ~Hub Shift Limit; its turn ~Hub Turn a about the
   hit's moment about the hub, (r x n) / max(|r|, tyre radius), r from the hub to the hit, n the push (a hit ahead of
   the hub or behind it turns it in toe, one above or below it in camber), each held to ~Hub Turn Limit; its set the sum
   of the a. Past ~Hub Drag From the wheel rubs (hub_drag), past ~Hub Lock From it is locked. An AI car whose hub moved
   has to pit (mechanical state 1, as with a lost wing); any repair at the pits mends the hub with the body. No draw:
   the game's tables keep their sequence. Every change goes to the caller's queue (phys_take_hub) for the drawing and
   the replay. */
#define HUB_Q 64
static PhysHub g_hub_q[HUB_Q];
static int g_hub_qn;

static void hub_report(const Car *c) {
    PhysHub *q;
    int i, k;
    if (c->grid_key < 0 || g_hub_qn >= HUB_Q) return;
    q = &g_hub_q[g_hub_qn++];
    q->grid = c->grid_key;
    q->time = g_dent_clock;
    for (i = 0; i < 4; i++) {
        for (k = 0; k < 3; k++) q->shift[i][k] = (float)c->dmg.hub_shift[i][k];
        q->turn[i][0] = (float)c->dmg.hub_turn[i][0];
        q->turn[i][1] = (float)c->dmg.hub_turn[i][1];
        q->set[i] = c->dmg.hub_set[i];
    }
    q->semi = 0;
    q->cut = 0;
    for (i = 0; i < PHYS_PARTS; i++) {
        q->semi |= (unsigned)(c->dmg.part_semi[i] & 3u) << (2 * i);
        q->cut |= (unsigned)(c->dmg.part_cut[i] & 3u) << (2 * i);
    }
}

static void hub_hit(Car *c, int i, float x, const float local[3], const float dir[3], const float hub[3], float j, int surface) {
    Damage *d = &c->dmg;
    float a = x - g_hub.from, r[3], t[3], n, rl;
    int k;
    if (!(a > 0)) return;
    n = sqrtf(dir[0] * dir[0] + dir[2] * dir[2]);
    if (n > 1.0e-6f) {
        preal s2;
        d->hub_shift[i][0] += g_hub.shift * a * dir[0] / n;
        d->hub_shift[i][2] += g_hub.shift * a * dir[2] / n;
        s2 = d->hub_shift[i][0] * d->hub_shift[i][0] + d->hub_shift[i][2] * d->hub_shift[i][2];
        if (s2 > (preal)g_hub.shift_max * g_hub.shift_max) {
            preal f = (preal)g_hub.shift_max / PR_SQRT(s2);
            d->hub_shift[i][0] *= f;
            d->hub_shift[i][2] *= f;
        }
    }
    for (k = 0; k < 3; k++) r[k] = local[k] - hub[k];
    sim_cross3(r, dir, t);
    rl = sim_fmaxf(sqrtf(sim_dot3(r, r)), c->w[i].radius);
    if (rl > 1.0e-6f) {
        d->hub_turn[i][0] = PR_FMAX(-(preal)g_hub.turn_max, PR_FMIN((preal)g_hub.turn_max, d->hub_turn[i][0] + g_hub.turn * a * t[1] / rl));
        d->hub_turn[i][1] = PR_FMAX(-(preal)g_hub.turn_max, PR_FMIN((preal)g_hub.turn_max, d->hub_turn[i][1] + g_hub.turn * a * t[2] / rl));
    }
    d->hub_set[i] += a;
    /* An AI car whose hub moved has to pit, as with a lost wing (spec_degats_ia 1; the port's reason). */
    if (c->ai_body && c->ai_mech == 0) {
        c->ai_mech = 1;
        mech_why(c, PHYS_MECH_HUB, j, local, surface);
    }
    hub_report(c);
}

/* The torque wheel i's hub rubs with against its spin (N m, 0 none): from ~Hub Drag From up to the full pedal's brake
   torque at ~Hub Lock From (the AI's BrakeTorqueAI share, the player's BrakeTorque times its pressure share), then
   locked. */
float hub_drag(const Car *c, int i) {
    float e = c->dmg.hub_set[i], full;
    if (!(e > g_hub.drag) || !g_hub.on) return 0;
    if (e >= g_hub.lock) return HUB_LOCK_TORQUE;
    full = c->ai_body ? c->w[i].ai_brake : c->w[i].brake;
    return full * (e - g_hub.drag) / (g_hub.lock - g_hub.drag);
}

/* The hubs mended (a repair at the pits, phys_repair_body). */
void hub_mend(Car *c) {
    Damage *d = &c->dmg;
    int i, any = 0;
    for (i = 0; i < 4; i++) {
        any |= d->hub_set[i] != 0 || d->hub_shift[i][0] != 0 || d->hub_shift[i][2] != 0 || d->hub_turn[i][0] != 0 || d->hub_turn[i][1] != 0;
    }
    /* ~Part Half Torn Off: a hanging piece put back on its mounts too; ~Part Torn Off By The Air: its mounts and crease
       whole again, a wing's half torn off back on (as the game puts the wings back; a DEBRIS's half stays off, as a DEBRIS
       does). */
    for (i = 0; i < PHYS_PARTS; i++) any |= d->part_semi[i] != 0 || (i < 2 && d->part_cut[i] != 0);
    for (i = 0; i < PHYS_PARTS; i++) any |= d->part_hurt[i][0] != 0 || d->part_hurt[i][1] != 0 || d->part_hurt[i][2] != 0;
    if (!any) return;
    memset(d->hub_shift, 0, sizeof(d->hub_shift));
    memset(d->hub_turn, 0, sizeof(d->hub_turn));
    memset(d->hub_set, 0, sizeof(d->hub_set));
    memset(d->part_semi, 0, sizeof(d->part_semi));
    memset(d->part_wear, 0, sizeof(d->part_wear));
    memset(d->part_hurt, 0, sizeof(d->part_hurt));
    d->part_cut[0] = d->part_cut[1] = 0;
    hub_report(c);
}

/* ~Part Needs A Support (port.h): piece i, which no longer rests on the body, leaves as its own object from its place
   (its damage point, car space), with the car's velocity and spin there and its values (half of them when the air cut
   half of it away), as a half the air tears off (chunk_go): no draw of the game's tables. */
static void support_launch(Car *c, int i) {
    Damage *d = &c->dmg;
    float pos[3], v[3], w[3], cgw[3], arm[3], r[3], coll[7];
    int k;
    sim_to_world(c->rot, d->part_pos[i], pos);
    for (k = 0; k < 3; k++) pos[k] += c->pos[k];
    car_vel_spin(c, v, w);
    sim_to_world(c->rot, c->cg, cgw);
    for (k = 0; k < 3; k++) arm[k] = pos[k] - (cgw[k] + c->pos[k]);
    sim_cross3(w, arm, r);
    for (k = 0; k < 3; k++) v[k] += r[k];
    memcpy(coll, d->part_coll[i], sizeof(coll));
    if (d->part_cut[i])
        for (k = 0; k < 4; k++) coll[k] *= 0.5f;
    if (g_objects && g_objects->launch && g_dmg_grid >= 0) g_objects->launch(g_dmg_grid, i < 2 ? 4 : 5, i < 2 ? i : i - 2, coll, pos, c->rot, v, w);
}

/* A piece knocked off (the game's branch for the wings and the DEBRIS): off the car, a lost wing's AI state and
   downforce, the detached bits, its launch as an object, the radiator cover's check. The game's, its order kept; own:
   the port's (~Part Needs A Support: support_launch instead of the game's launch). */
static void part_go_as(Car *c, int i, float j, const float local[3], int surface, int own) {
    Damage *d = &c->dmg;
    float base[3] = {0.0f, 5.0f, 0.0f}, v[3];
    int k;
    d->part_off[i] = 1;
    d->sup_dirty = 1;
    if (i < 2) d->wing_off[i] = 1;
    /* A lost wing sends an AI car to the pits, and the object's downforce is the damaged one, the tables built again
       (spec_degats_ia 1). */
    if (i < 2) {
        if (c->ai_body && c->ai_mech == 0) {
            c->ai_mech = 1;
            mech_why(c, i == 0 ? PHYS_MECH_FRONT_WING : PHYS_MECH_REAR_WING, j, local, surface);
        }
        c->ai_df = c->ai_dfd;
        c->ai_redo = 1;
    }
    d->detached |= i == 0 ? PHYS_PART_FWING : i == 1 ? PHYS_PART_RWING : PHYS_PART_DEBRIS << (i - 2);
    /* A wing leaves at (2 u, 5 + 2 u, 2 u) m/s, a DEBRIS piece with 0.3 of the car's velocity too. */
    if (i >= 2 && !own) {
        car_vel_spin(c, v, 0);
        for (k = 0; k < 3; k++) base[k] += 0.3f * v[k];
    }
    if (own) {
        support_launch(c, i);
    } else if (d->part_cut[i]) {
        /* ~Part Torn Off By The Air: the half left on the car, its half of the piece's values. */
        float half[7];
        memcpy(half, d->part_coll[i], sizeof(half));
        for (k = 0; k < 4; k++) half[k] *= 0.5f;
        part_launch(c, i < 2 ? 4 : 5, i < 2 ? i : i - 2, d->part_pos[i], half, base, 2.0f, -1, v);
    } else {
        part_launch(c, i < 2 ? 4 : 5, i < 2 ? i : i - 2, d->part_pos[i], d->part_coll[i], base, 2.0f, -1, v);
    }
    if (i >= 2) cover_check(c);
    if (d->part_semi[i]) {
        d->part_semi[i] = 0;
        d->part_wear[i] = 0;
        hub_report(c);
    }
}

static void part_go(Car *c, int i, float j, const float local[3], int surface) {
    part_go_as(c, i, j, local, surface, 0);
}

/* ~Part Needs A Support (port.h; PORTING "Nothing hangs on nothing: pieces and panels without a support (port
   choice)"): once a piece came off (the game's, a half the air cut away, a DEBRIS gone with its wheel), every wing and
   DEBRIS still on that no longer reaches the body through what its halves rest on (PhysPartModel.support: the halves of
   the pieces they touch, the body; a piece's halves join at its crease) leaves too, the port's way (support_launch).
   A piece whose model gave nothing holds on its own (the game's). After the passes that take pieces off, so that the
   game's own tests and draws of the hit are all made first, on the steps' thread (the damage and the collision
   passes). */
static void support_check(Car *c) {
    Damage *d = &c->dmg;
    unsigned present = 0, held = 0, grow;
    int i, h;
    if (!d->sup_dirty) return;
    d->sup_dirty = 0;
    if (!g_hub.sup_on) return;
    for (i = 0; i < PHYS_PARTS; i++) {
        if (d->part_off[i] || !(d->present & (1u << (4 + i)))) continue;
        for (h = 0; h < 2; h++) {
            if (d->part_cut[i] == h + 1) continue;
            present |= PHYS_SUP_BIT(i, h);
            if (!(d->part_sup[i][0] | d->part_sup[i][1])) held |= PHYS_SUP_BIT(i, h);
        }
    }
    do {
        grow = held;
        for (i = 0; i < PHYS_PARTS; i++) {
            for (h = 0; h < 2; h++) {
                unsigned b = PHYS_SUP_BIT(i, h);
                if (!(present & b) || (grow & b)) continue;
                if ((d->part_sup[i][h] & (grow | PHYS_SUP_BODY)) || (grow & present & PHYS_SUP_BIT(i, 1 - h))) grow |= b;
            }
        }
        if (grow == held) break;
        held = grow;
    } while (1);
    for (i = 0; i < PHYS_PARTS; i++) {
        unsigned mine = present & (PHYS_SUP_BIT(i, 0) | PHYS_SUP_BIT(i, 1));
        if (!mine || (held & mine)) continue;
        part_go_as(c, i, 0.0f, d->part_pos[i], -1, 1);
    }
    d->sup_dirty = 0;
}

/* A wing's share still in its place: a half that hangs or is gone takes its half away. */
float wing_keep(const Damage *d, int e) {
    float k = 1.0f;
    if (d->part_semi[e]) k -= 0.5f;
    if (d->part_cut[e]) k -= 0.5f;
    return k;
}

/* ~Part Loss Changes The Car: an AI car's downforce toward its damaged one by the larger share a wing lost (a whole wing
   gone: the damaged one, the game's), the tables built again. */
static void wing_share_lost(Car *c) {
    const Damage *d = &c->dmg;
    float s = 0, target;
    int e;
    if (!g_hub.loss_on) return;
    for (e = 0; e < 2; e++) {
        if (d->part_off[e] || !(d->present & (1u << (4 + e)))) continue;
        if (1.0f - wing_keep(d, e) > s) s = 1.0f - wing_keep(d, e);
    }
    target = c->ai_df0 + s * (c->ai_dfd - c->ai_df0);
    if (target < c->ai_df) {
        c->ai_df = target;
        c->ai_redo = 1;
    }
}

/* A piece's halves and crease: the middle of half 1 (low) or 2 (high), or of its crease (0), car space; the half's
   length along the piece; the area one half shows the air. */
void piece_half(const Damage *d, int i, int half, float at[3], float *len, float *area) {
    const float *lo = d->part_box[i][0], *hi = d->part_box[i][1];
    float e[3];
    int ax = hi[0] - lo[0] >= hi[2] - lo[2] ? 0 : 2, k, a, b;
    for (k = 0; k < 3; k++) {
        at[k] = 0.5f * (lo[k] + hi[k]);
        e[k] = hi[k] - lo[k];
    }
    if (half) at[ax] += (half == 1 ? -0.25f : 0.25f) * e[ax];
    if (len) *len = 0.5f * e[ax];
    /* The plate: the piece's two longest sides, the half of one along its length. */
    a = e[0] >= e[1] && e[0] >= e[2] ? 0 : e[1] >= e[2] ? 1 : 2;
    b = a == 0 ? (e[1] >= e[2] ? 1 : 2) : a == 1 ? (e[0] >= e[2] ? 0 : 2) : (e[0] >= e[1] ? 0 : 1);
    if (area) *area = 0.5f * e[a] * e[b];
}

/* A hit's load at the piece's halves and crease (impact_damage: jd, its point, the damage radius squared), the share of
   the piece's threshold each took away. */
static void piece_hurt(Car *c, int i, float jd, const float local[3], float r2) {
    Damage *d = &c->dmg;
    int k, q;
    if (!g_hub.air_on || !(d->part_detach[i] > 0) || !(d->part_box[i][1][0] >= d->part_box[i][0][0])) return;
    for (q = 0; q < 3; q++) {
        float at[3], dd[3], d2;
        piece_half(d, i, q == 2 ? 0 : q + 1, at, 0, 0);
        for (k = 0; k < 3; k++) dd[k] = local[k] - at[k];
        d2 = sim_dot3(dd, dd);
        if (d2 >= r2) continue;
        d->part_hurt[i][q] = sim_fminf(1.0f, d->part_hurt[i][q] + jd * (1.0f - d2 / r2) / d->part_detach[i]);
    }
}

/* A force (N, world) on the car at a world point (absolute) for this collision pass: the player's as its collision
   pass's forces over the steps that follow, an AI car's at once (semi_drag's way). */
static void car_push(Car *c, const float cgw[3], const float at[3], const float f[3]) {
    float ra[3], tq[3];
    int k;
    for (k = 0; k < 3; k++) ra[k] = at[k] - (cgw[k] + c->pos[k]);
    sim_cross3(ra, f, tq);
    if (!c->ai_body) {
        float left = (float)c->ext_n / (float)COLL_STEPS;
        for (k = 0; k < 3; k++) {
            c->ext_f[k] = (c->ext_n > 0 ? c->ext_f[k] * left : 0) + f[k];
            c->ext_t[k] = (c->ext_n > 0 ? c->ext_t[k] * left : 0) + tq[k];
        }
        c->ext_n = COLL_STEPS;
    } else {
        float mm = coll_mass(c), tl[3], aw[3];
        for (k = 0; k < 3; k++) {
            c->vel[k] += f[k] / COLL_RATE / mm;
            tq[k] /= COLL_RATE;
        }
        for (k = 0; k < 3; k++) tl[k] = sim_dot3(c->rot + k * 3, tq)
            / (c->inertia0[k] > 1.0e-3f ? c->inertia0[k] : 1.0e-3f);
        sim_to_world(c->rot, tl, aw);
        for (k = 0; k < 3; k++) c->avel[k] += aw[k];
    }
}

/* The direction a hanging half hangs along from its crease, in the car's axes (semi_drag's: gravity and the air's drag
   rearward, 0.015 v^2 per unit mass), unit; 0 when none. */
static int semi_dir(const Car *c, float dir[3]) {
    float sp2 = sim_dot3(c->vel, c->vel), l;
    int k;
    for (k = 0; k < 3; k++) dir[k] = GRAVITY * -c->rot[3 * k + 1] + (k == 2 ? 0.015f * sp2 : 0.0f);
    l = sqrtf(sim_dot3(dir, dir));
    if (!(l > 1.0e-6f)) return 0;
    for (k = 0; k < 3; k++) dir[k] /= l;
    return 1;
}

/* ~Part Torn Off By The Air: piece i's hanging half tears off (its crease broke): its own object, launched from where it
   hangs, turned as it hangs (its rest turned from its length's way to the hanging direction about the crease), with the
   car's velocity and spin there and half the piece's values; no draw of the game's tables. The piece keeps its other
   half on its mounts. */
static void chunk_go(Car *c, int i) {
    Damage *d = &c->dmg;
    float mid[3], dir[3], d0[3] = {0, 0, 0}, at[3], len, coll[7], hang[9], rot[9], pos[3], v[3], w[3], ax3[3], s, cs;
    int h = d->part_semi[i], ax = d->part_box[i][1][0] - d->part_box[i][0][0] >= d->part_box[i][1][2] - d->part_box[i][0][2] ? 0 : 2, k, col;
    if (!h) return;
    piece_half(d, i, 0, mid, &len, 0);
    d0[ax] = h == 1 ? -1.0f : 1.0f;
    if (!semi_dir(c, dir)) memcpy(dir, d0, sizeof(dir));
    {
        /* Its end not under the ground at rest under the car (its wheels' contact points): there it lies on the ground,
           along its hanging way across the car. */
        float gy = 0, hz, want;
        for (k = 0; k < 4; k++) gy += 0.25f * (c->w[k].hub[1] - c->w[k].radius);
        want = (gy + 0.02f - mid[1]) / len;
        if (dir[1] < want && want < 0.0f) {
            float hd[3] = {dir[0], 0.0f, dir[2]};
            hz = sqrtf(sim_dot3(hd, hd));
            if (!(hz > 1.0e-3f)) {
                memcpy(hd, d0, sizeof(hd));
                hd[1] = 0;
                hz = 1.0f;
            }
            for (k = 0; k < 3; k++) dir[k] = hd[k] / hz * sqrtf(1.0f - want * want);
            dir[1] = want;
        } else if (want >= 0.0f) {
            memcpy(dir, d0, sizeof(dir));
        }
    }
    /* The turn from d0 to dir, about their cross product (each column: an axis of the car turned). */
    sim_cross3(d0, dir, ax3);
    s = sqrtf(sim_dot3(ax3, ax3));
    cs = sim_dot3(d0, dir);
    for (col = 0; col < 3; col++) {
        float e[3] = {0, 0, 0};
        e[col] = 1.0f;
        if (s > 1.0e-6f) {
            float u[3], ux[3], ud;
            for (k = 0; k < 3; k++) u[k] = ax3[k] / s;
            sim_cross3(u, e, ux);
            ud = sim_dot3(u, e);
            for (k = 0; k < 3; k++) hang[3 * col + k] = e[k] * cs + ux[k] * s + u[k] * ud * (1.0f - cs);
        } else {
            for (k = 0; k < 3; k++) hang[3 * col + k] = e[k];
        }
    }
    /* Where its middle hangs, and its axes, in the world. */
    for (k = 0; k < 3; k++) at[k] = mid[k] + 0.5f * len * dir[k];
    sim_to_world(c->rot, at, pos);
    for (k = 0; k < 3; k++) pos[k] += c->pos[k];
    for (col = 0; col < 3; col++) sim_to_world(c->rot, hang + 3 * col, rot + 3 * col);
    car_vel_spin(c, v, w);
    {
        float cgw[3], arm[3], r[3];
        sim_to_world(c->rot, c->cg, cgw);
        for (k = 0; k < 3; k++) arm[k] = pos[k] - (cgw[k] + c->pos[k]);
        sim_cross3(w, arm, r);
        for (k = 0; k < 3; k++) v[k] += r[k];
    }
    memcpy(coll, d->part_coll[i], sizeof(coll));
    for (k = 0; k < 4; k++) coll[k] *= 0.5f;
    d->part_cut[i] = (unsigned char)h;
    d->part_semi[i] = 0;
    d->part_wear[i] = 0;
    d->sup_dirty = 1;
    if (g_objects && g_objects->launch && g_dmg_grid >= 0)
        g_objects->launch(g_dmg_grid, i < 2 ? 4 : 5, (i < 2 ? i : i - 2) + PHYS_CHUNK * h, coll, pos, rot, v, w);
    /* A wing's half gone sends an AI car to the pits, as a wing gone (spec_degats_ia 1, the port's half). */
    if (i < 2 && c->ai_body && c->ai_mech == 0) {
        c->ai_mech = 1;
        mech_why(c, i == 0 ? PHYS_MECH_FRONT_WING : PHYS_MECH_REAR_WING, 0, mid, -1);
    }
    if (i < 2) wing_share_lost(c);
    hub_report(c);
}

/* ---- ~Part Half Torn Off (port.h; PORTING "Pieces half torn off and soft bodies (port choice)") ----
   Not the game's: a piece is on its car or a free object. The port's: a hit that leaves a wing or a DEBRIS on with a
   load past ~Part Half Torn Off From of its threshold breaks the mounts of the half of it nearer the hit (its halves
   across its longest side, the car's x or z); it then hangs from the other half, its free end at half its length from
   its middle, along gravity and the air's drag (0.015 v^2 per unit mass, rearward), in the car's axes. Below the ground
   under the car at rest (its wheels' contact points) that end drags: at each 40 Hz pass a friction of ~Part Drag
   Friction times its load (half its weight, more by 4,000 N/m of depth up to 5 cm) against the end's speed along the
   ground, on the car at that point (the player's car as its collision pass's impulses, an AI car at once), with sparks
   at the nearest feeler when it slides faster than 3.5 m/s. The friction impulse it took past what its threshold left
   (1 - From of it), or a second hit past the share, tears it off as the game's. No draw of the game's tables but the
   launch's, as the game's. The steps' thread only (the damage and the collision passes). */
static void semi_hit(Car *c, int i, float j, const float local[3], int surface) {
    Damage *d = &c->dmg;
    const float *lo = d->part_box[i][0], *hi = d->part_box[i][1];
    int ax;
    if (!(hi[0] >= lo[0])) return;
    if (d->part_semi[i] || d->part_cut[i]) {
        part_go(c, i, j, local, surface);
        return;
    }
    ax = hi[0] - lo[0] >= hi[2] - lo[2] ? 0 : 2;
    d->part_semi[i] = local[ax] < 0.5f * (lo[ax] + hi[ax]) ? 1 : 2;
    d->part_wear[i] = 0;
    if (i < 2) wing_share_lost(c);
    hub_report(c);
}

/* The dragging ends of the car's hanging pieces, at its collision pass (coll_pass: p its CG, v and w its 40 Hz
   velocities). */
/* ~Part Loss Changes The Car: the weight of what came off the car (a piece, the game's or the port's half of one) taken
   off it, a force up at its place, at each collision pass. */
static void semi_weight(Car *c) {
    Damage *d = &c->dmg;
    float cgw[3];
    int i, k, got = 0;
    for (i = 0; i < PHYS_PARTS; i++) {
        float m, at[3], atw[3], f[3] = {0, 0, 0};
        if (!(d->present & (1u << (4 + i))) || (!d->part_off[i] && !d->part_cut[i])) continue;
        m = d->part_coll[i][0] > 0 ? d->part_coll[i][0] : 10.0f;
        if (d->part_off[i]) {
            memcpy(at, d->part_pos[i], sizeof(at));
        } else {
            piece_half(d, i, d->part_cut[i], at, 0, 0);
            m *= 0.5f;
        }
        if (!got) {
            sim_to_world(c->rot, c->cg, cgw);
            got = 1;
        }
        sim_to_world(c->rot, at, atw);
        for (k = 0; k < 3; k++) atw[k] += c->pos[k];
        f[1] = m * GRAVITY;
        car_push(c, cgw, atw, f);
    }
}

/* ~Part Torn Off By The Air: the air on piece i's hanging half at this pass (p the car's CG, v and w its 40 Hz
   velocities, cgw its CG from its origin): the dynamic pressure of the half's own speed over its area, rearward, on the
   car at the half's middle where it hangs; the pull at its crease (that and the half's weight) and at the other half's
   mounts (with that half's weight too): past the weaker one's strength, the half (chunk_go) or the whole piece
   (part_go) goes. 1 when it went. */
static int semi_air(Car *c, int i, const float p[3], const float v[3], const float w[3], const float cgw[3]) {
    Damage *d = &c->dmg;
    float mid[3], len, area, dir[3], at[3], atw[3], r[3], u[3], ul, q, f[3] = {0, 0, 0}, m, wh, sh, sm, lh, lm;
    int h = d->part_semi[i], kept = h == 1 ? 1 : 0, k;
    piece_half(d, i, 0, mid, &len, &area);
    if (!semi_dir(c, dir)) return 0;
    for (k = 0; k < 3; k++) at[k] = mid[k] + 0.5f * len * dir[k];
    sim_to_world(c->rot, at, atw);
    for (k = 0; k < 3; k++) {
        atw[k] += c->pos[k];
        r[k] = atw[k] - p[k];
    }
    sim_cross3(w, r, u);
    for (k = 0; k < 3; k++) u[k] += v[k];
    ul = sqrtf(sim_dot3(u, u));
    q = 0.5f * PIECE_AIR_RHO * ul * ul;
    if (ul > 0.5f) {
        for (k = 0; k < 3; k++) f[k] = -q * area * u[k] / ul;
        car_push(c, cgw, atw, f);
    }
    m = d->part_coll[i][0] > 0 ? d->part_coll[i][0] : 10.0f;
    wh = 0.5f * m * GRAVITY;
    lh = sqrtf(f[0] * f[0] + (f[1] - wh) * (f[1] - wh) + f[2] * f[2]);
    lm = sqrtf(f[0] * f[0] + (f[1] - 2.0f * wh) * (f[1] - 2.0f * wh) + f[2] * f[2]);
    sh = g_hub.hinge_g * m * GRAVITY * (1.0f - d->part_hurt[i][2]);
    sm = g_hub.hinge_g * m * GRAVITY * (1.0f - d->part_hurt[i][kept]);
    if (sh <= sm && lh > sh) {
        chunk_go(c, i);
        return 1;
    }
    if (sm < sh && lm > sm) {
        part_go(c, i, lm / COLL_RATE, at, -1);
        return 1;
    }
    return 0;
}

void semi_drag(Car *c, const float p[3], const float v[3], const float w[3]) {
    Damage *d = &c->dmg;
    float gy = 0, cgw[3];
    int i, k, n = 0;
    /* ~Part Needs A Support: what rested on the pieces the last passes took off. */
    support_check(c);
    if (g_hub.loss_on) semi_weight(c);
    for (i = 0; i < PHYS_PARTS; i++) n += d->part_semi[i] && !d->part_off[i];
    if (!n) return;
    for (i = 0; i < 4; i++) gy += 0.25f * (c->w[i].hub[1] - c->w[i].radius);
    sim_to_world(c->rot, c->cg, cgw);
    for (i = 0; i < PHYS_PARTS; i++) {
        const float *lo = d->part_box[i][0], *hi = d->part_box[i][1];
        float mid[3], down[3], dir[3], e[3], ew[3], r[3], pv[3], vh[3], vl, l, len, sp2, m, pen, f, imp[3];
        int ax, best = -1;
        if (!d->part_semi[i] || d->part_off[i]) continue;
        if (g_hub.air_on && semi_air(c, i, p, v, w, cgw)) continue;
        ax = hi[0] - lo[0] >= hi[2] - lo[2] ? 0 : 2;
        for (k = 0; k < 3; k++) mid[k] = 0.5f * (lo[k] + hi[k]);
        len = 0.5f * (hi[ax] - lo[ax]);
        /* The free end: from the middle along the world's down in the car's axes and the air's drag rearward. */
        for (k = 0; k < 3; k++) down[k] = -c->rot[3 * k + 1];
        sp2 = sim_dot3(c->vel, c->vel);
        for (k = 0; k < 3; k++) dir[k] = GRAVITY * down[k] + (k == 2 ? 0.015f * sp2 : 0.0f);
        l = sqrtf(sim_dot3(dir, dir));
        if (!(l > 1.0e-6f)) continue;
        for (k = 0; k < 3; k++) e[k] = mid[k] + len * dir[k] / l;
        pen = gy - e[1];
        if (!(pen > 0)) continue;
        if (pen > 0.05f) pen = 0.05f;
        /* Its speed along the ground. */
        sim_to_world(c->rot, e, ew);
        for (k = 0; k < 3; k++) {
            ew[k] += c->pos[k];
            r[k] = ew[k] - p[k];
        }
        sim_cross3(w, r, pv);
        for (k = 0; k < 3; k++) pv[k] += v[k];
        memcpy(vh, pv, sizeof(vh));
        vh[1] = 0;
        vl = sqrtf(sim_dot3(vh, vh));
        if (!(vl > 0.5f)) continue;
        m = d->part_coll[i][0] > 0 ? d->part_coll[i][0] : 10.0f;
        f = g_hub.semi_mu * (0.5f * m * GRAVITY + 4000.0f * pen);
        for (k = 0; k < 3; k++) imp[k] = -f / COLL_RATE * vh[k] / vl;
        if (!c->ai_body) {
            float left = (float)c->ext_n / (float)COLL_STEPS, fo[3], tq[3], ra[3];
            for (k = 0; k < 3; k++) {
                fo[k] = COLL_RATE * imp[k];
                ra[k] = ew[k] - (cgw[k] + c->pos[k]);
            }
            sim_cross3(ra, fo, tq);
            for (k = 0; k < 3; k++) {
                c->ext_f[k] = (c->ext_n > 0 ? c->ext_f[k] * left : 0) + fo[k];
                c->ext_t[k] = (c->ext_n > 0 ? c->ext_t[k] * left : 0) + tq[k];
            }
            c->ext_n = COLL_STEPS;
        } else {
            float mm = coll_mass(c), tq[3], tl[3], aw[3], ra[3];
            for (k = 0; k < 3; k++) {
                c->vel[k] += imp[k] / mm;
                ra[k] = ew[k] - (cgw[k] + c->pos[k]);
            }
            sim_cross3(ra, imp, tq);
            for (k = 0; k < 3; k++) tl[k] = sim_dot3(c->rot + k * 3, tq)
                / (c->inertia0[k] > 1.0e-3f ? c->inertia0[k] : 1.0e-3f);
            sim_to_world(c->rot, tl, aw);
            for (k = 0; k < 3; k++) c->avel[k] += aw[k];
        }
        /* Sparks at the nearest feeler's place, the end's point, its sliding speed. */
        if (vl > 3.5f) {
            float bd = 3.4e38f, sv[3];
            for (k = 0; k < FEELER_MAX; k++) {
                float q[3], dq;
                int a;
                if (!(c->pf_on >> k & 1)) continue;
                for (a = 0; a < 3; a++) q[a] = c->pf[k][a] - (e[a] - c->cg[a]);
                dq = sim_dot3(q, q);
                if (dq < bd) {
                    bd = dq;
                    best = k;
                }
            }
            for (k = 0; k < 3; k++) sv[k] = 0.5f * vh[k] + (k == 1 ? 2.0f : 0.0f);
            if (best >= 0) fx_spark(best, ew, sv, 6, 8);
        }
        d->part_wear[i] += f / COLL_RATE;
        if (d->part_wear[i] > (1.0f - g_hub.semi_from) * d->part_detach[i]) {
            /* ~Part Torn Off By The Air: the dragging half goes alone, its crease torn. */
            if (g_hub.air_on) chunk_go(c, i);
            else part_go(c, i, f / COLL_RATE, e, -1);
        }
    }
}

int phys_take_hub(PhysHub *out) {
    if (g_hub_qn <= 0) return 0;
    *out = g_hub_q[0];
    g_hub_qn--;
    memmove(g_hub_q, g_hub_q + 1, (size_t)g_hub_qn * sizeof(PhysHub));
    return 1;
}

void phys_hub_clear(void) {
    g_hub_qn = 0;
}

/* Damage file [PHYSICAL] of one impulse j (N s) at a car-space point, the body pushed along dir (car space, unit):
   thresholds compare the impulse scaled by the Damage Multiplier (100 = real life), except AeroMin, which is checked
   before it. Parts within the damage radius of the impact are affected. report: the impact goes to phys_take_impact. */
void impact_damage(Car *c, float j, const float local[3], const float dir[3], int surface, int report) {
    Damage *d = &c->dmg;
    /* The player is spared with Invulnerability, or in the pit lane with Autopit on (spec_contact 16.11); an AI car
       never by the lane (its phases 1 and 3 are the caller's, g_ai_spared). */
    float mult = (!c->ai_body || c->pl_car) && (g_aid[PHYS_AID_INVULNERABLE] > 0 || (d->pit_lane && g_aid[PHYS_AID_AUTOPIT] > 0))
                     ? 0.0f
                     : settings_value("Damage Multiplier", settings_value("QUICK Damage Multiplier", 50.0f)) / 100.0f;
    float jd = j * mult;
    float radius = sim_fminf(d->radius_max, d->radius_add + d->radius_mult * jd);
    float r2 = radius * radius;
    PhysImpact im;
    int i, k, failures;
    memset(&im, 0, sizeof(im));
    memcpy(im.point, local, sizeof(im.point));
    memcpy(im.dir, dir, sizeof(im.dir));
    im.impulse = j;
    im.radius = radius;
    im.surface = surface;
    im.rec_kind = g_imp_kind;
    im.rec_id = g_imp_id;
    /* Aero is lost at the front, rear or middle by where along the car the hit was, and dents the body. */
    if (j > d->aero_min && jd > 0) {
        float a = sim_fminf(1.0f, jd * d->aero_div);
        float body = 0, wing = 0, diffuser = 0;
        int which;
        if (local[2] < -1.0f) {
            wing = 0.25f * a;
            body = 0.75f * a;
            which = 1;
        } else if (local[2] > 1.0f) {
            wing = 0.25f * a;
            diffuser = 0.75f * a;
            which = 2;
        } else {
            float u = tab_u();
            body = u * a;
            diffuser = (1.0f - u) * a;
            which = 0;
        }
        /* The object's own aero (for every car), then the player's model's only on a car in the player's physics
           (control type 0, +0x1FB0); a car under the AI's physics, the player's handed to it included, never takes the
           model's damage. */
        ai_aero_hit(c, a, j, local, surface);
        if (!c->ai_body) {
            if (which) aero_damage(d, which, wing);
            aero_damage(d, 0, body);
            d->diffuser_add = sim_fminf(0.40f, d->diffuser_add + 0.37f * diffuser);
        }
        im.deform = sqrtf(sim_fminf(1.0f, d->vert_mult * a));
        /* The dent of its body, every car: the impulse's direction times that length. */
        {
            float vec[3];
            for (k = 0; k < 3; k++) vec[k] = dir[k] * im.deform;
            dent_car(c, DEFORM_DENT, local, vec);
        }
    }
    /* Failure Rate 1, 2 and 3 all break an engine on a hit past Engine (spec_annexes_physique 2.8): its life (or an AI
       car's engine timer) goes to the smallest positive value, and the failure comes at the next step. */
    failures = failure_rate() != 0;
    if (jd > d->engine && failures) engine_hit(c);
    /* Pieces knocked off, each only while its instance is on the car (the race model has it, not taken off): the front
       wing, the rear wing, the 12 DEBRIS, then the wheels. A wing measures its distance d across the car's side profile
       (y, z), the others in 3-D; within the radius, its load is (1 - d^2 / R^2) J_d; past its threshold, a draw under
       its Random takes it off, and it becomes an object (part_launch). */
    for (i = 0; i < PHYS_PARTS && jd > 0; i++) {
        float dd[3], d2;
        if (d->part_off[i] || !(d->present & (1u << (4 + i)))) continue;
        /* ~Part Torn Off By The Air (port choice): what the hit's load took of its mounts' and crease's strength. */
        piece_hurt(c, i, jd, local, r2);
        for (k = 0; k < 3; k++) dd[k] = local[k] - d->part_pos[i][k];
        d2 = i < 2 ? dd[1] * dd[1] + dd[2] * dd[2] : sim_dot3(dd, dd);
        if (d2 < r2 && jd * (1.0f - d2 / r2) > d->part_detach[i] && tab_u() < d->part_random[i]) {
            part_go(c, i, j, local, surface);
        } else if (g_hub.semi_on && d2 < r2 && d->part_detach[i] > 0 && jd * (1.0f - d2 / r2) > g_hub.semi_from * d->part_detach[i]) {
            /* ~Part Half Torn Off (port choice): a hit past its share of the piece's threshold that left it on breaks the
               mounts of its half nearer the hit; a second such hit, the others: the piece goes as the game's. */
            semi_hit(c, i, j, local, surface);
        }
    }
    for (i = 0; i < 4 && jd > 0; i++) {
        float dd[3], d2, load, hub[3];
        if (d->wheel_off[i] || !(d->present & (1u << i))) continue;
        /* The wheel's point of the 40 Hz state (its centre with the suspension's height, spec_contact 16.5). */
        wheel40(c, i, hub);
        for (k = 0; k < 3; k++) dd[k] = local[k] - hub[k];
        d2 = sim_dot3(dd, dd);
        if (d2 >= r2) continue;
        load = jd * (1.0f - d2 / r2);
        if (load > d->wheel_bend) {
            /* Torn off past both WheelBend and WheelDetach, WheelRandom of the time (spec_annexes_physique 7.4). */
            if (load > d->wheel_detach && tab_u() < d->wheel_random) {
                static const float up[3] = {0.0f, 5.0f, 0.0f};
                float wv[3];
                int n;
                d->wheel_off[i] = 1;
                d->detached |= PHYS_PART_WHEEL << i;
                part_launch(c, 3, i, hub, d->wheel_coll[i], up, 2.0f, i, wv);
                if (c->ai_body) {
                    /* An AI car is out, the accident its reason (spec_degats_ia 1). */
                    c->ai_mech = 2;
                    mech_why(c, PHYS_MECH_WHEEL, j, local, surface);
                    if (!c->dnf_reason) c->dnf_reason = 6;
                }
                /* A driven wheel torn off breaks the engine as a hit does (spec_annexes_physique 2.8). */
                if (c->w[i].driven && failures) engine_hit(c);
                /* The DEBRIS its SuspIns names go with it, each at half the wheel's launch velocity plus u. */
                for (n = 0; n < PHYS_PARTS - 2; n++) {
                    float half[3], v[3];
                    if (!(d->wheel_debris[i] & (1u << n)) || d->part_off[2 + n] || !(d->present & (1u << (6 + n)))) continue;
                    d->part_off[2 + n] = 1;
                    d->sup_dirty = 1;
                    d->detached |= PHYS_PART_DEBRIS << n;
                    cover_check(c);
                    for (k = 0; k < 3; k++) half[k] = 0.5f * wv[k];
                    part_launch(c, 5, n, d->part_pos[2 + n], d->part_coll[2 + n], half, 1.0f, -1, v);
                }
            } else {
                if (!c->ai_body && d->wheel_detach > d->wheel_bend) {
                    /* The player's wheels only bend (spec_contact 11.1). Bent (spec_annexes_physique 7.5): x = (load -
                       WheelBend) / (WheelDetach - WheelBend) up to 1, theta = 5 x degrees at an angle phi = u pi, sigma
                       sin phi theta on the toe (+ for wheels 0 and 3) and cos phi theta on the camber, each held within 10
                       degrees; past 0.015 rad of bends the suspension is the retirement reason (4). */
                    float amount = sim_fminf(1.0f, (load - d->wheel_bend) / (d->wheel_detach - d->wheel_bend));
                    preal theta = amount * WHEEL_BEND_MAX, phi = tab_u() * PR(3.141592653589793);
                    preal toe_sign = i == 0 || i == 3 ? PR(1.0) : PR(-1.0);
                    d->bend[i] = PR_FMAX(-WHEEL_BEND_LIMIT, PR_FMIN(WHEEL_BEND_LIMIT, d->bend[i] + toe_sign * PR_SIN(phi) * theta));
                    d->bend_camber[i] = PR_FMAX(-WHEEL_BEND_LIMIT, PR_FMIN(WHEEL_BEND_LIMIT, d->bend_camber[i] + PR_COS(phi) * theta));
                    d->bend_sum[i] += theta;
                    if (d->bend_sum[i] > PR(0.015) && !c->dnf_reason) c->dnf_reason = 4;
                }
                /* ~Hub Damage (port choice): a wheel that stays on, the player's or the AI's, on the bend's own measure. */
                if (g_hub.on && d->wheel_detach > d->wheel_bend)
                    hub_hit(c, i, (load - d->wheel_bend) / (d->wheel_detach - d->wheel_bend), local, dir, hub, j, surface);
            }
        }
        {
            /* The cut, tried for every wheel within the radius, the one just torn off too; only the player's goes flat. */
            const float *cut = g_dmg_kind == 4 || g_dmg_kind == 5 ? d->cut_sharp : d->cut_dull;
            if (load > cut[0] && tab_u() < cut[1] && !c->ai_body) d->flat[i] = 1;
        }
    }
    /* ~Part Needs A Support: what rested on the pieces this hit took off. */
    support_check(c);
    if (report && d->out_n < IMPACT_Q) d->out[d->out_n++] = im;
}

int phys_take_impact(PhysImpact *out) {
    Damage *d = &g_car.dmg;
    if (d->out_n <= 0) return 0;
    *out = d->out[0];
    d->out_n--;
    memmove(d->out, d->out + 1, (size_t)d->out_n * sizeof(d->out[0]));
    return 1;
}

int phys_take_detached(void) {
    int bits = g_car.dmg.detached;
    g_car.dmg.detached = 0;
    return bits;
}

void phys_scrape(float *force, float *speed) {
    *force = g_car.dmg.scrape_force;
    *speed = g_car.dmg.scrape_speed;
}

void phys_repair(void) {
    Damage *d = &g_car.dmg;
    int i, any = 0;
    /* The port's hubs and pieces (~Hub Damage, ~Part Half Torn Off, ~Part Torn Off By The Air) that the reload mends:
       their change goes to the caller's queue (phys_take_hub) as a pit repair's does (hub_mend), so that the car drawn
       and the replay have them mended from this moment on. */
    for (i = 0; i < 4; i++) {
        any |= d->hub_set[i] != 0 || d->hub_shift[i][0] != 0 || d->hub_shift[i][2] != 0 || d->hub_turn[i][0] != 0 || d->hub_turn[i][1] != 0;
    }
    for (i = 0; i < PHYS_PARTS; i++) any |= d->part_semi[i] != 0 || d->part_cut[i] != 0;
    memset(d->lift_add, 0, sizeof(d->lift_add));
    memset(d->drag_add, 0, sizeof(d->drag_add));
    d->diffuser_add = 0;
    memset(d->bend_camber, 0, sizeof(d->bend_camber));
    d->engine_dead = 0;
    g_car.eng_full_off = 0;
    memset(d->part_off, 0, sizeof(d->part_off));
    memset(d->wing_off, 0, sizeof(d->wing_off));
    memset(d->wheel_off, 0, sizeof(d->wheel_off));
    memset(d->flat, 0, sizeof(d->flat));
    memset(d->bend, 0, sizeof(d->bend));
    memset(d->bend_sum, 0, sizeof(d->bend_sum));
    memset(d->ai_rh, 0, sizeof(d->ai_rh));
    memset(d->hub_shift, 0, sizeof(d->hub_shift));
    memset(d->hub_turn, 0, sizeof(d->hub_turn));
    memset(d->hub_set, 0, sizeof(d->hub_set));
    memset(d->part_semi, 0, sizeof(d->part_semi));
    memset(d->part_wear, 0, sizeof(d->part_wear));
    memset(d->part_cut, 0, sizeof(d->part_cut));
    memset(d->part_hurt, 0, sizeof(d->part_hurt));
    d->out_n = 0;
    d->detached = 0;
    g_car.ai_cd = g_car.ai_cd0;
    g_car.ai_df = g_car.ai_df0;
    g_car.ai_redo = 1;
    g_car.ai_mech = 0;
    memset(&g_car.ai_why, 0, sizeof(g_car.ai_why));
    if (any) hub_report(&g_car);
}
