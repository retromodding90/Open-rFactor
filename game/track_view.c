/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The regions seen while driving (port choice ~View Regions; PORTING "Regions seen while driving"): a scene's
   ViewRegion lines name regions (instances of GMTs and height grids at the poses their lines give) that are not
   loaded at the load but drawn around the camera during the session. A thread of its own reads a region near the
   camera (its file, its meshes' files, the files of its materials' maps); the main thread makes its materials between
   two frames; the thread makes its lots (its meshes posed, their vertices in their materials' layouts); the main
   thread gives them to the graphics card, a budget a frame. The region is then drawn while the camera is within its
   reach, and the regions its Hides names (loaded at the load, or other seen regions) are not; far from the camera,
   it is freed. Nothing of the simulation reads them. */
#include "track.h"
#include "glview.h"
#include "gfx.h"
#include "hat.h"
#include "mas.h"
#include "matreg.h"
#include "omni.h"
#include "shaders.h"
#include "shadows.h"
#include "sky.h"
#include "texanim.h"
#include "track_motion.h"

#include "common.h"
#include "gmt.h"
#include "plat.h"
#include "port.h"
#include "track_internal.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* A mesh line of a region's file (MeshFile or HeightFile): its file, its instance, its LOD range, its depth push. */
typedef struct ViewMesh {
    char file[64];
    int inst;
    int glow;   /* 1 + the night lamp its instance NIGHTLIGHT<suffix>GLOW shows (omni_glow_lamp), 0 */
    float lod_in, lod_out;
    float push; /* DepthPush=(k) (scn_depth_push), 0 */
    uint8_t gmt;
} ViewMesh;

/* A mesh file of the region as its lines draw it (a file and a depth push): its materials' slots (first, n in the
   region's list of slots). */
typedef struct ViewFile {
    char name[64];
    float push;
    int slot0, slot_n;
} ViewFile;

/* A material of the region's meshes, once a depth push: the file's, its scene material (made by the main thread), its
   layout; an animated one's images (anim_material: its base stage plays by itself), which its lots' animations take. */
typedef struct ViewMat {
    GmtMaterial m;
    uint32_t flags; /* a height grid's: its material file's flags (hgt_mesh's) */
    float push;     /* the depth push of the lines that draw it (mat_for's) */
    int id;
    RMat r;
    unsigned *img;
    int img_n;
} ViewMat;

/* A region's states: nothing; with the builder (queued or being read); read, its materials waiting for the main
   thread; with the builder (queued or being made into lots); made, its lots waiting for their upload; shown (drawn
   while the camera is within its reach); no longer wanted, its lots being given back a few a frame. */
enum { VR_NONE, VR_READING, VR_READ, VR_MAKING, VR_MADE, VR_SHOWN, VR_FREEING };

#define VIEW_HIDES 4

typedef struct ViewRegion {
    char file[64];
    float box[4], reach;
    char hide_name[VIEW_HIDES][64];
    int hide_load[VIEW_HIDES]; /* each name's load region: 1 + its number (load_region_of), 0 none */
    int hide_seen[VIEW_HIDES]; /* each name's seen region: 1 + its place in g_view.r, 0 none */
    int hide_n;
    int state;            /* VR_*: the main thread and the builder (atomic) */
    int unwanted;         /* far from the camera while the builder had it: freed once it gives it back */
    int hidden;           /* the drawn regions that hide it */
    int drawn;            /* shown and the camera within its reach: drawn, its Hides applied */
    int active;           /* in g_view.active */
    int refused;          /* its file holds what a seen region cannot, or is not found: never asked again */
    int unrendered;       /* while read: the current instance's Render line is not TRUE */
    int glow;             /* while read: the current instance's night lamp (ViewMesh.glow) */
    const char *why;
    int serial;           /* its number for the sun's kept cascades, given at its first build: built again from the
                             same files (driving back, a lost device), it draws the same lots */
    /* what the builder read */
    ViewMesh *mesh;
    int mesh_n, mesh_cap;
    RegionPoses inst;
    ViewFile *vf;
    int vf_n, vf_cap;
    int *slot;
    int slot_n, slot_cap;
    ViewMat *mat;
    int mat_n, mat_cap, mats_done;
    RegionFileSet files;  /* the meshes' files, kept from the read to the lots */
    RegionFileSet maps;   /* the maps' files, for the main thread's materials */
    /* what it draws */
    ViewLot *lot;
    int lot_n, lot_cap, lots_up;
    ViewGroup *group;
    int group_n;
    ViewMember *memb;
    int memb_n;
    ViewSet *set;         /* its meshes' sets of omni lights, their candidates */
    int set_n, set_cap;
    int *set_cand;
    int set_cand_n, set_cand_cap;
    Piece bound; /* the box of its lots, as drawn */
    float out2;
    size_t gpu_bytes;
} ViewRegion;

#define VIEW_CELL 512.0f        /* the side of the cells that find the regions near the camera */
#define VIEW_FRAME_US 2000u     /* the main thread's work a frame (materials, uploads): at least one piece */
#define VIEW_PLAN_MOVE 16.0f    /* metres the camera moves before the regions near it are looked at again */
#define VIEW_LOG_US 10000000u   /* a log line at most every 10 s, when something changed */
#define VIEW_WARM 2             /* places besides the camera's the regions are read and kept around (track_view_warm) */
#define VIEW_WAIT_US 500u       /* the load's and the first frame's wait for the builder, between two looks */

static struct {
    ViewRegion *r;
    int n, cap;
    RegionFiles files;
    RegionCells cells;
    float reach_max, ahead;
    int scale_on, started, serial;
    /* the regions not at VR_NONE (the main thread's) */
    int *active;
    int active_n, active_cap;
    /* the builder's thread and queue */
    RegionQueue q;
    /* the main view's eye of the last frame drawn, and where the regions were last looked at */
    float eye[3], planned[3];
    int have_eye, have_plan;
    /* the places besides the camera's the regions are read and kept around (track_view_warm), and where they were when
       the regions were last looked at */
    float warm[VIEW_WARM][3], warm_planned[VIEW_WARM][3];
    int warm_n, warm_planned_n;
    /* the drawn regions not hidden, for the views */
    ViewDrawn *drawn;
    int drawn_n, drawn_cap, drawn_dirty;
    /* counts (the builder's added atomically) */
    unsigned read, made, shown, freed, refused, meshes, uploads;
    uint64_t read_us, make_us, longest_us, main_us, longest_main_us, gpu_bytes;
    /* the main thread's longest piece of each kind: a plan, a material, a lot's upload; the pieces done this frame; the
       lots' uploads so far (their time, their bytes: the rate a lot is weighed by against the frame's budget) */
    uint64_t plan_us, mat_us, lot_us, free_us;
    int frame_pieces;
    uint64_t up_us, up_bytes;
    unsigned logged_shown, logged_freed;
    uint64_t next_log;
    /* the sets of omni lights made so far (their keys: lit_key tells them from the scene's sets and each other) */
    unsigned sets;
} g_view;

/* ---- The scene's lines (the load's thread) ---- */

void view_region_add(const char *file, const float box[4], float reach, const char *hides) {
    ViewRegion *r;
    const char *p = hides;
    if (!LIST_ROOM(g_view.r, g_view.cap, g_view.n + 1)) return;
    r = &g_view.r[g_view.n++];
    memset(r, 0, sizeof(*r));
    str_copy(r->file, sizeof(r->file), file);
    r->box[0] = box[0] < box[2] ? box[0] : box[2];
    r->box[1] = box[1] < box[3] ? box[1] : box[3];
    r->box[2] = box[0] < box[2] ? box[2] : box[0];
    r->box[3] = box[1] < box[3] ? box[3] : box[1];
    r->reach = reach > 0.0f ? reach : 0.0f;
    /* Hides=(a.scn,b.scn): each name noted, so that a region the load then includes keeps its lots apart. */
    while (p && *p && r->hide_n < VIEW_HIDES) {
        size_t n = 0;
        while (*p == '(' || *p == ',' || *p == ' ') p++;
        while (p[n] && p[n] != ',' && p[n] != ')' && p[n] != ' ' && n + 1 < sizeof(r->hide_name[0])) n++;
        if (!n) break;
        memcpy(r->hide_name[r->hide_n], p, n);
        r->hide_name[r->hide_n][n] = 0;
        load_region_note(r->hide_name[r->hide_n++]);
        p += n;
    }
}

void view_regions_prepare(void) {
    char line[200];
    if (!g_view.n) return;
    region_files_open(&g_view.files);
    snprintf(line, sizeof(line), "track regions seen while driving: %d regions; the builder searches %d folders and %d "
             "archives", g_view.n, g_view.files.dir_n, g_view.files.src_n);
    glview_log(line);
}

/* ---- The builder's read of a region ---- */

static int line_false(const char *line, const char *key) {
    char v[32];
    return scn_value(line, key, v, sizeof(v)) && strcasecmp(str_trim(v), "FALSE") == 0;
}

/* A MeshFile or HeightFile line of the current instance; one the scene does not draw is passed over. */
static int view_mesh_line(ViewRegion *r, const char *line, const char *file, int gmt) {
    ViewMesh *m;
    char v[32];
    if (r->unrendered || line_false(line, "Visible") || line_false(line, "Render") ||
        scn_value(line, "ShadowObject", v, sizeof(v))) {
        return 1;
    }
    if (r->inst.n < 1 || !LIST_ROOM(r->mesh, r->mesh_cap, r->mesh_n + 1)) return 0;
    m = &r->mesh[r->mesh_n++];
    memset(m, 0, sizeof(*m));
    str_copy(m->file, sizeof(m->file), file);
    m->inst = r->inst.n - 1;
    m->glow = r->glow;
    m->gmt = (uint8_t)gmt;
    scn_floats(line, "LODIn", &m->lod_in, 1);
    scn_floats(line, "LODOut", &m->lod_out, 1);
    m->push = scn_depth_push(line);
    /* Loading a mesh poses the instance at the GMT's own pivot and turn: a pose line before it is undone (as the
       scene's scn_mesh_line); the values stay for a later pose line. */
    r->inst.p[r->inst.n - 1].posed = 0;
    return 1;
}

/* A line of the region's file for the builder (region_walk's): a new instance (a night lamp's glow by its name: drawn
   while its lamp is on, spec_eclairage 5), its Render line, its mesh lines kept. */
static const char *view_line(void *ctx, const char *p, int kind, const char *value) {
    ViewRegion *r = ctx;
    if (kind == REGION_LINE_OPEN) r->glow = omni_count() > 0 ? omni_glow_lamp(value) + 1 : 0;
    if (kind == REGION_LINE_OPEN || kind == REGION_LINE_RENDER) {
        /* The instance's own Render line: its meshes after it drawn only with TRUE (as the scene's). */
        r->unrendered = kind == REGION_LINE_RENDER && strcasecmp(value, "TRUE") != 0;
        return 0;
    }
    return view_mesh_line(r, p, value, kind == REGION_LINE_MESH) ? 0 : "no room to read it";
}

/* The region's entry of the file a mesh line draws, as it draws it (its depth push), -1 none yet. */
static int vf_index(const ViewRegion *r, const ViewMesh *vm) {
    int i;
    for (i = 0; i < r->vf_n; i++) {
        if (r->vf[i].push == vm->push && strcasecmp(r->vf[i].name, vm->file) == 0) return i;
    }
    return -1;
}

/* The slot of a material in the region (the same material with the same depth push once). */
static int mat_slot(ViewRegion *r, const GmtMaterial *m, uint32_t flags, float push) {
    int i;
    for (i = 0; i < r->mat_n; i++) {
        if (r->mat[i].flags == flags && r->mat[i].push == push && memcmp(&r->mat[i].m, m, sizeof(*m)) == 0) return i;
    }
    if (!LIST_ROOM(r->mat, r->mat_cap, r->mat_n + 1)) return -1;
    memset(&r->mat[r->mat_n], 0, sizeof(ViewMat));
    r->mat[r->mat_n].m = *m;
    r->mat[r->mat_n].flags = flags;
    r->mat[r->mat_n].push = push;
    r->mat[r->mat_n].id = -1;
    return r->mat_n++;
}

/* A height grid's material: the first one of the GMT file its header names, as hgt_mesh reads it. */
static int grid_material(ViewRegion *r, const RegionFile *grid, GmtMaterial *out, uint32_t *flags) {
    char name[64];
    const RegionFile *mf;
    GmtMesh m;
    int ok;
    if (!hgt_material_file(grid->data, grid->size, name, sizeof(name))) return 0;
    mf = region_file_get(&r->files, &g_view.files, name);
    if (!mf || !mf->found || !gmt_parse_full_plain(mf->data, mf->size, &m)) return 0;
    ok = m.material_count > 0;
    if (ok) *out = m.materials[0], *flags = m.flags;
    gmt_free(&m);
    return ok;
}

/* A mesh file's materials put in the region's slots (each file read once a depth push). 0 when it could not be read. */
static int file_materials(ViewRegion *r, const ViewMesh *vm) {
    const RegionFile *f;
    ViewFile *v;
    GmtMesh m;
    int i;
    if (vf_index(r, vm) >= 0) return 1;
    f = region_file_get(&r->files, &g_view.files, vm->file);
    if (!f || !f->found || !LIST_ROOM(r->vf, r->vf_cap, r->vf_n + 1)) return 0;
    v = &r->vf[r->vf_n];
    str_copy(v->name, sizeof(v->name), vm->file);
    v->push = vm->push;
    v->slot0 = r->slot_n;
    v->slot_n = 0;
    if (!vm->gmt) {
        GmtMaterial gm;
        uint32_t flags = 0;
        if (!grid_material(r, f, &gm, &flags) || !LIST_ROOM(r->slot, r->slot_cap, r->slot_n + 1)) return 0;
        r->slot[r->slot_n++] = mat_slot(r, &gm, flags, vm->push);
        v->slot_n = 1;
    } else {
        if (!gmt_parse_plain(f->data, f->size, &m)) return 0;
        for (i = 0; i < m.material_count; i++) {
            if (!LIST_ROOM(r->slot, r->slot_cap, r->slot_n + 1)) break;
            r->slot[r->slot_n++] = mat_slot(r, &m.materials[i], 0, vm->push);
            v->slot_n++;
        }
        gmt_free(&m);
    }
    r->vf_n++;
    return 1;
}

/* The first file of a base map's names (base_file: image frame's, the name's own extension, .dds, .tga, .bmp) found,
   read for the main thread. */
static void region_map(ViewRegion *r, const char *name, int frame) {
    char file[112];
    int step;
    for (step = 0; base_file(name, frame, step, file, sizeof(file)); step++) {
        const RegionFile *f = region_file_get(&r->maps, &g_view.files, file);
        if (f && f->found) break;
    }
}

/* The files of the maps the region's materials name, read for the main thread as the scene would look for them: a
   base map's names up to the first found, each image of an animated stage's (<base>NN, all of them as the game loads
   them: the scene's texture_for), and a stage's <base>.dds (load_stage); the scene's window is closed once the race
   is loaded. */
static void region_maps(ViewRegion *r) {
    int i, s, f;
    for (i = 0; i < r->mat_n; i++) {
        const GmtMaterial *m = &r->mat[i].m;
        for (s = 0; s < m->stage_count && s < GMT_MAX_STAGES; s++) {
            char file[112], base[64], *dot;
            const char *name = m->stages[s].texture;
            if (!name[0] || strcasecmp(name, "MATH") == 0) continue;
            region_map(r, name, -1);
            for (f = 0; m->stages[s].frames > 1 && f < m->stages[s].frames; f++) region_map(r, name, f);
            str_copy(base, sizeof(base), name);
            dot = strrchr(base, '.');
            if (dot) *dot = 0;
            snprintf(file, sizeof(file), "%s.dds", base);
            region_file_get(&r->maps, &g_view.files, file);
        }
    }
}

static const char *view_region_read(ViewRegion *r) {
    RegionWalk w = {r, &r->inst, g_view.scale_on, view_line};
    const char *why = region_walk(&g_view.files, r->file, &w);
    int k;
    for (k = 0; !why && k < r->mesh_n; k++) {
        if (!file_materials(r, &r->mesh[k])) why = "a mesh file is not read";
    }
    if (!why) region_maps(r);
    return why;
}

/* ---- The builder's lots ---- */

/* A mesh of the region parsed, at its pose: its LOD centre, the quarter of the region its centre is in, its range, its
   set of omni lights (-1 none) and its night lamp's glow (ViewGroup's). */
typedef struct MadeMesh {
    GmtMesh mesh;
    float c[3];
    int k, quarter;
    float in2, out2;
    int set, glow;
} MadeMesh;

/* A member while the lots are made: its lot, its LOD range, its set and glow, its box's corners. */
typedef struct MadeMember {
    int lot;
    float in2, out2;
    int set, glow;
    float lo[3], hi[3];
    ViewMember m;
} MadeMember;

typedef struct Making {
    MadeMesh *mm;
    int *open;            /* by slot and quarter: the lot being filled, -1 */
    MadeMember *memb;
    int memb_n, memb_cap;
    int *found;           /* a mesh's candidate lights (omni_candidates) */
    int found_cap;
} Making;


/* Mesh k parsed in full (its uv sets, colours, bump vectors), at its instance's pose. 0 when it could not be. */
static int mesh_full(ViewRegion *r, int k, GmtMesh *mesh) {
    const ViewMesh *vm = &r->mesh[k];
    const RegionFile *f = region_file_get(&r->files, &g_view.files, vm->file);
    int fi = vf_index(r, vm);
    if (fi < 0 || !f || !f->found) return 0;
    if (vm->gmt) {
        if (!gmt_parse_full_plain(f->data, f->size, mesh)) return 0;
    } else {
        const ViewMat *gm = &r->mat[r->slot[r->vf[fi].slot0]];
        if (!hgt_mesh_full_plain(f->data, f->size, &gm->m, gm->flags, mesh)) return 0;
    }
    region_pose_apply(&r->inst.p[vm->inst], mesh);
    return 1;
}

static void mesh_full_free(const ViewMesh *vm, GmtMesh *mesh) {
    if (vm->gmt) gmt_free(mesh);
    else hgt_mesh_plain_free(mesh);
}

/* The order the meshes go into the lots: by quarter of the region, then LOD range and glow, then place (so that a
   lot's members of one range and glow follow each other, those near each other side by side). Not by set of omni
   lights: the drawing without a light on is that of a scene without them; with lights on, members side by side whose
   lights are the same are drawn as one (view_run_set). */
static int made_order(const void *a, const void *b) {
    const MadeMesh *x = a, *y = b;
    if (x->quarter != y->quarter) return x->quarter - y->quarter;
    if (x->in2 != y->in2) return x->in2 < y->in2 ? -1 : 1;
    if (x->out2 != y->out2) return x->out2 < y->out2 ? -1 : 1;
    if (x->glow != y->glow) return x->glow - y->glow;
    if (floorf(x->c[2] / 96.0f) != floorf(y->c[2] / 96.0f)) return x->c[2] < y->c[2] ? -1 : 1;
    if (floorf(x->c[0] / 96.0f) != floorf(y->c[0] / 96.0f)) return x->c[0] < y->c[0] ? -1 : 1;
    return x->k - y->k;
}

/* The lot of slot's material and a quarter that takes n more vertices: the one being filled, or a new one. */
static ViewLot *lot_for(ViewRegion *r, Making *mk, int slot, int quarter, int n) {
    int *open = &mk->open[slot * 4 + quarter];
    ViewLot *l;
    if (*open >= 0 && r->lot[*open].b.vcount + n <= 65535) return &r->lot[*open];
    if (n > 65535 || !LIST_ROOM(r->lot, r->lot_cap, r->lot_n + 1)) return 0;
    l = &r->lot[r->lot_n];
    memset(l, 0, sizeof(*l));
    l->slot = slot;
    l->b.mat = r->mat[slot].id;
    l->b.chunk = -1;
    l->b.lod = 1;
    l->b.sky_own = l->b.sky_under = -1;
    *open = r->lot_n++;
    return l;
}

/* Room in a lot for verts more vertices and idx more indices (stride: its material's layout). */
static int lot_room(Batch *b, size_t stride, int verts, int idx) {
    if (b->vcount + verts > b->vcap) {
        int cap = b->vcap ? b->vcap : 1024;
        uint8_t *grown;
        while (cap < b->vcount + verts) cap += cap / 2 + 1024;
        grown = realloc(b->data, (size_t)cap * stride);
        if (!grown) return 0;
        b->data = grown;
        b->vcap = cap;
    }
    if (b->icount + idx > b->icap) {
        int cap = b->icap ? b->icap : 2048;
        uint16_t *grown;
        while (cap < b->icount + idx) cap += cap / 2 + 2048;
        grown = realloc(b->idx, (size_t)cap * sizeof(uint16_t));
        if (!grown) return 0;
        b->idx = grown;
        b->icap = cap;
    }
    return 1;
}

/* One primitive of a made mesh appended to its material's lot, as the load's batch_append writes it; its member (the
   mesh's in that lot) made or grown. */
static int prim_append(ViewRegion *r, Making *mk, const MadeMesh *mm, int slot, const GmtPrim *p) {
    const RMat *rm = &r->mat[slot].r;
    size_t stride = (size_t)rvert_stride(rm);
    ViewLot *l = lot_for(r, mk, slot, mm->quarter, p->vcount);
    MadeMember *m;
    int i, base, lot;
    if (!l || !lot_room(&l->b, stride, p->vcount, p->icount)) return 0;
    lot = (int)(l - r->lot);
    m = mk->memb_n ? &mk->memb[mk->memb_n - 1] : 0;
    if (!m || m->lot != lot || m->m.first + m->m.count != l->b.icount || m->in2 != mm->in2 || m->out2 != mm->out2 ||
        m->set != mm->set || m->glow != mm->glow || memcmp(m->m.c, mm->c, sizeof(mm->c)) != 0) {
        if (!LIST_ROOM(mk->memb, mk->memb_cap, mk->memb_n + 1)) return 0;
        m = &mk->memb[mk->memb_n++];
        memset(m, 0, sizeof(*m));
        m->lot = lot;
        m->in2 = mm->in2;
        m->out2 = mm->out2;
        m->set = m->m.set = mm->set;
        m->glow = mm->glow;
        memcpy(m->m.c, mm->c, sizeof(m->m.c));
        m->m.first = l->b.icount;
        for (i = 0; i < 3; i++) {
            m->lo[i] = 1e30f;
            m->hi[i] = -1e30f;
        }
    }
    base = l->b.vcount;
    rvert_write(p, rm, 0, l->b.data + (size_t)base * stride);
    if (rm->motion) motion_write(rm, p, &mm->mesh, l->b.data + (size_t)base * stride);
    for (i = 0; i < p->vcount; i++) {
        const float *v = p->verts + (size_t)i * 8;
        int c;
        for (c = 0; c < 3; c++) {
            if (v[c] < m->lo[c]) m->lo[c] = v[c];
            if (v[c] > m->hi[c]) m->hi[c] = v[c];
        }
    }
    for (i = 0; i < p->icount; i++) l->b.idx[l->b.icount + i] = (uint16_t)(p->indices[i] + base);
    l->b.vcount += p->vcount;
    l->b.icount += p->icount;
    m->m.count += p->icount;
    return 1;
}

/* The set of omni lights of a mesh at its pose (spec_eclairage 2, the scene's oset_for): its index in the region's
   sets, -1 when no light can reach it (or the scene has none, or the mesh does not ask for them: GMT flag 0x4000000);
   -2 short of room. */
static int region_set(ViewRegion *r, Making *mk, const GmtMesh *mesh) {
    const float *c = mesh->sphere;
    int n, i;
    ViewSet *s;
    if (omni_count() <= 0 || !(mesh->flags & 0x4000000u)) return -1;
    n = omni_candidates(c, c[3], &mk->found, &mk->found_cap);
    if (n < 0) return -2;
    if (!n) return -1;
    if (n <= OMNI_LIST) {
        /* Six or fewer: the same candidates, the same list whatever the centre (the region's first set with them). */
        for (i = 0; i < r->set_n; i++) {
            if (r->set[i].n == n && memcmp(r->set_cand + r->set[i].cand, mk->found, (size_t)n * sizeof(int)) == 0) return i;
        }
    }
    if (!LIST_ROOM(r->set, r->set_cap, r->set_n + 1) || !LIST_ROOM(r->set_cand, r->set_cand_cap, r->set_cand_n + n)) {
        return -2;
    }
    s = &r->set[r->set_n];
    memset(s, 0, sizeof(*s));
    s->cand = r->set_cand_n;
    s->n = n;
    memcpy(s->c, c, sizeof(s->c));
    s->key = 0x20000000u | (__atomic_add_fetch(&g_view.sets, 1u, __ATOMIC_RELAXED) & 0x0FFFFFFFu);
    memcpy(r->set_cand + r->set_cand_n, mk->found, (size_t)n * sizeof(int));
    r->set_cand_n += n;
    return r->set_n++;
}

/* Every mesh parsed at its pose (MadeMesh), its quarter, range, set of omni lights and glow noted. why: 0 when all
   were. */
static const char *meshes_parse(ViewRegion *r, Making *mk) {
    float mx = (r->box[0] + r->box[2]) * 0.5f, mz = (r->box[1] + r->box[3]) * 0.5f;
    int k;
    for (k = 0; k < r->mesh_n; k++) {
        MadeMesh *mm = &mk->mm[k];
        const ViewMesh *vm = &r->mesh[k];
        mm->k = k;
        if (!mesh_full(r, k, &mm->mesh)) return "a mesh is not read";
        mm->set = region_set(r, mk, &mm->mesh);
        if (mm->set < -1) return "no room to make it";
        mm->glow = vm->glow;
        lod_centre(&mm->mesh, mm->c);
        mm->quarter = (mm->c[0] >= mx) + 2 * (mm->c[2] >= mz);
        /* Drawn when LODIn < d <= LODOut (spec_perf 3.2), the load's values (a lot of one mesh). */
        mm->in2 = vm->lod_in > 0.0f ? vm->lod_in * vm->lod_in : 0.0f;
        mm->out2 = vm->lod_out > 0.0f ? vm->lod_out * vm->lod_out : 1e30f;
    }
    return 0;
}

/* The members put in their lots' order (a counting sort: a lot's members one after the other, in the order made). */
static int members_by_lot(ViewRegion *r, Making *mk) {
    int *start = calloc((size_t)r->lot_n + 1, sizeof(int)), k;
    r->memb = malloc((size_t)(mk->memb_n ? mk->memb_n : 1) * sizeof(ViewMember));
    if (!start || !r->memb) {
        free(start);
        return 0;
    }
    for (k = 0; k < mk->memb_n; k++) start[mk->memb[k].lot + 1]++;
    for (k = 0; k < r->lot_n; k++) start[k + 1] += start[k];
    for (k = 0; k < mk->memb_n; k++) {
        const MadeMember *m = &mk->memb[k];
        ViewMember *out = &r->memb[start[m->lot]++];
        int c;
        *out = m->m;
        for (c = 0; c < 3; c++) {
            out->box.c[c] = (m->lo[c] + m->hi[c]) * 0.5f;
            out->box.e[c] = (m->hi[c] - m->lo[c]) * 0.5f;
        }
    }
    r->memb_n = mk->memb_n;
    free(start);
    return 1;
}

/* A box's corners grown by another's. */
static void box_grow(float lo[3], float hi[3], const float c[3], const float e[3]) {
    int k;
    for (k = 0; k < 3; k++) {
        if (c[k] - e[k] < lo[k]) lo[k] = c[k] - e[k];
        if (c[k] + e[k] > hi[k]) hi[k] = c[k] + e[k];
    }
}

static void box_set(Piece *p, const float lo[3], const float hi[3]) {
    int k;
    for (k = 0; k < 3; k++) {
        p->c[k] = (lo[k] + hi[k]) * 0.5f;
        p->e[k] = (hi[k] - lo[k]) * 0.5f;
    }
}

/* A group's corners while it is made: its members' boxes and their LOD centres. */
typedef struct GroupBox {
    float lo[3], hi[3], clo[3], chi[3];
} GroupBox;

static void group_box_start(GroupBox *gb) {
    int k;
    for (k = 0; k < 3; k++) {
        gb->lo[k] = gb->clo[k] = 1e30f;
        gb->hi[k] = gb->chi[k] = -1e30f;
    }
}

/* A group's boxes set from its corners. */
static void group_box_end(ViewGroup *g, const GroupBox *gb) {
    int k;
    box_set(&g->box, gb->lo, gb->hi);
    for (k = 0; k < 3; k++) {
        g->lod_c[k] = (gb->clo[k] + gb->chi[k]) * 0.5f;
        g->lod_e[k] = (gb->chi[k] - gb->clo[k]) * 0.5f;
    }
}

/* A member's LOD range, set of omni lights and glow: what its group shares. */
typedef struct MemberKey {
    float in2, out2;
    int set, glow;
} MemberKey;

/* A lot's groups (its members [from, to) of one LOD range and glow one after the other; keys[]: each member's; the
   group's set the members' one, or -2) and the boxes of each, of the lot and of the region (rb: the region's
   corners). */
static void lot_groups(ViewRegion *r, ViewLot *l, int from, int to, const MemberKey *keys, GroupBox *rb) {
    static const float zero[3] = {0.0f, 0.0f, 0.0f};
    GroupBox lb, gb;
    ViewGroup *g = 0;
    int p;
    group_box_start(&lb);
    l->group = r->group_n;
    for (p = from; p < to; p++) {
        const ViewMember *m = &r->memb[p];
        const MemberKey *key = &keys[p];
        if (!g || g->in2 != key->in2 || g->out2 != key->out2 || g->glow != key->glow) {
            if (g) group_box_end(g, &gb);
            g = &r->group[r->group_n++];
            memset(g, 0, sizeof(*g));
            g->in2 = key->in2;
            g->out2 = key->out2;
            g->set = key->set;
            g->glow = key->glow;
            g->mem = p;
            g->first = m->first;
            group_box_start(&gb);
        }
        if (g->set != key->set) g->set = -2;
        box_grow(gb.lo, gb.hi, m->box.c, m->box.e);
        box_grow(gb.clo, gb.chi, m->c, zero);
        box_grow(lb.lo, lb.hi, m->box.c, m->box.e);
        box_grow(lb.clo, lb.chi, m->c, zero);
        g->mem_n++;
        g->count += m->count;
        if (g->out2 > r->out2) r->out2 = g->out2;
    }
    if (g) group_box_end(g, &gb);
    l->group_n = r->group_n - l->group;
    for (p = 0; p < 3; p++) {
        l->b.lo[p] = lb.lo[p];
        l->b.hi[p] = lb.hi[p];
        l->b.c[p] = (lb.lo[p] + lb.hi[p]) * 0.5f;
        l->b.e[p] = (lb.hi[p] - lb.lo[p]) * 0.5f;
        l->b.lod_c[p] = (lb.clo[p] + lb.chi[p]) * 0.5f;
        l->b.lod_e[p] = (lb.chi[p] - lb.clo[p]) * 0.5f;
    }
    box_grow(rb->lo, rb->hi, l->b.c, l->b.e);
}

/* The members' keys in the lots' order, the groups made, the boxes set. */
static int region_groups(ViewRegion *r, Making *mk) {
    MemberKey *keys = malloc((size_t)(mk->memb_n ? mk->memb_n : 1) * sizeof(MemberKey));
    int *start = calloc((size_t)r->lot_n + 1, sizeof(int)), k;
    GroupBox rb;
    r->group = malloc((size_t)(mk->memb_n ? mk->memb_n : 1) * sizeof(ViewGroup));
    if (!keys || !start || !r->group) {
        free(keys);
        free(start);
        return 0;
    }
    /* start[k]: lot k's first member, then (once each member's key is put in its place) the one past its last */
    for (k = 0; k < mk->memb_n; k++) start[mk->memb[k].lot + 1]++;
    for (k = 0; k < r->lot_n; k++) start[k + 1] += start[k];
    for (k = 0; k < mk->memb_n; k++) {
        MemberKey *key = &keys[start[mk->memb[k].lot]++];
        key->in2 = mk->memb[k].in2;
        key->out2 = mk->memb[k].out2;
        key->set = mk->memb[k].set;
        key->glow = mk->memb[k].glow;
    }
    group_box_start(&rb);
    r->out2 = 0.0f;
    for (k = 0; k < r->lot_n; k++) lot_groups(r, &r->lot[k], k ? start[k - 1] : 0, start[k], keys, &rb);
    box_set(&r->bound, rb.lo, rb.hi);
    free(keys);
    free(start);
    return 1;
}

/* The region's lots: its meshes parsed and posed, in made_order, their primitives appended to their materials'
   lots, then the members, groups and boxes. why: 0 when made. */
static const char *region_lots(ViewRegion *r) {
    Making mk = {0};
    const char *why = 0;
    int k, i;
    mk.mm = calloc((size_t)(r->mesh_n ? r->mesh_n : 1), sizeof(MadeMesh));
    mk.open = malloc((size_t)(r->mat_n ? r->mat_n : 1) * 4 * sizeof(int));
    if (!mk.mm || !mk.open) why = "no room to make it";
    for (k = 0; mk.open && k < r->mat_n * 4; k++) mk.open[k] = -1;
    if (!why) why = meshes_parse(r, &mk);
    if (!why) qsort(mk.mm, (size_t)r->mesh_n, sizeof(MadeMesh), made_order);
    for (k = 0; !why && k < r->mesh_n; k++) {
        const MadeMesh *mm = &mk.mm[k];
        const ViewFile *vf = &r->vf[vf_index(r, &r->mesh[mm->k])];
        for (i = 0; i < mm->mesh.prim_count && !why; i++) {
            const GmtPrim *p = &mm->mesh.prims[i];
            int slot = p->material >= 0 && p->material < vf->slot_n ? r->slot[vf->slot0 + p->material] : -1;
            if (slot < 0 || r->mat[slot].id < 0 || p->nodraw || !p->vcount || p->icount < 3) continue;
            if (!prim_append(r, &mk, mm, slot, p)) why = "no room to make it";
        }
    }
    for (k = 0; mk.mm && k < r->mesh_n; k++) {
        if (mk.mm[k].mesh.prims || mk.mm[k].mesh.materials) mesh_full_free(&r->mesh[mk.mm[k].k], &mk.mm[k].mesh);
    }
    if (!why && (!members_by_lot(r, &mk) || !region_groups(r, &mk))) why = "no room to make it";
    __atomic_fetch_add(&g_view.meshes, (unsigned)r->mesh_n, __ATOMIC_RELAXED);
    free(mk.mm);
    free(mk.open);
    free(mk.memb);
    free(mk.found);
    return why;
}

/* What the region keeps from its read once its lots are made, or once it is freed. */
static void region_read_free(ViewRegion *r) {
    region_file_set_free(&r->files);
    region_file_set_free(&r->maps);
    free(r->mesh);
    free(r->inst.p);
    free(r->vf);
    free(r->slot);
    r->mesh = 0;
    r->inst.p = 0;
    r->vf = 0;
    r->slot = 0;
    r->mesh_n = r->mesh_cap = r->inst.n = r->inst.cap = r->vf_n = r->vf_cap = r->slot_n = r->slot_cap = 0;
}

/* A lot's buffers, its animation and its vertices given back. */
static void lot_free(Batch *b) {
    if (b->vbo) gfx_buf_free(&b->vbo);
    if (b->ibo) gfx_buf_free(&b->ibo);
    if (b->anim) banim_free(b->anim);
    b->anim = 0;
    free(b->data);
    free(b->idx);
    b->data = 0;
    b->idx = 0;
}

static void region_lots_free(ViewRegion *r) {
    int k;
    for (k = 0; k < r->lot_n; k++) lot_free(&r->lot[k].b);
    for (k = 0; k < r->mat_n; k++) free(r->mat[k].img);
    free(r->lot);
    free(r->group);
    free(r->memb);
    free(r->mat);
    free(r->set);
    free(r->set_cand);
    r->lot = 0;
    r->group = 0;
    r->memb = 0;
    r->mat = 0;
    r->set = 0;
    r->set_cand = 0;
    r->set_n = r->set_cap = r->set_cand_n = r->set_cand_cap = 0;
    r->lot_n = r->lot_cap = r->lots_up = r->group_n = r->memb_n = r->mat_n = r->mat_cap = r->mats_done = 0;
    r->gpu_bytes = 0;
}

/* The builder's turn on a region: its read (VR_READING to VR_READ), or its lots (VR_MAKING to VR_MADE). A region it
   cannot do is refused and given back (the main thread frees it). */
static void region_work(ViewRegion *r) {
    uint64_t t0 = thread_now_us(), us;
    int s = __atomic_load_n(&r->state, __ATOMIC_ACQUIRE);
    const char *why = s == VR_READING ? view_region_read(r) : region_lots(r);
    if (why) region_refuse_note(&r->why, &r->refused, &g_view.refused, why);
    us = thread_now_us() - t0;
    if (us > __atomic_load_n(&g_view.longest_us, __ATOMIC_RELAXED)) {
        __atomic_store_n(&g_view.longest_us, us, __ATOMIC_RELAXED);
    }
    if (s == VR_READING) {
        __atomic_fetch_add(&g_view.read_us, us, __ATOMIC_RELAXED);
        __atomic_fetch_add(&g_view.read, 1u, __ATOMIC_RELAXED);
        __atomic_store_n(&r->state, VR_READ, __ATOMIC_RELEASE);
    } else {
        __atomic_fetch_add(&g_view.make_us, us, __ATOMIC_RELAXED);
        __atomic_fetch_add(&g_view.made, 1u, __ATOMIC_RELAXED);
        __atomic_store_n(&r->state, VR_MADE, __ATOMIC_RELEASE);
    }
}

static void view_turn(int i) {
    region_work(&g_view.r[i]);
}

/* A region given to the builder in state s (VR_READING or VR_MAKING). */
static void view_ask(int i, int s) {
    ViewRegion *r = &g_view.r[i];
    if (!r->active && LIST_ROOM(g_view.active, g_view.active_cap, g_view.active_n + 1)) {
        g_view.active[g_view.active_n++] = i;
        r->active = 1;
    }
    region_queue_put(&g_view.q, i, 0, &r->state, s);
}

/* ---- The main thread, between frames ---- */

/* The regions a drawn region's Hides names hidden (d +1) or shown again (d -1). */
static void hides_apply(const ViewRegion *r, int d) {
    int k;
    for (k = 0; k < r->hide_n; k++) {
        if (r->hide_load[k]) load_region_hide(r->hide_load[k], d);
        if (r->hide_seen[k]) g_view.r[r->hide_seen[k] - 1].hidden += d;
    }
    g_view.drawn_dirty = 1;
}

/* A shown region drawn or not, as the camera is within its reach or not; its Hides with it. */
static void drawn_set(ViewRegion *r, int on) {
    if (r->drawn == on) return;
    r->drawn = on;
    hides_apply(r, on ? 1 : -1);
}

static int near_place(const ViewRegion *r, const float at[3], float extra) {
    float lim = r->reach + extra;
    return region_box_d2(r->box, at[0], at[2]) <= lim * lim;
}

/* Within its reach and extra more of the camera (drawn within its reach of the camera alone). */
static int within_reach(const ViewRegion *r, float extra) {
    return near_place(r, g_view.eye, extra);
}

/* Within its reach and extra more of the camera or of a place track_view_warm gave: read and kept. */
static int wanted_near(const ViewRegion *r, float extra) {
    int k;
    if (within_reach(r, extra)) return 1;
    for (k = 0; k < g_view.warm_n; k++) {
        if (near_place(r, g_view.warm[k], extra)) return 1;
    }
    return 0;
}

/* How far a region is beyond its reach of the nearest of the n places (below 0: within it). */
static float reach_gap(const ViewRegion *r, const float (*at)[3], int n) {
    float best = 1e30f;
    int p;
    for (p = 0; p < n; p++) {
        float g = sqrtf(region_box_d2(r->box, at[p][0], at[p][2])) - r->reach;
        if (g < best) best = g;
    }
    return best;
}

/* A piece of the main thread's work done: the longest of its kind kept, from its start t0. */
static void piece_time(uint64_t *longest, uint64_t t0) {
    uint64_t us = thread_now_us() - t0;
    if (us > *longest) *longest = us;
    g_view.frame_pieces++;
}

/* The main thread's part of a region no longer wanted, within the frame's budget (until): undrawn and out of the
   counts first (VR_FREEING), then its lots given back from the last a piece at a time (each lot's buffers and their
   copies: some 50 µs a lot), then what it read and its lists, back to VR_NONE; 1 while lots are left. */
static int region_free_step(int i, uint64_t until) {
    ViewRegion *r = &g_view.r[i];
    if (r->state == VR_SHOWN) {
        drawn_set(r, 0);
        g_view.gpu_bytes -= (uint64_t)r->gpu_bytes;
        g_view.freed++;
        g_view.drawn_dirty = 1;
    }
    r->state = VR_FREEING;
    while (r->lot_n > 0 && thread_now_us() < until) {
        uint64_t t0 = thread_now_us();
        lot_free(&r->lot[--r->lot_n].b);
        piece_time(&g_view.free_us, t0);
    }
    if (r->lot_n) return 1;
    region_read_free(r);
    region_lots_free(r);
    r->unwanted = 0;
    r->state = VR_NONE;
    return 0;
}

/* The regions within their reach and extra more of the place at not asked yet, added to want (each once). */
static void want_around(const float at[3], float extra, int **want, int *want_n, int *want_cap) {
    int span[4], cx, cz, k;
    if (!region_cells_span(&g_view.cells, at[0], at[2], g_view.reach_max + extra, span)) return;
    for (cz = span[1]; cz <= span[3]; cz++) {
        for (cx = span[0]; cx <= span[2]; cx++) {
            int cell = cz * g_view.cells.w + cx;
            for (k = g_view.cells.start[cell]; k < g_view.cells.start[cell + 1]; k++) {
                int i = g_view.cells.items[k], j;
                const ViewRegion *r = &g_view.r[i];
                if (r->state != VR_NONE || r->refused || !near_place(r, at, extra)) continue;
                for (j = 0; j < *want_n && (*want)[j] != i; j++) {}
                if (j == *want_n && LIST_ROOM(*want, *want_cap, *want_n + 1)) (*want)[(*want_n)++] = i;
            }
        }
    }
}

/* The regions not asked yet within their reach and extra more of one of the n places, nearest to their reach
   first. */
static void ask_around(const float (*at)[3], int n, float extra) {
    int k, p, *want = 0, want_n = 0, want_cap = 0;
    float *key;
    for (p = 0; p < n; p++) want_around(at[p], extra, &want, &want_n, &want_cap);
    key = malloc((size_t)(want_n ? want_n : 1) * sizeof(float));
    for (k = 0; key && k < want_n; k++) key[k] = reach_gap(&g_view.r[want[k]], at, n);
    /* nearest first (an insertion sort: a few regions at a time) */
    for (k = 1; key && k < want_n; k++) {
        int w = want[k], j = k;
        float kk = key[k];
        for (; j > 0 && key[j - 1] > kk; j--) {
            key[j] = key[j - 1];
            want[j] = want[j - 1];
        }
        key[j] = kk;
        want[j] = w;
    }
    for (k = 0; key && k < want_n; k++) view_ask(want[k], VR_READING);
    free(key);
    free(want);
}

/* The camera or a place of track_view_warm moved: regions near them asked; the shown ones drawn or not by the
   camera's reach; those farther than their reach and twice ahead of all of them no longer wanted (freed by the
   frames' work, region_step; with the builder: when it gives them back). */
static void plan(void) {
    float at[1 + VIEW_WARM][3];
    int k, i, n = 1;
    memcpy(at[0], g_view.eye, sizeof(at[0]));
    for (k = 0; k < g_view.warm_n; k++) memcpy(at[n++], g_view.warm[k], sizeof(at[0]));
    ask_around((const float (*)[3])at, n, g_view.ahead);
    for (k = 0; k < g_view.active_n; k++) {
        ViewRegion *r = &g_view.r[g_view.active[k]];
        int s = __atomic_load_n(&r->state, __ATOMIC_ACQUIRE);
        r->unwanted = !wanted_near(r, 2.0f * g_view.ahead);
        if (s == VR_SHOWN) drawn_set(r, within_reach(r, 0.0f));
    }
    for (k = i = 0; k < g_view.active_n; k++) {
        ViewRegion *r = &g_view.r[g_view.active[k]];
        if (r->state == VR_NONE) r->active = 0;
        else g_view.active[i++] = g_view.active[k];
    }
    g_view.active_n = i;
    memcpy(g_view.planned, g_view.eye, sizeof(g_view.planned));
    memcpy(g_view.warm_planned, g_view.warm, sizeof(g_view.warm_planned));
    g_view.warm_planned_n = g_view.warm_n;
    g_view.have_plan = 1;
}

static int moved(const float a[3], const float b[3]) {
    float dx = a[0] - b[0], dz = a[2] - b[2];
    return dx * dx + dz * dz > VIEW_PLAN_MOVE * VIEW_PLAN_MOVE;
}

/* The regions to look at again: never looked at, or the camera or a place of track_view_warm moved. */
static int plan_due(void) {
    int k;
    if (!g_view.have_plan || moved(g_view.eye, g_view.planned) || g_view.warm_n != g_view.warm_planned_n) return 1;
    for (k = 0; k < g_view.warm_n; k++) {
        if (moved(g_view.warm[k], g_view.warm_planned[k])) return 1;
    }
    return 0;
}

/* One material of a read region made a scene material (the maps' files the builder read given to the scene), with an
   animated one's images. */
static void material_make(ViewRegion *r) {
    ViewMat *vm = &r->mat[r->mats_done++];
    pull_given(r->maps.f, r->maps.n);
    vm->id = mat_for(&vm->m, vm->push);
    if (vm->id >= 0 && anim_material(&vm->m, 0)) vm->img = banim_images(&vm->m, &vm->img_n);
    pull_given(0, 0);
    if (vm->id >= 0) vm->r = g_mats[vm->id].r;
}

/* One lot of a made region given to the graphics card; its vertices go back to the heap. */
static size_t lot_vertex_bytes(const Batch *b) {
    return (size_t)b->vcount * (size_t)rvert_stride(&g_mats[b->mat].r);
}

static void lot_upload(ViewRegion *r) {
    ViewLot *l = &r->lot[r->lots_up++];
    Batch *b = &l->b;
    size_t vbytes = lot_vertex_bytes(b), ibytes = (size_t)b->icount * sizeof(uint16_t);
    uint64_t t0 = thread_now_us();
    l->cls = order_class(b);
    b->vbo = gfx_buf_new();
    b->ibo = gfx_buf_new();
    /* No copy kept by the graphics: after a lost device the region is read again from its files
       (view_regions_device_lost). */
    gfx_buf_drop_copy(b->vbo);
    gfx_buf_drop_copy(b->ibo);
    if (!b->vbo || !b->ibo || !gfx_buf_data(b->vbo, GFX_VERTICES, vbytes, b->data, 0, "a seen region's lot") ||
        !gfx_buf_data(b->ibo, GFX_INDICES, ibytes, b->idx, 0, "a seen region's lot")) {
        if (b->vbo) gfx_buf_free(&b->vbo);
        if (b->ibo) gfx_buf_free(&b->ibo);
    } else {
        r->gpu_bytes += vbytes + ibytes;
        /* An animated map plays from its first image, as a primitive the game loads (spec_circuits 11.0). */
        if (r->mat[l->slot].img) banim_take(b, &r->mat[l->slot].m, r->mat[l->slot].img, r->mat[l->slot].img_n, 0);
    }
    free(b->data);
    free(b->idx);
    b->data = 0;
    b->idx = 0;
    b->vcap = b->icap = 0;
    g_view.uploads++;
    g_view.up_bytes += vbytes + ibytes;
    g_view.up_us += thread_now_us() - t0;
}

/* The next lot's upload started within the frame's budget (until): the frame's first piece always; another only when
   the time the uploads so far took for as many bytes fits what is left. */
static int lot_fits(const ViewRegion *r, uint64_t until) {
    const Batch *b = &r->lot[r->lots_up].b;
    uint64_t now = thread_now_us();
    double bytes = (double)(lot_vertex_bytes(b) + (size_t)b->icount * sizeof(uint16_t));
    if (now >= until) return 0;
    if (!g_view.frame_pieces || !g_view.up_bytes) return 1;
    return (double)now + bytes * (double)g_view.up_us / (double)g_view.up_bytes <= (double)until;
}

/* The main thread's part of one region within the frame's budget (until): a region no longer wanted freed, a read
   one's materials made, a made one's lots uploaded; 1 while it has work left. */
static int region_step(int i, uint64_t until) {
    ViewRegion *r = &g_view.r[i];
    int s = __atomic_load_n(&r->state, __ATOMIC_ACQUIRE);
    if (s == VR_FREEING || ((s == VR_READ || s == VR_MADE || s == VR_SHOWN) && (r->refused || r->unwanted))) {
        return region_free_step(i, until);
    }
    if (s == VR_READ) {
        uint64_t t0;
        while (r->mats_done < r->mat_n && (t0 = thread_now_us()) < until) {
            material_make(r);
            piece_time(&g_view.mat_us, t0);
        }
        if (r->mats_done < r->mat_n) return 1;
        view_ask(i, VR_MAKING);
        return 0;
    }
    if (s != VR_MADE) return 0;
    region_read_free(r);
    while (r->lots_up < r->lot_n && lot_fits(r, until)) {
        uint64_t t0 = thread_now_us();
        lot_upload(r);
        piece_time(&g_view.lot_us, t0);
    }
    if (r->lots_up < r->lot_n) return 1;
    if (!r->serial) r->serial = ++g_view.serial;
    r->state = VR_SHOWN;
    g_view.gpu_bytes += (uint64_t)r->gpu_bytes;
    g_view.shown++;
    drawn_set(r, within_reach(r, 0.0f));
    return 0;
}

/* The drawn regions not hidden, the views' list (made again when one is drawn, hidden or freed). */
static void drawn_make(void) {
    int k;
    g_view.drawn_n = 0;
    for (k = 0; k < g_view.active_n; k++) {
        const ViewRegion *r = &g_view.r[g_view.active[k]];
        ViewDrawn *d;
        if (!r->drawn || r->hidden > 0 || !r->lot_n) continue;
        if (!LIST_ROOM(g_view.drawn, g_view.drawn_cap, g_view.drawn_n + 1)) break;
        d = &g_view.drawn[g_view.drawn_n++];
        d->lot = r->lot;
        d->lot_n = r->lot_n;
        d->group = r->group;
        d->memb = r->memb;
        d->set = r->set;
        d->set_cand = r->set_cand;
        d->box = r->bound;
        d->out2 = r->out2;
        d->serial = r->serial;
    }
    g_view.drawn_dirty = 0;
}

static void view_log(const char *when) {
    char line[480];
    snprintf(line, sizeof(line),
             "track regions seen while driving%s: %u read (%.1f ms), %u made (%u meshes; %.1f ms; the longest turn "
             "%.1f ms), %u shown, %u freed, %u refused; the main thread %.1f ms (the longest frame's %.2f ms; the "
             "longest plan %.2f ms, material %.2f ms, lot %.2f ms, freeing %.2f ms), %u lots uploaded, %llu KiB on the "
             "card, %d drawn",
             when, __atomic_load_n(&g_view.read, __ATOMIC_RELAXED),
             (double)__atomic_load_n(&g_view.read_us, __ATOMIC_RELAXED) / 1000.0,
             __atomic_load_n(&g_view.made, __ATOMIC_RELAXED), __atomic_load_n(&g_view.meshes, __ATOMIC_RELAXED),
             (double)__atomic_load_n(&g_view.make_us, __ATOMIC_RELAXED) / 1000.0,
             (double)__atomic_load_n(&g_view.longest_us, __ATOMIC_RELAXED) / 1000.0, g_view.shown, g_view.freed,
             __atomic_load_n(&g_view.refused, __ATOMIC_RELAXED), (double)g_view.main_us / 1000.0,
             (double)g_view.longest_main_us / 1000.0, (double)g_view.plan_us / 1000.0,
             (double)g_view.mat_us / 1000.0, (double)g_view.lot_us / 1000.0, (double)g_view.free_us / 1000.0,
             g_view.uploads, (unsigned long long)(g_view.gpu_bytes / 1024u),
             g_view.drawn_n);
    glview_log(line);
    g_view.logged_shown = g_view.shown;
    g_view.logged_freed = g_view.freed;
}

/* The regions within their reach of one of the n places made ready now (shown), the builder waited for and the main
   thread's work done without a budget: at the load around the grid's slots and the garages, before the first frame
   around the camera, so that nothing appears in the picture at the session's start. A line in the log (when: where);
   the frames' figures (their longest pieces, the uploads' rate) left as they were. */
static void ready_around(const float (*at)[3], int n, const char *when) {
    uint64_t t0 = thread_now_us();
    uint64_t kept[5] = {g_view.mat_us, g_view.lot_us, g_view.free_us, g_view.up_us, g_view.up_bytes};
    unsigned ready = 0;
    int busy = 1, k, p;
    char line[200];
    ask_around(at, n, 0.0f);
    while (busy) {
        busy = 0;
        for (k = 0; k < g_view.active_n; k++) {
            int i = g_view.active[k], s, near = 0;
            ViewRegion *r = &g_view.r[i];
            for (p = 0; p < n && !near; p++) near = near_place(r, at[p], 0.0f);
            s = __atomic_load_n(&r->state, __ATOMIC_ACQUIRE);
            if (!near || __atomic_load_n(&r->refused, __ATOMIC_ACQUIRE) || s == VR_SHOWN || s == VR_NONE) continue;
            busy = 1;
            if ((s == VR_READ || s == VR_MADE) && !region_step(i, UINT64_MAX) && r->state == VR_SHOWN) ready++;
        }
        if (busy) thread_sleep_us(VIEW_WAIT_US);
    }
    if (g_view.drawn_dirty) drawn_make();
    g_view.mat_us = kept[0];
    g_view.lot_us = kept[1];
    g_view.free_us = kept[2];
    g_view.up_us = kept[3];
    g_view.up_bytes = kept[4];
    snprintf(line, sizeof(line), "track regions seen while driving: %u made ready %s (%.1f ms)", ready, when,
             (double)(thread_now_us() - t0) / 1000.0);
    glview_log(line);
}

/* The first region refused and why, said once. */
static void view_refused_log(void) {
    static int said;
    char line[300];
    int i;
    if (said || !__atomic_load_n(&g_view.refused, __ATOMIC_RELAXED)) return;
    for (i = 0; i < g_view.n; i++) {
        if (!__atomic_load_n(&g_view.r[i].refused, __ATOMIC_ACQUIRE)) continue;
        snprintf(line, sizeof(line), "track regions seen while driving: %s refused (%s)", g_view.r[i].file,
                 g_view.r[i].why ? g_view.r[i].why : "?");
        glview_log(line);
        said = 1;
        return;
    }
}

void track_view_frame(void) {
    uint64_t t0, until, now, spent;
    int k;
    track_device_check();
    if (!g_view.started || !g_view.have_eye) return;
    t0 = thread_now_us();
    until = t0 + VIEW_FRAME_US;
    g_view.frame_pieces = 0;
    if (!g_view.have_plan) {
        /* The session's first frame: the regions within reach of the camera made ready before it is drawn. */
        plan();
        ready_around((const float (*)[3])&g_view.eye, 1, "before the first frame, around the camera");
        t0 = thread_now_us();
        until = t0 + VIEW_FRAME_US;
    } else if (plan_due()) {
        plan();
        piece_time(&g_view.plan_us, t0);
    }
    /* The regions waiting for the main thread, in the order they came, within the frame's budget. */
    for (k = 0; k < g_view.active_n && thread_now_us() < until; k++) region_step(g_view.active[k], until);
    if (g_view.drawn_dirty) drawn_make();
    now = thread_now_us();
    spent = now - t0;
    g_view.main_us += spent;
    if (spent > g_view.longest_main_us) g_view.longest_main_us = spent;
    view_refused_log();
    if (now < g_view.next_log) return;
    g_view.next_log = now + VIEW_LOG_US;
    if (g_view.shown != g_view.logged_shown || g_view.freed != g_view.logged_freed) view_log("");
}

int track_view_on(void) {
    return g_view.started;
}

/* After a lost graphics device, before the next frame is drawn: the regions whose lots went to the card (shown, being
   freed, or made and partly uploaded) keep no copy of their bytes; they are freed at once, to be read again from their
   files, and those within reach of the camera made ready now, as at the session's first frame (the frame drawn with
   them, and the sun's cascades too). The builder's regions (being read or made) and the read ones (no lot on the card
   yet) stay as they are. */
void view_regions_device_lost(void) {
    int k, freed = 0;
    char line[160];
    if (!g_view.started) return;
    for (k = 0; k < g_view.active_n; k++) {
        int i = g_view.active[k], s = __atomic_load_n(&g_view.r[i].state, __ATOMIC_ACQUIRE);
        if (s == VR_SHOWN || s == VR_FREEING || (s == VR_MADE && g_view.r[i].lots_up > 0)) {
            region_free_step(i, UINT64_MAX);
            freed++;
        }
    }
    if (g_view.drawn_dirty) drawn_make();
    snprintf(line, sizeof(line),
             "track regions seen while driving: %d freed after the lost device, read again from their files", freed);
    glview_log(line);
    if (!g_view.have_eye) return;
    plan();
    ready_around((const float (*)[3])&g_view.eye, 1, "after the lost device, around the camera");
}

void track_view_warm(const float (*at)[3], int n) {
    if (n > VIEW_WARM) n = VIEW_WARM;
    if (n > 0) memcpy(g_view.warm, at, (size_t)n * sizeof(g_view.warm[0]));
    g_view.warm_n = n > 0 ? n : 0;
}

/* At the load's end: the regions within their reach of the grid's slots and of the garages made ready, the session's
   first camera being near one of them. */
void view_regions_ready_load(void) {
    float (*at)[3] = 0, yaw;
    int n = 0, cap = 0, k, team, spot;
    if (!g_view.started) return;
    for (k = 0; k < track_grid_count(); k++) {
        if (LIST_ROOM(at, cap, n + 1) && track_grid(k, at[n], &yaw)) n++;
    }
    for (team = 0; team < track_pit_count(); team++) {
        for (spot = 0; spot < GARAGE_SPOTS; spot++) {
            if (LIST_ROOM(at, cap, n + 1) && track_garage(team, spot, at[n], &yaw)) n++;
        }
    }
    if (n) ready_around((const float (*)[3])at, n, "at the load, around the grid and the garages");
    free(at);
}

void track_view_eye(const float eye[3]) {
    if (g_in_mirror || g_refl_draw || g_wet_view) return;
    memcpy(g_view.eye, eye, sizeof(g_view.eye));
    g_view.have_eye = 1;
}

int view_regions_drawn(const ViewDrawn **list) {
    *list = g_view.drawn;
    return g_view.started ? g_view.drawn_n : 0;
}

/* ---- The track's load and unload ---- */

/* Each Hides name: the region of the load that bears it (noted: its lots apart) and the seen region of that file,
   either or both (a square's far region may be loaded with the track near the path and seen elsewhere). The seen
   regions found by their files' names through the cells' order: a name looked up among those whose box meets the
   hiding region's. */
static int seen_region_of(const ViewRegion *r, const char *name) {
    int span[4], cx, cz, k;
    float mx = (r->box[0] + r->box[2]) * 0.5f, mz = (r->box[1] + r->box[3]) * 0.5f;
    float half = (r->box[2] - r->box[0] + r->box[3] - r->box[1]) * 0.5f;
    if (!region_cells_span(&g_view.cells, mx, mz, half, span)) return 0;
    for (cz = span[1]; cz <= span[3]; cz++) {
        for (cx = span[0]; cx <= span[2]; cx++) {
            int cell = cz * g_view.cells.w + cx;
            for (k = g_view.cells.start[cell]; k < g_view.cells.start[cell + 1]; k++) {
                int j = g_view.cells.items[k];
                if (&g_view.r[j] != r && strcasecmp(g_view.r[j].file, name) == 0) return j + 1;
            }
        }
    }
    return 0;
}

static void hides_resolve(void) {
    int i, k;
    for (i = 0; i < g_view.n; i++) {
        ViewRegion *r = &g_view.r[i];
        for (k = 0; k < r->hide_n; k++) {
            r->hide_load[k] = load_region_of(r->hide_name[k]);
            r->hide_seen[k] = seen_region_of(r, r->hide_name[k]);
        }
    }
}

void view_regions_start(void) {
    int i;
    if (!g_view.n) return;
    for (i = 0; i < g_view.n; i++) {
        if (g_view.r[i].reach > g_view.reach_max) g_view.reach_max = g_view.r[i].reach;
    }
    if (!region_cells_make(&g_view.cells, VIEW_CELL, g_view.r[0].box, sizeof(ViewRegion), g_view.n)) return;
    hides_resolve();
    g_view.ahead = port_value(PORT_VIEW_REGIONS_AHEAD) > 0.0f ? port_value(PORT_VIEW_REGIONS_AHEAD) : 0.0f;
    g_view.scale_on = port_on(PORT_INSTANCE_SCALE);
    /* The vertices' layout is read once (rvert_stride's port choice) before the builder writes any. */
    if (g_mat_count > 0) (void)rvert_stride(&g_mats[0].r);
    if (!region_queue_start(&g_view.q, "seen regions", view_turn)) {
        glview_log("track regions seen while driving: no thread for their builder: none is drawn");
        return;
    }
    g_view.started = 1;
}

void view_regions_free(void) {
    int i;
    if (g_view.started) {
        region_queue_stop(&g_view.q);
        view_log(" (the track's end)");
    }
    for (i = 0; i < g_view.n; i++) {
        region_read_free(&g_view.r[i]);
        region_lots_free(&g_view.r[i]);
    }
    region_files_free(&g_view.files);
    region_cells_free(&g_view.cells);
    free(g_view.r);
    free(g_view.active);
    free(g_view.drawn);
    memset(&g_view, 0, sizeof(g_view));
}
