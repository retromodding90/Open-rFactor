/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The body's measures and moving parts: the parts' boxes and vertices, the car's kind and shape (top, sides,
   half width) the effects read, and the suspension's parts that follow the physics' wheels. */
#include "spin.h"
#include "common.h"
#include "scalar.h"
#include "soft.h"
#include "unionfind.h"
#include "vec3.h"

#include "apps.h"
#include "cockpit.h"
#include "glview.h"
#include "gmt.h"
#include "gmtcrypt.h"
#include "fsutil.h"
#include "image.h"
#include "lights.h"
#include "physics.h"
#include "mas.h"
#include "occl.h"
#include "omni.h"
#include "plat.h"
#include "port.h"
#include "prof.h"
#include "race.h"
#include "rainfx.h"
#include "rearview.h"
#include "rfm.h"
#include "settings.h"
#include "shaders.h"
#include "shadows.h"
#include "simthread.h"
#include "texcache.h"
#include "texanim.h"
#include "track.h"
#include "upfile.h"
#include "matreg.h"
#include "modfs.h"
#include "wiperfile.h"


#include <ctype.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "spin_internal.h"

/* Same side and far planes as the track batches of this track_draw. Not an occlusion test. */
int sphere_visible(const float c[3], float r) {
    return track_sphere_visible(c, r);
}

static const RMat k_plain_mat = {.prog = -1, .bucket = 3, .cull = 1, .src = 2, .dst = 1, .uv_sets = 1};

/* The states of a part: its material's, or opaque single-sided without one. */
const RMat *part_rmat(const SpinPart *part) {
    return part->mat >= 0 ? &g_mats[part->mat].r : &k_plain_mat;
}

/* Occlusion (port, occl.h): the part's box and its pieces' boxes and cones, from the vertices still at hand. A
   deformable part (the player's panels) may move each vertex by the damage file's largest limit: its boxes are grown
   by it and it has no cones. */
int part_box_count(const SpinPart *part) {
    int n = (part->icount + OCCL_PIECE_IDX - 1) / OCCL_PIECE_IDX;
    if (part->occ || part->vbo || !part->verts || !part->indices || part->vcount <= 0 || part->icount < 3) return 0;
    return 1 + (n < 2 ? 0 : n);
}

/* Room for n boxes in the model's block, made in one step for all the parts of an upload (upload_parts); the parts that
   have their boxes already follow the block when it moves. 0 when the heap has no room. */
int occ_room(int n) {
    OcclPiece *was = g_m->occ_store, *now;
    int p;
    if (n <= g_m->occ_cap) return 1;
    now = malloc((size_t)n * sizeof(OcclPiece));
    if (!now) return 0;
    if (g_m->occ_used > 0) memcpy(now, was, (size_t)g_m->occ_used * sizeof(OcclPiece));
    memset(now + g_m->occ_used, 0, (size_t)(n - g_m->occ_used) * sizeof(OcclPiece));
    for (p = 0; p < g_part_count; p++) {
        if (g_parts[p].occ) g_parts[p].occ = now + (g_parts[p].occ - was);
    }
    free(was);
    g_m->occ_store = now;
    g_m->occ_cap = n;
    return 1;
}

/* How far a part's vertices can move from their rest places with the deformation (spec_deformation): a mesh the game
   dents or a follower vertex by vertex, the largest limit; a rigid follower, the limit and its turn about the body's
   points (twice its size). 0 for a part that does not move. */
float part_dent_grow(const SpinPart *part) {
    if (!part->dent) return 0.0f;
    if (part->dent == DENT_RIGID && part->dp) return g_max_limit + 2.0f * part->dp->r;
    return g_max_limit;
}

void part_boxes(SpinPart *part) {
    int count = part_box_count(part), n = count - 1, p;
    float grow = part_dent_grow(part);
    int cone = !part->dent && part_rmat(part)->cull;
    if (!count) return;
    if (!occ_room(g_m->occ_used + count)) {
        g_occ_over++;
        return;
    }
    part->occ = g_m->occ_store + g_m->occ_used;
    g_m->occ_used += count;
    part->occ_n = n;
    part->occ_cones = 0;
    part->occ_emin = 1e30f;
    occl_piece_make(&part->occ[0], part->verts, 8 * sizeof(float), part->indices, part->icount, grow, 0);
    if (part->dash && cockpit_is_mirror(part->dash)) {
        /* Port tool (log.txt): the part of the rear view's picture this mirror shows. */
        float u0 = 1e30f, u1 = -1e30f, v0 = 1e30f, v1 = -1e30f;
        char line[160];
        int v;
        for (v = 0; v < part->vcount; v++) {
            const float *q = part->verts + (size_t)v * 8;
            if (q[6] < u0) u0 = q[6];
            if (q[6] > u1) u1 = q[6];
            if (q[7] < v0) v0 = q[7];
            if (q[7] > v1) v1 = q[7];
        }
        snprintf(line, sizeof(line), "rear view: a mirror of %d triangles shows u %.3f..%.3f, v %.3f..%.3f of its picture", part->icount / 3, u0, u1, v0,
                 v1);
        glview_log(line);
    }
    for (p = 0; p < n; p++) {
        int i0 = p * OCCL_PIECE_IDX, c = i0 + OCCL_PIECE_IDX < part->icount ? OCCL_PIECE_IDX : part->icount - i0;
        const OcclPiece *pc = &part->occ[1 + p];
        int k;
        occl_piece_make(&part->occ[1 + p], part->verts, 8 * sizeof(float), part->indices + i0, c, grow, cone);
        if (pc->cone.cut != 255) part->occ_cones++;
        for (k = 0; k < 3; k++) {
            if (pc->e[k] < part->occ_emin) part->occ_emin = pc->e[k];
        }
    }
}

/* The part's vertices in its material's layout (shaders.c rvert_write): position, normal, colour, uv pairs, tangents. */
uint8_t *part_vertices(const SpinPart *part, size_t *bytes) {
    const RMat *r = part_rmat(part);
    GmtPrim prim;
    uint8_t *out;
    memset(&prim, 0, sizeof(prim));
    prim.verts = part->verts;
    prim.vcount = part->vcount;
    prim.uv4 = part->uv4;
    prim.colors = part->colors;
    prim.bump = part->bump;
    *bytes = (size_t)part->vcount * (size_t)rvert_stride(r);
    out = xmalloc(*bytes);
    rvert_write(&prim, r, 0, out);
    return out;
}
int g_draw_id;
static float g_susp_d[4][2];
static float g_susp_u[4][2]; /* the carrier's up in the x-y plane, unit: (0, 1) without a turn */
static float g_susp_h[4][3]; /* ~Hub Damage: the moved hub's shift along the car, toe, camber (0: the game's pull) */
static unsigned g_susp_mask;
int g_susp_live, g_susp_replay, g_susp_cockpit_cam;
static unsigned g_susp_pulls;

static int susp_nearest(const float *p) {
    int k, best = 0;
    float bd = 3.4e38f;
    for (k = 0; k < 4; k++) {
        float dx, dy, dz, d;
        if (!g_wheel_found[k]) continue;
        dx = p[0] - g_wheel_geom[k][0];
        dy = p[1] - g_wheel_geom[k][1];
        dz = p[2] - g_wheel_geom[k][2];
        d = dx * dx + dy * dy + dz * dz;
        if (d < bd) {
            bd = d;
            best = k;
        }
    }
    return best;
}

static SuspPart *susp_entry(int p) {
    SpinPart *part = &g_parts[p];
    SuspPart *s;
    size_t bytes;
    int v;
    if (part->susp) return &g_m->susp[part->susp - 1];
    s = realloc(g_m->susp, (size_t)(g_m->susp_n + 1) * sizeof(SuspPart));
    if (!s) return 0;
    g_m->susp = s;
    s = &g_m->susp[g_m->susp_n];
    memset(s, 0, sizeof(*s));
    s->part = p;
    s->vcount = part->vcount;
    s->stride = rvert_stride(part_rmat(part));
    s->bytes = part_vertices(part, &bytes);
    s->w = malloc((size_t)part->vcount * sizeof(float));
    s->wheel = malloc((size_t)part->vcount);
    if (!s->bytes || !s->w || !s->wheel) {
        free(s->bytes);
        free(s->w);
        free(s->wheel);
        return 0;
    }
    for (v = 0; v < part->vcount; v++) {
        s->w[v] = 0.0f;
        s->wheel[v] = -1;
    }
    part->susp = (int16_t)(++g_m->susp_n);
    return s;
}

/* A part's extent in the car's frame. */
static void part_extent(const SpinPart *part, float lo[3], float hi[3]) {
    int v, k;
    for (k = 0; k < 3; k++) lo[k] = 1e30f, hi[k] = -1e30f;
    for (v = 0; v < part->vcount; v++) {
        const float *q = part->verts + (size_t)v * 8;
        for (k = 0; k < 3; k++) lo[k] = minf(lo[k], q[k]), hi[k] = maxf(hi[k], q[k]);
    }
}

/* m: a blended part this far beyond the opaque parts' box is no body (a lamp's glow or beam) */
#define BODY_GLOW_M 1.5f

/* The car's box (g_m->box_lo, box_hi: every part but the scene's and the far LODs) and its body's ends along (*zlo,
   *zhi: the same without the wheels and spindles). The parts drawn opaque (their destination blend ZERO) first; a
   blended one only within BODY_GLOW_M of their box: a lamp's beam may reach metres beyond the car (Venom RC3's reverse
   light, 7 m behind it), while a car's lamps, glass and decals lie on its body. */
static void body_box(float *zlo, float *zhi) {
    float olo[3], ohi[3], lo[3], hi[3];
    int p, k, pass;
    *zlo = 1e30f;
    *zhi = -1e30f;
    for (k = 0; k < 3; k++) g_m->box_lo[k] = 1e30f, g_m->box_hi[k] = -1e30f;
    for (pass = 0; pass < 2; pass++) {
        if (pass == 1) {
            v3_copy(olo, g_m->box_lo);
            v3_copy(ohi, g_m->box_hi);
        }
        for (p = 0; p < g_part_count; p++) {
            const SpinPart *part = &g_parts[p];
            int blended = part->dst_blend != 1, inside = 1;   /* (D3D's blend 1: ZERO) */
            if (part->scene || !part->verts || part->vcount <= 0 || part->lod_in > 0.0f) continue;
            if (blended != pass) continue;
            part_extent(part, lo, hi);
            for (k = 0; k < 3 && pass == 1 && olo[0] <= ohi[0]; k++)
                inside &= lo[k] >= olo[k] - BODY_GLOW_M && hi[k] <= ohi[k] + BODY_GLOW_M;
            if (!inside) continue;
            for (k = 0; k < 3; k++) {
                g_m->box_lo[k] = minf(g_m->box_lo[k], lo[k]);
                g_m->box_hi[k] = maxf(g_m->box_hi[k], hi[k]);
            }
            if (part->corner) continue;
            *zlo = minf(*zlo, lo[2]);
            *zhi = maxf(*zhi, hi[2]);
        }
    }
}

/* The port's animated pit crew (~Pit Crew Car Kind; not the game's: rFactor 1 has no key telling an open-wheeler from a
   closed car, PORTING "The animated crew's props, carried wheels, departure and filler"): a vertical ray from 2 cm above
   each front tyre's top (its centre and radius, the wheel's measure) up 0.8 m, against the triangles of the body's parts
   (every part but the wheels and spindles, the scene's and the far LODs): a hit is a body over the wheel. No hit over
   either front tyre: an open-wheeler. Also the body's half width, slice by slice along the car, above the front tyres'
   tops (where an open-wheeler's sidepods are not): the side of the chassis by the driver, for the fuel man. */
static void car_kind_keep(void);
void car_kind_measure(const char *veh_path) {
    int c, p, t, k, hit[2] = {0, 0};
    float top = -1e30f, zlo = 1e30f, zhi = -1e30f;
    char who[160] = "";
    char line[PATH_CAP + 160];
    const char *name = strrchr(veh_path ? veh_path : "", '/');
    g_m->kind = -1;
    for (k = 0; k < CAR_SLICES; k++) {
        for (t = 0; t < CAR_LAYERS; t++) g_m->body_hw[k][t] = -1.0f;
        for (t = 0; t < CAR_BINS; t++) g_m->body_top[k][t] = -1e30f;
    }
    if (!g_wheel_found[0] || !g_wheel_found[1]) {
        snprintf(line, sizeof(line), "spin: car kind (pit crew): %s: front tyres not found, not measured", name ? name + 1 : veh_path);
        glview_log(line);
        car_kind_keep();
        return;
    }
    for (c = 0; c < 2; c++) {
        float t2 = g_wheel_geom[c][1] + g_wheel_geom[c][3];
        if (t2 > top) top = t2;
    }
    body_box(&zlo, &zhi);
    g_m->body_z0 = zlo;
    g_m->body_y0 = top;
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        int v;
        if (part->corner || part->scene || !part->verts || part->vcount <= 0 || part->lod_in > 0.0f) continue;
        for (v = 0; v < part->vcount; v++) {
            const float *q = part->verts + (size_t)v * 8;
            int h = (int)((q[1] - top) / 0.1f), b = (int)(fabsf(q[0]) / 0.05f);
            k = (int)((q[2] - zlo) / 0.1f);
            if (k >= 0 && k < CAR_SLICES && b < CAR_BINS && q[1] > g_m->body_top[k][b]) g_m->body_top[k][b] = q[1];
            if (q[1] < top || h >= CAR_LAYERS) continue;
            if (k >= 0 && k < CAR_SLICES && fabsf(q[0]) > g_m->body_hw[k][h]) g_m->body_hw[k][h] = fabsf(q[0]);
        }
        if (!part->indices) continue;
        for (c = 0; c < 2; c++) {
            const float *g = g_wheel_geom[c];
            float x = g[0], z = g[2], y0 = g[1] + g[3] + 0.02f, y1 = y0 + 0.8f;
            if (hit[c]) continue;
            for (t = 0; t + 2 < part->icount && !hit[c]; t += 3) {
                const float *a = part->verts + (size_t)part->indices[t] * 8, *b = part->verts + (size_t)part->indices[t + 1] * 8,
                            *d = part->verts + (size_t)part->indices[t + 2] * 8;
                float e1x = b[0] - a[0], e1z = b[2] - a[2], e2x = d[0] - a[0], e2z = d[2] - a[2], den = e1x * e2z - e2x * e1z, u, w, y;
                if (fabsf(den) < 1e-9f) continue;
                u = ((x - a[0]) * e2z - e2x * (z - a[2])) / den;
                w = (e1x * (z - a[2]) - (x - a[0]) * e1z) / den;
                if (u < 0 || w < 0 || u + w > 1) continue;
                y = a[1] + u * (b[1] - a[1]) + w * (d[1] - a[1]);
                if (y >= y0 && y <= y1) {
                    hit[c] = 1;
                    if (!who[0] && part->instance >= 0 && part->instance < g_inst_count)
                        snprintf(who, sizeof(who), "%s at %.2f m (mesh %d, sphere %.2f %.2f %.2f r %.2f, %d triangles)", g_inst[part->instance].name, y,
                                 part->mesh_no, part->mesh_c[0], part->mesh_c[1], part->mesh_c[2], part->mesh_r, part->icount / 3);
                }
            }
        }
    }
    g_m->kind = !hit[0] && !hit[1];
    snprintf(line, sizeof(line), "spin: car kind (pit crew): %s: body over the front tyres LF %s RF %s%s%s: %s (tyre tops %.2f m, LF tyre at %.2f %.2f %.2f r %.2f, body %.2f to %.2f m along)",
             name ? name + 1 : veh_path, hit[0] ? "yes" : "no", hit[1] ? "yes" : "no", who[0] ? ", first " : "", who,
             g_m->kind ? "open wheels" : "closed wheels", top, g_wheel_geom[0][0], g_wheel_geom[0][1], g_wheel_geom[0][2], g_wheel_geom[0][3], zlo, zhi);
    glview_log(line);
    car_kind_keep();
}

/* The player's car's measure, kept apart from its model (the model swaps its race and showroom variants). */
static struct {
    int kind;
    float z0, y0, hw[CAR_SLICES][CAR_LAYERS];
    float top[CAR_SLICES][CAR_BINS];
    float lo[3], hi[3];
} g_player_kind = {-1, 0, 0, {{0}}, {{0}}, {0, 0, 0}, {0, 0, 0}};

static void car_kind_keep(void) {
    if (g_body_load) return;
    g_player_kind.kind = g_m->kind;
    g_player_kind.z0 = g_m->body_z0;
    g_player_kind.y0 = g_m->body_y0;
    memcpy(g_player_kind.hw, g_m->body_hw, sizeof(g_player_kind.hw));
    memcpy(g_player_kind.top, g_m->body_top, sizeof(g_player_kind.top));
    memcpy(g_player_kind.lo, g_m->box_lo, sizeof(g_player_kind.lo));
    memcpy(g_player_kind.hi, g_m->box_hi, sizeof(g_player_kind.hi));
}

/* A car's measure for the crew: the player's (kept apart, above), or an opponent model's own (its race model stays
   loaded through the session; an opponent model of the player's GEN reads the player's, as the wheels do). */
typedef struct KindView {
    int kind;
    float z0, y0;
    const float (*hw)[CAR_LAYERS];
    const float (*top)[CAR_BINS];
    const float *lo, *hi;
} KindView;

static void kind_view(int body, KindView *v) {
    const SpinModel *m = body ? body_model(physics_body(body)) : 0;
    if (!m || m == g_models[0]) {
        v->kind = g_player_kind.kind;
        v->z0 = g_player_kind.z0;
        v->y0 = g_player_kind.y0;
        v->hw = (const float (*)[CAR_LAYERS])g_player_kind.hw;
        v->top = (const float (*)[CAR_BINS])g_player_kind.top;
        v->lo = g_player_kind.lo;
        v->hi = g_player_kind.hi;
        return;
    }
    v->kind = m->kind;
    v->z0 = m->body_z0;
    v->y0 = m->body_y0;
    v->hw = (const float (*)[CAR_LAYERS])m->body_hw;
    v->top = (const float (*)[CAR_BINS])m->body_top;
    v->lo = m->box_lo;
    v->hi = m->box_hi;
}

int spin_body_car_box(int body, float lo[3], float hi[3]) {
    KindView v;
    kind_view(body, &v);
    if (v.kind < 0 || v.hi[0] < v.lo[0]) return 0;
    memcpy(lo, v.lo, 3 * sizeof(float));
    memcpy(hi, v.hi, 3 * sizeof(float));
    return 1;
}

int spin_body_windscreen(int body, float frame[12], float span[4], float *h, int n) {
    const SpinModel *m = body ? body_model(physics_body(body)) : 0;
    /* (an empty slot: the player's model, as its other measures) */
    if (!m) m = g_models[0];
    return m && m->rg && rainfx_glass_windscreen(m->rg, frame, span, h, n);
}

int spin_body_dents(int body, int car, float z_split, float sum[2][4]) {
    const SpinModel *m = body ? body_model(physics_body(body)) : 0;
    const DentCar *dc;
    int k, i, n = 0;
    memset(sum, 0, 2 * 4 * sizeof(float));
    /* (an empty slot: the player's model, as its other measures; its cars' lists by draw id, as dent_car_of) */
    if (!m) m = g_models[0];
    if (!m || car + 2 < 0 || car + 2 >= m->dcar_n) return 0;
    dc = &m->dcar[car + 2];
    for (k = dc->list.n - 1; k >= 0 && dc->list.op[k].type == DEFORM_DENT; k--) {
        const DeformOp *op = &dc->list.op[k];
        float *s = sum[op->p[2] < z_split ? 0 : 1];
        for (i = 0; i < 3; i++) s[i] += op->p[i] * op->len;
        s[3] += op->len;
        n++;
    }
    return n;
}

/* A part of the car's body as it is drawn outside the car (not a wheel or a spindle, the scene's or a far LOD's, a
   cockpit's alone or one off the car: inst_off, its pieces gone), the vertices it is drawn from: the car's soft
   panels as they hang (a panel off collapsed to a point), else its dents, else its rest. */
static const float *near_part_verts(const DentCar *dc, int p) {
    const SpinPart *part = &g_parts[p];
    const SoftCar *sc = dc ? dc->soft : 0;
    if (part->corner || part->scene || !part->verts || !part->indices || part->lod_in > 0.0f) return 0;
    if (part->instance >= 0 && (inst_off(part->instance) || !(g_inst[part->instance].show & SHOW_OUTSIDE))) return 0;
    if (sc && part->soft > 0 && sc->v[SOFT_CAR] && p < sc->parts && sc->v[SOFT_CAR][p]) return sc->v[SOFT_CAR][p];
    return dent_verts(dc, p);
}

/* The nearest point of a part's triangles to p (model frame) nearer than *best: written to q, its triangle's normal
   to n (turned as its vertices' own normals: out of the body), *best lowered. Its triangles of no area (a soft panel
   off the car) left out. */
static void near_part(const SpinPart *part, const float *v, const float p[3], float *best, float q[3], float n[3]) {
    int t;
    for (t = 0; t + 2 < part->icount; t += 3) {
        const float *a = v + (size_t)part->indices[t] * 8, *b = v + (size_t)part->indices[t + 1] * 8,
                    *c = v + (size_t)part->indices[t + 2] * 8;
        float e1[3], e2[3], f[3], o[3], vn[3], d;
        v3_sub(e1, b, a);
        v3_sub(e2, c, a);
        v3_cross(f, e1, e2);
        if (v3_dot(f, f) < 1e-10f) continue;
        v3_nearest_on_triangle(o, p, a, b, c);
        d = v3_dist(o, p);
        if (d >= *best) continue;
        *best = d;
        v3_copy(q, o);
        v3_add(vn, a + 3, b + 3);
        v3_add(vn, vn, c + 3);
        if (v3_dot(f, vn) < 0.0f) v3_scale(f, f, -1.0f);
        v3_unit(f, 1e-12f);
        v3_copy(n, f);
    }
}

float spin_body_near(int body, int car, unsigned gone, const float p[3], float reach, float q[3], float n[3]) {
    SpinModel *keep = g_m;
    const SpinModel *m = body ? body_model(physics_body(body)) : 0;
    const DentCar *dc;
    unsigned keep_gone = g_gone_mask;
    float best = reach;
    int i;
    /* (an empty slot: the player's model, as its other measures; the drawing's own state for the model and the pieces
       off its car while it is read, then given back) */
    if (!m) m = g_models[0];
    if (!m) return reach;
    g_m = (SpinModel *)m;
    g_gone_mask = gone;
    dc = car + 2 >= 0 && car + 2 < m->dcar_n ? &m->dcar[car + 2] : 0;
    for (i = 0; i < g_part_count; i++) {
        const SpinPart *part = &g_parts[i];
        const float *v = near_part_verts(dc, i);
        if (v && v3_dist(p, part->mesh_c) - part->mesh_r < best) near_part(part, v, p, &best, q, n);
    }
    g_m = keep;
    g_gone_mask = keep_gone;
    return best;
}

float spin_body_top_of(int body, float z, float x0, float x1) {
    KindView v;
    int k, b, b0 = (int)(x0 / 0.05f), b1 = (int)(x1 / 0.05f);
    float y = -1e30f;
    kind_view(body, &v);
    k = (int)((z - v.z0) / 0.1f);
    if (v.kind < 0 || k < 0 || k >= CAR_SLICES) return y;
    if (b0 < 0) b0 = 0;
    for (b = b0; b <= b1 && b < CAR_BINS; b++) {
        if (v.top[k][b] > y) y = v.top[k][b];
    }
    return y;
}

float spin_body_side_of(int body, float z) {
    KindView v;
    int k, h;
    float w = -1.0f;
    kind_view(body, &v);
    k = (int)((z - v.z0) / 0.1f);
    if (v.kind < 0 || k < 0 || k >= CAR_SLICES) return w;
    for (h = 0; h < CAR_LAYERS; h++) {
        if (v.hw[k][h] > w) w = v.hw[k][h];
    }
    return w;
}

int spin_body_car_kind(int body) {
    KindView v;
    kind_view(body, &v);
    return v.kind;
}

int spin_car_kind(void) {
    return g_player_kind.kind;
}

float spin_body_half_width_of(int body, float z, float y, char *profile, size_t cap) {
    KindView v;
    int k, h;
    float w = -1.0f;
    if (profile && cap) profile[0] = 0;
    kind_view(body, &v);
    if (v.kind < 0) return -1.0f;
    k = (int)((z - v.z0) / 0.1f);
    if (k < 0 || k >= CAR_SLICES) return -1.0f;
    for (h = 0; h < CAR_LAYERS; h++) {
        float yh = v.y0 + 0.1f * (float)h;
        if (profile && cap) {
            size_t n = strlen(profile);
            snprintf(profile + n, cap - n, "%s%.1f:%.2f", h ? " " : "", yh, v.hw[k][h]);
        }
        if (yh + 0.1f > y && v.hw[k][h] > w) w = v.hw[k][h];
    }
    return w;
}

void susp_prepare(void) {
    char line[160];
    short all = dv_find("SUSPENSION");
    int k, p, v;
    susp_free(g_m);
    for (k = 0; k < 4; k++) {
        short inst = dv_find(g_m->susp_ins[k]);
        int whole = inst >= 0, mesh = -1;
        float lo = 3.4e38f, hi = -3.4e38f, a, b;
        if (!whole) {
            if (all < 0) continue;
            inst = all;
        }
        for (p = 0; p < g_part_count; p++) {
            const SpinPart *part = &g_parts[p];
            if (part->instance == inst && !part->scene && part->lod_in == 0.0f) mesh = part->mesh_no;
        }
        if (mesh < 0) {
            snprintf(line, sizeof(line), "spin: %s: Disabling suspension deformation because instance has no mesh with an LOD switch in of 0.0",
                     g_inst[inst].name);
            glview_log(line);
            if (!whole) all = -1;
            continue;
        }
        for (p = 0; p < g_part_count; p++) {
            const SpinPart *part = &g_parts[p];
            if (part->instance != inst || part->mesh_no != mesh || part->scene || !part->verts) continue;
            for (v = 0; v < part->vcount; v++) {
                const float *s = part->verts + (size_t)v * 8;
                float ax = fabsf(s[0]);
                if (!whole && susp_nearest(s) != k) continue;
                if (ax < lo) lo = ax;
                if (ax > hi) hi = ax;
            }
        }
        if (!(hi >= lo)) continue;
        a = lo + g_m->susp_conn[k][0] * (hi - lo);
        b = lo + g_m->susp_conn[k][1] * (hi - lo);
        for (p = 0; p < g_part_count; p++) {
            const SpinPart *part = &g_parts[p];
            SuspPart *s;
            if (part->instance != inst || part->mesh_no != mesh || part->scene || !part->verts || part->vcount <= 0) continue;
            s = susp_entry(p);
            if (!s) continue;
            for (v = 0; v < part->vcount; v++) {
                const float *q = part->verts + (size_t)v * 8;
                float w;
                if (!whole && susp_nearest(q) != k) continue;
                w = b <= a ? 0.0f : (fabsf(q[0]) - a) / (b - a);
                s->w[v] = w < 0.0f ? 0.0f : w > 1.0f ? 1.0f : w;
                s->wheel[v] = (int8_t)k;
            }
        }
    }
    if (g_m->susp_n) {
        int n = 0;
        for (k = 0; k < g_m->susp_n; k++) n += g_m->susp[k].vcount;
        snprintf(line, sizeof(line), "spin: suspension pulled with the wheels: %d parts, %d vertices (FL %s, FR %s, RL %s, RR %s)", g_m->susp_n, n,
                 g_m->susp_ins[0][0] ? g_m->susp_ins[0] : "SUSPENSION", g_m->susp_ins[1][0] ? g_m->susp_ins[1] : "SUSPENSION",
                 g_m->susp_ins[2][0] ? g_m->susp_ins[2] : "SUSPENSION", g_m->susp_ins[3][0] ? g_m->susp_ins[3] : "SUSPENSION");
        glview_log(line);
    }
}

SuspCar *susp_car(void) {
    SpinModel *m = g_m;
    int slot = g_draw_id + 2, s;
    if (slot < 0) slot = 0;
    if (slot >= m->susp_cars) {
        int n = slot + 1 > 2 * m->susp_cars ? slot + 1 : 2 * m->susp_cars;
        SuspCar *c = realloc(m->susp_car, (size_t)n * sizeof(SuspCar));
        if (!c) return 0;
        for (s = m->susp_cars; s < n; s++) memset(&c[s], 0, sizeof(SuspCar));
        m->susp_car = c;
        m->susp_cars = n;
    }
    return &m->susp_car[slot];
}

void susp_begin(const float pos[3], const SpinWheels *wheels) {
    float d2 = 0.0f;
    int mode, k;
    SuspCar *c;
    g_susp_live = 0;
    if (!g_m->susp_n || g_piece_only >= 0 || !wheels || !(c = susp_car())) return;
    if (g_cam_valid) {
        float dx = g_cam_eye[0] - pos[0], dz = g_cam_eye[2] - pos[2];
        d2 = dx * dx + dz * dz;
    }
    if (d2 < 160000.0f && !(g_susp_cockpit_cam && !(settings_value("Wheels Visible In Cockpit", 1.0f) != 0.0f && g_front_in_cockpit)) &&
        ((g_watched && settings_value("Player Detail", 3.0f) >= 1.0f) || g_susp_replay) && d2 < 2500.0f) {
        unsigned mask;
        mode = g_dv_mode >= 0 ? g_dv_mode : 0;
        mask = mode == 0 ? 15u : mode == 1 ? 3u : mode == 2 ? (settings_value("Shadows In TV Cockpit", 0.0f) != 0.0f ? 15u : 3u) : 0u;
        for (k = 0; k < 4; k++) {
            float ux = 0.0f, uy = 1.0f, n;
            if (!(mask & (1u << k)) || (g_gone_mask & (1u << k))) continue;
            c->d[k][0] = wheels->offset[k][0];
            c->d[k][1] = wheels->offset[k][1];
            /* The game builds the turn from the spindle's matrix (its up axis in the x-y plane, the identity when both
               are 0); on the full physics the carrier's up of now (static camber included). */
            if (wheels->full && (n = sqrtf(wheels->up[k][0] * wheels->up[k][0] + wheels->up[k][1] * wheels->up[k][1])) > 0.0f) {
                ux = wheels->up[k][0] / n;
                uy = wheels->up[k][1] / n;
            }
            c->u[k][0] = ux;
            c->u[k][1] = uy;
            c->h[k][0] = wheels->hub_z[k];
            c->h[k][1] = wheels->hub_toe[k];
            c->h[k][2] = wheels->hub_cam[k];
            c->have |= 1u << k;
        }
    }
    memcpy(g_susp_d, c->d, sizeof(g_susp_d));
    memcpy(g_susp_u, c->u, sizeof(g_susp_u));
    memcpy(g_susp_h, c->h, sizeof(g_susp_h));
    g_susp_mask = c->have;
    g_susp_live = c->have != 0;
}

/* The buffer the part is drawn from in this car's draw: a block of its pulled vertices (made at the car's first draw of
   the frame, kept for its other views), 0 when there is none. */
unsigned susp_vbo(SpinPart *part) {
    SuspPart *s = &g_m->susp[part->susp - 1];
    unsigned frame = glview_frame_number();
    int k, slot = -1, v;
    size_t size = (size_t)s->vcount * (size_t)s->stride;
    uint8_t *dst;
    for (k = 0; k < s->ring; k++) {
        if (s->vbo[k] && s->frame[k] == frame && s->car[k] == g_draw_id) return s->vbo[k];
    }
    for (k = 0; k < s->ring && slot < 0; k++) {
        int at = (s->next + k) % s->ring;
        if (!s->vbo[at] || frame - s->frame[at] >= 3u) slot = at;
    }
    if (slot < 0) {
        /* Every block is the GPU's: the ring grows (no cap on the cars pulled in one frame, as the game). */
        int grown = s->ring + SUSP_RING;
        unsigned *vbo = realloc(s->vbo, (size_t)grown * sizeof(unsigned));
        void **blk = vbo ? realloc(s->blk, (size_t)grown * sizeof(void *)) : 0;
        unsigned *fr = blk ? realloc(s->frame, (size_t)grown * sizeof(unsigned)) : 0;
        int *car = fr ? realloc(s->car, (size_t)grown * sizeof(int)) : 0;
        if (vbo) s->vbo = vbo;
        if (blk) s->blk = blk;
        if (fr) s->frame = fr;
        if (!car) return 0;
        s->car = car;
        for (k = s->ring; k < grown; k++) {
            s->vbo[k] = 0;
            s->blk[k] = 0;
            s->frame[k] = 0;
            s->car[k] = -1;
        }
        slot = s->ring;
        s->ring = grown;
    }
    if (!s->blk[slot]) {
        s->blk[slot] = gfx_block_alloc(size, "pulled suspension");
        if (!s->blk[slot]) return 0;
        s->vbo[slot] = gfx_buf_new();
        gfx_buf_block(GFX_VERTICES, s->vbo[slot], s->blk[slot]);
    }
    s->next = (slot + 1) % s->ring;
    dst = s->blk[slot];
    if (part->verts && part->vcount == s->vcount) {
        /* A part the deformation moves keeps its CPU mesh: the car's shape of now (its copy, else the rest). */
        GmtPrim prim;
        memset(&prim, 0, sizeof(prim));
        prim.verts = (float *)dent_verts(dent_car_of(g_draw_id, 0), (int)(part - g_parts));
        prim.vcount = part->vcount;
        prim.uv4 = part->uv4;
        prim.colors = part->colors;
        prim.bump = part->bump;
        rvert_write(&prim, part_rmat(part), 0, dst);
    } else {
        memcpy(dst, s->bytes, size);
    }
    for (v = 0; v < s->vcount; v++) {
        int k2 = s->wheel[v];
        float *f;
        float qx, qy, ux, uy;
        if (k2 < 0 || !(g_susp_mask & (1u << k2)) || s->w[v] == 0.0f) continue;
        f = (float *)(dst + (size_t)v * (size_t)s->stride);
        /* q: its offset from the wheel's place at the load; R q - q: the camber's turn about z (R takes (0, 1) to u). */
        qx = f[0] - g_wheel_geom[k2][0];
        qy = f[1] - g_wheel_geom[k2][1];
        ux = g_susp_u[k2][0];
        uy = g_susp_u[k2][1];
        if (g_susp_h[k2][0] != 0.0f || g_susp_h[k2][1] != 0.0f || g_susp_h[k2][2] != 0.0f) {
            /* ~Hub Damage (port choice): the pulled part follows the moved hub, its turn (camber about z, then toe about y)
               before the carrier's, and its shift along the car; across and up the wheel's offset holds it already. */
            const float *hh = g_susp_h[k2];
            float qz = f[2] - g_wheel_geom[k2][2], cc = cosf(hh[2]), sc = sinf(hh[2]), ct = cosf(hh[1]), st = sinf(hh[1]);
            float ax = cc * qx - sc * qy, ay = sc * qx + cc * qy, bx = ct * ax + st * qz, bz = -st * ax + ct * qz;
            f[0] += s->w[v] * (g_susp_d[k2][0] + (uy * bx + ux * ay - qx));
            f[1] += s->w[v] * (g_susp_d[k2][1] + (-ux * bx + uy * ay - qy));
            f[2] += s->w[v] * (hh[0] + bz - qz);
            continue;
        }
        f[0] += s->w[v] * (g_susp_d[k2][0] + (uy * qx + ux * qy - qx));
        f[1] += s->w[v] * (g_susp_d[k2][1] + (-ux * qx + uy * qy - qy));
    }
    s->frame[slot] = frame;
    s->car[slot] = g_draw_id;
    g_susp_pulls++;
    return s->vbo[slot];
}

void spin_set_susp_frame(int replay, int cockpit_cam) {
    g_susp_replay = replay != 0;
    g_susp_cockpit_cam = cockpit_cam != 0;
}

unsigned spin_susp_pulls(void) {
    unsigned n = g_susp_pulls;
    g_susp_pulls = 0;
    return n;
}
