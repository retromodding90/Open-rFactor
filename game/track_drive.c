/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The regions loaded while driving (port choice ~Drive Regions; PORTING "Regions while driving"): a scene's
   DriveRegion lines name regions (instances of height grids and of GMTs, at the poses their lines give) whose
   collision is not made at the load but around the cars during the session; their files are read when they are
   built. At the start of each step, the regions within their reach of a car (any car:
   the player's, the AI's, the remote ones) make the set the step's queries see (track_ground.c), in the regions'
   order; a region of the set not built yet is built before the step goes on (the step waits for it). A thread of its
   own builds beforehand the regions within ~Drive Regions Ahead more of a car; those farther than twice that are freed
   between frames. The queries' answers depend on the cars' places alone, never on what was built ahead or when: the
   same whatever the machine, the workers or the timing. */
#include "track.h"
#include "glview.h"
#include "hat.h"
#include "mas.h"
#include "matreg.h"
#include "omni.h"
#include "shaders.h"
#include "shadows.h"
#include "sky.h"
#include "texanim.h"

#include "common.h"
#include "gmt.h"
#include "plat.h"
#include "port.h"
#include "track_internal.h"

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* A mesh of a region as its file names it (the builder reads the file when it builds the region): a height grid
   (HeightFile) or a GMT (MeshFile), its line's flags as the scene reads them. */
typedef struct DriveMesh {
    char file[64];
    int inst;           /* its instance's place in the region */
    uint8_t mesh_index; /* its place among its instance's meshes */
    uint8_t coll, hat;  /* CollTarget (when its instance's first mesh is), HATTarget */
    uint8_t gmt;        /* a MeshFile's GMT, else a HeightFile's grid */
} DriveMesh;

/* What the builder read of a region's file: its meshes and its instances. */
typedef struct DriveRead {
    DriveMesh *m;
    int m_n, m_cap;
    RegionPoses inst;
    int coll_first; /* the current instance's first mesh is CollTarget */
    int meshes;     /* the current instance's mesh lines so far */
} DriveRead;

/* A region's states: no content; asked of the builder (queued or being built); built (its ground usable); no longer
   near a car, its content freed between frames unless a car wants it again first. */
enum { DR_NONE, DR_ASKED, DR_BUILT, DR_RETIRED };

typedef struct DriveRegion {
    char file[64];
    float box[4];      /* x0, z0, x1, z1 */
    float reach;
    int state;         /* DR_*: the steps' thread and the builder (atomic) */
    int refused;       /* its file holds what a driving region cannot, or is not found (the builder's): never built */
    const char *why;   /* why it was refused (a fixed text), for the log */
    int failed;        /* built with nothing (no room, a file not read) */
    int in_set;        /* in the set published last (the steps' thread) */
    size_t bytes;
    DriveGround g;
} DriveRegion;

/* A material file's terrain block, found once by the builder. */
typedef struct DriveMaterial {
    char file[64];
    uint8_t ter;
} DriveMaterial;

#define DRIVE_CELL 512.0f      /* the side of the cells that find the regions near a point */
#define DRIVE_AHEAD_STEPS 30   /* the steps between two passes over the regions to build ahead and to free */
#define DRIVE_LOG_US 10000000u /* a log line at most every 10 s, when something changed */

static struct {
    DriveRegion *r;
    int n, cap;
    /* the builder's own view of the scene's window (made at the load, read by the builder alone) */
    RegionFiles files;
    DriveMaterial *mat;
    int mat_n, mat_cap;
    /* the cells over the regions' boxes, each listing the regions its square meets */
    RegionCells cells;
    float reach_max, ahead;
    /* the builder: its thread and queue, its signal of a region built */
    RegionQueue q;
    ThreadSema done;
    int started;
    float dry[TER_MAX + 1], sink[TER_MAX + 1];
    int ter_count, planes, planes_fallback, scale_on;
    int stride_tri, stride_inst, inst_base;
    /* the set and what waits for the end of the frame to be freed */
    DriveSet *set;
    DriveSet **old_sets;
    int old_n, old_cap;
    int *retired;
    int ret_n, ret_cap;
    /* the steps' scratch */
    int *need, *near, *stamp;
    int stamp_now, steps;
    /* counts (the builder's added atomically) */
    unsigned built, failed, waits, freed, refused, meshes;
    uint64_t build_us, longest_us, wait_us, wait_longest_us;
    int wait_longest_step;
    uint64_t bytes_now;
    unsigned logged_built, logged_freed, logged_waits, logged_refused;
    uint64_t next_log;
} g_drv;

/* ---- The scene's lines and the builder's view of the window (the load's thread) ---- */

void drive_region_add(const char *file, const float box[4], float reach) {
    DriveRegion *r;
    if (!LIST_ROOM(g_drv.r, g_drv.cap, g_drv.n + 1)) return;
    r = &g_drv.r[g_drv.n++];
    memset(r, 0, sizeof(*r));
    str_copy(r->file, sizeof(r->file), file);
    r->box[0] = box[0] < box[2] ? box[0] : box[2];
    r->box[1] = box[1] < box[3] ? box[1] : box[3];
    r->box[2] = box[0] < box[2] ? box[2] : box[0];
    r->box[3] = box[1] < box[3] ? box[3] : box[1];
    r->reach = reach > 0.0f ? reach : 0.0f;
}

/* The scene's window as the builder will search it (the scene's own indexes belong to the main thread): its folders,
   then its archives in its order, each opened again for the builder alone. */
void drive_regions_prepare(void) {
    char line[200];
    if (!g_drv.n) return;
    region_files_open(&g_drv.files);
    snprintf(line, sizeof(line),
             "track regions while driving: %d regions; the builder searches %d folders and %d archives", g_drv.n,
             g_drv.files.dir_n, g_drv.files.src_n);
    glview_log(line);
}

/* ---- The builder's reading of a region's file ---- */

/* The terrain block of a height grid's material file (its first material's name against the TDF), found once. */
static uint8_t terrain_of_file(const char *file) {
    uint8_t *data = 0, ter = TER_NONE;
    size_t size = 0;
    GmtMesh m;
    int i;
    for (i = 0; i < g_drv.mat_n; i++) {
        if (strcasecmp(g_drv.mat[i].file, file) == 0) return g_drv.mat[i].ter;
    }
    if (region_files_read(&g_drv.files, file, &data, &size) && gmt_parse_plain(data, size, &m)) {
        if (m.material_count > 0) ter = terrain_for(m.materials[0].name);
        gmt_free(&m);
    }
    free(data);
    if (LIST_ROOM(g_drv.mat, g_drv.mat_cap, g_drv.mat_n + 1)) {
        str_copy(g_drv.mat[g_drv.mat_n].file, sizeof(g_drv.mat[0].file), file);
        g_drv.mat[g_drv.mat_n++].ter = ter;
    }
    return ter;
}

static int line_true(const char *line, const char *key) {
    char v[32];
    return scn_value(line, key, v, sizeof(v)) && strcasecmp(str_trim(v), "TRUE") == 0;
}

/* A HeightFile or MeshFile line of the current instance. */
static int mesh_line(DriveRead *rd, const char *line, const char *file, int gmt, int mesh_index) {
    DriveMesh *m;
    int coll = line_true(line, "CollTarget");
    if (rd->inst.n < 1 || !LIST_ROOM(rd->m, rd->m_cap, rd->m_n + 1)) return 0;
    m = &rd->m[rd->m_n++];
    memset(m, 0, sizeof(*m));
    str_copy(m->file, sizeof(m->file), file);
    /* The fixed collision list takes an instance whose first mesh is CollTarget (spec_collisions_joueur 3.1). */
    if (mesh_index == 0) rd->coll_first = coll;
    m->coll = (uint8_t)(coll && rd->coll_first);
    m->hat = (uint8_t)line_true(line, "HATTarget");
    m->gmt = (uint8_t)gmt;
    m->inst = rd->inst.n - 1;
    m->mesh_index = (uint8_t)(mesh_index > 255 ? 255 : mesh_index);
    /* Loading a mesh poses the instance at the GMT's own pivot and turn: a pose line before it is undone (as the
       scene's scn_mesh_line); the values stay for a later pose line. */
    rd->inst.p[rd->inst.n - 1].posed = 0;
    return 1;
}

/* A line of the region's file for the builder (region_walk's): a new instance, its mesh lines kept. */
static const char *drive_line(void *ctx, const char *p, int kind, const char *file) {
    DriveRead *rd = ctx;
    if (kind == REGION_LINE_OPEN) {
        rd->meshes = 0;
        return 0;
    }
    if (kind == REGION_LINE_RENDER) return 0;
    return mesh_line(rd, p, file, kind == REGION_LINE_MESH, rd->meshes++) ? 0 : "no room to read it";
}

/* A region's file read by the builder: its instances, their height grids and GMTs and their poses (region_walk). What
   a driving region cannot hold (an instance inside another, a moveable one, one of VisGroups) refuses the region; why:
   0 when it was read. */
static const char *region_read(const DriveRegion *r, DriveRead *rd) {
    RegionWalk w = {rd, &rd->inst, g_drv.scale_on, drive_line};
    return region_walk(&g_drv.files, r->file, &w);
}

/* ---- The cells that find the regions near a point ---- */

/* The regions (not refused) within their reach plus extra of one of the n points, each once, in out; their count. */
static int regions_near(const float (*at)[3], int n, float extra, int *out) {
    int c, count = 0, st = ++g_drv.stamp_now;
    for (c = 0; c < n; c++) {
        float x = at[c][0], z = at[c][2];
        int span[4], cx, cz, k;
        if (!region_cells_span(&g_drv.cells, x, z, g_drv.reach_max + extra, span)) continue;
        for (cz = span[1]; cz <= span[3]; cz++) {
            for (cx = span[0]; cx <= span[2]; cx++) {
                int cell = cz * g_drv.cells.w + cx;
                for (k = g_drv.cells.start[cell]; k < g_drv.cells.start[cell + 1]; k++) {
                    int i = g_drv.cells.items[k];
                    const DriveRegion *r = &g_drv.r[i];
                    float lim = r->reach + extra;
                    if (g_drv.stamp[i] == st || __atomic_load_n(&r->refused, __ATOMIC_ACQUIRE) ||
                        region_box_d2(r->box, x, z) > lim * lim) {
                        continue;
                    }
                    g_drv.stamp[i] = st;
                    out[count++] = i;
                }
            }
        }
    }
    return count;
}

/* ---- The builder (a thread of its own) ---- */

static void *plain_get(size_t bytes, const char *what) {
    (void)what;
    return malloc(bytes ? bytes : 1);
}

/* What a build gathers before the ground is made: the ground's triangles. */
typedef struct Gather {
    HatIn *in;
    int n, cap, failed;
} Gather;

/* One triangle in a region's grid (as grid_add, every array of malloc). */
static int grid_put(TriGrid *g, const float *a, const float *b, const float *c, uint8_t tag, int ci, uint32_t mt) {
    if (g->count >= g->cap) {
        int cap = g->cap ? g->cap * 2 : 1024;
        float *tri = realloc(g->tri, (size_t)cap * 9 * sizeof(float));
        uint8_t *t1, *t2, *t3;
        int32_t *t4;
        uint32_t *t5;
        if (tri) g->tri = tri;
        t1 = realloc(g->tag, (size_t)cap);
        if (t1) g->tag = t1;
        t2 = realloc(g->pit, (size_t)cap);
        if (t2) g->pit = t2;
        t3 = realloc(g->coll, (size_t)cap);
        if (t3) g->coll = t3;
        t4 = realloc(g->ci, (size_t)cap * sizeof(int32_t));
        if (t4) g->ci = t4;
        t5 = realloc(g->mt, (size_t)cap * sizeof(uint32_t));
        if (t5) g->mt = t5;
        if (!tri || !t1 || !t2 || !t3 || !t4 || !t5) return 0;
        g->cap = cap;
    }
    memcpy(g->tri + (size_t)g->count * 9, a, 3 * sizeof(float));
    memcpy(g->tri + (size_t)g->count * 9 + 3, b, 3 * sizeof(float));
    memcpy(g->tri + (size_t)g->count * 9 + 6, c, 3 * sizeof(float));
    g->tag[g->count] = tag;
    g->pit[g->count] = 0;
    g->coll[g->count] = 1;
    g->ci[g->count] = ci;
    g->mt[g->count++] = mt;
    return 1;
}

/* Triangle t of a mesh in the order the game tests them (the mesh's own list, GmtMesh.tris; the primitives' order when
   it has none, as track_build.c tri_append_mesh): its primitive and its three corners. 0 past the last or for a
   triangle the mesh's list names wrongly (left out, as the load leaves it). */
static int mesh_tri(const GmtMesh *mesh, int t, const GmtPrim **prim, const float *v[3]) {
    int k;
    if (mesh->tris && mesh->tri_count > 0) {
        const GmtTri *tr = &mesh->tris[t];
        if (tr->prim < 0 || tr->prim >= mesh->prim_count) return 0;
        *prim = &mesh->prims[tr->prim];
        for (k = 0; k < 3; k++) {
            if (tr->v[k] >= (*prim)->vcount) return 0;
            v[k] = (*prim)->verts + (size_t)tr->v[k] * 8;
        }
        return 1;
    }
    for (k = 0; k < mesh->prim_count; k++) {
        const GmtPrim *p = &mesh->prims[k];
        if (t * 3 + 2 < p->icount) {
            *prim = p;
            v[0] = p->verts + (size_t)p->indices[t * 3] * 8;
            v[1] = p->verts + (size_t)p->indices[t * 3 + 1] * 8;
            v[2] = p->verts + (size_t)p->indices[t * 3 + 2] * 8;
            return 1;
        }
        t -= p->icount / 3;
    }
    return 0;
}

/* The triangles mesh_tri walks: the mesh's own list's, else the primitives'. */
static int mesh_tri_count(const GmtMesh *mesh) {
    int n = 0, p;
    if (mesh->tris && mesh->tri_count > 0) return mesh->tri_count;
    for (p = 0; p < mesh->prim_count; p++) n += mesh->prims[p].icount / 3;
    return n;
}

/* A mesh's triangles as the load sorts them (track_build.c tri_append_one, track_gdb.c ground_gather): every one of a
   HATTarget mesh to the ground's build; of a CollTarget mesh, a ground face to the ground grid and a steep one (or any
   of a mesh that is not HATTarget) to the walls; each with its place in the mesh's list and its material's terrain
   (ter: by the mesh's materials; a height grid's one for all). */
static int mesh_triangles(DriveGround *g, Gather *ga, const GmtMesh *mesh, const DriveMesh *m, int ci,
                          const uint8_t *ter) {
    uint32_t mi = (uint32_t)m->mesh_index << 24;
    int t, n = mesh_tri_count(mesh);
    for (t = 0; t < n; t++) {
        const GmtPrim *prim;
        const float *v[3];
        uint8_t tag;
        int steep;
        if (!mesh_tri(mesh, t, &prim, v)) continue;
        if (!m->gmt) tag = ter[0];
        else tag = prim->material >= 0 && prim->material < mesh->material_count ? ter[prim->material] : TER_NONE;
        if (m->hat) {
            HatIn *h;
            if (!LIST_ROOM(ga->in, ga->cap, ga->n + 1)) return 0;
            h = &ga->in[ga->n++];
            memcpy(h->p, v[0], 3 * sizeof(float));
            memcpy(h->p + 3, v[1], 3 * sizeof(float));
            memcpy(h->p + 6, v[2], 3 * sizeof(float));
            h->ter = tag;
            h->pit = 0;
        }
        steep = face_steep(v[0], v[1], v[2]);
        if (steep < 0 || !m->coll) continue;
        if (!grid_put(m->hat && !steep ? &g->ground : &g->walls, v[0], v[1], v[2], tag, ci,
                      mi | ((uint32_t)t & 0xFFFFFFu))) {
            return 0;
        }
    }
    return 1;
}

/* Its fixed collision instance (the instance's first mesh, CollTarget), its place in the scene's order after the
   scene's own instances and the regions before it. -1 none. */
static int region_inst(DriveGround *g, const GmtMesh *mesh, const DriveMesh *m, int rank) {
    CollInst *grown;
    if (!m->coll || m->mesh_index != 0) return -2;
    grown = realloc(g->ci, (size_t)(g->ci_n + 1) * sizeof(CollInst));
    if (!grown) return -1;
    g->ci = grown;
    sg_inst_make(mesh, g_drv.inst_base + rank * g_drv.stride_inst + m->inst, &g->ci[g->ci_n]);
    sg_inst_cells(&g->ci[g->ci_n]);
    return g->ci_n++;
}

static void region_content_free(DriveGround *g) {
    hat_free(&g->hat);
    grid_free(&g->walls);
    grid_free(&g->ground);
    free(g->ci);
    g->ci = 0;
    g->ci_n = 0;
}

static size_t region_bytes(const DriveGround *g) {
    size_t n = hat_bytes(&g->hat) + (size_t)g->ci_n * sizeof(CollInst);
    const TriGrid *grids[2] = {&g->walls, &g->ground};
    int k;
    for (k = 0; k < 2; k++) {
        const TriGrid *t = grids[k];
        n += (size_t)t->cap * (9 * sizeof(float) + 3 + 2 * sizeof(int32_t)) + (size_t)t->count * 6 * sizeof(float);
        if (t->start) n += ((size_t)t->w * t->h + 1 + (size_t)t->start[t->w * t->h]) * sizeof(int) +
                           (size_t)t->start[t->w * t->h] * 6 * sizeof(int32_t);
    }
    return n;
}

/* A mesh of the region parsed from its file's bytes and put at its instance's pose: a height grid (its material's
   terrain in ter[0]) or a GMT (each material's terrain in *ter, a block of malloc). 0 when it could not be read. */
static int mesh_make(const DriveMesh *m, const RegionFile *f, const RegionPose *in, GmtMesh *mesh, uint8_t **ter) {
    int i;
    if (!m->gmt) {
        char mat[64];
        if (!hgt_material_file(f->data, f->size, mat, sizeof(mat)) || !hgt_mesh_plain(f->data, f->size, mesh)) return 0;
        *ter = malloc(1);
        if (!*ter) {
            hgt_mesh_plain_free(mesh);
            return 0;
        }
        (*ter)[0] = terrain_of_file(mat);
    } else {
        if (!gmt_parse_plain(f->data, f->size, mesh)) return 0;
        *ter = malloc((size_t)(mesh->material_count > 0 ? mesh->material_count : 1));
        if (!*ter) {
            gmt_free(mesh);
            return 0;
        }
        for (i = 0; i < mesh->material_count; i++) (*ter)[i] = terrain_for(mesh->materials[i].name);
    }
    region_pose_apply(in, mesh);
    return 1;
}

static void mesh_unmake(const DriveMesh *m, GmtMesh *mesh, uint8_t *ter) {
    if (m->gmt) gmt_free(mesh);
    else hgt_mesh_plain_free(mesh);
    free(ter);
}

/* The region's meshes made into its collision instances and triangles; 0 when one could not be read or had no room. */
static int region_meshes(DriveRegion *r, const DriveRead *rd, Gather *ga) {
    DriveGround *g = &r->g;
    RegionFileSet files = {0};
    int k, ok = rd->inst.n <= g_drv.stride_inst, ci = -1;
    for (k = 0; ok && k < rd->m_n; k++) {
        const DriveMesh *m = &rd->m[k];
        const RegionFile *f = region_file_get(&files, &g_drv.files, m->file);
        GmtMesh mesh;
        uint8_t *ter = 0;
        int made;
        if (!f || !f->found || !mesh_make(m, f, &rd->inst.p[m->inst], &mesh, &ter)) {
            ok = 0;
            break;
        }
        if (m->mesh_index == 0) ci = -1;
        made = region_inst(g, &mesh, m, g->rank);
        if (made == -1) ok = 0;
        else if (made >= 0) ci = made;
        if (ok && !mesh_triangles(g, ga, &mesh, m, ci, ter)) ok = 0;
        mesh_unmake(m, &mesh, ter);
    }
    region_file_set_free(&files);
    __atomic_fetch_add(&g_drv.meshes, (unsigned)rd->m_n, __ATOMIC_RELAXED);
    return ok;
}

/* A region built: its file read, its meshes made into triangles, its ground and its grids made. */
static void region_build(DriveRegion *r) {
    DriveGround *g = &r->g;
    DriveRead rd = {0};
    Gather ga = {0};
    uint64_t t0 = thread_now_us(), us;
    const char *why = region_read(r, &rd);
    int ok = !why;
    /* refused (said once in the log, between frames): never asked again */
    if (why) region_refuse_note(&r->why, &r->refused, &g_drv.refused, why);
    if (ok) ok = region_meshes(r, &rd, &ga);
    free(rd.m);
    free(rd.inst.p);
    if (ok && ga.n) {
        ok = hat_build(&g->hat, ga.in, ga.n, g_drv.dry, g_drv.sink, g_drv.ter_count, g_drv.planes, 0, 0, 0);
        if (!ok && g_drv.planes_fallback) {
            ok = hat_build(&g->hat, ga.in, ga.n, g_drv.dry, g_drv.sink, g_drv.ter_count, 1, 0, 0, 0);
        }
        if (ok && g->hat.count > g_drv.stride_tri) ok = 0;
    }
    free(ga.in);
    if (ok && ((grid_cells(&g->walls, plain_get) | grid_cells(&g->ground, plain_get)) & GRID_FAILED)) ok = 0;
    if (!ok) {
        region_content_free(g);
        r->failed = 1;
        __atomic_fetch_add(&g_drv.failed, 1u, __ATOMIC_RELAXED);
    }
    r->bytes = region_bytes(g);
    __atomic_fetch_add(&g_drv.bytes_now, (uint64_t)r->bytes, __ATOMIC_RELAXED);
    us = thread_now_us() - t0;
    __atomic_fetch_add(&g_drv.build_us, us, __ATOMIC_RELAXED);
    __atomic_fetch_add(&g_drv.built, 1u, __ATOMIC_RELAXED);
    if (us > __atomic_load_n(&g_drv.longest_us, __ATOMIC_RELAXED)) {
        __atomic_store_n(&g_drv.longest_us, us, __ATOMIC_RELAXED);
    }
}

/* The builder's turn on region i: built, then said built to a step that waits for it. */
static void build_turn(int i) {
    region_build(&g_drv.r[i]);
    __atomic_store_n(&g_drv.r[i].state, DR_BUILT, __ATOMIC_RELEASE);
    thread_sema_post(&g_drv.done);
}

/* A region asked of the builder: at the queue's end, or first when a step needs it now. */
static void ask(int i, int first) {
    region_queue_put(&g_drv.q, i, first, &g_drv.r[i].state, DR_ASKED);
}

/* ---- The steps ---- */

/* A region the step needs, built before the step goes on. */
static void need_built(int i) {
    DriveRegion *r = &g_drv.r[i];
    int s = __atomic_load_n(&r->state, __ATOMIC_ACQUIRE);
    uint64_t t0;
    if (s == DR_BUILT) return;
    if (s == DR_RETIRED) {
        r->state = DR_BUILT;
        return;
    }
    ask(i, 1);
    t0 = thread_now_us();
    g_drv.waits++;
    while (__atomic_load_n(&r->state, __ATOMIC_ACQUIRE) == DR_ASKED) thread_sema_wait(&g_drv.done);
    t0 = thread_now_us() - t0;
    g_drv.wait_us += t0;
    if (t0 > g_drv.wait_longest_us) {
        g_drv.wait_longest_us = t0;
        g_drv.wait_longest_step = g_drv.steps;
    }
}

static int by_rank(const void *a, const void *b) {
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}

/* The set of the n regions idx (in their order) published when it is not the one now; the old one freed between
   frames. */
static void set_publish(const int *idx, int n) {
    DriveSet *cur = g_drv.set, *s;
    int k;
    if (cur ? cur->n == n : n == 0) {
        for (k = 0; k < n && cur->g[k] == &g_drv.r[idx[k]].g; k++) {}
        if (k == n) return;
    }
    s = xmalloc(sizeof(DriveSet) + (size_t)n * sizeof(const DriveGround *));
    s->n = n;
    for (k = 0; cur && k < cur->n; k++) g_drv.r[cur->g[k]->rank].in_set = 0;
    for (k = 0; k < n; k++) {
        s->g[k] = &g_drv.r[idx[k]].g;
        g_drv.r[idx[k]].in_set = 1;
    }
    __atomic_store_n(&g_drv.set, s, __ATOMIC_RELEASE);
    if (cur && LIST_ROOM(g_drv.old_sets, g_drv.old_cap, g_drv.old_n + 1)) g_drv.old_sets[g_drv.old_n++] = cur;
}

/* Every DRIVE_AHEAD_STEPS steps: the regions within ahead more of a car asked of the builder (a retired one wanted
   again kept); the built ones farther than twice that, out of the set, retired. */
static void build_ahead(const float (*at)[3], int n) {
    int k, count;
    if (g_drv.ahead > 0.0f) {
        count = regions_near(at, n, g_drv.ahead, g_drv.near);
        for (k = 0; k < count; k++) {
            DriveRegion *r = &g_drv.r[g_drv.near[k]];
            int s = __atomic_load_n(&r->state, __ATOMIC_ACQUIRE);
            if (s == DR_NONE) ask(g_drv.near[k], 0);
            else if (s == DR_RETIRED) r->state = DR_BUILT;
        }
    }
    count = regions_near(at, n, 2.0f * g_drv.ahead, g_drv.near);
    for (k = 0; k < count; k++) g_drv.stamp[g_drv.near[k]] = -1;
    for (k = 0; k < g_drv.n; k++) {
        DriveRegion *r = &g_drv.r[k];
        if (g_drv.stamp[k] == -1) {
            g_drv.stamp[k] = 0;
            continue;
        }
        if (r->in_set || __atomic_load_n(&r->state, __ATOMIC_ACQUIRE) != DR_BUILT) continue;
        if (!LIST_ROOM(g_drv.retired, g_drv.ret_cap, g_drv.ret_n + 1)) continue;
        r->state = DR_RETIRED;
        g_drv.retired[g_drv.ret_n++] = k;
    }
}

int track_drive_on(void) {
    return g_drv.started;
}

void track_drive_step(const float (*cars)[3], int n) {
    int k, count;
    if (!g_drv.started) return;
    if (g_drv.steps++ % DRIVE_AHEAD_STEPS == 0) build_ahead(cars, n);
    count = regions_near(cars, n, 0.0f, g_drv.need);
    qsort(g_drv.need, (size_t)count, sizeof(int), by_rank);
    for (k = 0; k < count; k++) need_built(g_drv.need[k]);
    set_publish(g_drv.need, count);
}

const DriveSet *drive_set(void) {
    return __atomic_load_n(&g_drv.set, __ATOMIC_ACQUIRE);
}

const Hat *drive_tri_hat(const DriveSet *s, int tri, int *local) {
    int k;
    if (tri <= 0) return 0;
    if (tri <= g_hat.count) {
        *local = tri;
        return &g_hat;
    }
    for (k = 0; s && k < s->n; k++) {
        const DriveGround *g = s->g[k];
        if (tri > g->tri_base && tri <= g->tri_base + g->hat.count) {
            *local = tri - g->tri_base;
            return &g->hat;
        }
    }
    return 0;
}

/* ---- Between frames: what no longer serves freed, the log's line ---- */

/* The first region the builder refused and why, said once in the log. */
static void refused_log(void) {
    char line[300];
    int i;
    for (i = 0; i < g_drv.n; i++) {
        if (!__atomic_load_n(&g_drv.r[i].refused, __ATOMIC_ACQUIRE)) continue;
        snprintf(line, sizeof(line), "track regions while driving: %s refused (%s); %u refused so far", g_drv.r[i].file,
                 g_drv.r[i].why ? g_drv.r[i].why : "?", __atomic_load_n(&g_drv.refused, __ATOMIC_RELAXED));
        glview_log(line);
        return;
    }
}

static void drive_log(const char *when) {
    char line[400];
    unsigned built = __atomic_load_n(&g_drv.built, __ATOMIC_RELAXED);
    unsigned failed = __atomic_load_n(&g_drv.failed, __ATOMIC_RELAXED);
    uint64_t us = __atomic_load_n(&g_drv.build_us, __ATOMIC_RELAXED);
    uint64_t longest = __atomic_load_n(&g_drv.longest_us, __ATOMIC_RELAXED);
    uint64_t bytes = __atomic_load_n(&g_drv.bytes_now, __ATOMIC_RELAXED);
    const DriveSet *s = drive_set();
    snprintf(line, sizeof(line),
             "track regions while driving%s: %u built (%u meshes; %.1f ms, the longest %.1f ms; %u with nothing), the "
             "steps waited %u times (%.1f ms, the longest %.1f ms at step %d), %u freed, %llu KiB held, the set %d "
             "regions",
             when, built, __atomic_load_n(&g_drv.meshes, __ATOMIC_RELAXED), (double)us / 1000.0,
             (double)longest / 1000.0, failed, g_drv.waits,
             (double)g_drv.wait_us / 1000.0, (double)g_drv.wait_longest_us / 1000.0, g_drv.wait_longest_step,
             g_drv.freed, (unsigned long long)(bytes / 1024u), s ? s->n : 0);
    glview_log(line);
    g_drv.logged_built = built;
    g_drv.logged_freed = g_drv.freed;
    g_drv.logged_waits = g_drv.waits;
    if (__atomic_load_n(&g_drv.refused, __ATOMIC_RELAXED) != g_drv.logged_refused) {
        if (!g_drv.logged_refused) refused_log();
        g_drv.logged_refused = __atomic_load_n(&g_drv.refused, __ATOMIC_RELAXED);
    }
}

void track_drive_frame(void) {
    int k;
    uint64_t now;
    if (!g_drv.started) return;
    for (k = 0; k < g_drv.old_n; k++) free(g_drv.old_sets[k]);
    g_drv.old_n = 0;
    for (k = 0; k < g_drv.ret_n; k++) {
        DriveRegion *r = &g_drv.r[g_drv.retired[k]];
        if (r->state != DR_RETIRED) continue;
        region_content_free(&r->g);
        __atomic_fetch_sub(&g_drv.bytes_now, (uint64_t)r->bytes, __ATOMIC_RELAXED);
        r->bytes = 0;
        r->failed = 0;
        r->state = DR_NONE;
        g_drv.freed++;
    }
    g_drv.ret_n = 0;
    now = thread_now_us();
    if (now < g_drv.next_log) return;
    g_drv.next_log = now + DRIVE_LOG_US;
    if (__atomic_load_n(&g_drv.built, __ATOMIC_RELAXED) != g_drv.logged_built || g_drv.freed != g_drv.logged_freed ||
        g_drv.waits != g_drv.logged_waits) {
        drive_log("");
    }
}

/* ---- The track's load and unload ---- */

void drive_regions_start(void) {
    int i, live = 0;
    float choice = port_value(PORT_GROUND_PLANES);
    if (!g_drv.n) return;
    for (i = 0; i < g_drv.n; i++) live += !g_drv.r[i].refused;
    if (!live || !region_cells_make(&g_drv.cells, DRIVE_CELL, g_drv.r[0].box, sizeof(DriveRegion), g_drv.n)) return;
    g_drv.need = calloc((size_t)g_drv.n, sizeof(int));
    g_drv.near = calloc((size_t)g_drv.n, sizeof(int));
    g_drv.stamp = calloc((size_t)g_drv.n, sizeof(int));
    if (!g_drv.need || !g_drv.near || !g_drv.stamp) return;
    /* The triangles' numbers of the queries and the instances' places of the game's order: the scene's first, then a
       band of each region, in the regions' order. */
    g_drv.stride_tri = (INT_MAX - 1 - g_hat.count) / g_drv.n;
    g_drv.inst_base = g_sinst_n;
    g_drv.stride_inst = (0x3FFFFFF - g_sinst_n) / g_drv.n;
    for (i = 0; i < g_drv.n; i++) {
        g_drv.r[i].g.rank = i;
        g_drv.r[i].g.tri_base = g_hat.count + i * g_drv.stride_tri;
        if (g_drv.r[i].reach > g_drv.reach_max) g_drv.reach_max = g_drv.r[i].reach;
    }
    for (i = 0; i < g_ter_count; i++) {
        g_drv.dry[i] = g_ter[i].dry;
        g_drv.sink[i] = g_ter[i].sink;
    }
    g_drv.ter_count = g_ter_count;
    g_drv.planes = (int)(choice + 0.5f) == 1;
    g_drv.planes_fallback = (int)(choice + 0.5f) == 2;
    g_drv.ahead = port_value(PORT_DRIVE_REGIONS_AHEAD) > 0.0f ? port_value(PORT_DRIVE_REGIONS_AHEAD) : 0.0f;
    g_drv.scale_on = port_on(PORT_INSTANCE_SCALE);
    if (thread_sema_create(&g_drv.done, "drive regions built", 0) != 0 ||
        !region_queue_start(&g_drv.q, "drive regions", build_turn)) {
        glview_log("track regions while driving: no thread for their builder: none is loaded");
        return;
    }
    g_drv.started = 1;
}

void drive_regions_free(void) {
    int i;
    if (g_drv.started) {
        region_queue_stop(&g_drv.q);
        drive_log(" (the track's end)");
        thread_sema_free(&g_drv.done);
    }
    for (i = 0; i < g_drv.n; i++) region_content_free(&g_drv.r[i].g);
    region_files_free(&g_drv.files);
    region_cells_free(&g_drv.cells);
    for (i = 0; i < g_drv.old_n; i++) free(g_drv.old_sets[i]);
    free(g_drv.set);
    free(g_drv.r);
    free(g_drv.mat);
    free(g_drv.old_sets);
    free(g_drv.retired);
    free(g_drv.need);
    free(g_drv.near);
    free(g_drv.stamp);
    memset(&g_drv, 0, sizeof(g_drv));
}
