/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* Loading a vehicle (phys_load, phys_def_load): the collision hull and the feelers of its race model, its damage
   file, the upgrades merged into its HDV (spec_physique_inventaire 3.3), the track's VehicleConfig and TrackConfig
   files, and the definitions kept for each vehicle of the session. */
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

/* The collision hull of the definition's race model (spec_contact 16.2), taken at the load: its vertices and triangles,
   and the port's grid that finds the triangles a segment may cut (a triangle in every cell its box, widened by 0.1 mm,
   meets; each cell's list in the triangles' order). */
#define HULL_DIM 48
static void def_hull_free(VehDef *d);
static void hull_tri_box(const HullGrid *g, const float *v, const int *ix, int c0[3], int c1[3]) {
    int k, j;
    for (k = 0; k < 3; k++) {
        float lo = v[(size_t)ix[0] * 3 + k], hi = lo;
        for (j = 1; j < 3; j++) {
            float x = v[(size_t)ix[j] * 3 + k];
            if (x < lo) lo = x;
            if (x > hi) hi = x;
        }
        c0[k] = (int)floorf((lo - 1.0e-4f - g->lo[k]) / g->cell[k]);
        c1[k] = (int)floorf((hi + 1.0e-4f - g->lo[k]) / g->cell[k]);
        if (c0[k] < 0) c0[k] = 0;
        if (c1[k] >= g->dim[k]) c1[k] = g->dim[k] - 1;
    }
}

void hull_grid_free(HullGrid *g) {
    free(g->start);
    free(g->items);
    g->start = g->items = 0;
}

/* The grid over the vertices v (vn of them) of the triangles idx (tn): its cells, -1 without memory. */
int hull_grid_build(HullGrid *g, const float *v, int vn, const int *idx, int tn) {
    float hi[3];
    int i, k, cells = 1, pass;
    hull_grid_free(g);
    for (k = 0; k < 3; k++) g->lo[k] = hi[k] = v[k];
    for (i = 1; i < vn; i++) {
        for (k = 0; k < 3; k++) {
            float x = v[(size_t)i * 3 + k];
            if (x < g->lo[k]) g->lo[k] = x;
            if (x > hi[k]) hi[k] = x;
        }
    }
    for (k = 0; k < 3; k++) {
        float ext = hi[k] - g->lo[k];
        int n = (int)ceilf(ext / 0.1f);
        g->dim[k] = n < 1 ? 1 : n > HULL_DIM ? HULL_DIM : n;
        g->cell[k] = ext > 1.0e-3f ? ext / (float)g->dim[k] : 1.0e-3f;
        cells *= g->dim[k];
    }
    g->start = calloc((size_t)cells + 1, sizeof(int));
    if (!g->start) return -1;
    /* Two passes: the count of each cell, then its triangles in their order. */
    for (pass = 0; pass < 2; pass++) {
        int *fill = 0;
        if (pass == 1) {
            for (i = 0; i < cells; i++) g->start[i + 1] += g->start[i];
            g->items = malloc((size_t)(g->start[cells] > 0 ? g->start[cells] : 1) * sizeof(int));
            fill = malloc((size_t)cells * sizeof(int));
            if (!g->items || !fill) {
                free(fill);
                hull_grid_free(g);
                return -1;
            }
            memcpy(fill, g->start, (size_t)cells * sizeof(int));
        }
        for (i = 0; i < tn; i++) {
            int c0[3], c1[3], x, y, z;
            hull_tri_box(g, v, idx + (size_t)i * 3, c0, c1);
            for (x = c0[0]; x <= c1[0]; x++) {
                for (y = c0[1]; y <= c1[1]; y++) {
                    for (z = c0[2]; z <= c1[2]; z++) {
                        int cell = (x * g->dim[1] + y) * g->dim[2] + z;
                        if (pass == 0) g->start[cell + 1]++;
                        else g->items[fill[cell]++] = i;
                    }
                }
            }
        }
        free(fill);
    }
    return cells;
}

static unsigned g_hull_serial;

static void def_hull_take(VehDef *d) {
    SpinHull h;
    float hi[3], c[3];
    int i, k, cells;
    def_hull_free(d);
    if (spin_body_hull(d->body, &h) <= 0 || !h.verts || !h.idx || h.vert_count <= 0) return;
    d->hull_v = malloc((size_t)h.vert_count * 3 * sizeof(float));
    d->hull_i = malloc((size_t)h.tri_count * 3 * sizeof(int));
    if (!d->hull_v || !d->hull_i) {
        def_hull_free(d);
        return;
    }
    memcpy(d->hull_v, h.verts, (size_t)h.vert_count * 3 * sizeof(float));
    for (i = 0; i < h.tri_count * 3; i++) {
        int v = h.idx[i];
        d->hull_i[i] = v >= 0 && v < h.vert_count ? v : 0;
    }
    d->hull_vn = h.vert_count;
    d->hull_n = h.tri_count;
    d->hull_meshes = h.mesh_count;
    d->hull_serial = __atomic_add_fetch(&g_hull_serial, 1u, __ATOMIC_RELAXED); /* threads that prepare cars too */
    cells = hull_grid_build(&d->hull_g, d->hull_v, d->hull_vn, d->hull_i, d->hull_n);
    if (cells < 0) {
        def_hull_free(d);
        return;
    }
    for (k = 0; k < 3; k++) {
        hi[k] = d->hull_g.lo[k] + d->hull_g.cell[k] * (float)d->hull_g.dim[k];
        c[k] = 0.5f * (d->hull_g.lo[k] + hi[k]);
    }
    d->hull_kib = (int)(((size_t)h.vert_count * 12 + (size_t)h.tri_count * 12 + ((size_t)cells + 1 + (size_t)d->hull_g.start[cells]) * 4 + 1023) / 1024);
    for (i = 0; i < h.tri_count; i++) {
        /* The winding's check for the log: faces that look away from the middle of the hull's box. */
        const int *ix = d->hull_i + (size_t)i * 3;
        const float *a = d->hull_v + (size_t)ix[0] * 3, *b = d->hull_v + (size_t)ix[1] * 3, *e = d->hull_v + (size_t)ix[2] * 3;
        float e1[3], e2[3], n[3], g[3];
        for (k = 0; k < 3; k++) {
            e1[k] = e[k] - a[k];
            e2[k] = b[k] - a[k];
            g[k] = (a[k] + b[k] + e[k]) / 3.0f - c[k];
        }
        n[0] = e1[1] * e2[2] - e1[2] * e2[1];
        n[1] = e1[2] * e2[0] - e1[0] * e2[2];
        n[2] = e1[0] * e2[1] - e1[1] * e2[0];
        if (g[0] * n[0] + g[1] * n[1] + g[2] * n[2] > 0) d->hull_out++;
    }
}

/* The hull's vertex limits and the ForceFieldSpheres' vertices (on the root instance, whose meshes the hull is), once
   the damage file is read (load_damage). */
static void def_hull_limits(VehDef *d) {
    int i;
    free(d->hull_lim2);
    free(d->hull_fat);
    free(d->hull_fv);
    d->hull_lim2 = 0;
    d->hull_fat = d->hull_fv = 0;
    if (d->hull_vn <= 0 || !d->hull_v) return;
    d->hull_lim2 = malloc((size_t)d->hull_vn * sizeof(float));
    if (!d->hull_lim2) return;
    for (i = 0; i < d->hull_vn; i++) d->hull_lim2[i] = deform_limit2(&d->dset, d->hull_v + (size_t)i * 3);
    if (deform_field_lists(&d->dset, d->hull_v, 3, d->hull_lim2, d->hull_vn, &d->hull_fat, &d->hull_fv) < 0) {
        free(d->hull_lim2);
        d->hull_lim2 = 0;
    }
}

static void feel_max(float *v, float a, float b, float c, int most) {
    /* The extreme of three along x or z: the largest (most) or the smallest. */
    float m = a;
    if (most ? b > m : b < m) m = b;
    if (most ? c > m : c < m) m = c;
    *v = m;
}

/* The game's 13 feelers relative to the CG (spec_contact 3.1 and 13.4, spec_collisions_joueur 4.1), into
   f[k] with the bits of info->on. d is the model's origin seen from the CG: an HDV value and a point of the model are
   both points of the model's frame, and both get d.
   - An HDV value that is not (0, 0, 0): value + d; FeelersAtCGHeight (default 1) puts the corner and side feelers 0-7
     at the CG's height. FeelerOffset is not a key of the game.
   - A missing or (0, 0, 0) one is generated from the race model (SpinFeelShape, in the model's frame, which is the car
     space): a point p of the model gives p + d. FeelerFlags (default 0):
     1 the corners drawn 62 % of the way to the box's corner, 2 the corners and sides 1.5 cm low, 4 the corners 6 cm
     and the sides 7 cm wider and the top feelers higher (front ones 0.2 m and 0.25 m forward, rear ones 0.4 m), 8 other
     directions for the top feelers.
     - corners 0-3: x the widest of the root, the tyre and (front) FWING along the corner's direction, z the furthest
       of the root and the tyre (front: of FWING and the tyre when there is a FWING), at the CG's height;
     - front, rear, right, left 4-7: the root's box on the CG's axis, at the CG's height;
     - top front 8, 9: the root's highest point leaning (-0.1 or 0.1) sideways, (-0.5 or 0.5) and forward with flag 8;
     - top rear 10, 11: the same leaning rearwards (0.8), or RWING's when it reaches further (then their contacts are
       ignored once the rear wing has fallen, coll_pass);
     - bottom 12: half way from the CG down to the root's box.
   - Without a race model a missing feeler stays off (the harness, which lends the wheels).
   R_max = max |f|. */
void make_feelers(const SpinFeelShape *s, const float d[3], float f[FEELER_MAX][3], FeelInfo *info) {
    int at_cg = (int)hdv_f(0, "FeelersAtCGHeight", 0, 1.0f);
    unsigned flags = (unsigned)hdv_f(0, "FeelerFlags", 0, 0);
    int i, k;
    memset(info, 0, sizeof(*info));
    for (i = 0; i < (int)(sizeof(k_feelers) / sizeof(k_feelers[0])) && i < FEELER_MAX; i++) {
        const Kv *kv = kv_find(D->hdv, D->hdv_count, 0, k_feelers[i]);
        float *v = f[i];
        memset(v, 0, 3 * sizeof(float));
        if (kv && kv->n >= 3 && !(kv->v[0] == 0 && kv->v[1] == 0 && kv->v[2] == 0)) {
            for (k = 0; k < 3; k++) v[k] = kv->v[k] + d[k];
            if (at_cg && i < 8) v[1] = 0;
            info->read++;
        } else if (s && s->ok) {
            if (i < 4) {
                /* The game's search along (+-1, 0, -+1): the root, the tyre, FWING for a front corner. */
                const float *b = s->body[i];
                const float *w = s->tyre_on[i] ? s->tyre[i] : b;
                const float *fw = i < 2 && s->fwing_on ? s->fwing[i] : b;
                int left = i == 0 || i == 2;
                float x, z;
                feel_max(&x, b[0], w[0], fw[0], left);
                /* With a FWING, a front corner's reach forward is FWING's or the tyre's: the root's is not counted. */
                if (i < 2) z = sim_fminf(s->fwing_on ? fw[2] : b[2], w[2]);
                else z = sim_fmaxf(b[2], w[2]);
                v[0] = x + d[0];
                v[2] = z + d[2];
                if (flags & 1u) {
                    float tx = (left ? s->hi[0] : s->lo[0]) + d[0];
                    float tz = (i < 2 ? s->lo[2] : s->hi[2]) + d[2];
                    v[0] = (float)((double)v[0] * 0.38f + (double)tx * 0.62f);
                    v[2] = (float)((double)v[2] * 0.38f + (double)tz * 0.62f);
                }
                if (flags & 2u) v[1] = -0.015f;
                if (flags & 4u) v[0] = left ? v[0] + 0.06f : v[0] - 0.06f;
            } else if (i < 8) {
                if (i == 4) v[2] = s->lo[2] + d[2];
                else if (i == 5) v[2] = s->hi[2] + d[2];
                else if (i == 6) v[0] = s->lo[0] + d[0];
                else v[0] = s->hi[0] + d[0];
                if (flags & 2u) v[1] -= 0.015f;
                if (flags & 4u) {
                    if (i == 6) v[0] -= 0.07f;
                    else if (i == 7) v[0] += 0.07f;
                }
            } else if (i < 12) {
                int front = i < 10, dir = (front ? 4 : 8) + ((flags & 8u) ? 2 : 0) + (i & 1);
                const float *p = s->body[dir];
                if (!front && s->rwing_on && s->rwing_reach[dir - 8] > s->body_reach[dir]) {
                    p = s->rwing[dir - 8];
                    info->wing = 1;
                }
                for (k = 0; k < 3; k++) v[k] = p[k] + d[k];
                if (flags & 4u) {
                    if (front) {
                        v[2] -= 0.25f;
                        v[1] += 0.2f;
                    } else {
                        v[1] += 0.4f;
                    }
                }
            } else {
                v[1] = 0.5f * (s->lo[1] + d[1]);
            }
            info->gen |= 1u << i;
        } else {
            continue;
        }
        info->on |= 1u << i;
        info->rmax = sim_fmaxf(info->rmax, sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]));
    }
}

/* The log's line on a car's feelers (phys_def_feelers_note): how many the HDV gave and how many the model; none at all
   is said loudly, the car would cross every wall. */
void feel_note(const SpinFeelShape *s, const FeelInfo *fi, unsigned flags) {
    int n = 0, i, tyres = 0;
    for (i = 0; i < FEELER_MAX; i++) n += (fi->on >> i) & 1u;
    for (i = 0; i < 4; i++) tyres += s->tyre_on[i];
    if (!n) {
        snprintf(D->feel_note, sizeof(D->feel_note), "feelers: NONE (none in the HDV, %s): the car goes through the walls",
                 s->ok ? "none generated" : "no race model to generate them");
        return;
    }
    snprintf(D->feel_note, sizeof(D->feel_note),
             "feelers: %d of 13, %d read in the HDV, %d generated (%s: %d wheels, FWING %d, RWING %d%s), FeelerFlags %u, R_max %.3f m",
             n, fi->read, n - fi->read, s->ok ? "race model" : "no race model", tyres, s->fwing_on, s->rwing_on,
             fi->wing ? ", rear roof on the wing" : "", flags, fi->rmax);
}

const char *phys_def_feelers_note(int def) {
    const VehDef *d = def > 0 && def < g_def_n && g_defs[def] ? g_defs[def] : &g_def0;
    return d->feel_note;
}

int phys_def_feelers(int def, int *read, int *generated, int *on_wing, int *model) {
    const VehDef *d = def > 0 && def < g_def_n && g_defs[def] ? g_defs[def] : &g_def0;
    int n = 0, g = 0, i;
    for (i = 0; i < FEELER_MAX; i++) {
        n += (d->feel_on >> i) & 1u;
        g += (d->feel_gen >> i) & 1u;
    }
    if (read) *read = d->feel_read;
    if (generated) *generated = g;
    if (on_wing) *on_wing = d->feel_wing;
    if (model) *model = d->shape.ok;
    return n;
}

void load_feelers(void) {
    Car *c = &g_car;
    const PlayerAero *a = &c->pa;
    float o[3], d[3];
    FeelInfo fi;
    int i, k;
    /* The game's feelers for the collision pass (make_feelers), relative to the setup's CG. The model's origin seen
       from the CG: GraphicalOffset x and z less the CG's, and in height GraphicalOffset.y less the CG's height over the
       reference plane (d = (GOx - CGx, -CGy, GOz - CGz) in the model's frame, where the plane lies at -GOy; o.y is the
       plane here). */
    for (k = 0; k < 3; k++) o[k] = 0.5f * (a->mf[k] + a->mr[k]);
    d[0] = c->go[0] - c->cg[0];
    d[1] = c->go[1] - (c->cg[1] - o[1]);
    d[2] = c->go[2] - c->cg[2];
    make_feelers(&D->shape, d, c->pf, &fi);
    c->pf_on = fi.on;
    c->pf_rmax = fi.rmax;
    c->pf_wing = fi.wing;
    memcpy(c->pf_d, d, sizeof(c->pf_d));
    D->feel_on = fi.on;
    D->feel_gen = fi.gen;
    D->feel_read = fi.read;
    D->feel_wing = fi.wing;
    feel_note(&D->shape, &fi, (unsigned)hdv_f(0, "FeelerFlags", 0, 0));
    {
        /* Its collision hull on the same line: what the other cars' feelers meet (spec_contact 16.2). */
        size_t len = strlen(D->feel_note);
        if (D->hull_n > 0)
            snprintf(D->feel_note + len, sizeof(D->feel_note) - len, "; hull: %d triangles CollTarget (%d meshes, %d facing outwards, %d KiB)",
                     D->hull_n, D->hull_meshes, D->hull_out, D->hull_kib);
        else
            snprintf(D->feel_note + len, sizeof(D->feel_note) - len, "; hull: NONE (no CollTarget mesh at the root): the others do not touch it");
    }
    /* The car's box for the other cars and the AI (phys_box): each HDV feeler as the file gives it, the corner and side
       ones at the CG's height (FeelersAtCGHeight, default 1); a generated one where an HDV value would give it (f - d).
       Without a race model, a (0, 0, 0) value stays as the file gives it. */
    {
        int at_cg = (int)hdv_f(0, "FeelersAtCGHeight", 0, 1.0f);
        c->feeler_count = 0;
        for (i = 0; i < (int)(sizeof(k_feelers) / sizeof(k_feelers[0])) && i < FEELER_MAX; i++) {
            const Kv *kv = kv_find(D->hdv, D->hdv_count, 0, k_feelers[i]);
            float *f;
            if ((fi.gen >> i) & 1u) {
                f = c->feeler[c->feeler_count++];
                for (k = 0; k < 3; k++) f[k] = c->pf[i][k] - d[k];
                continue;
            }
            if (!kv || kv->n < 3) continue;
            f = c->feeler[c->feeler_count++];
            for (k = 0; k < 3; k++) f[k] = kv->v[k];
            if (at_cg && i < 8) f[1] = c->cg[1];
        }
    }
}


static float dmg_f(const char *key, int idx, float fallback) {
    return kv_value(D->dmg_kv, D->dmg_count, "PHYSICAL", key, idx, fallback);
}

/* GearFile, DamageFile and PhysicalModelFile in session (spec_shared 1.1.2): every line of the key in the merged HDV,
   in any section and in file order; a line whose file is not found is passed over (an upgrade naming a missing file
   keeps the base HDV's), so the last one found wins. shown gets the last name written, with its extension, for the
   notes ("" when no line names a file). */
static int hdv_last_found(const char *hdv_dir, const char *key, const char *ext, char *path, size_t cap, char *shown, size_t scap) {
    int i, found = 0;
    shown[0] = 0;
    for (i = 0; i < D->hdv_count; i++) {
        const Kv *k = &D->hdv[i];
        char p[320];
        if (k->op || !k->str[0] || strcasecmp(k->key, key) != 0) continue;
        vref_with_ext(k->str, ext, shown, scap);
        if (find_from_hdv(hdv_dir, k->str, ext, p, sizeof(p))) {
            str_copy(path, cap, p);
            found = 1;
        }
    }
    return found;
}

/* The body's base drag and lift with the radiator's value and the brake ducts' (spec_aero_joueur 5; worked out again
   for a new radiator value, which also gives the water's cooling: radiator_cooling reads c->radiator). */
void body_aero_set(Car *c) {
    preal duct = set_val("BODYAERO", "BrakeDuct", 0);
    c->aero[0].drag = hdv_f("BODYAERO", "BodyDragBase", 0, 0) + hdv_f("BODYAERO", "RadiatorDrag", 0, 0) * c->radiator +
                      hdv_f("BODYAERO", "BrakeDuctDrag", 0, 0) * duct;
    c->aero[0].lift = hdv_f("BODYAERO", "BodyFore", 1, 0) + hdv_f("BODYAERO", "RadiatorLift", 0, 0) * c->radiator +
                      hdv_f("BODYAERO", "BrakeDuctLift", 0, 0) * duct;
#if !PR_FLOAT
    {
        /* The player's in double: the HDV's doubles, the radiator's and the ducts' values as the game's ranges. */
        double d = set_val_pr("BODYAERO", "BrakeDuct", 0);
        c->aero[0].pl_drag = hdv_pr("BODYAERO", "BodyDragBase", 0, 0) + hdv_pr("BODYAERO", "RadiatorDrag", 0, 0) * c->pl_radiator +
                             hdv_pr("BODYAERO", "BrakeDuctDrag", 0, 0) * d;
        c->aero[0].pl_lift = hdv_pr("BODYAERO", "BodyFore", 1, 0) + hdv_pr("BODYAERO", "RadiatorLift", 0, 0) * c->pl_radiator +
                             hdv_pr("BODYAERO", "BrakeDuctLift", 0, 0) * d;
    }
#endif
}

/* HDV DamageFile names an .ini searched from the HDV directory up (Physics\ or GameData\Vehicles\damage.ini). */
static void load_damage(const char *hdv_dir) {
    Damage *d = &g_car.dmg;
    char name[80], path[PATH_CAP];
    memset(d, 0, sizeof(*d));
    D->dmg_count = 0;
    if (!D->dmg_kv) D->dmg_kv = xmalloc(sizeof(Kv) * DMG_KV_MAX);
    deform_settings_free(&D->dset);
    if (hdv_last_found(hdv_dir, "DamageFile", ".INI", path, sizeof(path), name, sizeof(name))) {
        uint8_t *text = 0;
        size_t size = 0;
        D->dmg_count = read_kv(path, D->dmg_kv, DMG_KV_MAX);
        if (D->dmg_count < 0) D->dmg_count = 0;
        /* Its vertex keys, read on every line as the game reads them: the dents of the hull. */
        if (read_file(path, &text, &size)) {
            text = xrealloc(text, size + 1);
            text[size] = 0;
            deform_settings_read(&D->dset, (const char *)text);
            free(text);
        } else {
            deform_settings_read(&D->dset, 0);
        }
    } else {
        deform_settings_read(&D->dset, 0);
        load_note(name[0] ? "damage not found (%s)" : "damage: no DamageFile%.0s", name);
    }
    def_hull_limits(D);
    /* A key the file does not give keeps the game's default: 0, except TireCutDull (8 000 ; 0.3), TireCutSharp (1 000 ;
       0.6) and WallSkidThresh (3.4e38). */
    d->radius_add = dmg_f("RadiusAdd", 0, 0);
    d->radius_mult = dmg_f("RadiusMult", 0, 0);
    d->radius_max = dmg_f("RadiusMax", 0, 0);
    d->engine = dmg_f("Engine", 0, 0);
    d->aero_div = dmg_f("AeroDiv", 0, 0);
    d->aero_min = dmg_f("AeroMin", 0, 0);
    d->vert_mult = dmg_f("VertMult", 0, 0);
    d->wing_detach[0] = dmg_f("FrontWingDetach", 0, 0);
    d->wing_random[0] = dmg_f("FrontWingRandom", 0, 0);
    d->wing_detach[1] = dmg_f("RearWingDetach", 0, 0);
    d->wing_random[1] = dmg_f("RearWingRandom", 0, 0);
    d->cut_dull[0] = dmg_f("TireCutDull", 0, 8000.0f);
    d->cut_dull[1] = dmg_f("TireCutDull", 1, 0.3f);
    d->cut_sharp[0] = dmg_f("TireCutSharp", 0, 1000.0f);
    d->cut_sharp[1] = dmg_f("TireCutSharp", 1, 0.6f);
    d->wheel_bend = dmg_f("WheelBend", 0, 0);
    d->wheel_detach = dmg_f("WheelDetach", 0, 0);
    d->wheel_random = dmg_f("WheelRandom", 0, 0);
    /* Effects only (spec_effets 9): the impulse past which a corner feeler marks a WallSkids wall. */
    /* Without the key the game's threshold stays at its initial FLT_MAX: no wall skid (spec_effets_restants 8). */
    d->wallskid_thresh = dmg_f("WallSkidThresh", 0, 3.4028235e38f);
    /* RadiatorCoverInstance: the DEBRIS piece whose instance has that name (case aside); the DEBRIS instances are found
       by their names DEBRIS0..11, so a cover named otherwise (RadCover, every installed file) is none, and its loss
       never happens. */
    d->cover = -1;
    {
        const Kv *ck = kv_find(D->dmg_kv, D->dmg_count, "PHYSICAL", "RadiatorCoverInstance");
        int n;
        for (n = 0; ck && ck->str[0] && n < PHYS_PARTS - 2; n++) {
            char nm[16];
            snprintf(nm, sizeof(nm), "DEBRIS%d", n);
            if (strcasecmp(nm, ck->str) == 0) d->cover = n;
        }
    }
    {
        int i, k;
        for (i = 0; i < PHYS_PARTS; i++) {
            char key[32];
            const char *base = i == 0 ? "FrontWing" : i == 1 ? "RearWing" : 0;
            if (base) {
                d->part_detach[i] = d->wing_detach[i];
                d->part_random[i] = d->wing_random[i];
                snprintf(key, sizeof(key), "%sPos", base);
            } else {
                snprintf(key, sizeof(key), "Part%dDetach", i - 2);
                d->part_detach[i] = dmg_f(key, 0, 0);
                snprintf(key, sizeof(key), "Part%dRandom", i - 2);
                d->part_random[i] = dmg_f(key, 0, 0);
                snprintf(key, sizeof(key), "Part%dPos", i - 2);
            }
            for (k = 0; k < 3; k++) d->part_pos[i][k] = dmg_f(key, k, 0);
            d->part_known[i] = d->part_pos[i][0] != 0 || d->part_pos[i][1] != 0 || d->part_pos[i][2] != 0;
        }
        /* The objects' values of the pieces (the game's defaults: mass 10, inertia 1, 1, 1, spring 2 500, damper 60,
           friction 0.7; a value missing on its line keeps its default). */
        for (i = 0; i < PHYS_PARTS + 4; i++) {
            static const float def[7] = {10.0f, 1.0f, 1.0f, 1.0f, 2500.0f, 60.0f, 0.7f};
            float *v = i < PHYS_PARTS ? d->part_coll[i] : d->wheel_coll[i - PHYS_PARTS];
            char mi[32], cp[32];
            if (i < 2) {
                snprintf(mi, sizeof(mi), "%sMassInertia", i == 0 ? "FrontWing" : "RearWing");
                snprintf(cp, sizeof(cp), "%sCollParams", i == 0 ? "FrontWing" : "RearWing");
            } else if (i < PHYS_PARTS) {
                snprintf(mi, sizeof(mi), "Part%dMassInertia", i - 2);
                snprintf(cp, sizeof(cp), "Part%dCollParams", i - 2);
            } else {
                snprintf(mi, sizeof(mi), "Wheel%dMassInertia", i - PHYS_PARTS);
                snprintf(cp, sizeof(cp), "Wheel%dCollParams", i - PHYS_PARTS);
            }
            for (k = 0; k < 4; k++) v[k] = dmg_f(mi, k, def[k]);
            for (k = 0; k < 3; k++) v[4 + k] = dmg_f(cp, k, def[4 + k]);
        }
    }
#ifdef PHYS_HARNESS
    /* The harness's car has no race model: it has its four tyres (it lends the wheels), and no wing nor DEBRIS. */
    d->present = 0xFu;
#endif
}

void phys_set_part_pos(int part, const float pos[3]) {
    Damage *d = &g_car.dmg;
    if (part < 0 || part >= PHYS_PARTS || d->part_known[part] == 1) return;
    memcpy(d->part_pos[part], pos, sizeof(d->part_pos[part]));
    d->part_known[part] = 2;
}

void phys_set_part_model(const PhysPartModel *m) {
    Damage *d = &g_car.dmg;
    int i;
    d->present = m ? m->present : 0;
    for (i = 0; i < 4; i++) d->wheel_debris[i] = m ? m->wheel_debris[i] : 0;
    /* A wing's or DEBRIS's position of (0, 0, 0) in the damage file is its instance's (the pose of its instance, the
       pivot of its last MeshFile, when it has one). */
    for (i = 0; i < PHYS_PARTS && m; i++) {
        memcpy(d->part_box[i], m->box[4 + i], sizeof(d->part_box[i]));
        memcpy(d->part_sup[i], m->support[i], sizeof(d->part_sup[i]));
        if (d->part_known[i] == 1 || !(m->present & (1u << (4 + i)))) continue;
        memcpy(d->part_pos[i], m->pivot[4 + i], sizeof(d->part_pos[i]));
        d->part_known[i] = 2;
    }
}

int phys_state_part_damage(const void *buf, int bit, PhysPartDamage *out) {
    const Car *c = buf ? (const Car *)buf : &g_car;
    const Damage *d = &c->dmg;
    memset(out, 0, sizeof(*out));
    if (bit < 0 || bit >= PHYS_GONE_N || !(d->present & (1u << bit))) return 0;
    out->radius_add = d->radius_add;
    out->radius_mult = d->radius_mult;
    out->radius_max = d->radius_max;
    if (bit < 4) {
        memcpy(out->pos, c->w[bit].hub, sizeof(out->pos));
        out->detach = d->wheel_detach;
        out->random = d->wheel_random;
        return 1;
    }
    memcpy(out->pos, d->part_pos[bit - 4], sizeof(out->pos));
    out->from_file = d->part_known[bit - 4] == 1;
    out->detach = d->part_detach[bit - 4];
    out->random = d->part_random[bit - 4];
    if (bit >= 6) {
        int i;
        for (i = 0; i < 4 && !out->with_wheel; i++) {
            if (d->wheel_debris[i] & (1u << (bit - 6))) out->with_wheel = i + 1;
        }
    }
    return 1;
}

unsigned phys_parts_gone(void) {
    return phys_state_parts_gone(0);
}

unsigned phys_state_parts_gone(const void *buf) {
    const Car *c = buf ? (const Car *)buf : &g_car;
    unsigned gone = 0;
    int i;
    for (i = 0; i < 4; i++) {
        if (c->dmg.wheel_off[i]) gone |= 1u << i;
    }
    for (i = 0; i < PHYS_PARTS; i++) {
        if (c->dmg.part_off[i]) gone |= 1u << (4 + i);
    }
    return gone;
}

void phys_set_pit_lane(int in_pit_lane) {
    g_car.dmg.pit_lane = in_pit_lane;
}

/* ---------- upgrades and the merged HDV (spec_physique_inventaire 3.3) ---------- */

/* A TrackConfig*.ini entry: "Track"="UpgradeClass", or "Track": then Type=level lines up to an empty line. */
typedef struct UpEntry {
    int found;
    char cls[48];
    int n;
    UpPick pick[UP_TYPES];
} UpEntry;

/* The tables a vehicle's reading fills, the program's (g_tables_shared) or, on a thread that prepares cars in the
   background, the thread's own (phys_work_private): the HDV's upgrade file as the game reads it (g_up), the readings of
   phys_veh_levels and phys_cockpit_text (their own: the HDV's untouched), the VEH's keys, the track's entries met and
   the AI car's upgrade code its readings take (phys_ai_code_begin). */
typedef struct LoadTables {
    UpFile up;
    UpFile levels_up, cockpit_up, sfx_up;
    Kv merged_veh[KV_MAX], levels_veh[KV_MAX];
    UpEntry track_star, track_entry;
    int ai_code_on, ai_code_has;
    unsigned char ai_code[UP_CODE_BYTES];
} LoadTables;
static LoadTables g_tables_shared;
static PLAT_THREAD_LOCAL LoadTables *g_tables = &g_tables_shared;
#define g_up (g_tables->up)

void phys_load_tables_private(void) {
    if (g_tables != &g_tables_shared) return;
    g_tables = xmalloc(sizeof(LoadTables));
    memset(g_tables, 0, sizeof(LoadTables));
}

char g_track_name[96]; /* GDB TrackName of the track being loaded */
static UpPick g_player_up[UP_TYPES];
static int g_player_up_n;

static int up_find(char names[][48], int n, const char *name) {
    int i;
    for (i = 0; i < n; i++) {
        if (strcasecmp(names[i], name) == 0) return i;
    }
    return -1;
}

static void up_apply(UpFile *u, const UpPick *p, int n, int *levels) {
    int i;
    for (i = 0; i < n; i++) {
        int t = up_find(u->type, u->types, p[i].type);
        if (t >= 0) levels[t] = p[i].level;
    }
}

/* The TrackConfig*.ini files of the upgrade file's folder, read in name order: the first entry named after the GDB's
   TrackName (any case), else the last "*" entry. */
static void up_track_entry(const char *dir, UpEntry *hit) {
    UpEntry *star = &g_tables->track_star;
    const char *list[32];
    char *names = 0;
    int count = dir[0] ? dir_list(dir, &names) : -1, n = 0, i;
    memset(hit, 0, sizeof(*hit));
    memset(star, 0, sizeof(*star));
    if (count > 0) {
        const char *p = names;
        for (i = 0; i < count && n < 32; i++) {
            size_t l = strlen(p);
            if (l > 15 && strncasecmp(p, "TrackConfig", 11) == 0 && strcasecmp(p + l - 4, ".ini") == 0) list[n++] = p;
            p += l + 1;
        }
    }
    qsort(list, (size_t)n, sizeof(list[0]), cmp_text_pointer_ci);
    for (i = 0; i < n; i++) {
        char path[PATH_CAP];
        uint8_t *data = 0;
        size_t size = 0;
        const char *cursor;
        UpEntry *fill = 0; /* the entry whose Type=level lines follow */
        snprintf(path, sizeof(path), "%s/%s", dir, list[i]);
        if (!read_file(path, &data, &size)) continue;
        data = xrealloc(data, size + 1);
        data[size] = 0;
        for (cursor = (const char *)data; *cursor;) {
            char line[256], name[96], *rest, *end;
            int list_entry;
            cursor = text_next_line(cursor, line, sizeof(line));
            if (!str_trim(line)[0]) {
                fill = 0; /* an empty line ends a list */
                continue;
            }
            strip_comment(line);
            if (!line[0]) continue;
            if (fill && line[0] != '"') {
                char *eq = strchr(line, '=');
                if (eq && fill->n < UP_TYPES) {
                    *eq = 0;
                    upfile_name(fill->pick[fill->n].type, sizeof(fill->pick[0].type), line);
                    fill->pick[fill->n].level = atoi(str_trim(eq + 1));
                    fill->n++;
                }
                continue;
            }
            fill = 0;
            if (line[0] == '"') {
                end = strchr(line + 1, '"');
                if (!end) continue;
                *end = 0;
                upfile_name(name, sizeof(name), line + 1);
                rest = str_trim(end + 1);
            } else {
                char mark;
                end = strpbrk(line, ":=");
                if (!end) continue;
                mark = *end;
                *end = 0;
                upfile_name(name, sizeof(name), line);
                *end = mark;
                rest = end;
            }
            if (*rest != ':' && *rest != '=') continue;
            list_entry = *rest == ':';
            {
                UpEntry *e = 0;
                if (!hit->found && g_track_name[0] && strcasecmp(name, g_track_name) == 0) {
                    e = hit;
                } else if (strcmp(name, "*") == 0) {
                    /* The game's lookup keeps the last "*" of the list, not the first. */
                    memset(star, 0, sizeof(*star));
                    e = star;
                }
                if (!e) continue;
                e->found = 1;
                if (list_entry) fill = e;
                else upfile_name(e->cls, sizeof(e->cls), rest + 1);
            }
        }
        free(data);
    }
    free(names);
    if (!hit->found) *hit = *star;
}

/* ---------- VehicleConfig*.ini (spec_physique_inventaire 9.5) ---------- Files of the track's folder named
   VehicleConfig*.ini (read in name order when the track is set): each line cut at "//"; a line without a quote is left;
   "<name>"="<UpgradeClass>" is an entry with a class; "<name>": is an entry with a list, the next lines up to an empty
   one (or one ending with '}'), each "Type=level" (the type as written up to the '=', the level the first number after
   it; a line without '=' is passed over). A line the reader cannot make out (a quote not closed, "=" without the
   class's quotes, neither "=" nor ":") goes to the trace: Couldn't figure out line in VehicleConfigs file "<file>":
   Erroneous line-><line>. The entries are kept in file order. */
#define VC_MAX 64
typedef struct VcEntry {
    char name[128];
    UpEntry e;
} VcEntry;
static VcEntry g_vc[VC_MAX];
static int g_vc_n;
static char g_vc_notes[320];

/* A list line as the game's line reader normalises it: its comment cut, the ends' blanks off. 1 at the end of a list
   (empty, or ending with '}'). */
static int vc_list_line(char *s) {
    char *c = strstr(s, "//"), *b;
    if (c) *c = 0;
    b = str_trim(s);
    if (b != s) memmove(s, b, strlen(b) + 1);
    return !s[0] || s[strlen(s) - 1] == '}';
}

static void vc_note(const char *file, const char *line) {
    size_t n = strlen(g_vc_notes);
    if (n + 1 < sizeof(g_vc_notes))
        snprintf(g_vc_notes + n, sizeof(g_vc_notes) - n, "Couldn't figure out line in VehicleConfigs file \"%s\": Erroneous line->%s\n", file, line);
}

static void vc_load(const char *dir) {
    const char *list[32];
    char *names = 0;
    int count = dir && dir[0] ? dir_list(dir, &names) : -1, n = 0, i;
    g_vc_n = 0;
    g_vc_notes[0] = 0;
    if (count > 0) {
        const char *p = names;
        for (i = 0; i < count && n < 32; i++) {
            size_t l = strlen(p);
            if (l > 17 && strncasecmp(p, "VehicleConfig", 13) == 0 && strcasecmp(p + l - 4, ".ini") == 0) list[n++] = p;
            p += l + 1;
        }
    }
    qsort(list, (size_t)n, sizeof(list[0]), cmp_text_pointer_ci);
    for (i = 0; i < n; i++) {
        char path[PATH_CAP];
        uint8_t *data = 0;
        size_t size = 0;
        const char *cursor;
        snprintf(path, sizeof(path), "%s/%s", dir, list[i]);
        if (!read_file(path, &data, &size)) continue;
        data = xrealloc(data, size + 1);
        data[size] = 0;
        for (cursor = (const char *)data; *cursor;) {
            char line[256], raw[256], *q1, *q2, *eq, *c;
            cursor = text_next_line(cursor, line, sizeof(line));
            str_copy(raw, sizeof(raw), line);
            if ((c = strstr(line, "//")) != 0) *c = 0;
            if (!(q1 = strchr(line, '"'))) continue;
            if (!(q2 = strchr(q1 + 1, '"'))) {
                vc_note(list[i], raw);
                continue;
            }
            *q2 = 0;
            if ((eq = strchr(q2 + 1, '=')) != 0) {
                char *q3 = strchr(eq + 1, '"'), *q4 = q3 ? strchr(q3 + 1, '"') : 0;
                if (!q4) {
                    vc_note(list[i], raw);
                    continue;
                }
                *q4 = 0;
                if (g_vc_n >= VC_MAX) continue;
                memset(&g_vc[g_vc_n], 0, sizeof(g_vc[0]));
                str_copy(g_vc[g_vc_n].name, sizeof(g_vc[0].name), q1 + 1);
                str_copy(g_vc[g_vc_n].e.cls, sizeof(g_vc[0].e.cls), q3 + 1);
                g_vc[g_vc_n++].e.found = 1;
            } else if (strchr(q2 + 1, ':')) {
                VcEntry *v = g_vc_n < VC_MAX ? &g_vc[g_vc_n++] : 0;
                if (v) {
                    memset(v, 0, sizeof(*v));
                    str_copy(v->name, sizeof(v->name), q1 + 1);
                    v->e.found = 1;
                }
                while (*cursor) {
                    char item[256], *e2;
                    cursor = text_next_line(cursor, item, sizeof(item));
                    if (vc_list_line(item)) break;
                    if (!(e2 = strchr(item, '=')) || !v || v->e.n >= UP_TYPES) continue;
                    *e2 = 0;
                    str_copy(v->e.pick[v->e.n].type, sizeof(v->e.pick[0].type), item);
                    v->e.pick[v->e.n].level = atoi(e2 + 1);
                    v->e.n++;
                }
            } else {
                vc_note(list[i], raw);
            }
        }
        free(data);
    }
    free(names);
}

/* The vehicle's key in VehicleConfig*.ini (as the game's level list asks it): the words of its VEH Classes (split at
   spaces, commas, tabs), less those naming an UpgradeClass of its upgrade file and NO_AI, AI_ONLY and PACECAR, joined
   by one space. */
static void vc_key(UpFile *u, const char *classes, char *out, size_t cap) {
    char buf[256], *tok;
    out[0] = 0;
    str_copy(buf, sizeof(buf), classes ? classes : "");
    for (tok = strtok(buf, " ,\t\n"); tok; tok = strtok(0, " ,\t\n")) {
        size_t l = strlen(out);
        if (up_find(u->cls, u->classes, tok) >= 0) continue;
        if (strcasecmp(tok, "NO_AI") == 0 || strcasecmp(tok, "AI_ONLY") == 0 || strcasecmp(tok, "PACECAR") == 0) continue;
        snprintf(out + l, cap - l, "%s%s", l ? " " : "", tok);
    }
}

/* The level of each UpgradeType (spec 3.3): the base list (the player's installed levels, or the VEH's AIUpgradeClass
   for an AI car, or a replayed vehicle's upgrade code; a type it does not name is level 0), then the configuration of
   the track: the first VehicleConfig entry of the track named after the vehicle's key (vc_key) when the track has any,
   else the vehicle's TrackConfig entry; a class replaces the whole list (nothing when the upgrade file has no such
   class), a Type=level list sets the types it names. */
static void up_levels(UpFile *u, const char *up_dir, int ai, const char *ai_class, const char *classes, const unsigned char *code, int *levels) {
    UpEntry *e = &g_tables->track_entry;
    const UpEntry *use = 0;
    int t, c, i;
    for (t = 0; t < u->types; t++) levels[t] = 0;
    if (!u->types) return;
    if (code) {
        /* A replayed vehicle: the levels of its replay's upgrade code, a type past the code's end at level 0. */
        upfile_code_unpack(u, code, UP_CODE_BYTES, levels);
    } else if (ai) {
        c = up_find(u->cls, u->classes, ai_class);
        if (c >= 0) up_apply(u, &u->pick[u->cls_first[c]], u->cls_picks[c], levels);
    } else {
        up_apply(u, g_player_up, g_player_up_n, levels);
    }
    if (g_vc_n > 0) {
        char key[256];
        vc_key(u, classes, key, sizeof(key));
        for (i = 0; i < g_vc_n && !use; i++) {
            if (strcasecmp(g_vc[i].name, key) == 0) use = &g_vc[i].e;
        }
    }
    if (!use) {
        up_track_entry(up_dir, e);
        if (e->found) use = e;
    }
    if (!use) return;
    if (use->cls[0]) {
        c = up_find(u->cls, u->classes, use->cls);
        if (c < 0) return;
        for (t = 0; t < u->types; t++) levels[t] = 0;
        up_apply(u, &u->pick[u->cls_first[c]], u->cls_picks[c], levels);
    } else {
        up_apply(u, use->pick, use->n, levels);
    }
}

/* The merged HDV: the base file, then for each UpgradeType in file order an empty line and the HDV= lines of its
   level. A level past the type's last one adds nothing. */
static char *up_merge(const char *hdv_path, const UpFile *u, const int *levels) {
    uint8_t *data = 0;
    size_t size = 0, len;
    char *out;
    int t;
    if (!read_file(hdv_path, &data, &size)) return 0;
    out = xrealloc(data, size + 2 + (size_t)u->types + u->len);
    len = size;
    if (len && out[len - 1] != '\n') out[len++] = '\n';
    for (t = 0; t < u->types; t++) {
        out[len++] = '\n';
        if (levels[t] >= 0 && levels[t] < u->type_levels[t]) {
            int k = u->type_first[t] + levels[t];
            memcpy(out + len, u->text + u->lev_off[k], u->lev_len[k]);
            len += u->lev_len[k];
        }
    }
    out[len] = 0;
    return out;
}

/* The replayed vehicles' upgrade codes (spec_physique_inventaire 3.5): the game gives a vehicle of a replay the levels
   of the code its entry records, then the track's configuration; the port gives them to the vehicle's every reading
   (HDV, cockpit info, sounds, the race models' GEN): an AI car's own code while its readings run (phys_ai_code_begin,
   the car's replay entry: two AI cars of one VEH each their own), otherwise by its VEH and driver (the player's car;
   the first entry of a VEH and driver kept). */
typedef struct UpCode {
    char *veh;
    int ai;
    unsigned char code[UP_CODE_BYTES];
} UpCode;
static UpCode *g_codes;
static int g_code_n, g_code_cap;

void phys_set_upgrade_code(const char *veh_path, int ai, const unsigned char *code) {
    int i;
    if (!veh_path) {
        for (i = 0; i < g_code_n; i++) free(g_codes[i].veh);
        g_code_n = 0;
        return;
    }
    if (!code) return;
    for (i = 0; i < g_code_n; i++) {
        if (g_codes[i].ai == !!ai && strcasecmp(g_codes[i].veh, veh_path) == 0) return;
    }
    if (g_code_n == g_code_cap) {
        g_code_cap = g_code_cap ? 2 * g_code_cap : 16;
        g_codes = xrealloc(g_codes, (size_t)g_code_cap * sizeof(*g_codes));
    }
    g_codes[g_code_n].veh = xmalloc(strlen(veh_path) + 1);
    memcpy(g_codes[g_code_n].veh, veh_path, strlen(veh_path) + 1);
    g_codes[g_code_n].ai = !!ai;
    memcpy(g_codes[g_code_n].code, code, UP_CODE_BYTES);
    g_code_n++;
}

/* The AI car being read (phys_ai_code_begin): its replay entry's own code, or none (its AIUpgradeClass); the thread's
   (LoadTables). */
void phys_ai_code_begin(const unsigned char *code) {
    g_tables->ai_code_on = 1;
    g_tables->ai_code_has = code != 0;
    if (code) memcpy(g_tables->ai_code, code, UP_CODE_BYTES);
}

void phys_ai_code_end(void) {
    g_tables->ai_code_on = 0;
}

int phys_ai_code_now(unsigned char *code) {
    if (!g_tables->ai_code_on) return -1;
    if (g_tables->ai_code_has) memcpy(code, g_tables->ai_code, UP_CODE_BYTES);
    return g_tables->ai_code_has;
}

static const unsigned char *up_code_of(const char *veh_path, int ai) {
    int i;
    if (ai && g_tables->ai_code_on) return g_tables->ai_code_has ? g_tables->ai_code : 0;
    for (i = 0; i < g_code_n; i++) {
        if (g_codes[i].ai == !!ai && strcasecmp(g_codes[i].veh, veh_path) == 0) return g_codes[i].code;
    }
    return 0;
}

/* A vehicle's upgrade file (its VEH's Upgrades=, found from the VEH's folder up to VehiclesDir; veh, n: the VEH's keys,
   dir its folder) read into up as the game reads it (upfile_load: no brace counted), and the level of each of its types
   (the game's list, the vehicle's +0x5F30, the one the HDV, the GEN, the cockpit info and the sounds are read with: the
   player's installed levels, an AI car's AIUpgradeClass or a replayed vehicle's code, then the track's configuration; a
   type the list does not name is level 0). The calling thread's tables (LoadTables). */
static void veh_levels_of(const char *veh_path, const Kv *veh, int n, const char *dir, int ai, UpFile *up, int *levels) {
    char up_path[PATH_CAP] = "", up_dir[PATH_CAP] = "";
    const Kv *k = n > 0 ? kv_find(veh, n, 0, "Upgrades") : 0;
    if (k && k->str[0] && veh_ref_find(dir, vref_vehicles_dir(), k->str, ".INI", up_path, sizeof(up_path))) parent_of(up_path, up_dir, sizeof(up_dir));
    else up_path[0] = 0;
    upfile_load(up, up_path);
    {
        const Kv *cls = n > 0 ? kv_find(veh, n, 0, "Classes") : 0;
        k = n > 0 ? kv_find(veh, n, 0, "AIUpgradeClass") : 0;
        up_levels(up, up_dir, ai, k ? k->str : "", cls ? cls->str : "", up_code_of(veh_path, ai), levels);
    }
}

/* A vehicle's HDV as the game reads it: its base HDV (found from the .veh's folder), the level picked for each
   upgrade type ("l0,l1,...", for sig; as the upgrade code, for code) and, when text is given, the merged text
   (malloc'd). ai: the VEH's AIUpgradeClass instead of the player's levels. Returns 0 without an HDV, -1 when it cannot
   be read. */
static int veh_hdv_merged(const char *veh_path, int ai, char *hdv_path, size_t hcap, char *sig, size_t scap, unsigned char *code, char **text) {
    Kv *veh = g_tables->merged_veh;
    char dir[PATH_CAP];
    int levels[UP_TYPES], n, t;
    const Kv *k;
    if (text) *text = 0;
    if (sig && scap) sig[0] = 0;
    if (code) memset(code, 0, UP_CODE_BYTES);
    if (!veh_path || !veh_path[0]) return 0;
    parent_of(veh_path, dir, sizeof(dir));
    n = read_kv(veh_path, veh, KV_MAX);
    k = n > 0 ? kv_find(veh, n, 0, "HDVehicle") : 0;
    /* The VEH's references, from its folder up to VehiclesDir (spec_shared 1, 1.1.4: .HDV, .INI added without a dot). */
    if (!k || !veh_ref_find(dir, vref_vehicles_dir(), k->str, ".HDV", hdv_path, hcap)) return 0;
    veh_levels_of(veh_path, veh, n, dir, ai, &g_up, levels);
    if (!ai && g_up.types && g_vc_notes[0]) {
        /* The reader's messages of the track's files (the game's trace), one note each. */
        const char *p = g_vc_notes, *e;
        while ((e = strchr(p, 10)) != 0) {
            load_note("%.*s", (int)(e - p), p);
            p = e + 1;
        }
    }
    for (t = 0; sig && t < g_up.types; t++) {
        size_t l = strlen(sig);
        snprintf(sig + l, scap - l, "%d,", levels[t]);
    }
    if (code) upfile_code_pack(&g_up, levels, code, UP_CODE_BYTES);
    if (text && !(*text = up_merge(hdv_path, &g_up, levels))) return -1;
    return 1;
}

/* The log's line on the player's vehicle as its last load merged it (phys_upgrade_note): each upgrade type of the file
   (g_up, the game's reading) with its level, the HDV= lines its levels added, the code, then the merged HDV's engine as
   the vehicle sheet scans it (its [ENGINE] Normal=, the largest power and torque and their engine speeds) and its mass. */
static char g_up_note[2000];
static int sheet_of(const char *merged, const char *hdv_dir, PhysSheet *out);

static void up_note(const char *merged, const char *hdv_dir) {
    PhysSheet sh;
    const char *p, *q = D->upg;
    char engine[96] = "", sec[24] = "";
    size_t n = 0;
    int t, lines = 0;
    for (t = 0; t < g_up.types; t++) {
        int lv = atoi(q), k;
        q = strchr(q, ',');
        q = q ? q + 1 : "";
        if (lv >= 0 && lv < g_up.type_levels[t]) {
            k = g_up.type_first[t] + lv;
            for (p = g_up.text + g_up.lev_off[k]; p < g_up.text + g_up.lev_off[k] + g_up.lev_len[k]; p++) lines += *p == 10 && p > g_up.text && p[-1] != 10;
        }
        if (n + 1 < sizeof(g_up_note)) n += (size_t)snprintf(g_up_note + n, sizeof(g_up_note) - n, "%s%s=%d", t ? ", " : "", g_up.type[t], lv);
    }
    for (p = merged; *p;) {
        char line[256], *eq;
        p = text_next_line(p, line, sizeof(line));
        strip_comment(line);
        if (line[0] == '[') {
            char *close = strchr(line, ']');
            if (close) *close = 0;
            str_copy(sec, sizeof(sec), str_trim(line + 1));
        } else if ((eq = strchr(line, '=')) != 0) {
            *eq = 0;
            if (strcasecmp(sec, "ENGINE") == 0 && strcasecmp(str_trim(line), "Normal") == 0) str_copy(engine, sizeof(engine), str_trim(eq + 1));
        }
    }
    memset(&sh, 0, sizeof(sh));
    sheet_of(merged, hdv_dir, &sh);
    if (n + 1 < sizeof(g_up_note))
        snprintf(g_up_note + n, sizeof(g_up_note) - n, "%s(%d types, %d HDV= lines, code %02x%02x%02x%02x %02x%02x%02x%02x); engine %s: %.1f kW at %.0f rpm, %.1f N m at %.0f rpm; mass %.1f kg",
                 g_up.types ? " " : "", g_up.types, lines, D->code[0], D->code[1], D->code[2], D->code[3], D->code[4], D->code[5], D->code[6], D->code[7],
                 engine[0] ? engine : "-", sh.power / 1000.0, sh.power_at * RAD_TO_RPM, sh.torque, sh.torque_at * RAD_TO_RPM, (double)sh.mass);
}

const char *phys_upgrade_note(void) {
    return g_up_note;
}

/* veh_levels_of for a VEH given by its path. */
static void veh_up_levels(const char *veh_path, int ai, UpFile *up, int *levels) {
    Kv *veh = g_tables->levels_veh;
    char dir[PATH_CAP];
    int n;
    parent_of(veh_path, dir, sizeof(dir));
    n = read_kv(veh_path, veh, KV_MAX);
    veh_levels_of(veh_path, veh, n, dir, ai, up, levels);
}

/* The level of each upgrade type of a vehicle as its session's load takes them (veh_up_levels): its types' names
   (pointing into this function's reading, valid until its next call on the same thread) and levels. The calling
   thread's tables (LoadTables): the model's ask reads them on the thread that prepares cars. */
int phys_veh_levels(const char *veh_path, int ai, const char **types, int *levels, int cap) {
    UpFile *up = &g_tables->levels_up;
    int lv[UP_TYPES], t, n = 0;
    if (!veh_path || !veh_path[0]) return 0;
    veh_up_levels(veh_path, ai, up, lv);
    for (t = 0; t < up->types && n < cap; t++, n++) {
        types[n] = up->type[t];
        levels[n] = lv[t];
    }
    return n;
}

int phys_def_upgrade_code(int def, unsigned char *code) {
    const VehDef *d = def == 0 ? &g_def0 : def > 0 && def < g_def_n ? g_defs[def] : 0;
    memset(code, 0, UP_CODE_BYTES);
    if (!d) return 0;
    memcpy(code, d->code, UP_CODE_BYTES);
    return 1;
}

/* A vehicle's cockpit info as the game reads it: the file the VEH's Cockpit= names (cockpit, found by the caller; "" or
   0 when the VEH names none or it is not found: the game then reads the VEH itself, its vehicle entry's file), copied
   line by line, then for each UpgradeType of the upgrade file in its order, when the vehicle's level of that type
   exists, an empty line and that level's CPIT= lines without their prefix, each on its own line. The level is the one
   the HDV is merged with (the game's list, the vehicle's +0x5F30: the player's installed levels, or an AI car's
   AIUpgradeClass, then the track's configuration; a type the list does not name is level 0). The cockpit info's reader
   takes each line in order, so an upgrade's line replaces the file's value of its key (the last one read wins). ai: an
   AI car's levels. Returns the text (malloc'd, NUL-terminated), 0 when no file can be read; *merged the count of CPIT=
   lines added. Its own upgrade reading, the HDV's (g_up) untouched, in the calling thread's tables (LoadTables). */
char *phys_cockpit_text(const char *veh_path, int ai, const char *cockpit, int *merged) {
    UpFile *up = &g_tables->cockpit_up;
    int levels[UP_TYPES], t;
    uint8_t *data = 0;
    size_t size = 0, len;
    char *out;
    if (merged) *merged = 0;
    if (!veh_path || !veh_path[0]) return 0;
    if (!read_file(cockpit && cockpit[0] ? cockpit : veh_path, &data, &size)) return 0;
    veh_up_levels(veh_path, ai, up, levels);
    out = xrealloc(data, size + 2 + (size_t)up->types + up->clen);
    /* A NUL byte in the file reads as a blank (as the port reads a .cam: some carry NULs in their header line). */
    for (len = 0; len < size; len++) {
        if (!out[len]) out[len] = ' ';
    }
    len = size;
    if (len && out[len - 1] != '\n') out[len++] = '\n';
    for (t = 0; t < up->types; t++) {
        if (levels[t] >= 0 && levels[t] < up->type_levels[t]) {
            int lv = up->type_first[t] + levels[t];
            out[len++] = '\n';
            if (up->cp_len[lv]) memcpy(out + len, up->ctext + up->cp_off[lv], up->cp_len[lv]);
            len += up->cp_len[lv];
            if (merged) {
                size_t c;
                for (c = 0; c < up->cp_len[lv]; c++) *merged += up->ctext[up->cp_off[lv] + c] == 10;
            }
        }
    }
    out[len] = 0;
    return out;
}

/* A vehicle's sounds as the game reads them (then the reader on the result): the file sfx (the car's .sfx; "" or 0
   none, the lines below are still read), copied line by line, then for each UpgradeType of the upgrade file in its
   order, when the vehicle's level of that type exists, an empty line and that level's SFX= lines (as the game's line
   reader leaves them) without their prefix, each on its own line; the upgrade file read as the game reads it
   (upfile_load: no brace counted). The level: the player's installed levels, or an AI car's AIUpgradeClass (ai), then
   the track's configuration (veh_up_levels). The reader takes every line in order, so an upgrade's line replaces the
   file's sample or table of the same key. Returns the text (malloc'd, NUL-terminated), 0 when there is neither a file
   nor a line; *sfx_len the length of the file's part, *lines the count of SFX= lines added, note the types whose level
   added some ("Engine 0, Horns 0"). Its upgrade reading the calling thread's (LoadTables). */
char *phys_sfx_text(const char *veh_path, int ai, const char *sfx, size_t *sfx_len, int *lines, char *note, size_t ncap) {
    UpFile *const up = &g_tables->sfx_up;
    int levels[UP_TYPES], t, added = 0;
    uint8_t *data = 0;
    size_t size = 0, len, i;
    char *out;
    if (sfx_len) *sfx_len = 0;
    if (lines) *lines = 0;
    if (note && ncap) note[0] = 0;
    if (!veh_path || !veh_path[0]) return 0;
    if (!(sfx && sfx[0] && read_file(sfx, &data, &size))) {
        free(data);
        data = 0;
        size = 0;
    }
    veh_up_levels(veh_path, ai, up, levels);
    out = xrealloc(data, size + 2 + (size_t)up->types + up->slen);
    /* A NUL byte in the file reads as a blank (the cockpit's rule). */
    for (i = 0; i < size; i++) {
        if (!out[i]) out[i] = ' ';
    }
    len = size;
    if (len && out[len - 1] != '\n') out[len++] = '\n';
    if (sfx_len) *sfx_len = len;
    for (t = 0; t < up->types; t++) {
        if (levels[t] >= 0 && levels[t] < up->type_levels[t]) {
            int lv = up->type_first[t] + levels[t], k = 0;
            out[len++] = '\n';
            if (up->sf_len[lv]) memcpy(out + len, up->stext + up->sf_off[lv], up->sf_len[lv]);
            len += up->sf_len[lv];
            for (i = 0; i < up->sf_len[lv]; i++) k += up->stext[up->sf_off[lv] + i] == '\n';
            if (k && note && ncap) {
                size_t l = strlen(note);
                snprintf(note + l, ncap - l, "%s%s %d", l ? ", " : "", up->type[t], levels[t]);
            }
            added += k;
        }
    }
    out[len] = 0;
    if (lines) *lines = added;
    if (!size && !added) {
        free(out);
        return 0;
    }
    return out;
}

/* The sheet's figures of a merged HDV (its folder hdv_dir: the engine file's search). 0 when it cannot be read. */
static int sheet_of(const char *merged, const char *hdv_dir, PhysSheet *out) {
    int kn, en, last_pts = 0, named = 0, count;
    float rpm[TORQUE_POINTS], back[TORQUE_POINTS], full[TORQUE_POINTS];
    char *eng;
    Kv *kv;
    EngMults m;
    kv = xmalloc(sizeof(Kv) * HDV_KV_MAX);
    kn = parse_kv(merged, kv, HDV_KV_MAX, 1);
    out->mass = kn > 0 ? kv_value(kv, kn, "GENERAL", "Mass", 0, 0.0f) : 0.0f;
    if (kn > 0) {
        /* the tank and the gearbox, as a session reads them (the fuel's last step, ForwardGears) */
        out->fuel_max = kv_value(kv, kn, "GENERAL", "FuelRange", 0, 1.0f) + kv_value(kv, kn, "GENERAL", "FuelRange", 1, 1.0f) *
                                                                                  (kv_value(kv, kn, "GENERAL", "FuelRange", 2, 100.0f) - 1.0f);
        out->gears = (int)kv_value(kv, kn, "DRIVELINE", "ForwardGears", 0, 5.0f);
    }
    eng = engine_text(merged, hdv_dir, 0, &last_pts, &named, 0);
    en = parse_kv(eng, kv, HDV_KV_MAX, 0);
    free(eng);
    count = en > 0 ? engine_points(kv, en, last_pts, rpm, back, full) : 0;
    if (en > 0) {
        /* the rev limit at its setting (as the session's engine), the curve's points */
        const Kv *k = kv_find(kv, en, 0, "RevLimitRange");
        int steps = k && k->n >= 3 ? (int)k->v[2] : 1, set = (int)kv_value(kv, en, 0, "RevLimitSetting", 0, 0.0f), i;
        if (steps < 1) steps = 1;
        if (set > steps - 1) set = steps - 1;
        if (set < 0) set = 0;
        out->rev_limit = k && k->n >= 2 ? k->v[0] + k->v[1] * (float)set : 0.0f;
        for (i = 0; i < count && i < PHYS_SHEET_POINTS; i++) {
            out->curve_rpm[i] = rpm[i];
            out->curve_torque[i] = full[i];
        }
        out->curve_n = i;
    }
    engine_mults(kv, en > 0 ? en : 0, rpm, full, count, &m);
    free(kv);
    if (kn <= 0) return 0;
    {
        double w_last = count > 0 ? (double)(rpm[count - 1] / RAD_TO_RPM) : 0.0, w = 0.0;
        while (w_last > 0.0) {
            float t0, t1;
            engine_curve_pts(rpm, back, full, count, &m, (float)w, &t0, &t1);
            if ((double)t1 * w > out->power) {
                out->power = (double)t1 * w;
                out->power_at = w;
            }
            if (t1 > out->torque) {
                out->torque = t1;
                out->torque_at = w;
            }
            w += 10.47197551196598;
            if (w_last <= w) break;
        }
    }
    out->ok = 1;
    return 1;
}

/* The vehicle sheet's figures (APP_SELBOX_VEHICLEDESCRIPTION's <power>, <torque> and <mass>): the game writes the HDV
   with the levels given (the owned car's installed upgrades, else none; no track's configuration), reads it as a
   vehicle, then scans its engine from 0 every 100 rpm (10.47197551 rad/s) while under its last RPMTorque point, at full
   throttle without boost nor ram: the largest power (speed x torque) and its speed, the largest torque and its speed;
   the mass is the HDV's Mass. Main thread only (the reader's tables are its own). 0 when the HDV cannot be read. */
int phys_sheet(const char *veh_path, const char *const *types, const int *levels_in, int n, PhysSheet *out) {
    static UpFile up;
    static Kv veh[KV_MAX];
    UpPick picks[UP_TYPES];
    char dir[PATH_CAP], hdv_path[PATH_CAP], hdv_dir[PATH_CAP], up_path[PATH_CAP] = "";
    int levels[UP_TYPES], np = 0, nv, i, ok;
    const Kv *k;
    char *merged;
    memset(out, 0, sizeof(*out));
    if (!veh_path || !veh_path[0]) return 0;
    parent_of(veh_path, dir, sizeof(dir));
    nv = read_kv(veh_path, veh, KV_MAX);
    k = nv > 0 ? kv_find(veh, nv, 0, "HDVehicle") : 0;
    if (!k || !veh_ref_find(dir, vref_vehicles_dir(), k->str, ".HDV", hdv_path, sizeof(hdv_path))) return 0;
    parent_of(hdv_path, hdv_dir, sizeof(hdv_dir));
    k = kv_find(veh, nv, 0, "Upgrades");
    if (!(k && k->str[0] && veh_ref_find(dir, vref_vehicles_dir(), k->str, ".INI", up_path, sizeof(up_path)))) up_path[0] = 0;
    upfile_load(&up, up_path);
    for (i = 0; types && i < n && np < UP_TYPES; i++) {
        if (!types[i]) continue;
        str_copy(picks[np].type, sizeof(picks[np].type), types[i]);
        picks[np++].level = levels_in ? levels_in[i] : 0;
    }
    for (i = 0; i < up.types; i++) levels[i] = 0;
    up_apply(&up, picks, np, levels);
    merged = up_merge(hdv_path, &up, levels);
    if (!merged) return 0;
    ok = sheet_of(merged, hdv_dir, out);
    free(merged);
    return ok;
}

/* Port tool "upsurvey" (apps_upgrade_survey): a vehicle's HDV merged as a session's load merges it (veh_hdv_merged: the
   player's installed levels, none outside a career, or ai: its AIUpgradeClass; then the track's configuration, none
   without a track) and what the merge gives: the types its reading found and their levels, the HDV= lines added, the
   sheet's figures (mass, power, torque), the last TireBrand and [ENGINE] Normal=, a hash of its non-empty lines
   (without case and blanks). 0 when the HDV cannot be read. Main thread. */
int phys_up_survey(const char *veh_path, int ai, PhysUpSurvey *out) {
    char hdv_path[PATH_CAP], hdv_dir[PATH_CAP], sec[24] = "", sig[sizeof(g_def0.upg)];
    char *text = 0;
    const char *p, *q;
    int t, ok;
    memset(out, 0, sizeof(*out));
    ok = veh_hdv_merged(veh_path, ai, hdv_path, sizeof(hdv_path), sig, sizeof(sig), 0, &text);
    if (ok <= 0 || !text) return 0;
    parent_of(hdv_path, hdv_dir, sizeof(hdv_dir));
    out->types = g_up.types;
    {
        /* Each type and its level ("Type=level,..."; sig: "l0,l1,..."). */
        size_t l = 0;
        for (t = 0, q = sig; t < g_up.types && l + 1 < sizeof(out->levels); t++) {
            l += (size_t)snprintf(out->levels + l, sizeof(out->levels) - l, "%s%s=%d", t ? "," : "", g_up.type[t], atoi(q));
            q = strchr(q, ',');
            q = q ? q + 1 : "";
        }
    }
    {
        /* The HDV= lines added: the merged text past the HDV's own. */
        uint8_t *data = 0;
        size_t size = 0;
        if (read_file(hdv_path, &data, &size)) {
            for (p = text + (size <= strlen(text) ? size : strlen(text)); *p; p++) out->lines += *p == 10 && p[1] && p[1] != 10;
            free(data);
        }
    }
    {
        uint32_t h = 2166136261u;
        for (p = text; *p;) {
            char line[512], *s;
            p = text_next_line(p, line, sizeof(line));
            s = str_trim(line);
            if (!s[0]) continue;
            /* Without case and blanks: the game's reader upper-cases the upgrade lines outside quotes and drops the blanks
               between parentheses, which its readers take alike. */
            for (; *s; s++) {
                if (!isspace((unsigned char)*s)) h = (h ^ (uint8_t)tolower((unsigned char)*s)) * 16777619u;
            }
            h = (h ^ 10u) * 16777619u;
            strip_comment(line);
            if (line[0] == '[') {
                char *close = strchr(line, ']');
                if (close) *close = 0;
                str_copy(sec, sizeof(sec), str_trim(line + 1));
            } else {
                char *eq = strchr(line, '=');
                if (!eq) continue;
                *eq = 0;
                if (strcasecmp(sec, "ENGINE") == 0 && strcasecmp(str_trim(line), "Normal") == 0) str_copy(out->engine, sizeof(out->engine), str_trim(eq + 1));
                else if (strcasecmp(str_trim(line), "TireBrand") == 0) str_copy(out->tyres, sizeof(out->tyres), str_trim(eq + 1));
            }
        }
        out->hash = h;
    }
    {
        PhysSheet sh;
        memset(&sh, 0, sizeof(sh));
        sheet_of(text, hdv_dir, &sh);
        out->mass = sh.mass;
        out->power = sh.power;
        out->power_at = sh.power_at;
        out->torque = sh.torque;
        out->torque_at = sh.torque_at;
    }
    free(text);
    return 1;
}

static char g_track_gdb[PATH_CAP];

const char *phys_track_gdb(void) {
    return g_track_gdb;
}

void phys_set_track(const char *gdb_path) {
    uint8_t *data = 0;
    size_t size = 0;
    const char *cursor;
    int have_name = 0, have_plate = 0, have_heat[3] = {0, 0, 0}, have_tires = 0;
    float heat[3] = {1.0f, 1.0f, 1.0f};
    /* Kept for the garage's stock car rules (GDB limits, oval or road course), read with the settings. */
    str_copy(g_track_gdb, sizeof(g_track_gdb), gdb_path ? gdb_path : "");
    {
        /* The track's VehicleConfig*.ini (its folder: the GDB's, the scene's). */
        char vdir[PATH_CAP] = "";
        if (gdb_path && gdb_path[0]) parent_of(gdb_path, vdir, sizeof(vdir));
        vc_load(vdir);
    }
    g_track_name[0] = 0;
    g_track_plate = 0;
    g_tire_override[0] = 0;
    g_track_oval = 0;
    g_heat_mult[0] = g_heat_mult[1] = 1.0f;
    if (!gdb_path || !gdb_path[0] || !read_file(gdb_path, &data, &size)) return;
    data = xrealloc(data, size + 1);
    data[size] = 0;
    for (cursor = (const char *)data; *cursor;) {
        char line[256], val[96], *eq, *key;
        cursor = text_next_line(cursor, line, sizeof(line));
        strip_comment(line);
        eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        key = str_trim(line);
        upfile_name(val, sizeof(val), eq + 1);
        if (!have_name && strcasecmp(key, "TrackName") == 0) {
            str_copy(g_track_name, sizeof(g_track_name), val);
            have_name = 1;
        } else if (!have_plate && strcasecmp(key, "RestrictorPlate") == 0) {
            g_track_plate = strcasecmp(val, "true") == 0 || strcasecmp(val, "yes") == 0 || strcmp(val, "1") == 0;
            have_plate = 1;
        } else if (!have_tires && strcasecmp(key, "TireBrandOverride") == 0 && val[0]) {
            /* None installed: taken like the other keys of this reader, the first line that gives one. */
            str_copy(g_tire_override, sizeof(g_tire_override), val);
            have_tires = 1;
        } else if (strcasecmp(key, "TrackType") == 0) {
            /* The track reader's oval types, compared without case; any other type is a road course. "superspeedway"
               (Jacksonville500) is one: the spec's list missed it, lifted (spec_transmission_joueur 9). */
            static const char *const ovals[6] = {"superspeedway", "superspeedway oval", "speedway", "speedway oval", "short track", "short track oval"};
            int k;
            g_track_oval = 0;
            for (k = 0; k < 6; k++) {
                if (strcasecmp(val, ovals[k]) == 0) g_track_oval = 1;
            }
        } else {
            static const char *const hk[3] = {"FrontTireHeatMult", "RearTireHeatMult", "TireHeatMult"};
            int k;
            for (k = 0; k < 3; k++) {
                if (!have_heat[k] && strcasecmp(key, hk[k]) == 0) {
                    heat[k] = (float)atof(val);
                    have_heat[k] = 1;
                }
            }
        }
    }
    /* Air and track come from the weather (phys_set_weather): the GDB's Weather block counts only in its mode
       (spec_annexes_physique 6.2, 12). */
    g_heat_mult[0] = have_heat[0] ? heat[0] : have_heat[2] ? heat[2] : 1.0f;
    g_heat_mult[1] = have_heat[1] ? heat[1] : have_heat[2] ? heat[2] : 1.0f;
    free(data);
}

void phys_set_upgrades(const char *const *types, const int *levels, int n) {
    int i;
    g_player_up_n = 0;
    for (i = 0; types && i < n && g_player_up_n < UP_TYPES; i++) {
        if (!types[i]) continue;
        str_copy(g_player_up[g_player_up_n].type, sizeof(g_player_up[0].type), types[i]);
        g_player_up[g_player_up_n].level = levels ? levels[i] : 0;
        g_player_up_n++;
    }
}

/* ~Hub Damage and its values (port.h), read at each car's load on the main thread: the steps and the AI's passes read
   only this copy. */
static void hub_rule_read(void) {
    HubRule h;
    memset(&h, 0, sizeof(h));
    h.on = port_on(PORT_HUB_DAMAGE);
    h.from = port_value(PORT_HUB_DAMAGE_FROM);
    h.shift = port_value(PORT_HUB_SHIFT);
    h.shift_max = port_value(PORT_HUB_SHIFT_LIMIT);
    h.turn = port_value(PORT_HUB_TURN) * 0.017453292f;
    h.turn_max = port_value(PORT_HUB_TURN_LIMIT) * 0.017453292f;
    h.drag = port_value(PORT_HUB_DRAG_FROM) - h.from;
    h.lock = port_value(PORT_HUB_LOCK_FROM) - h.from;
    h.semi_on = port_on(PORT_PART_SEMI);
    h.semi_from = port_value(PORT_PART_SEMI_FROM);
    h.semi_mu = port_value(PORT_PART_DRAG_FRICTION);
    h.air_on = h.semi_on && port_on(PORT_PART_AIR_TEAR);
    h.hinge_g = port_value(PORT_PART_HINGE_STRENGTH);
    h.loss_on = port_on(PORT_PART_LOSS);
    h.sup_on = port_on(PORT_PART_SUPPORT);
    /* The simulation's threads read these: a thread that prepares a car leaves them (the same at every load of a
       run). */
    if (!phys_work_is_private()) g_hub = h;
    else if (memcmp(&g_hub, &h, sizeof(h)) != 0) PHYS_WORK->conflict = 1;
    phys_session_int(&g_aqua, port_on(PORT_AQUAPLANING) && port_value(PORT_STANDING_WATER) > 0.0f);
    phys_session_int(&g_slick, port_on(PORT_SLICKS_IN_THE_WET));
    phys_session_int(&g_cold_slick, port_on(PORT_COLD_SLICK_GRIP));
    phys_session_int(&g_dry, port_on(PORT_DRY_LINE) && port_value(PORT_STANDING_WATER) > 0.0f);
}

/* Gears, final drive and compound are indices into the gear file and the TBC. Gears 1 to ForwardGears start at
   step 0, then the HDV's GearNSetting lines; more than one line, but not ForwardGears of them, are spread over
   the ForwardGears gears (linear, to the nearest step, kept only inside the list); the garage rules then order
   them (spec_garage_moniteur 1.3, 3.3). The game reads Gear1Setting to Gear7Setting and holds seven gears; the
   engine holds as many as ForwardGears asks, up to PHYS_GEARS_MAX, and reads their lines up to GearNSetting
   with N = ForwardGears (manual, "More than seven forward gears (an extension of the engine)"): a car of seven
   gears or fewer reads exactly the game's seven lines. */
static void gear_settings(void) {
    int i, n;
    n = (int)hdv_f("DRIVELINE", "ForwardGears", 0, 5);
    if (n > PHYS_GEARS_MAX) {
        load_note("ForwardGears %d held to the engine's %d", n, PHYS_GEARS_MAX);
        n = PHYS_GEARS_MAX;
    }
    {
        float lines[PHYS_GEARS_MAX];
        int m = 0, steps[PHYS_GEARS_MAX] = {0}, top = n > 7 ? n : 7;
        for (i = 1; i <= top; i++) {
            char set_key[24];
            snprintf(set_key, sizeof(set_key), "Gear%dSetting", i);
            if (kv_find(D->hdv, D->hdv_count, "DRIVELINE", set_key)) lines[m++] = hdv_f("DRIVELINE", set_key, 0, 0);
        }
        for (i = 1; i <= n; i++) {
            if (m > 1 && m != n && n > 1) {
                float x = (float)(i - 1) * (float)(m - 1) / (float)(n - 1), t;
                int i0 = (int)floorf(x), k;
                if (i0 > m - 1) i0 = m - 1;
                t = x - (float)i0;
                k = (int)rintf(lines[i0] + (i0 + 1 < m ? (lines[i0 + 1] - lines[i0]) * t : 0.0f));
                if (k >= 0 && k < D->gear_list_count) steps[i - 1] = k;
            } else if (i <= m) {
                steps[i - 1] = (int)rintf(lines[i - 1]);
            }
        }
        for (i = 1; i <= n; i++) {
            char key[24];
            snprintf(key, sizeof(key), "Gear%d", i);
            add_setting("DRIVELINE", key, 0, 1, D->gear_list_count, steps[i - 1]);
        }
    }
}

/* The files the merged HDV names (engine, gears, tyres, physical model, damage), the settings they bring,
   the garage rules over them and the factory setup; the HDV's text is freed once the engine has read it. */
static void load_part_files(char *text, const char *hdv_dir, int ai) {
    char name[80];
    char path[PATH_CAP];
    /* The engine file is read at its Normal= (RestrictorPlate= with the track's plate) line of the merged HDV's
       [ENGINE] sections, with those sections' own lines (spec_freins_moteur 2.1). */
    load_engine(text, hdv_dir);
    free(text);
    collect_settings(D->engine_kv, D->engine_count, "ENGINE");
    /* The gear file gets ".INI" when the HDV gives no dot (NSC06_gears, RALLY_Gears), as the engine file: its
       lists are the gear settings' steps (spec_garage_moniteur 1.3). The last one found wins. */
    if (hdv_last_found(hdv_dir, "GearFile", ".INI", path, sizeof(path), name, sizeof(name))) load_gears(path);
    else load_note(name[0] ? "gearbox not found (%s)" : "gearbox: no GearFile%.0s", name);
    if (!D->gear_list_count) load_note("gearbox: no gear");
    {
        /* The tyres by name in the mod's TBC registry (spec_shared 1.1.3): the last TireBrand line of the merged
           HDV, or the GDB's TireBrandOverride, cut at its last dot; the first TBC of that name under VehiclesDir
           wins, wherever it is; the HDV's folder plays no part. */
        const Kv *tb = 0;
        int k;
        for (k = D->hdv_count - 1; k >= 0 && !tb; k--) {
            if (!D->hdv[k].op && D->hdv[k].str[0] && strcasecmp(D->hdv[k].key, "TireBrand") == 0) tb = &D->hdv[k];
        }
        str_copy(name, sizeof(name), g_tire_override[0] ? g_tire_override : tb ? tb->str : "");
        if (!name[0] || !vref_tbc_find(name, path, sizeof(path))) {
            path[0] = 0;
            load_note(name[0] ? "tyres not found (%s)" : "tyres: no TireBrand%.0s", name);
        }
    }
    load_tyres(path);
    /* The PM gets ".PM" when the HDV gives no dot (GTONE, AUDIR18, SPEED8 of RALLYWORLD4.0 write
       PhysicalModelFile=GTONE), as the engine, gear and damage files get theirs. */
    if (!hdv_last_found(hdv_dir, "PhysicalModelFile", ".PM", path, sizeof(path), name, sizeof(name))) {
        path[0] = 0;
        load_note(name[0] ? "PM not found (%s)" : "PM: no PhysicalModelFile%.0s", name);
    }
    load_pm(path);
    load_damage(hdv_dir);
    draft_setup();
    gear_settings();
    add_setting("DRIVELINE", "FinalDrive", 0, 1, D->final_list_count, (int)rintf(hdv_f("DRIVELINE", "FinalDriveSetting", 0, 0)));
    add_setting("DRIVELINE", "Reverse", 0, 1, D->gear_list_count, (int)rintf(hdv_f("DRIVELINE", "ReverseSetting", 0, 0)));
    add_setting("GENERAL", "FrontTireCompound", 0, 1, D->compound_count, (int)rintf(hdv_f("GENERAL", "FrontTireCompoundSetting", 0, 0)));
    add_setting("GENERAL", "RearTireCompound", 0, 1, D->compound_count, (int)rintf(hdv_f("GENERAL", "RearTireCompoundSetting", 0, 0)));
    garage_rules();
    memcpy(D->factory, D->settings, sizeof(D->factory));
    D->factory_count = D->setting_count;
    /* An AI definition's setup file over the HDV's, as the game reads it after loading the vehicle; a file it
       cannot read leaves the HDV's setup. */
    if (ai && D->setup[0] && !garage_vehicle_setup(D->setup)) load_note("AI setup unreadable (%s)", D->setup);
}

static int load_files(const char *veh_path, int ai) {
    char dir[PATH_CAP], hdv_path[PATH_CAP], hdv_dir[PATH_CAP];
    char *text = 0;
    int ok;
    hub_rule_read();
    g_loaded = 0;
    if (D == &g_def0) g_notes[0] = 0;
    if (!D->hdv) {
        D->hdv = xmalloc(sizeof(Kv) * HDV_KV_MAX);
    }
    D->bevel_in = 30;
    D->bevel_out = 42;
    memset(&g_car, 0, sizeof(g_car));
    g_car.def = D->id;
    g_car.grid_key = -1;
    {
        /* The wheel's grip Phi starts at 1 (the wheel's constructor, spec_pneu_joueur 2); the steps set it after. */
        int i;
        for (i = 0; i < 4; i++) g_car.w[i].phi = 1.0f;
    }
    parent_of(veh_path, dir, sizeof(dir));
    ok = veh_hdv_merged(veh_path, ai, hdv_path, sizeof(hdv_path), D->upg, sizeof(D->upg), D->code, &text);
    if (ok <= 0) {
        snprintf(g_status, sizeof(g_status), ok < 0 ? "physics: HDV unreadable" : "physics: HDV not found");
        return 0;
    }
    parent_of(hdv_path, hdv_dir, sizeof(hdv_dir));
    str_copy(D->key, sizeof(D->key), hdv_path);
    if (D == &g_def0) up_note(text, hdv_dir);
    /* The race model the feelers are generated from (its race model is loaded before the physics: race.c's
       spin_race_model for the player, spin_load_body for an AI car). */
    if (!spin_body_feeler_shape(D->body, &D->shape)) memset(&D->shape, 0, sizeof(D->shape));
    /* Its collision hull, from the same model (the triangles the other cars' feelers meet), and its cockpit info's
       BodySparks. */
    def_hull_take(D);
    D->body_sparks = spin_body_sparks(D->body);
    /* The HDV and its upgrade lines, read as one file (spec 3.1, 3.3). */
    D->hdv_count = parse_kv(text, D->hdv, HDV_KV_MAX, 1);
    if (D->hdv_count <= 0) {
        free(text);
        snprintf(g_status, sizeof(g_status), "physics: HDV unreadable");
        return 0;
    }
    D->setting_count = 0;
    D->gear_list_count = D->final_list_count = 0;
    collect_settings(D->hdv, D->hdv_count, 0);
    load_part_files(text, hdv_dir, ai);
    phys_apply_settings();
    if (!ai) {
        const char *why = compound_unusable(g_car.compound);
        if (!why) why = compound_unusable(g_car.compound_rear);
        if (why) {
            snprintf(g_status, sizeof(g_status), "physics: %s", why);
            load_note("refused: %s", why);
            return 0;
        }
    }
    if (!ai && !g_car.mb) {
        /* The player's car is the game's multibody model (spec_multicorps): a PM it cannot run (no body, a wheel or its
           carrier missing, a link to an unknown body) is refused, as the game stops at a PM error. */
        snprintf(g_status, sizeof(g_status), "physics: PM not supported by the multibody model (%s)", g_mb_why);
        load_note("multibody refusal: %s", g_mb_why);
        return 0;
    }
    /* Physics preparation (spec_reglages D.2, D.7.1): Fuel Consumption Multiplier x PlayerFuelMult, tyres mounted. */
    g_car.fuel_mult = sim_fmaxf(0.0f, settings_value("Fuel Consumption Multiplier", 1.0f)) * g_track_fuel_mult;
    tyre_mount(&g_car, 15);
    snprintf(g_status, sizeof(g_status), "physics: %.0f kg, %d gears, %d curves, %d settings", g_car.mass, g_car.gear_count, D->curve_count, D->setting_count);
    if (g_car.t.miss) {
        /* Keys the game reads without a default (spec_transmission_joueur 2.1): the port's fallback is not the game. */
        static const char *const keys[7] = {"ClutchTorque", "ClutchInertia", "ClutchFriction", "BaulkTorque", "WheelDrive", "ForwardGears",
                                            "EngineInertia"};
        size_t n = strlen(g_status);
        int k;
        snprintf(g_status + n, sizeof(g_status) - n, ", the port's fallback:");
        for (k = 0; k < 7; k++) {
            n = strlen(g_status);
            if (!(g_car.t.miss & (1 << k))) continue;
            snprintf(g_status + n, sizeof(g_status) - n, " %s", keys[k]);
            load_note("the port's fallback: %s", keys[k]);
        }
    }
    g_loaded = 1;
    g_generation++;
    return 1;
}

int phys_load(const char *veh_path) {
    return phys_load_body(veh_path, 0);
}

int phys_load_body(const char *veh_path, int body) {
    /* A car of its own: the A/B of its tyres on two threads again. */
    tab_reset();
    D = &g_def0;
    D->id = 0;
    D->body = body;
    D->gear_base_ok = 0;
    /* A car loaded again is prepared from its setup: no pit crew's value stands (spec_stands 8.10). */
    g_pitv_n = 0;
    g_pit_cmp[0] = g_pit_cmp[1] = g_pit_cmp[2] = g_pit_cmp[3] = -1;
    return load_files(veh_path, 0);
}

static void def_hull_free(VehDef *d) {
    free(d->hull_v);
    free(d->hull_i);
    hull_grid_free(&d->hull_g);
    free(d->hull_lim2);
    free(d->hull_fat);
    free(d->hull_fv);
    d->hull_v = 0;
    d->hull_i = 0;
    d->hull_lim2 = 0;
    d->hull_fat = d->hull_fv = 0;
    d->hull_vn = d->hull_n = d->hull_meshes = d->hull_out = d->hull_kib = 0;
}

static void def_free(VehDef *d) {
    if (!d || d == &g_def0) return;
    def_hull_free(d);
    deform_settings_free(&d->dset);
    free(d->hdv);
    free(d->engine_kv);
    free(d->dmg_kv);
    free(d->curves);
    free(d->compounds);
    free(d->tmpl);
    free(d->draft_t);
    free(d);
}

void phys_defs_clear(void) {
    int i;
    for (i = 1; i < g_def_n; i++) {
        def_free(g_defs[i]);
        g_defs[i] = 0;
    }
    g_def_n = 1;
    D = &g_def0;
}

static Kv *kv_shrink(Kv *kv, int count) {
    Kv *k;
    if (!kv) return 0;
    k = realloc(kv, sizeof(Kv) * (size_t)(count > 0 ? count : 1));
    return k ? k : kv;
}

/* An AI car's physics are the player's when its .veh names the same HDV with the same upgrade levels (its
   AIUpgradeClass and the track's configuration, spec 3.3). */
int phys_same_vehicle(const char *veh_path) {
    char hdv[320], sig[sizeof(g_def0.upg)];
    if (!g_def0.key[0] || veh_hdv_merged(veh_path, 1, hdv, sizeof(hdv), sig, sizeof(sig), 0, 0) <= 0) return 0;
    return strcasecmp(hdv, g_def0.key) == 0 && strcmp(sig, g_def0.upg) == 0;
}

/* An AI car of another vehicle than the player's: its own HDV merged with its AIUpgradeClass levels, engine, gear
   file, tyres, PM and damage file, its wheels from its own model (spin body), and the HDV's default setup. One
   definition per HDV and upgrade levels, shared by every car that uses it. The settled car is written to car_out
   (phys_state_bytes); the player's car and definition stay current. Returns 0 when the vehicle cannot be read. */
int phys_def_load(const char *veh_path, int body, void *car_out) {
    return phys_def_load_setup(veh_path, 0, body, car_out);
}

/* The same with an AI car's setup file (0 or "" the HDV's setup): one definition per HDV, upgrade levels and setup
   file. */
int phys_def_load_setup(const char *veh_path, const char *setup, int body, void *car_out) {
    static Car keep;
    VehDef *was = D, *d = 0;
    char status[sizeof(g_status)], hdv[320], sig[sizeof(g_def0.upg)];
    int loaded = g_loaded, generation = g_generation, i, ok;
    if (!setup) setup = "";
    if (!veh_path || !veh_path[0] || !car_out || veh_hdv_merged(veh_path, 1, hdv, sizeof(hdv), sig, sizeof(sig), 0, 0) <= 0) return 0;
    /* The liveries of a car share its physics (with the same setup file). */
    for (i = 1; i < g_def_n; i++) {
        VehDef *e = g_defs[i];
        if (e && strcasecmp(e->key, hdv) == 0 && strcmp(e->upg, sig) == 0 && strcasecmp(e->setup, setup) == 0) {
            d = e;
            break;
        }
    }
    /* The live car is built over and put back: in the module's own place, never in a car's buffer in use. */
    phys_state_release();
    memcpy(&keep, &g_car, sizeof(Car));
    str_copy(status, sizeof(status), g_status);
    if (!d) {
        if (g_def_n >= PHYS_DEF_MAX) return 0;
        d = calloc(1, sizeof(VehDef));
        if (!d) return 0;
        d->id = g_def_n;
        d->body = body;
        str_copy(d->setup, sizeof(d->setup), setup);
        D = d;
        ok = load_files(veh_path, 1);
        if (!ok) {
            D = was;
            free(d->hdv);
            free(d->engine_kv);
            free(d->dmg_kv);
            free(d->curves);
            free(d->compounds);
            free(d);
            memcpy(&g_car, &keep, sizeof(Car));
            g_loaded = loaded;
            g_generation = generation;
            str_copy(g_status, sizeof(g_status), status);
            return 0;
        }
        d->hdv = kv_shrink(d->hdv, d->hdv_count);
        d->engine_kv = kv_shrink(d->engine_kv, d->engine_count);
        d->dmg_kv = kv_shrink(d->dmg_kv, d->dmg_count);
        {
            /* The pieces of its race model that can come off. */
            PhysPartModel pm;
            if (spin_part_model(body, &pm)) phys_set_part_model(&pm);
        }
        d->tmpl = malloc(sizeof(Car));
        if (d->tmpl) memcpy(d->tmpl, &g_car, sizeof(Car));
        g_defs[g_def_n++] = d;
        memcpy(car_out, &g_car, sizeof(Car));
    } else {
        /* Same files: the car as first built from them. */
        ok = d->tmpl != 0;
        if (ok) memcpy(car_out, d->tmpl, sizeof(Car));
    }
    memcpy(&g_car, &keep, sizeof(Car));
    D = was;
    g_loaded = loaded;
    g_generation = generation;
    str_copy(g_status, sizeof(g_status), status);
    return ok;
}

/* ---------- a car's definition prepared on another thread (physics.h phys_def_prepare) ---------- */

VehDef *phys_def_prepare(const char *veh_path, const char *setup, int body, void *car_out) {
    VehDef *d;
    if (!phys_work_is_private() || !veh_path || !veh_path[0] || !car_out || !(d = calloc(1, sizeof(VehDef)))) return 0;
    /* its number is given when the main thread enters it (phys_def_adopt): 0 meanwhile, as its car's */
    d->body = body;
    str_copy(d->setup, sizeof(d->setup), setup ? setup : "");
    D = d;
    if (load_files(veh_path, 1)) {
        PhysPartModel pm;
        d->hdv = kv_shrink(d->hdv, d->hdv_count);
        d->engine_kv = kv_shrink(d->engine_kv, d->engine_count);
        d->dmg_kv = kv_shrink(d->dmg_kv, d->dmg_count);
        if (spin_part_model(body, &pm)) phys_set_part_model(&pm);
        if ((d->tmpl = malloc(sizeof(Car))) != 0) {
            memcpy(d->tmpl, &g_car, sizeof(Car));
            memcpy(car_out, &g_car, sizeof(Car));
            return d;
        }
    }
    phys_def_drop(d);
    return 0;
}

void phys_prep_use(struct VehDef *d) {
    if (!phys_work_is_private()) return;
    if (!d || !d->tmpl) {
        D = PHYS_WORK->own_def;
        return;
    }
    memcpy(&g_car, d->tmpl, sizeof(Car));
    D = d;
}

int phys_def_adopt(struct VehDef *d, void *car_out, int *fresh) {
    int i;
    *fresh = 0;
    if (!d || !d->tmpl || !car_out) return 0;
    for (i = 1; i < g_def_n; i++) {
        const VehDef *e = g_defs[i];
        if (e && strcasecmp(e->key, d->key) == 0 && strcmp(e->upg, d->upg) == 0 &&
            strcasecmp(e->setup, d->setup) == 0) {
            phys_def_drop(d);
            if (!e->tmpl) return 0;
            memcpy(car_out, e->tmpl, sizeof(Car));
            return i;
        }
    }
    if (g_def_n >= PHYS_DEF_MAX) {
        phys_def_drop(d);
        return 0;
    }
    d->id = g_def_n;
    ((Car *)d->tmpl)->def = d->id;
    g_defs[g_def_n++] = d;
    memcpy(car_out, d->tmpl, sizeof(Car));
    *fresh = 1;
    return d->id;
}

void phys_def_drop(struct VehDef *d) {
    if (!d) return;
    if (D == d) D = PHYS_WORK->own_def ? PHYS_WORK->own_def : &g_def0;
    def_free(d);
}

const char *phys_status(void) {
    return g_status;
}
