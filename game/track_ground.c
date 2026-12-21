/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The ground and the collisions (spec_collisions_joueur): the game's search grid of the scene, the height and the
   surface under a point, the segments against the walls, the feelers, the triggers, and their counters. */
#include "track.h"
#include "cockpit.h"
#include "common.h"
#include "crew.h"
#include "hash.h"
#include "mat4.h"
#include "matreg.h"
#include "image.h"
#include "physics.h"
#include "prof.h"

#include "fsutil.h"
#include "gamerand.h"
#include "glview.h"
#include "gmt.h"
#include "hat.h"
#include "lights.h"
#include "loadbar.h"
#include "mas.h"
#include "modfs.h"
#include "objects.h"
#include "omni.h"
#include "occl.h"
#include "particles.h"
#include "plat.h"
#include "movie.h"
#include "nethash.h"
#include "port.h"
#include "rainfx.h"
#include "rfm.h"
#include "settings.h"
#include "spots.h"
#include "shaders.h"
#include "shadows.h"
#include "simthread.h"
#include "sky.h"
#include "spin.h"
#include "pylon.h"
#include "texanim.h"
#include "water.h"

#include <ctype.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <strings.h>

#include "track_internal.h"

/* ---- The game's search grid of the scene (spec_collisions_joueur 25; searchgrid.cpp, CollObjects.cpp) ---- */

/* The six directions of a mesh's slabs (an icosahedron's), as the game builds them (single precision) and tests them
   (double). */
static const float k_slab_f[6][3] = {{0.0f, 0.0f, 1.0f},
                                     {0.89442718f, 0.0f, 0.44721359f},
                                     {0.2763932f, 0.85065079f, 0.44721359f},
                                     {-0.72360682f, 0.52573109f, 0.44721359f},
                                     {-0.72360682f, -0.52573109f, 0.44721359f},
                                     {0.2763932f, -0.85065079f, 0.44721359f}};
static const double k_slab_d[6][3] = {{0.0, 0.0, 1.0},
                                      {0.8944271909999159, 0.0, 0.4472135954999579},
                                      {0.276393202250021, 0.8506508083520399, 0.4472135954999579},
                                      {-0.7236067977499789, 0.5257311121191336, 0.4472135954999579},
                                      {-0.7236067977499789, -0.5257311121191336, 0.4472135954999579},
                                      {0.276393202250021, -0.8506508083520399, 0.4472135954999579}};

/* The farthest vertex of the mesh from (x, y, z), double. */
static double sg_far(const GmtMesh *m, double x, double y, double z) {
    double best = 0.0;
    int p, v;
    for (p = 0; p < m->prim_count; p++) {
        const GmtPrim *pr = &m->prims[p];
        for (v = 0; v < pr->vcount; v++) {
            const float *q = pr->verts + (size_t)v * 8;
            double dx = (double)q[0] - x, dy = (double)q[1] - y, dz = (double)q[2] - z;
            double d = dz * dz + dy * dy + dx * dx;
            if (d > best) best = d;
        }
    }
    return sqrt(best);
}

/* The game's sphere of a fixed collision instance (its first mesh): from the file's centre, a walk on a lattice of 2 %
   of the file's radius; of the 27 points around the current one (x fastest, then y, then z) the first whose farthest
   vertex is strictly nearest becomes the centre, unless it is the current one (the end); 25 moves at most. The
   radius is that point's farthest vertex. */
static void sg_sphere(const GmtMesh *m, float c[3], float *r) {
    double h = 0.02 * (double)m->sphere[3], c0[3], cache[27], old[27], best = 0.0, bp[3];
    int off[3] = {0, 0, 0}, it, n, k;
    for (k = 0; k < 3; k++) bp[k] = c0[k] = (double)m->sphere[k];
    for (n = 0; n < 27; n++) cache[n] = -1.0;
    for (it = 0; it < 25; it++) {
        int bi = 1, bj = 1, bk = 1, idx;
        best = 1.0e308;
        for (idx = 0; idx < 27; idx++) {
            int i = idx % 3, j = idx / 3 % 3, kk = idx / 9;
            double x = (double)(off[0] + i - 1) * h + c0[0], y = (double)(off[1] + j - 1) * h + c0[1], z = (double)(off[2] + kk - 1) * h + c0[2];
            double *cv = &cache[9 * i + 3 * j + kk];
            if (*cv < 0.0) *cv = sg_far(m, x, y, z);
            if (*cv < best) {
                best = *cv;
                bi = i;
                bj = j;
                bk = kk;
                bp[0] = x;
                bp[1] = y;
                bp[2] = z;
            }
        }
        if (bi == 1 && bj == 1 && bk == 1) break;
        memcpy(old, cache, sizeof(old));
        for (n = 0; n < 27; n++) {
            int i = n / 9 + bi - 1, j = n / 3 % 3 + bj - 1, kk = n % 3 + bk - 1;
            cache[n] = i >= 0 && i < 3 && j >= 0 && j < 3 && kk >= 0 && kk < 3 ? old[9 * i + 3 * j + kk] : -1.0;
        }
        off[0] += bi - 1;
        off[1] += bj - 1;
        off[2] += bk - 1;
    }
    for (k = 0; k < 3; k++) c[k] = (float)bp[k];
    *r = (float)best;
}

/* The grid's level of a mesh for the instance's box: 0 with a LODIn; else 4, less 2 with the GMT's flag 0x200 and 1
   when the line is CollTarget. The box takes the meshes of the instance's highest level. */
void sg_mesh(const GmtMesh *mesh, const MeshReq *req) {
    ScnInst *s;
    float lodin;
    int level, p, v, k;
    if (req->inst < 0 || req->inst >= g_sinst_n) return;
    s = &g_sinst[req->inst];
    lodin = req->lod_in > 0.0f ? req->lod_in : mesh->lod_in;
    level = lodin != 0.0f ? 0 : ((mesh->flags & 0x200u) ? 2 : 4) - (req->mesh_coll ? 1 : 0);
    if (level > s->ext_level) {
        s->ext_level = level;
        for (k = 0; k < 3; k++) {
            s->ext_lo[k] = 3.4028235e38f;
            s->ext_hi[k] = -3.4028235e38f;
        }
    }
    for (p = 0; p < mesh->prim_count; p++) {
        const GmtPrim *pr = &mesh->prims[p];
        if (level != s->ext_level) continue;
        for (v = 0; v < pr->vcount; v++) {
            const float *q = pr->verts + (size_t)v * 8;
            for (k = 0; k < 3; k++) {
                if (q[k] < s->ext_lo[k]) s->ext_lo[k] = q[k];
                if (q[k] > s->ext_hi[k]) s->ext_hi[k] = q[k];
            }
        }
    }
    /* A fixed collision instance: not moveable, its first mesh CollTarget, not a timing trigger. Its entry is made with
       its first mesh. */
    if (req->mesh_index == 0 && (req->flags & MESH_COLL) && !req->moveable && !s->trigger && s->ci < 0) {
        if (g_ci_n >= g_ci_cap) {
            int cap = g_ci_cap ? g_ci_cap * 2 : 1024;
            CollInst *grown = mem_must_realloc(g_ci, (size_t)cap * sizeof(CollInst), "the fixed collision instances");
            if (!grown) return;
            g_ci = grown;
            g_ci_cap = cap;
        }
        sg_inst_make(mesh, req->inst, &g_ci[g_ci_n]);
        s->ci = g_ci_n++;
    }
}

void sg_inst_make(const GmtMesh *mesh, int rank, CollInst *ci) {
    int p, v, count = 0;
    memset(ci, 0, sizeof(*ci));
    ci->rank = rank;
    sg_sphere(mesh, ci->c, &ci->r);
    for (p = 0; p < mesh->prim_count; p++) count += mesh->prims[p].vcount;
    if (count > 75) {
        int d;
        ci->has_slab = 1;
        for (d = 0; d < 6; d++) {
            ci->slab[2 * d] = 3.4028235e38f;
            ci->slab[2 * d + 1] = -3.4028235e38f;
        }
        for (p = 0; p < mesh->prim_count; p++) {
            const GmtPrim *pr = &mesh->prims[p];
            for (v = 0; v < pr->vcount; v++) {
                const float *q = pr->verts + (size_t)v * 8;
                for (d = 0; d < 6; d++) {
                    float x = (float)((double)q[0] * k_slab_f[d][0] + (double)q[1] * k_slab_f[d][1] + (double)q[2] * k_slab_f[d][2]);
                    if (x < ci->slab[2 * d]) ci->slab[2 * d] = x;
                    if (x > ci->slab[2 * d + 1]) ci->slab[2 * d + 1] = x;
                }
            }
        }
    }
}

/* A coordinate's cell (the game: truncated, held in 0..7; a value held there is also in the grid's outside list, which a
   query meets last: never first, so it does not change the order). */
static int sg_cell(double v, double x0, double s) {
    int c = (int)((v - x0) * s);
    return c < 0 ? 0 : c > 7 ? 7 : c;
}

/* After the scene's meshes: the grid over the boxes of the fixed instances with the CollTarget bit; each fixed
   collision instance's cells. Without a valid extent (none, or flat in x, y or z) every query is the cell 0's. */
void sg_finish(void) {
    float lo[3] = {3.4028235e38f, 3.4028235e38f, 3.4028235e38f}, hi[3] = {-3.4028235e38f, -3.4028235e38f, -3.4028235e38f};
    int i, k;
    for (i = 0; i < g_sinst_n; i++) {
        const ScnInst *s = &g_sinst[i];
        if (!s->coll_bit || s->moveable || s->ext_level < 0) continue;
        for (k = 0; k < 3; k++) {
            if (s->ext_lo[k] < lo[k]) lo[k] = s->ext_lo[k];
            if (s->ext_hi[k] > hi[k]) hi[k] = s->ext_hi[k];
        }
    }
    if (hi[0] <= lo[0] || lo[1] >= hi[1] || hi[2] <= lo[2]) {
        g_sg_x0 = g_sg_z0 = 0.0;
        g_sg_sx = g_sg_sz = 0.0;
    } else {
        g_sg_x0 = lo[0];
        g_sg_sx = (float)(8.0 / ((double)hi[0] - (double)lo[0]));
        g_sg_z0 = lo[2];
        g_sg_sz = (float)(8.0 / ((double)hi[2] - (double)lo[2]));
    }
    for (i = 0; i < g_ci_n; i++) sg_inst_cells(&g_ci[i]);
}

void sg_inst_cells(CollInst *ci) {
    ci->ix0 = sg_cell((double)ci->c[0] - ci->r, g_sg_x0, g_sg_sx);
    ci->ix1 = sg_cell((double)ci->c[0] + ci->r, g_sg_x0, g_sg_sx);
    ci->iz0 = sg_cell((double)ci->c[2] - ci->r, g_sg_z0, g_sg_sz);
    ci->iz1 = sg_cell((double)ci->c[2] + ci->r, g_sg_z0, g_sg_sz);
}

void track_search_grid(double *x0, double *sx, double *z0, double *sz) {
    *x0 = g_sg_x0;
    *sx = g_sg_sx;
    *z0 = g_sg_z0;
    *sz = g_sg_sz;
}

int sg_ci_of(int inst) {
    return inst >= 0 && inst < g_sinst_n ? g_sinst[inst].ci : -1;
}

void sg_free(void) {
    free(g_ci);
    g_ci = 0;
    g_ci_n = g_ci_cap = 0;
    g_sg_x0 = g_sg_z0 = g_sg_sx = g_sg_sz = 0.0;
}

/* Loaded instances' VisGroups, for the count of those each session hides (track_status). */
unsigned *g_inst_vis;
int g_inst_count, g_inst_moveable, g_inst_cap;

/* PLR Track Detail 0..3 picks which of the low five VisGroups bits load; bits from 32 up always do. */
unsigned visgroup_mask(void) {
    static const unsigned k_detail[4] = {16, 4 | 8, 2 | 4 | 8, 1 | 2 | 4 | 8};
    int d = (int)settings_value("Track Detail", 2);
    if (d < 0) d = 0;
    if (d > 3) d = 3;
    return ~31u | k_detail[d];
}

int trigger_for(const char *instance) {
    static const struct { const char *name; int bit; } k_triggers[] = {
        {"xfinish", TRIGGER_FINISH}, {"xsector1", TRIGGER_SECTOR1}, {"xsector2", TRIGGER_SECTOR2},
        {"xpitin", TRIGGER_PITIN}, {"xpitout", TRIGGER_PITOUT},
    };
    size_t i;
    for (i = 0; i < sizeof(k_triggers) / sizeof(k_triggers[0]); i++) {
        if (strcasecmp(instance, k_triggers[i].name) == 0) return k_triggers[i].bit;
    }
    return 0;
}

int pit_object(const char *instance) {
    static const struct { const char *prefix; int kind, first; } k_kinds[] = {
        {"PDOOR", PIT_DOOR, 0}, {"PTENT", PIT_TENT, 0}, {"PITBOX", PIT_BOX, 1},
    };
    size_t i;
    for (i = 0; i < sizeof(k_kinds) / sizeof(k_kinds[0]); i++) {
        size_t n = strlen(k_kinds[i].prefix);
        const char *d = instance + n;
        int pit;
        if (strncasecmp(instance, k_kinds[i].prefix, n) != 0 || !isdigit((unsigned char)d[0]) || !isdigit((unsigned char)d[1]) || d[2]) {
            continue;
        }
        pit = (d[0] - '0') * 10 + (d[1] - '0') - k_kinds[i].first;
        return pit >= 0 && pit < PIT_OBJ_PITS ? 1 + k_kinds[i].kind * PIT_OBJ_PITS + pit : 0;
    }
    return 0;
}

/* STARTLIGHT/STARTGLOW and PITLIGHTOUT/PITGLOWOUT carry a per-state on/off sequence. */
int signal_kind(const char *name) {
    if (strcasecmp(name, "STARTLIGHT") == 0 || strcasecmp(name, "STARTGLOW") == 0) return 1;
    if (strcasecmp(name, "PITLIGHTOUT") == 0 || strcasecmp(name, "PITGLOWOUT") == 0) return 2;
    return 0;
}

int track_height(float x, float z, float y_hint, float *y, float normal[3]) {
    return track_surface(x, z, y_hint, y, normal, 0);
}

/* track_height for the drawing (spin's debris): the same answer, without the counters, which belong to the steps'
   thread (simthread.h). */
int track_height_draw(float x, float z, float y_hint, float *y, float normal[3]) {
    unsigned tests = 0;
    return hat_surface(x, z, y_hint, y, normal, 0, &tests);
}

static const TrackTerrain *terrain_of(uint8_t ter) {
    return ter < g_ter_count ? &g_ter[ter] : &k_default_terrain;
}

/* The "prof track:" line (port tool): the physics' queries of the track since the last line, calls and triangles looked
   at; the time of one call in 16, times 16. */
enum { TQ_SURFACE, TQ_FEELERS, TQ_TRIGGERS, TQ_N };
static unsigned g_tq_calls[TQ_N], g_tq_tests[TQ_N];
static uint64_t g_tq_us[TQ_N];
static unsigned g_trig_hits; /* track_triggers answered from its cache */

/* The game's ground query (hat_query) over the scene's ground and the regions loaded while driving (track_drive.c,
   their set at this step): the triangle hint first, in whichever ground holds it, kept as hat_query keeps it; else each
   ground in turn, the scene's first, each search going on from the nearest surface found so far (a tie keeps the
   first). Without a region, hat_query on the scene's ground alone. The triangle found (0: none), its number in *id. */
static const HatTri *ground_find(double x, double y, double z, double up, int hint, int keep_flagged, double *h,
                                 unsigned *tests, int *id) {
    const DriveSet *s = drive_set();
    double best = (double)1e37f;
    const HatTri *tri = 0;
    const Hat *held;
    int k, t, local = 0;
    if (!s || !s->n) {
        t = hat_query(&g_hat, x, y, z, up, hint, keep_flagged, g_pit_on, h, tests);
        *id = t;
        return t ? &g_hat.tri[t - 1] : 0;
    }
    held = drive_tri_hat(s, hint, &local);
    if (held && hat_hint_kept(held, x, y, z, up, local, keep_flagged, held == &g_hat ? g_pit_on : 0, h)) {
        *id = hint;
        return &held->tri[local - 1];
    }
    t = hat_query_cells(&g_hat, x, y, z, up, g_pit_on, &best, h, tests);
    *id = t;
    if (t) tri = &g_hat.tri[t - 1];
    for (k = 0; k < s->n; k++) {
        const DriveGround *g = s->g[k];
        t = hat_query_cells(&g->hat, x, y, z, up, 0, &best, h, tests);
        if (!t) continue;
        *id = g->tri_base + t;
        tri = &g->hat.tri[t - 1];
    }
    return tri;
}

/* The highest surface of the game's ground at or under y_hint (hat.h: the game's query from y_hint with no reach
   upwards; the nearest under it is the highest). The height is the surface's (second degree, lowered by its
   material's Sink), without the material's relief; the normal is the surface's there. Reads the ground and the pit
   objects' switches only. */
int hat_surface(float x, float z, float y_hint, float *y, float normal[3], const TrackTerrain **terrain, unsigned *tests) {
    double h = 0;
    int id;
    const HatTri *t;
    if (terrain) *terrain = &k_default_terrain;
    t = ground_find((double)x, (double)y_hint, (double)z, 0.0, 0, 1, &h, tests, &id);
    if (!t) return 0;
    *y = (float)h;
    if (terrain) *terrain = terrain_of(t->ter);
    if (normal) hat_normal(t, (double)x, (double)z, normal);
    return 1;
}

int track_surface(float x, float z, float y_hint, float *y, float normal[3], const TrackTerrain **terrain) {
    if (++g_tq_calls[TQ_SURFACE] & 15) return hat_surface(x, z, y_hint, y, normal, terrain, &g_tq_tests[TQ_SURFACE]);
    {
        uint64_t t0 = prof_now();
        int r = hat_surface(x, z, y_hint, y, normal, terrain, &g_tq_tests[TQ_SURFACE]);
        g_tq_us[TQ_SURFACE] += (prof_now() - t0) * 16u;
        return r;
    }
}

/* The workers' query (track.h): the same function, without the counters; nothing read but the ground and the pit
   objects' switches, nothing written but the answer. */
int track_surface_mt(float x, float z, float y_hint, float *y, float normal[3], const TrackTerrain **terrain) {
    unsigned tests = 0;
    return hat_surface(x, z, y_hint, y, normal, terrain, &tests);
}

/* The game's ground probe (spec_sol_hat 4): from the point (x, y, z), the triangle under (x, z) whose surface is
   nearest y, above or below, none higher than y + up and no limit downwards; the first one met keeps a tie. *tri (1 +
   the triangle, 0 none) comes in as the triangle the same probe found last time: it is kept, without looking at any
   other, while (x, z) is in it and its surface is not higher than y + up; with any = 0 (the AI's wheels, the
   placements, the corners of the player's mesh) a triangle that lies over or under another (the game's flag) is not
   kept that way. Goes out as the triangle found, 0 with none (then 0 is returned and *y, normal are not written,
   *terrain is 0). Nothing written but the answer. */
int ground_probe(float x, float y, float z, float up, int any, int *tri, float *gy, float normal[3], const TrackTerrain **terrain,
                 unsigned *tests) {
    double h = 0;
    int id, last = tri ? *tri : 0;
    const HatTri *t;
    if (terrain) *terrain = 0;
    if (tri) *tri = 0;
    t = ground_find((double)x, (double)y, (double)z, (double)up, last, any, &h, tests, &id);
    if (!t) return 0;
    if (tri) *tri = id;
    *gy = (float)h;
    if (terrain) *terrain = terrain_of(t->ter);
    if (normal) hat_normal(t, (double)x, (double)z, normal);
    return 1;
}

int track_ground(float x, float y, float z, float up, int *tri, float *gy, float normal[3], const TrackTerrain **terrain) {
    if (++g_tq_calls[TQ_SURFACE] & 15) return ground_probe(x, y, z, up, 0, tri, gy, normal, terrain, &g_tq_tests[TQ_SURFACE]);
    {
        uint64_t t0 = prof_now();
        int r = ground_probe(x, y, z, up, 0, tri, gy, normal, terrain, &g_tq_tests[TQ_SURFACE]);
        g_tq_us[TQ_SURFACE] += (prof_now() - t0) * 16u;
        return r;
    }
}

int track_ground_mt(float x, float y, float z, float up, int *tri, float *gy, float normal[3], const TrackTerrain **terrain) {
    unsigned tests = 0;
    return ground_probe(x, y, z, up, 0, tri, gy, normal, terrain, &tests);
}

int track_ground_any(float x, float y, float z, float up, int *tri, float *gy, const TrackTerrain **terrain) {
    if (++g_tq_calls[TQ_SURFACE] & 15) return ground_probe(x, y, z, up, 1, tri, gy, 0, terrain, &g_tq_tests[TQ_SURFACE]);
    {
        uint64_t t0 = prof_now();
        int r = ground_probe(x, y, z, up, 1, tri, gy, 0, terrain, &g_tq_tests[TQ_SURFACE]);
        g_tq_us[TQ_SURFACE] += (prof_now() - t0) * 16u;
        return r;
    }
}

int track_ground_any_mt(float x, float y, float z, float up, int *tri, float *gy, const TrackTerrain **terrain) {
    unsigned tests = 0;
    return ground_probe(x, y, z, up, 1, tri, gy, 0, terrain, &tests);
}

int track_ground_flagged(int tri) {
    int local = 0;
    const Hat *held = drive_tri_hat(drive_set(), tri, &local);
    return held && held->tri[local - 1].flag;
}

int track_terrain_number(const TrackTerrain *t) {
    if (!t) return 0;
    if (t == &k_default_terrain) return 1;
    if (t >= g_ter && t < g_ter + g_ter_count) return 2 + (int)(t - g_ter);
    return -1;
}

const TrackTerrain *track_terrain_by_number(int n, int *ok) {
    *ok = 1;
    if (n == 0) return 0;
    if (n == 1) return &k_default_terrain;
    if (n >= 2 && n - 2 < g_ter_count) return &g_ter[n - 2];
    *ok = 0;
    return 0;
}

void track_prof_line(char *out, size_t cap, int frames) {
    float f = frames > 0 ? 1.0f / (float)frames : 0.0f;
    snprintf(out, cap,
             "prof track: surface %.0f calls (%.0f tests) %.2f ms, feelers %.1f calls (%.0f tests) %.2f ms, triggers %.1f calls (%.0f tests) "
             "%.2f ms, %.1f answered again, per frame (time of 1 call in 16); feelers cut %u, %u of them kept by the game's order "
             "past the nearest cut (since the last line)",
             (float)g_tq_calls[TQ_SURFACE] * f, (float)g_tq_tests[TQ_SURFACE] * f, (float)g_tq_us[TQ_SURFACE] / 1000.0f * f,
             (float)g_tq_calls[TQ_FEELERS] * f, (float)g_tq_tests[TQ_FEELERS] * f, (float)g_tq_us[TQ_FEELERS] / 1000.0f * f,
             (float)g_tq_calls[TQ_TRIGGERS] * f, (float)g_tq_tests[TQ_TRIGGERS] * f, (float)g_tq_us[TQ_TRIGGERS] / 1000.0f * f,
             (float)g_trig_hits * f, g_sg_cut, g_sg_far);
    g_sg_cut = g_sg_far = 0;
    {
        size_t n = strlen(out);
        snprintf(out + n, cap > n ? cap - n : 0,
                 "; lots: largest draw %u indices, run list peak %u of %u (a frame asked %d at most), full %u; vertices reached %.0f a "
                 "frame (largest draw %u)",
                 g_draw_imax, g_run_peak, (unsigned)g_run_room[g_run_slot], g_run_asked_peak, g_run_full, (double)g_span_sum * f, g_span_max);
        g_draw_imax = g_run_peak = g_run_full = g_span_max = 0;
        g_span_sum = 0;
        n = strlen(out);
        snprintf(out + n, cap > n ? cap - n : 0,
                 "; view eye %.1f %.1f %.1f fwd %.2f %.2f %.2f up %.2f %.2f %.2f fov %.1f near %.3f far %.0f %gx%g",
                 g_dbg_view[0], g_dbg_view[1], g_dbg_view[2], g_dbg_view[3], g_dbg_view[4], g_dbg_view[5], g_dbg_view[6],
                 g_dbg_view[7], g_dbg_view[8], g_dbg_view[9], g_dbg_view[10], g_dbg_view[11], g_dbg_view[12], g_dbg_view[13]);
        /* The sky (spec_ciel): its vertices written again and sent (J, the clouds), and the time of that work. */
        n = strlen(out);
        snprintf(out + n, cap > n ? cap - n : 0, "; sky: %.2f batches sent again a frame (%.2f KiB), %.4f ms, %d follow the camera",
                 (double)g_sky_uploads * f, (double)g_sky_uploaded_bytes / 1024.0 * f, (double)g_sky_us / 1000.0 * f, g_sky_list_n);
        g_sky_uploads = g_sky_uploaded_bytes = 0;
        g_sky_us = 0;
        if (sky_enabled()) {
            /* The port's dynamic sky (sky.h): its clouds, the sun seen through them, the exposure (its own line). */
            char sl[1200];
            sky_status(sl, sizeof(sl));
            glview_log(sl);
            sky_fx_prof_line(sl, sizeof(sl));
            glview_log(sl);
            sky_rain_prof_line(sl, sizeof(sl));
            glview_log(sl);
            if (port_on(PORT_RAIN_LENS_DROPS) || port_on(PORT_RAIN_MIRROR_DROPS)) {
                /* the drops on the camera's lens and on the mirror (~Rain Lens Drops, ~Rain Mirror Drops, rainfx.h) */
                rainfx_lens_prof_line(sl, sizeof(sl));
                glview_log(sl);
            }
            if (port_on(PORT_RAIN_CAR_DRIPS)) {
                /* the drops leaving the cars (~Rain Car Drips, rainfx.h) */
                rainfx_drips_prof_line(sl, sizeof(sl));
                glview_log(sl);
            }
        }
        {
            /* The light's measure (light_line). */
            char ll[1024];
            light_line(ll, sizeof(ll));
            glview_log(ll);
        }
        if (g_lite_sky) {
            /* The light sky (~Light Sky): its tables and the processor's time (its own line). */
            char sl[400];
            sky_lite_prof_line(sl, sizeof(sl));
            glview_log(sl);
        }
        if (water_present()) {
            /* ~Standing Water (water.h): the session's water and the puddles' tiles (its own line); ~Dry Line's surface */
            char sl[640];
            water_prof_line(sl, sizeof(sl), frames);
            glview_log(sl);
        }
        if (port_on(PORT_DYNAMIC_SHADOWS) && sun_cascades_made()) {
            /* The port's sun cascades (~Dynamic Shadows): the processor's time of their draws (its own line). */
            char sl[1024];
            track_sun_prof_line(sl, sizeof(sl));
            glview_log(sl);
        }
        /* The scene's omni lights (spec_eclairage): the draws that took a program with them, the lights they read, the
           Dyn lists made again, and the lights on now. */
        n = strlen(out);
        snprintf(out + n, cap > n ? cap - n : 0, "; omni: %d on of %d, %.1f lit draws a frame (%.1f lights each), %.1f Dyn lists made",
                 omni_live(), omni_count(), (double)g_omni_draws * f, g_omni_draws ? (double)g_omni_lights / (double)g_omni_draws : 0.0,
                 (double)g_omni_made * f);
        g_omni_draws = g_omni_lights = g_omni_made = 0;
        if (port_on(PORT_SPOT_LIGHTS) && omni_spot_count() > 0) {
            /* ~Spot Lights (spots.h): the square of the spots about the eye (its own line) */
            char sl[256];
            spots_status(sl, sizeof(sl));
            glview_log(sl);
        }
    }
    g_trig_hits = 0;
    memset(g_tq_calls, 0, sizeof(g_tq_calls));
    memset(g_tq_tests, 0, sizeof(g_tq_tests));
    memset(g_tq_us, 0, sizeof(g_tq_us));
}

/* Segment against triangle: fraction along a->b, or -1. */
float seg_tri(const float a[3], const float d[3], const float *t, float n_out[3]) {
    float e1[3] = {t[3] - t[0], t[4] - t[1], t[5] - t[2]};
    float e2[3] = {t[6] - t[0], t[7] - t[1], t[8] - t[2]};
    float p[3], q[3], s[3], det, inv, u, v, f;
    p[0] = d[1] * e2[2] - d[2] * e2[1];
    p[1] = d[2] * e2[0] - d[0] * e2[2];
    p[2] = d[0] * e2[1] - d[1] * e2[0];
    det = e1[0] * p[0] + e1[1] * p[1] + e1[2] * p[2];
    if (fabsf(det) < 1e-12f) return -1.0f;
    inv = 1.0f / det;
    s[0] = a[0] - t[0];
    s[1] = a[1] - t[1];
    s[2] = a[2] - t[2];
    u = (s[0] * p[0] + s[1] * p[1] + s[2] * p[2]) * inv;
    if (u < 0 || u > 1) return -1.0f;
    q[0] = s[1] * e1[2] - s[2] * e1[1];
    q[1] = s[2] * e1[0] - s[0] * e1[2];
    q[2] = s[0] * e1[1] - s[1] * e1[0];
    v = (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]) * inv;
    if (v < 0 || u + v > 1) return -1.0f;
    f = (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]) * inv;
    if (f < 0 || f > 1) return -1.0f;
    if (n_out) {
        float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
        float len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        float sgn = (n[0] * d[0] + n[1] * d[1] + n[2] * d[2]) > 0 ? -1.0f : 1.0f;
        n_out[0] = n[0] * sgn / len;
        n_out[1] = n[1] * sgn / len;
        n_out[2] = n[2] * sgn / len;
    }
    return f;
}

/* Closest hit on the segment in grid g; returns the triangle index or -1. */
/* The segment's box against a triangle's widened box. */
static int seg_misses(const float *bx, const float lo[3], const float hi[3]) {
    return bx && (hi[0] < bx[0] || lo[0] > bx[1] || hi[1] < bx[2] || lo[1] > bx[3] || hi[2] < bx[4] || lo[2] > bx[5]);
}

/* The nearest cut of the segment a b with a triangle of the grid nearer than *best (a fraction of the segment, which
   it lowers): the triangle (-1 none) and its face normal. */
static int grid_segment(const TriGrid *g, const float a[3], const float b[3], float *best, float normal[3]) {
    float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    float lo[3] = {fminf(a[0], b[0]), fminf(a[1], b[1]), fminf(a[2], b[2])};
    float hi[3] = {fmaxf(a[0], b[0]), fmaxf(a[1], b[1]), fmaxf(a[2], b[2])};
    int cx0, cx1, cz0, cz1, cx, cz, k, hit = -1;
    if (!g->start || !g->items) {
        return -1;
    }
    cx0 = (int)((fminf(a[0], b[0]) - g->x0) / HAT_CELL);
    cx1 = (int)((fmaxf(a[0], b[0]) - g->x0) / HAT_CELL);
    cz0 = (int)((fminf(a[2], b[2]) - g->z0) / HAT_CELL);
    cz1 = (int)((fmaxf(a[2], b[2]) - g->z0) / HAT_CELL);
    if (cx1 < 0 || cz1 < 0 || cx0 >= g->w || cz0 >= g->h) {
        return -1;
    }
    if (cx0 < 0) cx0 = 0;
    if (cz0 < 0) cz0 = 0;
    if (cx1 >= g->w) cx1 = g->w - 1;
    if (cz1 >= g->h) cz1 = g->h - 1;
    for (cz = cz0; cz <= cz1; cz++) {
        for (cx = cx0; cx <= cx1; cx++) {
            int c = cz * g->w + cx;
            for (k = g->start[c]; k < g->start[c + 1]; k++) {
                float n[3];
                float f;
                if (seg_misses(g->box ? g->box + (size_t)g->items[k] * 6 : 0, lo, hi)) continue;
                f = pit_off(g, g->items[k]) ? -1.0f : seg_tri(a, d, g->tri + (size_t)g->items[k] * 9, n);
                if (f >= 0 && f < *best) {
                    *best = f;
                    hit = g->items[k];
                    if (normal) memcpy(normal, n, sizeof(n));
                }
            }
        }
    }
    return hit;
}

/* The walls of the scene, then those of the regions loaded while driving (their set at this step). */
int track_collide(const float a[3], const float b[3], float *t, float normal[3], const TrackTerrain **terrain) {
    const DriveSet *s = drive_set();
    const TriGrid *held = &g_walls;
    float best = 2.0f;
    int hit = grid_segment(&g_walls, a, b, &best, normal), k;
    for (k = 0; s && k < s->n; k++) {
        int h = grid_segment(&s->g[k]->walls, a, b, &best, normal);
        if (h >= 0) hit = h, held = &s->g[k]->walls;
    }
    if (hit < 0) {
        return 0;
    }
    if (t) *t = best;
    if (terrain) *terrain = terrain_of(held->tag[hit]);
    return 1;
}

/* One grid's part of track_feelers: the CollTarget triangles of the cells under the segments' box. The face normal is
   (c - a) x (b - a): the files wind their faces that way (on Brianza every road, kerb, wall and rail triangle so wound
   agrees with its vertex normals, the road's points up). */
static void feeler_grid(const TriGrid *g, const float s[3], const float (*ends)[3], int n, const float lo[3], const float hi[3],
                        PhysFeelerHit *hits, int *mask) {
    int cx0, cx1, cz0, cz1, cx, cz, k, j;
    int32_t klo[3], khi[3];
    if (!g->start || !g->items) return;
    for (j = 0; j < 3; j++) {
        klo[j] = fkey(lo[j]);
        khi[j] = fkey(hi[j]);
    }
    cx0 = (int)((lo[0] - g->x0) / HAT_CELL);
    cx1 = (int)((hi[0] - g->x0) / HAT_CELL);
    cz0 = (int)((lo[2] - g->z0) / HAT_CELL);
    cz1 = (int)((hi[2] - g->z0) / HAT_CELL);
    if (cx1 < 0 || cz1 < 0 || cx0 >= g->w || cz0 >= g->h) return;
    if (cx0 < 0) cx0 = 0;
    if (cz0 < 0) cz0 = 0;
    if (cx1 >= g->w) cx1 = g->w - 1;
    if (cz1 >= g->h) cz1 = g->h - 1;
    for (cz = cz0; cz <= cz1; cz++) {
        for (cx = cx0; cx <= cx1; cx++) {
            int c = cz * g->w + cx;
            g_tq_tests[TQ_FEELERS] += (unsigned)(g->start[c + 1] - g->start[c]);
            const int32_t *q = g->kbox ? g->kbox + (size_t)g->start[c] * 6 : 0;
            for (k = g->start[c]; k < g->start[c + 1]; k++, q += q ? 6 : 0) {
                int id;
                const float *t;
                float e1[3], e2[3], nn[3], ds;
                /* seg_misses on the packed box (the same six comparisons), before the triangle's own bytes */
                if (q && (khi[0] < q[0] || klo[0] > q[1] || khi[1] < q[2] || klo[1] > q[3] || khi[2] < q[4] || klo[2] > q[5])) continue;
                id = g->items[k];
                t = g->tri + (size_t)id * 9;
                if (!g->coll[id] || (!q && seg_misses(g->box ? g->box + (size_t)id * 6 : 0, lo, hi)) || pit_off(g, id)) continue;
                e1[0] = t[6] - t[0]; e1[1] = t[7] - t[1]; e1[2] = t[8] - t[2];
                e2[0] = t[3] - t[0]; e2[1] = t[4] - t[1]; e2[2] = t[5] - t[2];
                nn[0] = e1[1] * e2[2] - e1[2] * e2[1];
                nn[1] = e1[2] * e2[0] - e1[0] * e2[2];
                nn[2] = e1[0] * e2[1] - e1[1] * e2[0];
                /* The start in front of the face (n.S > d), else no segment of this set cuts it. */
                ds = nn[0] * (s[0] - t[0]) + nn[1] * (s[1] - t[1]) + nn[2] * (s[2] - t[2]);
                if (!(ds > 0)) continue;
                for (j = 0; j < n; j++) {
                    const float *f = ends[j];
                    float df = nn[0] * (f[0] - t[0]) + nn[1] * (f[1] - t[1]) + nn[2] * (f[2] - t[2]);
                    float u, h[3], p[3], q[3], w[3];
                    int a, in = 1;
                    if (!(df < 0)) continue;
                    u = ds / (ds - df);
                    if ((*mask >> j & 1) && u >= hits[j].t) continue;
                    for (a = 0; a < 3; a++) h[a] = s[a] + (f[a] - s[a]) * u;
                    /* Inside: H on the inner side of each edge, taken in the face's winding a -> c -> b. */
                    for (a = 0; a < 3 && in; a++) {
                        static const int from[3] = {0, 6, 3}, to[3] = {6, 3, 0};
                        const float *va = t + from[a], *vb = t + to[a];
                        p[0] = vb[0] - va[0]; p[1] = vb[1] - va[1]; p[2] = vb[2] - va[2];
                        q[0] = h[0] - va[0]; q[1] = h[1] - va[1]; q[2] = h[2] - va[2];
                        w[0] = p[1] * q[2] - p[2] * q[1];
                        w[1] = p[2] * q[0] - p[0] * q[2];
                        w[2] = p[0] * q[1] - p[1] * q[0];
                        in = w[0] * nn[0] + w[1] * nn[1] + w[2] * nn[2] >= 0;
                    }
                    if (!in) continue;
                    {
                        float len = sqrtf(nn[0] * nn[0] + nn[1] * nn[1] + nn[2] * nn[2]);
                        if (!(len > 1e-12f)) continue;
                        hits[j].t = u;
                        hits[j].n[0] = nn[0] / len;
                        hits[j].n[1] = nn[1] / len;
                        hits[j].n[2] = nn[2] / len;
                        hits[j].terrain = terrain_of(g->tag[id]);
                        *mask |= 1 << j;
                    }
                }
            }
        }
    }
}

static int feelers_query(const float s[3], const float (*ends)[3], int n, PhysFeelerHit *hits) {
    const DriveSet *set = drive_set();
    float lo[3], hi[3];
    int mask = 0, j, a;
    if (n <= 0 || n > 31) return 0;
    for (a = 0; a < 3; a++) lo[a] = hi[a] = s[a];
    for (j = 0; j < n; j++) {
        for (a = 0; a < 3; a++) {
            lo[a] = fminf(lo[a], ends[j][a]);
            hi[a] = fmaxf(hi[a], ends[j][a]);
        }
    }
    feeler_grid(&g_walls, s, ends, n, lo, hi, hits, &mask);
    feeler_grid(&g_ground, s, ends, n, lo, hi, hits, &mask);
    for (j = 0; set && j < set->n; j++) {
        feeler_grid(&set->g[j]->walls, s, ends, n, lo, hi, hits, &mask);
        feeler_grid(&set->g[j]->ground, s, ends, n, lo, hi, hits, &mask);
    }
    return mask;
}

/* H inside the face t (a, b, c; normal nn = (c - a) x (b - a)) as the game tests it (spec_contact 16.2.1): on the axis
   where |nn| is largest (z on a tie, then y against x), each edge's (edge x (H - its start)) times nn's sign there is
   not positive. */
static int sg_inside(const float *t, const float nn[3], const float h[3]) {
    float ax = fabsf(nn[0]), ay = fabsf(nn[1]), az = fabsf(nn[2]), sg;
    int a, b, c3, e;
    if (ay >= ax) a = az >= ay ? 2 : 1;
    else a = az >= ax ? 2 : 0;
    sg = nn[a] > 0 ? 1.0f : -1.0f;
    b = (a + 1) % 3;
    c3 = (a + 2) % 3;
    for (e = 0; e < 3; e++) {
        const float *p = t + e * 3, *q = t + ((e + 1) % 3) * 3;
        float cr = (q[b] - p[b]) * (h[c3] - p[c3]) - (q[c3] - p[c3]) * (h[b] - p[b]);
        if (sg * cr > 0) return 0;
    }
    return 1;
}

/* Whether the query (centre p, radius rq) meets a fixed collision instance: its sphere, then its slabs. */
static int sg_meets(const CollInst *ci, const float p[3], float rq) {
    double dx = (double)p[0] - ci->c[0], dy = (double)p[1] - ci->c[1], dz = (double)p[2] - ci->c[2], rr = (double)ci->r + rq;
    int d;
    if (dx * dx + dy * dy + dz * dz > rr * rr) return 0;
    if (!ci->has_slab) return 1;
    for (d = 0; d < 6; d++) {
        double x = k_slab_d[d][0] * p[0] + k_slab_d[d][1] * p[1] + k_slab_d[d][2] * p[2];
        if (x + rq < ci->slab[2 * d] || x - rq > ci->slab[2 * d + 1]) return 0;
    }
    return 1;
}

/* The fixed collision instances a grid's triangles name (TriGrid.ci): the scene's, or a driving region's. */
typedef struct InstList {
    const CollInst *ci;
    int n;
} InstList;

/* One grid's part of track_feelers_game: every cut of the cells under the segments' box, the game's last kept. */
static void feeler_grid_game(const TriGrid *g, InstList insts, const float p[3], float rq, const int q0[2],
                             const float s[3], const float (*ends)[3], int n, const float lo[3], const float hi[3],
                             PhysFeelerHit *hits, uint64_t *key, float *tmin, int *mask) {
    int cx0, cx1, cz0, cz1, cx, cz, k, j;
    int32_t klo[3], khi[3];
    if (!g->start || !g->items) return;
    for (j = 0; j < 3; j++) {
        klo[j] = fkey(lo[j]);
        khi[j] = fkey(hi[j]);
    }
    cx0 = (int)((lo[0] - g->x0) / HAT_CELL);
    cx1 = (int)((hi[0] - g->x0) / HAT_CELL);
    cz0 = (int)((lo[2] - g->z0) / HAT_CELL);
    cz1 = (int)((hi[2] - g->z0) / HAT_CELL);
    if (cx1 < 0 || cz1 < 0 || cx0 >= g->w || cz0 >= g->h) return;
    if (cx0 < 0) cx0 = 0;
    if (cz0 < 0) cz0 = 0;
    if (cx1 >= g->w) cx1 = g->w - 1;
    if (cz1 >= g->h) cz1 = g->h - 1;
    for (cz = cz0; cz <= cz1; cz++) {
        for (cx = cx0; cx <= cx1; cx++) {
            int c = cz * g->w + cx;
            const int32_t *qb = g->kbox ? g->kbox + (size_t)g->start[c] * 6 : 0;
            g_tq_tests[TQ_FEELERS] += (unsigned)(g->start[c + 1] - g->start[c]);
            for (k = g->start[c]; k < g->start[c + 1]; k++, qb += qb ? 6 : 0) {
                int id, inst;
                const float *t;
                float e1[3], e2[3], nn[3], ds;
                uint64_t tk = 0;
                const CollInst *ci = 0;
                if (qb && (khi[0] < qb[0] || klo[0] > qb[1] || khi[1] < qb[2] || klo[1] > qb[3] || khi[2] < qb[4] || klo[2] > qb[5])) continue;
                id = g->items[k];
                t = g->tri + (size_t)id * 9;
                if (!g->coll[id] || (!qb && seg_misses(g->box ? g->box + (size_t)id * 6 : 0, lo, hi)) || pit_off(g, id)) continue;
                e1[0] = t[6] - t[0]; e1[1] = t[7] - t[1]; e1[2] = t[8] - t[2];
                e2[0] = t[3] - t[0]; e2[1] = t[4] - t[1]; e2[2] = t[5] - t[2];
                nn[0] = e1[1] * e2[2] - e1[2] * e2[1];
                nn[1] = e1[2] * e2[0] - e1[0] * e2[2];
                nn[2] = e1[0] * e2[1] - e1[1] * e2[0];
                /* The start in front of the face (n.S > d), else no segment of this set cuts it. */
                ds = nn[0] * (s[0] - t[0]) + nn[1] * (s[1] - t[1]) + nn[2] * (s[2] - t[2]);
                if (!(ds > 0)) continue;
                inst = g->ci ? g->ci[id] : -1;
                if (inst >= 0 && inst < insts.n) {
                    /* The order the game meets it in: the first cell of the query's square it shares (x, then z), its
                       instance's place in the scene, the mesh's place, the triangle's in the mesh's list. */
                    int ix, iz;
                    ci = &insts.ci[inst];
                    ix = ci->ix0 > q0[0] ? ci->ix0 : q0[0];
                    iz = ci->iz0 > q0[1] ? ci->iz0 : q0[1];
                    tk = (uint64_t)ix << 61 | (uint64_t)iz << 58 | (uint64_t)((uint32_t)ci->rank & 0x3FFFFFFu) << 32 | (uint64_t)g->mt[id];
                }
                for (j = 0; j < n; j++) {
                    const float *f = ends[j];
                    float df = nn[0] * (f[0] - t[0]) + nn[1] * (f[1] - t[1]) + nn[2] * (f[2] - t[2]);
                    float u, h[3];
                    int a;
                    if (!(df < 0)) continue;
                    u = ds / (ds - df);
                    if ((*mask >> j & 1) && tk < key[j] && u >= tmin[j]) continue;
                    for (a = 0; a < 3; a++) h[a] = s[a] + (f[a] - s[a]) * u;
                    if (!sg_inside(t, nn, h)) continue;
                    if (ci && !sg_meets(ci, p, rq)) continue;
                    if (!(*mask >> j & 1) || u < tmin[j]) tmin[j] = u;
                    if ((*mask >> j & 1) && tk < key[j]) continue;
                    {
                        float len = sqrtf(nn[0] * nn[0] + nn[1] * nn[1] + nn[2] * nn[2]);
                        if (!(len > 1e-12f)) continue;
                        hits[j].t = u;
                        hits[j].n[0] = nn[0] / len;
                        hits[j].n[1] = nn[1] / len;
                        hits[j].n[2] = nn[2] / len;
                        hits[j].terrain = terrain_of(g->tag[id]);
                        key[j] = tk;
                        *mask |= 1 << j;
                    }
                }
            }
        }
    }
}

int track_feelers_game(const float p[3], float rq, const float s[3], const float (*ends)[3], int n, PhysFeelerHit *hits) {
    const DriveSet *set = drive_set();
    InstList scene = {g_ci, g_ci_n};
    float lo[3], hi[3], tmin[32];
    uint64_t key[32];
    int q0[2], mask = 0, j, a;
    uint64_t t0 = (++g_tq_calls[TQ_FEELERS] & 15) ? 0 : prof_now();
    if (n <= 0 || n > 31) return 0;
    for (a = 0; a < 3; a++) lo[a] = hi[a] = s[a];
    for (j = 0; j < n; j++) {
        for (a = 0; a < 3; a++) {
            lo[a] = fminf(lo[a], ends[j][a]);
            hi[a] = fmaxf(hi[a], ends[j][a]);
        }
    }
    /* The query's first cell: the square of side 2 rq about p. */
    q0[0] = sg_cell((double)p[0] - rq, g_sg_x0, g_sg_sx);
    q0[1] = sg_cell((double)p[2] - rq, g_sg_z0, g_sg_sz);
    feeler_grid_game(&g_walls, scene, p, rq, q0, s, ends, n, lo, hi, hits, key, tmin, &mask);
    feeler_grid_game(&g_ground, scene, p, rq, q0, s, ends, n, lo, hi, hits, key, tmin, &mask);
    for (j = 0; set && j < set->n; j++) {
        InstList own = {set->g[j]->ci, set->g[j]->ci_n};
        feeler_grid_game(&set->g[j]->walls, own, p, rq, q0, s, ends, n, lo, hi, hits, key, tmin, &mask);
        feeler_grid_game(&set->g[j]->ground, own, p, rq, q0, s, ends, n, lo, hi, hits, key, tmin, &mask);
    }
    for (j = 0; j < n; j++) {
        if (!(mask >> j & 1)) continue;
        g_sg_cut++;
        g_sg_far += hits[j].t > tmin[j];
    }
    if (t0) g_tq_us[TQ_FEELERS] += (prof_now() - t0) * 16u;
    return mask;
}

int track_feelers(const float s[3], const float (*ends)[3], int n, PhysFeelerHit *hits) {
    if (++g_tq_calls[TQ_FEELERS] & 15) return feelers_query(s, ends, n, hits);
    {
        uint64_t t0 = prof_now();
        int r = feelers_query(s, ends, n, hits);
        g_tq_us[TQ_FEELERS] += (prof_now() - t0) * 16u;
        return r;
    }
}

static int triggers_query(const float a[3], const float b[3]) {
    float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    float lo[3] = {fminf(a[0], b[0]), fminf(a[1], b[1]), fminf(a[2], b[2])};
    float hi[3] = {fmaxf(a[0], b[0]), fmaxf(a[1], b[1]), fmaxf(a[2], b[2])};
    int bits = 0, i;
    g_tq_tests[TQ_TRIGGERS] += (unsigned)g_trig.count;
    /* Few triangles: test them all rather than walk the grid. */
    for (i = 0; i < g_trig.count; i++) {
        if (seg_misses(g_trig.box ? g_trig.box + (size_t)i * 6 : 0, lo, hi)) continue;
        if (seg_tri(a, d, g_trig.tri + (size_t)i * 9, 0) >= 0) bits |= g_trig.tag[i];
    }
    return bits;
}

/* The crossings of the segment a -> b: a pure function of the segment and the trigger grid, asked up to four times
   with the same segment by an AI car's tick (its pit exit, the line, its sectors). The last four answers are kept with
   the segment's bits and the grid's number: a hit is the answer the triangles would give again. */
static struct {
    float ab[6];
    unsigned gen;
    int bits, on;
} g_trig_cache[4];
static unsigned g_trig_next;

int track_triggers(const float a[3], const float b[3]) {
    float ab[6] = {a[0], a[1], a[2], b[0], b[1], b[2]};
    int r, k;
    for (k = 0; k < 4; k++) {
        if (g_trig_cache[k].on && g_trig_cache[k].gen == g_trig_gen && !memcmp(g_trig_cache[k].ab, ab, sizeof(ab))) {
            g_trig_hits++;
            return g_trig_cache[k].bits;
        }
    }
    if (++g_tq_calls[TQ_TRIGGERS] & 15) {
        r = triggers_query(a, b);
    } else {
        uint64_t t0 = prof_now();
        r = triggers_query(a, b);
        g_tq_us[TQ_TRIGGERS] += (prof_now() - t0) * 16u;
    }
    k = (int)(g_trig_next++ & 3);
    memcpy(g_trig_cache[k].ab, ab, sizeof(ab));
    g_trig_cache[k].gen = g_trig_gen;
    g_trig_cache[k].bits = r;
    g_trig_cache[k].on = 1;
    return r;
}

int track_trigger_cuts(const float s[3], const float (*ends)[3], int n, int want, TrackTriggerCut out[TRIGGER_N]) {
    float d[32][3], lo[32][3], hi[32][3];
    int found = 0, i, j, k;
    if (n > 32) n = 32;
    for (j = 0; j < n; j++) {
        for (k = 0; k < 3; k++) {
            d[j][k] = ends[j][k] - s[k];
            lo[j][k] = fminf(s[k], ends[j][k]);
            hi[j][k] = fmaxf(s[k], ends[j][k]);
        }
    }
    for (i = 0; i < g_trig.count && (want & ~found); i++) {
        int tag = g_trig.tag[i] & want & ~found;
        if (!tag) continue;
        for (j = 0; j < n; j++) {
            float nn[3], f;
            if (seg_misses(g_trig.box ? g_trig.box + (size_t)i * 6 : 0, lo[j], hi[j])) continue;
            f = seg_tri(s, d[j], g_trig.tri + (size_t)i * 9, nn);
            if (f < 0) continue;
            for (k = 0; k < TRIGGER_N; k++) {
                if (!(tag >> k & 1)) continue;
                out[k].seg = j;
                memcpy(out[k].n, nn, sizeof(nn));
                out[k].p[0] = s[0] + f * d[j][0];
                out[k].p[1] = s[1] + f * d[j][1];
                out[k].p[2] = s[2] + f * d[j][2];
            }
            found |= tag;
            break;
        }
    }
    return found;
}
