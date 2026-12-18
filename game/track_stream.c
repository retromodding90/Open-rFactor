/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* Large scenes (PORTING "Large scenes: regions, shared meshes, scaled instances and height grids (port choices)"): the
   GMT files named by several lines of a scene parsed once (~Shared Mesh Files), and the scene's regions loaded around
   the layout's path (~Stream Regions, ~Stream Margin). Everything here runs at the track's load, on the loading
   thread. */
/* What track_internal.h's declarations need, then what this file uses. */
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
#include "fsutil.h"
#include "gmt.h"
#include "hash.h"
#include "plat.h"
#include "port.h"
#include "track_internal.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Shared mesh files ---- */

/* A file of the scene and the kind of its parse (game geometry or not, a height grid or a GMT): its lines still to
   load, and its parse once made. */
typedef struct SharedMesh {
    char file[64];
    uint8_t game, height, parsed, used;
    int left;
    GmtMesh mesh;
} SharedMesh;

static SharedMesh *g_shared;
static int g_shared_cap;
static struct {
    int files, lines, copies;
} g_shared_count;

static uint32_t shared_hash(const char *file, int game, int height) {
    uint32_t h = 2166136261u;
    const unsigned char *p;
    for (p = (const unsigned char *)file; *p; p++) h = (h ^ (uint32_t)tolower(*p)) * 16777619u;
    return hash32_mix(h ^ (uint32_t)(game | height << 1));
}

/* The table's entry of a file and kind: its own, or the empty one it would take; 0 without a table. */
static SharedMesh *shared_slot(const char *file, int game, int height) {
    uint32_t mask, i;
    if (!g_shared_cap) return 0;
    mask = (uint32_t)g_shared_cap - 1;
    for (i = shared_hash(file, game, height) & mask;; i = (i + 1) & mask) {
        SharedMesh *e = &g_shared[i];
        if (!e->used || (e->game == game && e->height == height && strcasecmp(e->file, file) == 0)) return e;
    }
}

void shared_meshes_begin(const MeshReq *reqs, int count) {
    int i, cap = 16;
    shared_meshes_end();
    if (!port_on(PORT_SHARED_MESH_FILES) || count < 2) return;
    while (cap < count * 2) cap *= 2;
    g_shared = calloc((size_t)cap, sizeof(SharedMesh));
    if (!g_shared) return;
    g_shared_cap = cap;
    for (i = 0; i < count; i++) {
        int game = req_is_game(&reqs[i]);
        SharedMesh *e = reqs[i].file[0] ? shared_slot(reqs[i].file, game, reqs[i].height) : 0;
        if (!e) continue;
        if (!e->used) {
            str_copy(e->file, sizeof(e->file), reqs[i].file);
            e->game = (uint8_t)game;
            e->height = reqs[i].height;
            e->used = 1;
        }
        e->left++;
    }
}

/* The entry of a request whose file is named by two lines or more; 0 for any other. */
static SharedMesh *shared_of(const MeshReq *req) {
    SharedMesh *e = req->file[0] ? shared_slot(req->file, req_is_game(req), req->height) : 0;
    return e && e->used && (e->left > 1 || e->parsed) ? e : 0;
}

int shared_mesh_take(const MeshReq *req, GmtMesh *mesh) {
    SharedMesh *e = shared_of(req);
    if (!e || !e->parsed || !gmt_copy(mesh, &e->mesh)) return 0;
    g_shared_count.copies++;
    return 1;
}

void shared_mesh_keep(const MeshReq *req, const GmtMesh *mesh) {
    SharedMesh *e = shared_of(req);
    if (!e || e->parsed || e->left < 2) return;
    if (!gmt_copy(&e->mesh, mesh)) return;
    e->parsed = 1;
    g_shared_count.files++;
}

void shared_mesh_done(const MeshReq *req) {
    SharedMesh *e = shared_of(req);
    if (!e) return;
    g_shared_count.lines++;
    if (--e->left > 0) return;
    if (e->parsed) gmt_free(&e->mesh);
    e->parsed = 0;
}

void shared_meshes_end(void) {
    int i;
    char line[160];
    if (g_shared_count.files) {
        snprintf(line, sizeof(line), "track shared meshes: %d files parsed once for %d lines (%d copies)",
                 g_shared_count.files, g_shared_count.lines, g_shared_count.copies);
        glview_log(line);
    }
    for (i = 0; i < g_shared_cap; i++) {
        if (g_shared[i].parsed) gmt_free(&g_shared[i].mesh);
    }
    free(g_shared);
    g_shared = 0;
    g_shared_cap = 0;
    memset(&g_shared_count, 0, sizeof(g_shared_count));
}

/* ---- Regions loaded around the layout's path ---- */

/* The layout's path seen from above: the AIW's waypoints, grid, pits and garages (x, z). */
static float (*g_path)[2];
static int g_path_n, g_path_cap;
static struct {
    int declared, loaded, missing, driving, drive_left, viewing, view_left;
    float margin;
    uint8_t on, drive, view, whole;
} g_regions;

static void path_add(float x, float z) {
    if (!LIST_ROOM(g_path, g_path_cap, g_path_n + 1)) return;
    g_path[g_path_n][0] = x;
    g_path[g_path_n][1] = z;
    g_path_n++;
}

/* One line of the AIW: a waypoint's wp_pos, a grid slot's Pos, a pit's PitPos, a garage's GarPos (its index first). */
static void path_line(const char *line) {
    float v[4];
    if (starts_key(line, "wp_pos=") && floats_after(line, "wp_pos=", v, 3) == 3) path_add(v[0], v[2]);
    else if (starts_key(line, "Pos=") && floats_after(line, "Pos=", v, 3) == 3) path_add(v[0], v[2]);
    else if (starts_key(line, "PitPos=") && floats_after(line, "PitPos=", v, 3) == 3) path_add(v[0], v[2]);
    else if (starts_key(line, "GarPos=") && floats_after(line, "GarPos=", v, 4) == 4) path_add(v[1], v[3]);
}

void stream_begin(const char *gdb_path) {
    char aiw[PATH_CAP], line[512];
    uint8_t *text = 0;
    size_t size = 0, k;
    const char *cursor;
    memset(&g_regions, 0, sizeof(g_regions));
    g_path_n = 0;
    g_regions.on = (uint8_t)port_on(PORT_STREAM_REGIONS);
    g_regions.drive = (uint8_t)port_on(PORT_DRIVE_REGIONS);
    g_regions.view = (uint8_t)port_on(PORT_VIEW_REGIONS);
    g_regions.margin = port_value(PORT_STREAM_MARGIN);
    load_regions_free();
    if (!g_regions.on && !g_regions.drive && !g_regions.view) return;
    if (!sibling(gdb_path, ".aiw", aiw, sizeof(aiw)) || !read_file(aiw, &text, &size)) {
        g_regions.whole = 1;
        return;
    }
    /* NUL bytes in an AIW's header comment are read as blanks (track.c read_aiw). */
    for (k = 0; k < size; k++) {
        if (!text[k]) text[k] = ' ';
    }
    for (cursor = (const char *)text; *cursor;) {
        cursor = next_line_uncommented(cursor, line, sizeof(line));
        path_line(line);
    }
    free(text);
    g_regions.whole = g_path_n == 0;
}

/* The distance seen from above from the path to a box (0 when a point of the path is inside it). */
static float path_distance(const float box[4]) {
    float best = 1e30f;
    int i;
    for (i = 0; i < g_path_n; i++) {
        float x = g_path[i][0], z = g_path[i][1];
        float dx = x < box[0] ? box[0] - x : x > box[2] ? x - box[2] : 0.0f;
        float dz = z < box[1] ? box[1] - z : z > box[3] ? z - box[3] : 0.0f;
        float d = dx * dx + dz * dz;
        if (d < best) best = d;
    }
    return sqrtf(best);
}

int stream_region_wanted(const float box[4], float within, float beyond) {
    float lo[4] = {box[0] < box[2] ? box[0] : box[2], box[1] < box[3] ? box[1] : box[3],
                   box[0] < box[2] ? box[2] : box[0], box[1] < box[3] ? box[3] : box[1]};
    float d;
    if (!g_regions.on) return 0;
    g_regions.declared++;
    /* A layout without an AIW path: every region, as a scene without regions loads every instance. */
    d = g_regions.whole ? 0.0f : path_distance(lo);
    if (d > (within >= 0.0f ? within : g_regions.margin) || (beyond >= 0.0f && d <= beyond)) return 0;
    g_regions.loaded++;
    return 1;
}

/* Whether a region of the session (driving or seen) passes the path's rule: within its Within, beyond its Beyond (-1:
   no limit). */
static int session_region_kept(const float box[4], float within, float beyond) {
    float lo[4] = {box[0] < box[2] ? box[0] : box[2], box[1] < box[3] ? box[1] : box[3],
                   box[0] < box[2] ? box[2] : box[0], box[1] < box[3] ? box[3] : box[1]};
    float d = g_regions.whole ? 0.0f : path_distance(lo);
    return !((within >= 0.0f && d > within) || (beyond >= 0.0f && d <= beyond));
}

int stream_region_drive(const float box[4], float within, float beyond) {
    if (!g_regions.drive) return 0;
    if (!session_region_kept(box, within, beyond)) {
        g_regions.drive_left++;
        return 0;
    }
    g_regions.driving++;
    return 1;
}

int stream_region_view(const float box[4], float within, float beyond) {
    if (!g_regions.view) return 0;
    if (!session_region_kept(box, within, beyond)) {
        g_regions.view_left++;
        return 0;
    }
    g_regions.viewing++;
    return 1;
}

/* ---- The regions loaded at the load that a seen region may hide ---- */

/* Their names (a hash of lower-case names, its entries numbered in the order they were noted) and how many shown
   regions hide each. Noted at the load, read and changed by the main thread during the session. */
typedef struct LoadRegion {
    char name[64];
    int hidden;
} LoadRegion;

static struct {
    LoadRegion *r;
    int *slot;       /* the hash: 1 + a name's number, 0 empty */
    int n, cap, slot_cap;
} g_load;

static uint32_t load_name_hash(const char *name) {
    uint32_t h = 2166136261u;
    const unsigned char *p;
    for (p = (const unsigned char *)name; *p; p++) h = (h ^ (uint32_t)tolower(*p)) * 16777619u;
    return hash32_mix(h);
}

/* The hash's entry of a name: its own, or the empty one it would take. */
static int *name_slot(const char *name) {
    uint32_t mask = (uint32_t)g_load.slot_cap - 1, i;
    for (i = load_name_hash(name) & mask;; i = (i + 1) & mask) {
        int k = g_load.slot[i];
        if (!k || strcasecmp(g_load.r[k - 1].name, name) == 0) return &g_load.slot[i];
    }
}

/* The hash made again twice as large (each name's number kept). */
static int names_grow(void) {
    int cap = g_load.slot_cap ? g_load.slot_cap * 2 : 1024, *old = g_load.slot, old_cap = g_load.slot_cap, i;
    g_load.slot = calloc((size_t)cap, sizeof(int));
    if (!g_load.slot) {
        g_load.slot = old;
        return 0;
    }
    g_load.slot_cap = cap;
    for (i = 0; i < old_cap; i++) {
        if (old[i]) *name_slot(g_load.r[old[i] - 1].name) = old[i];
    }
    free(old);
    return 1;
}

void load_region_note(const char *name) {
    int *slot;
    if (!name[0] || ((g_load.n + 1) * 2 > g_load.slot_cap && !names_grow())) return;
    slot = name_slot(name);
    if (*slot) return;
    if (!LIST_ROOM(g_load.r, g_load.cap, g_load.n + 1)) return;
    str_copy(g_load.r[g_load.n].name, sizeof(g_load.r[0].name), name);
    g_load.r[g_load.n].hidden = 0;
    *slot = ++g_load.n;
}

int load_region_of(const char *name) {
    return g_load.slot_cap ? *name_slot(name) : 0;
}

void load_region_hide(int region, int d) {
    if (region > 0 && region <= g_load.n) g_load.r[region - 1].hidden += d;
}

int load_region_hidden(int region) {
    return region > 0 && region <= g_load.n && g_load.r[region - 1].hidden > 0;
}

void load_regions_free(void) {
    free(g_load.r);
    free(g_load.slot);
    memset(&g_load, 0, sizeof(g_load));
}

void stream_region_missing(const char *name) {
    char line[160];
    g_regions.missing++;
    g_regions.loaded--;
    snprintf(line, sizeof(line), "track regions: %s not found: the region is left out", name);
    glview_log(line);
}

void stream_end(void) {
    char line[200];
    /* The regions loaded while driving and those seen while driving read their files now, while the scene's window is
       open (track_drive.c, track_view.c). */
    drive_regions_prepare();
    view_regions_prepare();
    if (g_regions.declared) {
        int left = g_regions.declared - g_regions.loaded - g_regions.missing;
        snprintf(line, sizeof(line),
                 "track regions: %d declared, %d loaded, %d left out, %d not found; the path %d points%s, the margin %.0f m",
                 g_regions.declared, g_regions.loaded, left, g_regions.missing, g_path_n,
                 g_regions.whole ? " (none: every region)" : "", (double)g_regions.margin);
        glview_log(line);
    }
    if (g_regions.driving || g_regions.drive_left) {
        snprintf(line, sizeof(line), "track regions while driving: %d kept, %d left out by their distance to the path",
                 g_regions.driving, g_regions.drive_left);
        glview_log(line);
    }
    if (g_regions.viewing || g_regions.view_left) {
        snprintf(line, sizeof(line),
                 "track regions seen while driving: %d kept, %d left out by their distance to the path; %d regions "
                 "of the load they may hide",
                 g_regions.viewing, g_regions.view_left, g_load.n);
        glview_log(line);
    }
    free(g_path);
    g_path = 0;
    g_path_n = g_path_cap = 0;
}
