/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The scene's build at the load: the batches and the lots' storage, the game geometry the physics and the AI stand
   on (its grid), the shadow casters, the omni lights' sets, a mesh adopted, the small batches merged, the draw order,
   the chunks packed and uploaded. */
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
#include "shaders.h"
#include "shadows.h"
#include "simthread.h"
#include "sky.h"
#include "spin.h"
#include "pylon.h"
#include "texanim.h"
#include "track_motion.h"
#include "water.h"

#include <ctype.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <strings.h>

#include "track_internal.h"

/* ---- batches ---- */

static int cell_of(float x, float z) {
    int cx = (int)floorf(x / CELL_SIZE) + 512;
    int cz = (int)floorf(z / CELL_SIZE) + 512;
    return (cx & 1023) | ((cz & 1023) << 10);
}

static unsigned batch_hash(int cell, int mat) {
    unsigned h = (unsigned)cell * 2654435761u;
    h ^= (unsigned)mat * 40503u;
    h ^= h >> 13;
    return h;
}

/* A lot's key: its cell, its material, its set of omni lights (spec_eclairage 2; 0 none), the scene's group that
   draws it (Group=, spec_scene_reflets 6; 0 the ordinary list) and the region a seen region may hide (0 none). */
static unsigned batch_key(int cell, int mat, int oset, int scg, int region) {
    return batch_hash(cell, mat) ^ ((unsigned)oset * 2246822519u) ^ ((unsigned)scg * 3266489917u) ^
           ((unsigned)region * 668265263u);
}

static int batch_is(const Batch *b, int cell, int mat, int oset, int scg, int region) {
    return b->cell == cell && b->mat == mat && b->oset == oset && b->scg == scg && b->region == region;
}

/* Room for one more lot: the lots' table and its hash grow with the scene (the game has no bound). */
static int batch_room(void) {
    if (g_batch_count >= g_batch_cap) {
        int cap = g_batch_cap ? g_batch_cap * 2 : 6144;
        Batch *grown = realloc(g_batches, (size_t)cap * sizeof(Batch));
        if (!grown) return 0;
        g_batches = grown;
        g_batch_cap = cap;
    }
    if ((g_batch_count + 1) * 2 > g_slot_cap) {
        int cap = g_slot_cap ? g_slot_cap * 2 : 16384, i;
        int *slots = malloc((size_t)cap * sizeof(int));
        if (!slots) return 0;
        for (i = 0; i < cap; i++) slots[i] = -1;
        /* Each key's newest lot is the one its slot keeps (an older full lot of the same key is no longer found). */
        for (i = 0; i < g_batch_count; i++) {
            const Batch *x = &g_batches[i];
            unsigned h = batch_key(x->cell, x->mat, x->oset, x->scg, x->region) & (unsigned)(cap - 1);
            while (slots[h] >= 0 && !batch_is(&g_batches[slots[h]], x->cell, x->mat, x->oset, x->scg, x->region)) {
                h = (h + 1) & (unsigned)(cap - 1);
            }
            slots[h] = i;
        }
        free(g_batch_slots);
        g_batch_slots = slots;
        g_slot_cap = cap;
    }
    return 1;
}

/* The batch of a cell, a material, a set of omni lights (0 none), a group (0 the ordinary list) and a region a seen
   region may hide (0 none). */
static Batch *batch_for(int cell, int mat, int oset, int scg, int region, int need) {
    unsigned h = batch_key(cell, mat, oset, scg, region) & (unsigned)(g_slot_cap - 1);
    int probes;
    for (probes = 0; probes < g_slot_cap; probes++, h = (h + 1) & (unsigned)(g_slot_cap - 1)) {
        int index = g_batch_slots[h];
        Batch *b;
        if (index < 0) {
            break;
        }
        b = &g_batches[index];
        if (batch_is(b, cell, mat, oset, scg, region)) {
            if (b->vcount + need <= 65535) {
                return b;
            }
            if (!batch_room()) {
                return 0;
            }
            /* The hash may have been made again: find the key's slot there. */
            h = batch_key(cell, mat, oset, scg, region) & (unsigned)(g_slot_cap - 1);
            while (g_batch_slots[h] >= 0 && !batch_is(&g_batches[g_batch_slots[h]], cell, mat, oset, scg, region)) {
                h = (h + 1) & (unsigned)(g_slot_cap - 1);
            }
            g_batch_slots[h] = g_batch_count;
            goto fresh;
        }
    }
    if (!batch_room()) {
        return 0;
    }
    h = batch_key(cell, mat, oset, scg, region) & (unsigned)(g_slot_cap - 1);
    while (g_batch_slots[h] >= 0) h = (h + 1) & (unsigned)(g_slot_cap - 1);
    g_batch_slots[h] = g_batch_count;
fresh:
    {
        Batch *b = &g_batches[g_batch_count++];
        memset(b, 0, sizeof(*b));
        b->cell = cell;
        b->mat = mat;
        b->sky_own = b->sky_under = -1;
        b->oset = oset;
        b->scg = scg;
        b->region = region;
        b->lo[0] = b->lo[1] = b->lo[2] = 1e30f;
        b->hi[0] = b->hi[1] = b->hi[2] = -1e30f;
        return b;
    }
}
#define LOT_ARENAS 12
static struct {
    uint8_t *block;
    size_t size;
    void *ms;
} g_arena[LOT_ARENAS];
int g_arena_n;
static size_t g_lot_live, g_lot_peak, g_lot_heap;
/* Meshes left out of their lot because neither the block nor the heap had room (lot_realloc). */
static unsigned g_lot_refused;

/* ---- the game geometry comes first (port, newlib heap) ---- What the physics and the AI stand on: the triangles of
   the ground (HATTarget), of the collision (CollTarget) and of the triggers, the free objects, the AIW. A circuit keeps
   its collision in meshes of its own, often never drawn (Nuerburg: 17 "Collision_NN" instances under Render=False,
   beside walls drawn with CollTarget=False). Since the heap's refusals are handled without an abort, a refused file ("a
   file of an archive (not loaded)") or refused arrays ("the arrays of a mesh (a primitive is left out)") left such a
   mesh out silently: walls drawn, and driven through. The same when a grid's tables found no room (grid_build left the
   whole grid without cells). Now: the files and triangles of a game mesh are asked with mem_must (common.h), below the
   heap's floor; when the heap still refuses, the lots of drawn vertices go back to it one by one, the largest first
   (lots_give_up: those lots are not drawn); the drawing of a mesh may be refused, its triangles are added first and
   whatever the lot answers. Each load counts the triangles of the game meshes' files against those given to the grids
   and the objects ("collision check:" in the log), and a load whose count is short fails with a message instead of
   starting a session with walls one drives through. */
CollisionCheck g_cc;

void cc_name(const char *file, const char *why) {
    size_t n = strlen(g_cc.names);
    if (n + 8 < sizeof(g_cc.names)) snprintf(g_cc.names + n, sizeof(g_cc.names) - n, "%s%s (%s)", n ? ", " : "", file, why);
}

static int lot_arena_of(const void *p) {
    int i;
    for (i = 0; i < g_arena_n; i++) {
        if (p && (const uint8_t *)p >= g_arena[i].block && (const uint8_t *)p < g_arena[i].block + g_arena[i].size) return i;
    }
    return -1;
}

int lot_arena_add(size_t size) {
    uint8_t *block;
    if (g_arena_n >= LOT_ARENAS) return 0;
    block = malloc(size);
    if (!block) return 0;
    g_arena[g_arena_n].block = block;
    g_arena[g_arena_n].size = size;
    g_arena[g_arena_n].ms = plat_mspace_create(block, (size_t)size);
    if (!g_arena[g_arena_n].ms) {
        free(block);
        return 0;
    }
    g_arena_n++;
    return 1;
}

void lot_free_sized(void *p, size_t bytes) {
    int a = lot_arena_of(p);
    if (!p) return;
    g_lot_live -= bytes < g_lot_live ? bytes : g_lot_live;
    if (a >= 0) plat_mspace_free(g_arena[a].ms, p);
    else free(p);
}

/* realloc for a lot's vertices or indices: the old block held old_bytes, of which `used` are kept. */
static void *lot_realloc(void *old, size_t old_bytes, size_t used, size_t bytes) {
    int a = lot_arena_of(old), i;
    void *p = 0;
    if (a >= 0) p = plat_mspace_realloc(g_arena[a].ms, old, (size_t)bytes);
    if (p) {
        g_lot_live += bytes - (old_bytes < bytes ? old_bytes : bytes);
        if (g_lot_live > g_lot_peak) g_lot_peak = g_lot_live;
        return p;
    }
    for (i = 0; i < g_arena_n && !p; i++) p = plat_mspace_malloc(g_arena[i].ms, (size_t)bytes);
    if (!p && a < 0) {
        /* The heap (the lots have no block of their own: main.c's large-block space holds them, and is whole again once
           they are sent). Grown in place when it can be; when the heap has no room (its floor kept, common.c), 0: the
           mesh that asked is left out of its lot (not drawn), instead of the program stopping. */
        if (!mem_room(bytes > old_bytes ? bytes - old_bytes : 0)) {
            mem_fail("a track lot (a mesh is left out)", bytes);
            return 0;
        }
        p = old ? realloc(old, bytes) : mem_large(bytes);
        if (!p) {
            mem_fail("a track lot (a mesh is left out)", bytes);
            return 0;
        }
        g_lot_live += bytes - (old_bytes < bytes ? old_bytes : bytes);
        if (g_lot_live > g_lot_peak) g_lot_peak = g_lot_live;
        return p;
    }
    if (!p) {
        p = mem_try(bytes, "a track lot (a mesh is left out)");
        if (!p) return 0;
        g_lot_heap += bytes;
    }
    g_lot_live += bytes;
    if (g_lot_live > g_lot_peak) g_lot_peak = g_lot_live;
    if (old) {
        memcpy(p, old, used < bytes ? used : bytes);
        lot_free_sized(old, old_bytes);
    }
    return p;
}

static unsigned g_scr_blocks;

void lot_arenas_free(int keep_first) {
    int i;
    /* A car model may still hold arrays in the first block (a piece whose buffers found no room keeps its mesh): the
       block then stays until they are freed, whatever the caller asked. */
    if (g_arena_n && g_scr_blocks) keep_first = 1;
    if (g_lot_peak) {
        /* Port tool (log.txt): the blocks the lots took and the most they held. */
        char line[240];
        size_t n = 0, total = 0;
        PlatHeap mi;
        plat_heap_info(&mi);
        for (i = 0; i < g_arena_n; i++) total += g_arena[i].size;
        n = (size_t)snprintf(line, sizeof(line), "track lots: %u KiB held at most in %d blocks of", (unsigned)(g_lot_peak / 1024u), g_arena_n);
        for (i = 0; i < g_arena_n && n < sizeof(line); i++) n += (size_t)snprintf(line + n, sizeof(line) - n, " %u", (unsigned)(g_arena[i].size / 1024u));
        if (!g_arena_n)
            snprintf(line, sizeof(line), "track lots: %u KiB held at most, as large blocks of the heap (given back now the lots are sent)",
                     (unsigned)(g_lot_peak / 1024u));
        else if (n < sizeof(line))
            snprintf(line + n, sizeof(line) - n, " KiB (%u KiB in all; %u KiB taken from the heap itself); heap top %u KiB", (unsigned)(total / 1024u),
                     (unsigned)(g_lot_heap / 1024u), (unsigned)(mi.top / 1024));
        glview_log(line);
    }
    /* keep_first (no caller asks for it any more): the first block stays as a scratch block for track_scratch_alloc.
       Otherwise every block goes back to the heap, one hole the later files and decodes fit in. */
    for (i = keep_first && g_arena_n ? 1 : 0; i < g_arena_n; i++) {
        plat_mspace_destroy(g_arena[i].ms);
        free(g_arena[i].block);
    }
    g_arena_n = keep_first && g_arena_n ? 1 : 0;
    g_lot_live = g_lot_peak = g_lot_heap = 0;
}

/* Port tool (log.txt, track_scratch_note): the blocks it holds now, those it gave since the last note with the
   largest, and the requests it had no room for (count, the largest). */
static size_t g_scr_max, g_scr_miss_max;
static unsigned g_scr_given, g_scr_miss;

void *track_scratch_alloc(size_t bytes) {
    void *p;
    /* Only a big block: the small ones find room in the heap's holes. Without a block (the usual case now) 0: the
       caller takes the heap. */
    if (!g_arena_n || bytes < (256u << 10)) return 0;
    p = plat_mspace_malloc(g_arena[0].ms, (size_t)bytes);
    if (p) {
        g_scr_blocks++;
        g_scr_given++;
        if (bytes > g_scr_max) g_scr_max = bytes;
    } else {
        g_scr_miss++;
        if (bytes > g_scr_miss_max) g_scr_miss_max = bytes;
    }
    return p;
}

int track_scratch_holds(const void *p) {
    return p && lot_arena_of(p) >= 0;
}

void track_scratch_free(void *p) {
    int a = lot_arena_of(p);
    if (!p) return;
    if (a >= 0) {
        if (g_scr_blocks) g_scr_blocks--;
        plat_mspace_free(g_arena[a].ms, p);
    } else {
        free(p);
    }
}

void track_scratch_note(char *out, size_t cap) {
    /* Nothing to say without a block (the usual case since the lots' block goes back to the heap). */
    if (!g_arena_n && !g_scr_miss && !g_scr_given) {
        if (cap) out[0] = 0;
        return;
    }
    snprintf(out, cap, "scratch block %u KiB: %u blocks given since the last note (largest %u KiB), %u still held; no room for %u requests "
             "(largest %u KiB)",
             g_arena_n ? (unsigned)(g_arena[0].size / 1024u) : 0u, g_scr_given, (unsigned)(g_scr_max / 1024u), g_scr_blocks, g_scr_miss,
             (unsigned)(g_scr_miss_max / 1024u));
    g_scr_given = g_scr_miss = 0;
    g_scr_max = g_scr_miss_max = 0;
}

/* off (or 0): taken from the positions, a free object's mesh recentred on its centre of gravity. */
/* The heap has no room for game geometry (common.c's relief, set while the meshes are read): the largest lot still
   in the heap goes back to it. That lot is not drawn, and takes no more meshes. 0 when no lot is left. */
int lots_give_up(size_t need) {
    int i, best = -1;
    size_t most = 0;
    (void)need;
    for (i = 0; i < g_batch_count; i++) {
        const Batch *b = &g_batches[i];
        size_t bytes;
        if ((!b->data && !b->idx) || lot_arena_of(b->data) >= 0 || lot_arena_of(b->idx) >= 0) continue;
        bytes = (size_t)b->vcap * (size_t)rvert_stride(&g_mats[b->mat].r) + (size_t)b->icap * sizeof(uint16_t);
        if (bytes > most) {
            most = bytes;
            best = i;
        }
    }
    if (best < 0) return 0;
    {
        Batch *b = &g_batches[best];
        lot_free_sized(b->data, (size_t)b->vcap * (size_t)rvert_stride(&g_mats[b->mat].r));
        lot_free_sized(b->idx, (size_t)b->icap * sizeof(uint16_t));
        b->data = 0;
        b->idx = 0;
        b->vcount = b->vcap = b->icount = b->icap = 0;
        b->given_up = 1;
        g_cc.lots_given++;
        g_cc.lots_given_kib += (unsigned)(most / 1024u);
    }
    return 1;
}

/* A primitive of mesh appended to its lot (off, or 0, subtracted from its positions), with a moving material's motion
   pairs (track_motion.h). */
static void batch_append(Batch *b, const GmtPrim *prim, const float *off, const GmtMesh *mesh) {
    const RMat *r = &g_mats[b->mat].r;
    size_t stride = (size_t)rvert_stride(r);
    int i;
    int base = b->vcount;
    if (b->given_up || prim->nodraw) {
        /* A lot given up for the collision, or a primitive read for its triangles only. */
        g_lot_refused++;
        return;
    }
    if (b->vcount + prim->vcount > b->vcap) {
        /* Grown by a quarter (port load peak: doubling left up to half of every lot's block unused). */
        int cap = b->vcap ? b->vcap : 256;
        uint8_t *grown;
        while (cap < b->vcount + prim->vcount) cap += cap / 4 + 64;
        grown = lot_realloc(b->data, (size_t)b->vcap * stride, (size_t)b->vcount * stride, (size_t)cap * stride);
        if (!grown) {
            g_lot_refused++;
            return;
        }
        b->data = grown;
        b->vcap = cap;
    }
    if (b->icount + prim->icount > b->icap) {
        int cap = b->icap ? b->icap : 512;
        uint16_t *grown;
        while (cap < b->icount + prim->icount) cap += cap / 4 + 128;
        grown = lot_realloc(b->idx, (size_t)b->icap * sizeof(uint16_t), (size_t)b->icount * sizeof(uint16_t), (size_t)cap * sizeof(uint16_t));
        if (!grown) {
            g_lot_refused++;
            return;
        }
        b->idx = grown;
        b->icap = cap;
    }
    rvert_write(prim, r, off, b->data + (size_t)base * stride);
    if (r->motion) motion_write(r, prim, mesh, b->data + (size_t)base * stride);
    for (i = 0; i < prim->vcount; i++) {
        const float *v = prim->verts + (size_t)i * 8;
        int k;
        for (k = 0; k < 3; k++) {
            float x = v[k] - (off ? off[k] : 0.0f);
            if (x < b->lo[k]) b->lo[k] = x;
            if (x > b->hi[k]) b->hi[k] = x;
        }
    }
    for (i = 0; i < prim->icount; i++) {
        b->idx[b->icount + i] = (uint16_t)(prim->indices[i] + base);
    }
    b->vcount += prim->vcount;
    b->icount += prim->icount;
}

/* A float as an integer of the same order (-0 and +0 the same, as the float compares see them; no NaN in the boxes or
   the queries): f < g exactly when fkey(f) < fkey(g). */
int32_t fkey(float f) {
    uint32_t u;
    memcpy(&u, &f, sizeof(u));
    return (u & 0x80000000u) ? -(int32_t)(u & 0x7fffffffu) : (int32_t)u;
}

/* The triangle being appended: its fixed collision instance and its mesh / triangle places (spec_collisions_joueur 25). */
static int g_cur_ci = -1;
static uint32_t g_cur_mt;

static void grid_add(TriGrid *g, const float *a, const float *b, const float *c, uint8_t tag, uint8_t coll) {
    float *t;
    if (g->count >= g->cap) {
        /* Game geometry (mem_must): the lots of drawn vertices give way before a triangle is refused. A refusal is
           counted, and the load then fails (track_load's collision check) instead of the program stopping. */
        static const char what[] = "the triangles of a collision grid";
        int cap = g->cap ? g->cap * 2 : 8192;
        float *tri = mem_must_realloc(g->tri, (size_t)cap * 9 * sizeof(float), what);
        uint8_t *tag, *pit, *col;
        int32_t *ci;
        uint32_t *mt;
        if (tri) g->tri = tri;
        tag = mem_must_realloc(g->tag, (size_t)cap, what);
        if (tag) g->tag = tag;
        pit = mem_must_realloc(g->pit, (size_t)cap, what);
        if (pit) g->pit = pit;
        col = mem_must_realloc(g->coll, (size_t)cap, what);
        if (col) g->coll = col;
        ci = mem_must_realloc(g->ci, (size_t)cap * sizeof(int32_t), what);
        if (ci) g->ci = ci;
        mt = mem_must_realloc(g->mt, (size_t)cap * sizeof(uint32_t), what);
        if (mt) g->mt = mt;
        if (!tri || !tag || !pit || !col || !ci || !mt) {
            g_cc.tri_refused++;
            return;
        }
        g->cap = cap;
    }
    t = g->tri + (size_t)g->count * 9;
    memcpy(t, a, 3 * sizeof(float));
    memcpy(t + 3, b, 3 * sizeof(float));
    memcpy(t + 6, c, 3 * sizeof(float));
    g->pit[g->count] = (uint8_t)g_cur_pit;
    g->coll[g->count] = coll;
    g->ci[g->count] = coll ? g_cur_ci : -1;
    g->mt[g->count] = g_cur_mt;
    g->tag[g->count++] = tag;
}

void hat_in_add(const float *a, const float *b, const float *c, uint8_t ter) {
    HatIn *t;
    if (g_hat_in_n >= g_hat_in_cap) {
        int cap = g_hat_in_cap ? g_hat_in_cap * 2 : 8192;
        HatIn *in = mem_must_realloc(g_hat_in, (size_t)cap * sizeof(HatIn), "the triangles of the ground");
        if (!in) {
            g_cc.tri_refused++;
            return;
        }
        g_hat_in = in;
        g_hat_in_cap = cap;
    }
    t = &g_hat_in[g_hat_in_n++];
    memcpy(t->p, a, 3 * sizeof(float));
    memcpy(t->p + 3, b, 3 * sizeof(float));
    memcpy(t->p + 6, c, 3 * sizeof(float));
    t->ter = ter;
    t->pit = (uint8_t)g_cur_pit;
}

int pit_off(const TriGrid *g, int tri) {
    return g->pit[tri] && !g_pit_on[g->pit[tri]];
}

void grid_free(TriGrid *g) {
    free(g->kbox);
    free(g->tri);
    free(g->tag);
    free(g->pit);
    free(g->coll);
    free(g->ci);
    free(g->mt);
    free(g->start);
    free(g->items);
    free(g->box);
    memset(g, 0, sizeof(*g));
}

int face_steep(const float *a, const float *b, const float *c) {
    float e1[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    float e2[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
    float len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (len < 1e-9f) return -1;
    return fabsf(n[1]) / len < GROUND_MIN_NY;
}

/* Ground faces go to the HAT grid; steep ones and plain collision meshes are walls; triggers keep their bit. Every
   triangle of a CollTarget mesh, the ground ones included, is marked for the player's collision pass (track_feelers). */
static void tri_append_one(const GmtPrim *prim, int i0, int i1, int i2, int flags) {
    uint8_t ter = prim->material >= 0 && prim->material < g_cur_mats ? g_cur_ter[prim->material] : TER_NONE;
    const float *a = prim->verts + (size_t)i0 * 8;
    const float *b = prim->verts + (size_t)i1 * 8;
    const float *c = prim->verts + (size_t)i2 * 8;
    int steep = face_steep(a, b, c);
    if (steep < 0) return;
    if (g_cur_trigger) {
        grid_add(&g_trig, a, b, c, (uint8_t)g_cur_trigger, 0);
        return;
    }
    if ((flags & MESH_HAT) && !steep) {
        /* The ground itself is g_hat; this grid keeps what the collision pass tests. */
        if (flags & MESH_COLL) grid_add(&g_ground, a, b, c, ter, 1);
    } else if (flags & MESH_COLL) {
        grid_add(&g_walls, a, b, c, ter, 1);
    }
}

/* A mesh's triangles in the order the game tests them (the mesh's own list, GmtMesh.tris; the primitives' order when
   the file has none), each with its place in that list (spec_collisions_joueur 25). */
static void tri_append_mesh(const GmtMesh *mesh, int flags, int mesh_index) {
    uint32_t mi = (uint32_t)(mesh_index < 0 ? 0 : mesh_index > 255 ? 255 : mesh_index) << 24;
    int t, p, i;
    if (mesh->tris && mesh->tri_count > 0) {
        for (t = 0; t < mesh->tri_count; t++) {
            const GmtTri *tr = &mesh->tris[t];
            const GmtPrim *prim;
            if (tr->prim < 0 || tr->prim >= mesh->prim_count) continue;
            prim = &mesh->prims[tr->prim];
            if (tr->v[0] >= prim->vcount || tr->v[1] >= prim->vcount || tr->v[2] >= prim->vcount) continue;
            g_cur_mt = mi | ((uint32_t)t & 0xFFFFFFu);
            tri_append_one(prim, tr->v[0], tr->v[1], tr->v[2], flags);
        }
        return;
    }
    t = 0;
    for (p = 0; p < mesh->prim_count; p++) {
        const GmtPrim *prim = &mesh->prims[p];
        for (i = 0; i + 2 < prim->icount; i += 3, t++) {
            g_cur_mt = mi | ((uint32_t)t & 0xFFFFFFu);
            tri_append_one(prim, prim->indices[i], prim->indices[i + 1], prim->indices[i + 2], flags);
        }
    }
}

void *hat_alloc(size_t bytes) {
    return mem_must(bytes, "the ground");
}

void track_test_hat_dump(int on) {
    g_hat_dump = on;
}

/* Test word "hatdump" (autotest.txt): what the ground was built from and what was built, in hatdump.bin of the port's
   folder, for tools/hatcheck.py to compare with the file the game writes for the same track (UserData/LOG/HAT). */
void hat_dump(const HatCheck *chk, const float *dry, const float *sink) {
    char path[PATH_CAP];
    int fd, i;
    int32_t head[4] = {0x31544148, g_hat_in_n, g_ter_count, g_hat.count};
    snprintf(path, sizeof(path), "%s/hatdump.bin", plat_port_dir());
    fd = plat_open(path, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_TRUNC);
    if (fd < 0) return;
    plat_write(fd, head, sizeof(head));
    plat_write(fd, g_hat_in, (size_t)g_hat_in_n * sizeof(HatIn));
    plat_write(fd, dry, (size_t)g_ter_count * sizeof(float));
    plat_write(fd, sink, (size_t)g_ter_count * sizeof(float));
    for (i = 0; i < g_hat.count; i++) {
        uint8_t tag[4] = {g_hat.tri[i].ter, g_hat.tri[i].flag, g_hat.tri[i].pit, 0};
        plat_write(fd, &chk[i], sizeof(HatCheck));
        plat_write(fd, g_hat.tri[i].c, sizeof(g_hat.tri[i].c));
        plat_write(fd, tag, sizeof(tag));
    }
    plat_close(fd);
}

void grid_build(TriGrid *g) {
    /* The tables are game geometry too (mem_must): without the cells the grid answers nothing (counted, the load
       fails); without the boxes it answers the same, slower. */
    int r = grid_cells(g, mem_must);
    if (r & GRID_SLOW) g_cc.grids_slow++;
    if (r & GRID_FAILED) g_cc.grids_failed++;
}

int grid_cells(TriGrid *g, void *(*get)(size_t bytes, const char *what)) {
    float x0 = 1e30f, z0 = 1e30f, x1 = -1e30f, z1 = -1e30f;
    int *fill;
    int i, pass, r = 0;
    if (!g->count) {
        return 0;
    }
    free(g->box);
    g->box = get((size_t)g->count * 6 * sizeof(float), "the boxes of a collision grid");
    if (!g->box) r |= GRID_SLOW;
    for (i = 0; g->box && i < g->count; i++) {
        const float *t = g->tri + (size_t)i * 9;
        float *b = g->box + (size_t)i * 6;
        int a;
        for (a = 0; a < 3; a++) {
            float lo = fminf(t[a], fminf(t[3 + a], t[6 + a])), hi = fmaxf(t[a], fmaxf(t[3 + a], t[6 + a]));
            float m = 1e-3f * (hi - lo) + 1e-3f;
            b[a * 2] = lo - m;
            b[a * 2 + 1] = hi + m;
        }
    }
    for (i = 0; i < g->count * 3; i++) {
        float x = g->tri[i * 3], z = g->tri[i * 3 + 2];
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (z < z0) z0 = z;
        if (z > z1) z1 = z;
    }
    g->x0 = x0;
    g->z0 = z0;
    g->w = (int)((x1 - x0) / HAT_CELL) + 1;
    g->h = (int)((z1 - z0) / HAT_CELL) + 1;
    if (g->w > 2048) g->w = 2048;
    if (g->h > 2048) g->h = 2048;
    g->start = get(((size_t)g->w * g->h + 1) * sizeof(int), "the cells of a collision grid");
    fill = get(((size_t)g->w * g->h + 1) * sizeof(int), "the cells of a collision grid");
    if (!g->start || !fill) {
        free(fill);
        free(g->start);
        g->start = 0;
        return r | GRID_FAILED;
    }
    memset(g->start, 0, ((size_t)g->w * g->h + 1) * sizeof(int));
    memset(fill, 0, ((size_t)g->w * g->h + 1) * sizeof(int));
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < g->count; i++) {
            const float *t = g->tri + (size_t)i * 9;
            float tx0 = fminf(t[0], fminf(t[3], t[6])), tx1 = fmaxf(t[0], fmaxf(t[3], t[6]));
            float tz0 = fminf(t[2], fminf(t[5], t[8])), tz1 = fmaxf(t[2], fmaxf(t[5], t[8]));
            int cx0 = (int)((tx0 - x0) / HAT_CELL), cx1 = (int)((tx1 - x0) / HAT_CELL);
            int cz0 = (int)((tz0 - z0) / HAT_CELL), cz1 = (int)((tz1 - z0) / HAT_CELL);
            int cx, cz;
            if (cx1 >= g->w) cx1 = g->w - 1;
            if (cz1 >= g->h) cz1 = g->h - 1;
            for (cz = cz0 < 0 ? 0 : cz0; cz <= cz1; cz++) {
                for (cx = cx0 < 0 ? 0 : cx0; cx <= cx1; cx++) {
                    int c = cz * g->w + cx;
                    if (pass == 0) {
                        g->start[c + 1]++;
                    } else {
                        g->items[g->start[c] + fill[c]++] = i;
                    }
                }
            }
        }
        if (pass == 0) {
            int c;
            for (c = 0; c < g->w * g->h; c++) {
                g->start[c + 1] += g->start[c];
            }
            g->items = get((size_t)(g->start[g->w * g->h] + 1) * sizeof(int), "the cells of a collision grid");
            if (!g->items) {
                free(fill);
                free(g->start);
                g->start = 0;
                return r | GRID_FAILED;
            }
        }
    }
    free(fill);
    free(g->kbox);
    g->kbox = 0;
    if (g->box) {
        int n = g->start[g->w * g->h], k;
        g->kbox = get((size_t)(n + 1) * 6 * sizeof(int32_t), "the boxes of a collision grid");
        if (!g->kbox) r |= GRID_SLOW;
        for (k = 0; g->kbox && k < n; k++) {
            const float *bx = g->box + (size_t)g->items[k] * 6;
            int32_t *q = g->kbox + (size_t)k * 6;
            int a;
            for (a = 0; a < 6; a++) q[a] = fkey(bx[a]);
        }
    }
    return r;
}

/* The fixed blot of a shadow (the 5th value of its key): the file, clamped, read once. 0 without one. */
static unsigned blot_texture(const char *name) {
    char file[112];
    unsigned tex = 0;
    int step, i;
    if (!name || !name[0]) return 0;
    for (i = 0; i < g_blot_n; i++) {
        if (strcasecmp(g_blot_name[i], name) == 0) return g_blot_tex[i];
    }
    for (step = 0; !tex && base_file(name, -1, step, file, sizeof(file)); step++) {
        uint8_t *data = 0;
        size_t size = 0;
        if (pull(file, &data, &size)) {
            tex = glview_upload_encoded_skip(file, data, size, 0, 0, 0).tex;
            free(data);
        }
    }
    if (g_blot_n < 64) {
        str_copy(g_blot_name[g_blot_n], sizeof(g_blot_name[0]), name);
        g_blot_tex[g_blot_n++] = tex;
    }
    return tex;
}

/* A mesh's shadow (spec_ombres 3.1): its triangles kept apart (positions, base uv), its sphere (the box's centre, half
   its diagonal, as the cars' meshes), handed to shadows.c. off: a free object's centre of gravity, taken off the
   positions as for its drawing. */
static void caster_add(const GmtMesh *mesh, const MeshReq *req, const int *mat_ids, int dyn, const float *off) {
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f}, c[3], r;
    ShadowSpec spec = req->shadow;
    TrackCaster *tc;
    int i, v, k, first = g_cdraw_n;
    if (g_tcast_n >= g_tcast_cap) {
        int cap = g_tcast_cap ? g_tcast_cap * 2 : 128;
        TrackCaster *grown = realloc(g_tcast, sizeof(TrackCaster) * (size_t)cap);
        if (!grown) return;
        g_tcast = grown;
        g_tcast_cap = cap;
    }
    for (i = 0; i < mesh->prim_count; i++) {
        const GmtPrim *prim = &mesh->prims[i];
        CastDraw *d;
        float *buf;
        if (!prim->verts || !prim->indices || prim->vcount <= 0 || prim->icount < 3) continue;
        if (g_cdraw_n >= g_cdraw_cap) {
            int cap = g_cdraw_cap ? g_cdraw_cap * 2 : 256;
            CastDraw *grown = realloc(g_cdraw, sizeof(CastDraw) * (size_t)cap);
            if (!grown) break;
            g_cdraw = grown;
            g_cdraw_cap = cap;
        }
        buf = malloc(sizeof(float) * 5u * (size_t)prim->vcount);
        if (!buf) break;
        for (v = 0; v < prim->vcount; v++) {
            const float *s = prim->verts + (size_t)v * 8;
            for (k = 0; k < 3; k++) {
                float x = s[k] - (off ? off[k] : 0.0f);
                buf[(size_t)v * 5 + (size_t)k] = x;
                if (x < lo[k]) lo[k] = x;
                if (x > hi[k]) hi[k] = x;
            }
            buf[(size_t)v * 5 + 3] = s[6];
            buf[(size_t)v * 5 + 4] = s[7];
        }
        d = &g_cdraw[g_cdraw_n];
        memset(d, 0, sizeof(*d));
        d->vbo = gfx_buf_new();
        d->ibo = gfx_buf_new();
        if (!gfx_buf_data(d->vbo, GFX_VERTICES, sizeof(float) * 5u * (size_t)prim->vcount, buf, 0, "shadow caster") ||
            !gfx_buf_data(d->ibo, GFX_INDICES, sizeof(uint16_t) * (size_t)prim->icount, prim->indices, 0, "shadow caster")) {
            gfx_buf_free(&d->vbo);
            gfx_buf_free(&d->ibo);
            free(buf);
            continue;
        }
        free(buf);
        d->icount = prim->icount;
        d->mat = prim->material >= 0 && prim->material < mesh->material_count ? mat_ids[prim->material] : -1;
        g_cdraw_n++;
    }
    if (g_cdraw_n == first) return;
    for (k = 0; k < 3; k++) c[k] = 0.5f * (lo[k] + hi[k]);
    r = 0.5f * sqrtf((hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]) + (hi[2] - lo[2]) * (hi[2] - lo[2]));
    tc = &g_tcast[g_tcast_n];
    memset(tc, 0, sizeof(*tc));
    tc->first = first;
    tc->count = g_cdraw_n - first;
    tc->dyn = dyn;
    tc->moving = req->moveable;
    tc->texture = spec.texture;
    tc->vis = req->vis;
    memcpy(tc->c, c, sizeof(c));
    /* The projector's LODOut is its mesh's: the line's, else the file's. */
    spec.lod_out = req->lod_out > 0.0f ? req->lod_out : mesh->lod_out;
    spec.blot = blot_texture(req->blot);
    if (shadows_add_track(g_tcast_n, tc->moving, &spec, c, r) >= 0) {
        g_tcast_n++;
        for (i = first; i < g_cdraw_n; i++) {
            scene_cache_add(g_cdraw[i].vbo, GFX_VERTICES);
            scene_cache_add(g_cdraw[i].ibo, GFX_INDICES);
        }
    } else {
        for (i = first; i < g_cdraw_n; i++) {
            gfx_buf_free(&g_cdraw[i].vbo);
            gfx_buf_free(&g_cdraw[i].ibo);
        }
        g_cdraw_n = first;
    }
}

/* A mesh of the scene. A moveable instance's never enters the fixed collision (spec_circuits 4.1): a free object's mesh
   goes to objects.c, recentred on its centre of gravity, and is drawn at the object's pose; a ROTATE instance's is drawn
   turning about its GMT's origin; any other moveable mesh is drawn where it is, with no collision. */
/* The set of omni lights of a mesh of the fixed scene (spec_eclairage 2): 1 + its index, 0 when no light can reach it. */
/* The sets of six candidates or fewer outside a group, by their candidates (open addressing; 0 empty, else 1 + the
   set): the load's, freed with the sets. */
static int *g_oset_slot, g_oset_slot_cap, g_oset_slot_n;
/* oset_for's candidates, kept from mesh to mesh during the load */
static int *g_oset_found, g_oset_found_cap;

static unsigned cand_hash(const int *cand, int n) {
    unsigned h = 2166136261u;
    int i;
    for (i = 0; i < n; i++) h = (h ^ (unsigned)cand[i]) * 16777619u;
    return h ^ (unsigned)n;
}

/* The slot of a set with these candidates (six or fewer, outside a group): its own when found, else the empty slot
   it would take; -1 when the table cannot grow. */
static int oset_slot(const int *cand, int n) {
    unsigned h;
    if (g_oset_slot_n * 2 >= g_oset_slot_cap) {
        int cap = g_oset_slot_cap ? g_oset_slot_cap * 2 : 1024, *grown = calloc((size_t)cap, sizeof(int)), k;
        if (!grown) return -1;
        for (k = 0; k < g_oset_slot_cap; k++) {
            int s = g_oset_slot[k];
            if (!s) continue;
            h = cand_hash(g_oset_cand + g_oset[s - 1].cand, g_oset[s - 1].n) & (unsigned)(cap - 1);
            while (grown[h]) h = (h + 1) & (unsigned)(cap - 1);
            grown[h] = s;
        }
        free(g_oset_slot);
        g_oset_slot = grown;
        g_oset_slot_cap = cap;
    }
    for (h = cand_hash(cand, n) & (unsigned)(g_oset_slot_cap - 1);; h = (h + 1) & (unsigned)(g_oset_slot_cap - 1)) {
        const OSet *x;
        if (!g_oset_slot[h]) return (int)h;
        x = &g_oset[g_oset_slot[h] - 1];
        if (x->n == n && memcmp(g_oset_cand + x->cand, cand, (size_t)n * sizeof(int)) == 0) return (int)h;
    }
}

static int oset_for(const GmtMesh *mesh, const MeshReq *req, int lod, const float lod_c[3]) {
    float c[3] = {mesh->sphere[0], mesh->sphere[1], mesh->sphere[2]}, r = mesh->sphere[3];
    int n = omni_candidates(c, r, &g_oset_found, &g_oset_found_cap), slot = -1;
    int group = req->inst_meshes > 1 && req->inst >= 0 && req->inst < g_group_n ? req->inst : -1;
    const int *cand = g_oset_found;
    OSet *o;
    if (n <= 0) return 0;
    if (group < 0 && n <= OMNI_LIST) {
        /* Six or fewer: the same candidates, the same list whatever the centre (the first set made with them). */
        slot = oset_slot(cand, n);
        if (slot >= 0 && g_oset_slot[slot]) return g_oset_slot[slot];
    }
    if (g_oset_n >= g_oset_cap) {
        int cap = g_oset_cap ? g_oset_cap * 2 : 256;
        OSet *grown = realloc(g_oset, (size_t)cap * sizeof(OSet));
        if (!grown) return 0;
        g_oset = grown;
        g_oset_cap = cap;
    }
    if (g_oset_cand_n + n > g_oset_cand_cap) {
        int cap = (g_oset_cand_cap ? g_oset_cand_cap * 2 : 4096) + n;
        int *grown = realloc(g_oset_cand, (size_t)cap * sizeof(int));
        if (!grown) return 0;
        g_oset_cand = grown;
        g_oset_cand_cap = cap;
    }
    o = &g_oset[g_oset_n];
    memset(o, 0, sizeof(*o));
    o->cand = g_oset_cand_n;
    o->n = n;
    memcpy(g_oset_cand + g_oset_cand_n, cand, (size_t)n * sizeof(int));
    g_oset_cand_n += n;
    memcpy(o->c, c, sizeof(c));
    o->r = r;
    o->group = group;
    o->next = -1;
    o->vis = req->vis;
    o->lod_in2 = 0.0f;
    o->lod_out2 = 1e30f;
    if (lod) {
        memcpy(o->lod_c, lod_c, sizeof(o->lod_c));
        o->lod_in2 = req->lod_in > 0.0f ? req->lod_in * req->lod_in : 0.0f;
        o->lod_out2 = req->lod_out > 0.0f ? req->lod_out * req->lod_out : 1e30f;
    } else {
        memcpy(o->lod_c, c, sizeof(o->lod_c));
    }
    if (group >= 0) {
        /* The group's meshes in the instance's order (the order they are read). */
        int *at = &g_group_first[group];
        while (*at >= 0) at = &g_oset[*at].next;
        *at = g_oset_n;
    }
    if (slot >= 0) {
        g_oset_slot[slot] = g_oset_n + 1;
        g_oset_slot_n++;
    }
    return ++g_oset_n;
}

/* A set's list for the lights on now, made again when one went on or off. */
static const OmniList *oset_list(int s) {
    OSet *o = &g_oset[s];
    if (o->epoch != omni_epoch()) {
        omni_list_from(g_oset_cand + o->cand, o->n, o->c, &o->list);
        o->epoch = omni_epoch();
        g_omni_made++;
    }
    return &o->list;
}

/* The list a lot of set s is drawn with in the view being drawn (spec_eclairage 2.2): its own, or for a group the list
   of the group's last mesh in view (its VisGroups, its LOD, its sphere in the view volume), its own when none is. */
int g_live_on;
float g_live_eye[3];
const OmniList *oset_lights(int s) {
    const OSet *o = &g_oset[s];
    int g = o->group;
    if (g < 0) return oset_list(s);
    if (g_group_view[g] != g_omni_view) {
        int m, pick = -1;
        for (m = g_group_first[g]; m >= 0; m = g_oset[m].next) {
            const OSet *x = &g_oset[m];
            float dx = x->lod_c[0] - g_live_eye[0], dy = x->lod_c[1] - g_live_eye[1], dz = x->lod_c[2] - g_live_eye[2];
            float d2 = (dx * dx + dy * dy + dz * dz) * track_lod_bias();
            if (x->vis & ~g_track_run_mask) continue;
            if (d2 <= x->lod_in2 || d2 > x->lod_out2) continue;
            if (g_live_on && !sphere_in(live_frustum(), x->c, x->r)) continue;
            pick = m;
        }
        g_group_pick[g] = pick;
        g_group_view[g] = g_omni_view;
    }
    return oset_list(g_group_pick[g] >= 0 ? g_group_pick[g] : s);
}

void oset_free(void) {
    free(g_oset);
    free(g_oset_cand);
    free(g_oset_slot);
    free(g_oset_found);
    g_oset_slot = g_oset_found = 0;
    g_oset_slot_cap = g_oset_slot_n = g_oset_found_cap = 0;
    free(g_group_first);
    free(g_group_pick);
    free(g_group_view);
    free(g_dyn_list);
    g_oset = 0;
    g_oset_cand = 0;
    g_group_first = g_group_pick = 0;
    g_group_view = 0;
    g_dyn_list = 0;
    g_oset_n = g_oset_cap = g_oset_cand_n = g_oset_cand_cap = g_group_n = 0;
}

/* A mesh's sphere as the game tests it: the file's (radius at byte 8, centre at 0xCC, moved with the mesh's pose), else
   its box's centre and farthest vertex. */
static void mesh_sphere(const GmtMesh *mesh, float out[4]) {
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f}, r2 = 0.0f;
    int i, v, k;
    if (mesh->sphere[3] > 0.0f) {
        memcpy(out, mesh->sphere, 4 * sizeof(float));
        return;
    }
    for (i = 0; i < mesh->prim_count; i++) {
        for (v = 0; v < mesh->prims[i].vcount; v++) {
            for (k = 0; k < 3; k++) {
                float x = mesh->prims[i].verts[(size_t)v * 8 + k];
                if (x < lo[k]) lo[k] = x;
                if (x > hi[k]) hi[k] = x;
            }
        }
    }
    if (lo[0] > hi[0]) {
        memset(out, 0, 4 * sizeof(float));
        return;
    }
    for (k = 0; k < 3; k++) out[k] = 0.5f * (lo[k] + hi[k]);
    for (i = 0; i < mesh->prim_count; i++) {
        for (v = 0; v < mesh->prims[i].vcount; v++) {
            float d2 = 0.0f;
            for (k = 0; k < 3; k++) {
                float x = mesh->prims[i].verts[(size_t)v * 8 + k] - out[k];
                d2 += x * x;
            }
            if (d2 > r2) r2 = d2;
        }
    }
    /* A hair more: the farthest vertex stays inside. */
    out[3] = sqrtf(r2) + 1e-3f;
}

/* A sounding object's place (spec_son 7): the centre of this mesh; the start lights' from the first mesh of the
   gantry. */
static void adopt_sounder(const GmtMesh *mesh, const MeshReq *req) {
    int i;
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    int v, k, type = req->special2 > 0 ? req->special2 : 100, have = 0;
    for (k = 0; k < g_sounder_count && type == 100; k++) have |= g_sounder[k].type == 100;
    for (i = 0; i < mesh->prim_count && !have; i++) {
        for (v = 0; v < mesh->prims[i].vcount; v++) {
            for (k = 0; k < 3; k++) {
                float x = mesh->prims[i].verts[(size_t)v * 8 + k];
                if (x < lo[k]) lo[k] = x;
                if (x > hi[k]) hi[k] = x;
            }
        }
    }
    if (!have && lo[0] <= hi[0]) {
        g_sounder[g_sounder_count].type = type;
        for (k = 0; k < 3; k++) g_sounder[g_sounder_count].pos[k] = 0.5f * (lo[k] + hi[k]);
        g_sounder_count++;
    }
}

/* A free object's mesh: its object and its Dyn; the Dyn's slot, or -1 when it could not be made. */
static int adopt_object(GmtMesh *mesh, const MeshReq *req, float cg[3]) {
    int i;
    unsigned fails0 = mem_fail_count();
    int slot = g_dyn ? dyn_new() : -1;
    int id = slot >= 0 ? objects_add(req->name, req->obj_type, req->obj_number, mesh, req->mesh_coll, cg) : -1;
    if (id < 0) {
        /* For want of memory (a refusal was noted), or a table of the port is full. */
        if (slot >= 0) g_dyn_count--;
        if (mem_fail_count() != fails0 || slot < 0) g_cc.objects_lost++;
        else g_cc.limit = 1;
        return -1;
    }
    for (i = 0; i < mesh->prim_count; i++) g_cc.got += (unsigned)(mesh->prims[i].icount / 3);
    g_dyn[slot].obj = id;
    g_dyn[slot].kind = DYN_OBJECT;
    sinst_object(req->inst, id, cg);
    g_dyn[slot].radius = objects_radius(id);
    g_dyn[slot].vis = req->vis;
    if (req->dyn >= 0 && g_dyn[req->dyn].rot) {
        /* A free object whose name holds ROTATE turns by its law too (spec_scene_reflets 4: SIGNROTATEX...). */
        const Dyn *r = &g_dyn[req->dyn];
        g_dyn[slot].rot = 1;
        g_dyn[slot].axis = r->axis;
        g_dyn[slot].speed = r->speed;
        g_dyn[slot].dur = r->dur;
        g_dyn[slot].pause = r->pause;
        g_dyn[slot].t0 = prof_now();
        memset(g_dyn[slot].obj_last, 0, sizeof(g_dyn[slot].obj_last));
    }
    return slot;
}

/* A mesh of a draw group (ROTATE, Billboard, Stamp): its pivot, its radius and its LOD range. */
static void adopt_dyn_mesh(const GmtMesh *mesh, const MeshReq *req, Dyn *d, int lod) {
    int i;
    int v, k;
    if (!d->pivot_set) {
        /* The instance's place and turn (its first mesh's: the GMT's own, or the given pose): the centre of a
           rotation, Billboard or Stamp, and the turn the drawing undoes before its own (spec_scene_reflets 3, 4). */
        memcpy(d->pivot, mesh->origin, sizeof(d->pivot));
        memcpy(d->base, mesh->basis, sizeof(d->base));
        rows_ypr(d->base, d->ang);
        d->t0 = prof_now();
        d->pivot_set = 1;
    }
    for (i = 0; i < mesh->prim_count; i++) {
        for (v = 0; v < mesh->prims[i].vcount; v++) {
            const float *x = mesh->prims[i].verts + (size_t)v * 8;
            float r2 = 0;
            for (k = 0; k < 3; k++) r2 += (x[k] - d->pivot[k]) * (x[k] - d->pivot[k]);
            if (r2 > d->radius * d->radius) d->radius = sqrtf(r2);
        }
    }
    if (lod && !d->lod) {
        /* Its meshes' LODIn / LODOut (Targa Florio's Billboards: 400 m), about the centre of its box. */
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
        for (i = 0; i < mesh->prim_count; i++) {
            for (v = 0; v < mesh->prims[i].vcount; v++) {
                for (k = 0; k < 3; k++) {
                    float x = mesh->prims[i].verts[(size_t)v * 8 + k];
                    if (x < lo[k]) lo[k] = x;
                    if (x > hi[k]) hi[k] = x;
                }
            }
        }
        d->lod = 1;
        for (k = 0; k < 3; k++) d->lod_c[k] = (lo[k] + hi[k]) * 0.5f;
        d->lod_in2 = req->lod_in > 0.0f ? req->lod_in * req->lod_in : 0.0f;
        d->lod_out2 = req->lod_out > 0.0f ? req->lod_out * req->lod_out : 1e30f;
    }
}

/* The centre of the box of a mesh with a LOD range (a height grid's skirts left out: its ground's box). */
void lod_centre(const GmtMesh *mesh, float lod_c[3]) {
    int i;
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    for (i = 0; i < mesh->prim_count; i++) {
        const GmtPrim *prim = &mesh->prims[i];
        int v, k;
        if (prim->skirt) continue;
        for (v = 0; v < prim->vcount; v++) {
            for (k = 0; k < 3; k++) {
                float x = prim->verts[(size_t)v * 8 + k];
                if (x < lo[k]) lo[k] = x;
                if (x > hi[k]) hi[k] = x;
            }
        }
    }
    for (i = 0; i < 3; i++) {
        lod_c[i] = (lo[i] + hi[i]) * 0.5f;
    }
}

/* A mesh of the fixed scene that is drawn: its sphere, for the beams (RecvMesh); its index, or -1. */
static int adopt_receiver(const GmtMesh *mesh) {
    int i, recv_mesh = -1;
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f}, c[3], r2 = 0.0f;
    int v, k, any = 0;
    for (i = 0; i < mesh->prim_count; i++) {
        for (v = 0; v < mesh->prims[i].vcount; v++) {
            for (k = 0; k < 3; k++) {
                float x = mesh->prims[i].verts[(size_t)v * 8 + k];
                if (x < lo[k]) lo[k] = x;
                if (x > hi[k]) hi[k] = x;
            }
            any = 1;
        }
    }
    for (k = 0; k < 3; k++) c[k] = (lo[k] + hi[k]) * 0.5f;
    for (i = 0; i < mesh->prim_count; i++) {
        for (v = 0; v < mesh->prims[i].vcount; v++) {
            float d2 = 0.0f;
            for (k = 0; k < 3; k++) {
                float x = mesh->prims[i].verts[(size_t)v * 8 + k] - c[k];
                d2 += x * x;
            }
            if (d2 > r2) r2 = d2;
        }
    }
    if (any && g_recv_mesh_n >= g_recv_mesh_cap) {
        int cap = g_recv_mesh_cap ? g_recv_mesh_cap * 2 : 512;
        RecvMesh *grown = realloc(g_recv_mesh, (size_t)cap * sizeof(RecvMesh));
        if (grown) {
            g_recv_mesh = grown;
            g_recv_mesh_cap = cap;
        }
    }
    if (any && g_recv_mesh_n < g_recv_mesh_cap) {
        recv_mesh = g_recv_mesh_n++;
        if (mesh->sphere[3] > 0.0f) {
            /* The game tests a mesh by its own sphere, the file's (radius at byte 8, centre at 0xCC: the farthest
               vertex from that centre), as the omni lights do (spec_phares 6.4, spec_eclairage 2.1). */
            memcpy(g_recv_mesh[recv_mesh].c, mesh->sphere, sizeof(c));
            g_recv_mesh[recv_mesh].r = mesh->sphere[3];
        } else {
            memcpy(g_recv_mesh[recv_mesh].c, c, sizeof(c));
            g_recv_mesh[recv_mesh].r = sqrtf(r2);
        }
    }
    return recv_mesh;
}

/* What adopt decided for its mesh, read by each of its primitives. */
typedef struct Adoption {
    GmtMesh *mesh;
    const MeshReq *req;
    int req_index, flags;
    int lod, dyn, cloud;
    int glow;      /* its night lamp's glow + 1, 0 */
    int oset;      /* its set of omni lights */
    int recv_mesh; /* its sphere for the beams, -1 */
    int *mat_ids;  /* each material's block */
    int *path, npath;
    float *lod_c, *msph, *off;
} Adoption;

/* A primitive of the mesh into its batches: its material's, its cell's, once for each way the mesh is drawn. */
static void adopt_prim(const Adoption *a, int i) {
    GmtPrim *prim = &a->mesh->prims[i];
    int mat = -1, pi;
    float cx = 0, cz = 0;
    int v;
    int cell;
    Batch *b;
    const GmtMaterial *sig = 0, *amat = 0;
    int box = 0, score = 0, gsign = 0, livery = 0;
    if (prim->material >= 0 && prim->material < a->mesh->material_count) {
        const GmtMaterial *m = &a->mesh->materials[prim->material];
        mat = a->mat_ids[prim->material];
        if (g_sign_loading) gsign = strcasecmp(m->name, "WCNUMBER") == 0 ? 1 : strcasecmp(m->name, "WCFLAG") == 0 ? 2 : 0;
        if (g_actor_livery) livery = spin_generic_slot(m->name) + 1;
        if (g_actor_livery && !livery && g_test_lv_slot >= 0 && strcasecmp(m->name, g_test_lv_mat) == 0) livery = g_test_lv_slot + 1;
        if (a->req->light && m->seq_count > 1 && m->frames > 1) sig = m;
        else box = pitbox_material(m->name);
        /* spec_circuits 11: an animated map, a steward's lamp; the number pylon's map (its name without extension). */
        if (!sig && !(a->flags & MESH_SKY) && !a->cloud && anim_material(m, a->req)) amat = m;
        if (!sig && !amat && pylon_key()[0]) {
            char k[64], *dot;
            str_copy(k, sizeof(k), m->texture);
            dot = strrchr(k, '.');
            if (dot) *dot = 0;
            score = strcasecmp(k, pylon_key()) == 0;
        }
    }
    if (mat < 0) return;
    for (v = 0; v < prim->vcount; v++) {
        cx += prim->verts[(size_t)v * 8];
        cz += prim->verts[(size_t)v * 8 + 2];
    }
    cx /= (float)prim->vcount;
    cz /= (float)prim->vcount;
    /* An instance with a LOD range gets batches of its own so it switches as one piece.
       A signal lamp stays on its own key so its on/off frame can change without touching the track. */
    cell = (a->flags & MESH_SKY) ? -1 : (a->lod || a->req->pit) ? -2 - a->req_index : cell_of(cx, cz);
    /* A receiver's triangles keep lots of their own (the shadows' pass draws them again, spec_ombres 1.3). */
    if (cell >= 0 && a->req->recv) cell |= (int)a->req->recv << 20;
    if (a->dyn >= 0) cell = -(1 << 22) - a->dyn * 2 - (a->req->recv ? 1 : 0);
    if (sig) {
        cell = -5000 - a->req_index * 16 - prim->material;
    } else if (box && a->dyn < 0) {
        /* A PITBOXnn material keeps batches of its own (per instance and material): a car's map may replace its
           base texture (spec_modeles_voiture 6.4.4). */
        cell = -(1 << 21) - a->req_index * 64 - prim->material;
    }
    /* The sky (spec_ciel): a mesh of an entry (its colours, alpha, uvs or visibility change), one that follows the
       camera otherwise than SKYBOXI's x and z, or a SKYBOXI that is not the game's keeps batches of its own; the
       rest of SKYBOXI shares cell -1. */
    if (a->cloud || (a->req->sky_follow & ~SKY_XZ) || ((a->flags & MESH_SKY) && !a->req->sky_follow) || a->req->sky_dome) cell = -(1 << 23) - a->req_index;
    /* A night lamp's glow keeps batches of its own: shown and hidden with its lamp. A glow mesh with a LOD range has
       them already (its instance's, above), one for each of its meshes: they switch at their own ranges. */
    if (a->glow && a->dyn < 0 && !a->lod) cell = -(1 << 24) - a->glow;
    /* An animated map keeps batches of its own, per instance and material (its counter is the instance's); the
       pylon's too (its map is replaced). */
    if (amat) cell = -(1 << 26) - a->req_index * 64 - prim->material;
    else if (score) cell = -(1 << 27) - a->req_index * 64 - prim->material;
    /* Once for each way the mesh is drawn: the ordinary list, each group that has its instance (spec_scene_reflets 6). */
    for (pi = 0; pi < a->npath; pi++) {
        b = batch_for(a->path[pi] < 0 ? -(1 << 28) - a->req_index : cell, mat, a->dyn >= 0 ? 0 : a->oset, a->path[pi],
                      a->req->region, prim->vcount);
        if (!b) continue;
        if (a->path[pi] < 0) {
            int k;
            for (k = 0; k < 3; k++) b->rs[k] = a->msph[k] - (a->off ? a->off[k] : 0.0f);
            b->rs[3] = a->msph[3];
        }
        {
            int before = b->icount, v0 = b->vcount;
            if (sig) b->tex = texture_for(sig->texture, 0);
            if (amat && !b->anim) banim_make(b, amat, a->req);
            if (score) b->score = 1;
            b->cloud = (uint8_t)a->cloud;
            b->sky_follow = a->req->sky_follow;
            b->sky_dome = a->req->sky_dome;
            b->sky_own = a->req->sky_own;
            b->sky_under = a->req->sky_under;
            if (a->cloud) sky_adopt_batch(b, a->req, prim == &a->mesh->prims[0] ? v0 : -1, a->mesh->materials[prim->material].name);
            batch_append(b, prim, a->off, a->mesh);
            if (a->recv_mesh >= 0 && b->icount > before) {
                /* The stretch of the lot this primitive is: what a beam draws again when the mesh receives it. */
                if (g_recv_range_n >= g_recv_range_cap) {
                    int cap = g_recv_range_cap ? g_recv_range_cap * 2 : 1024;
                    RecvRange *grown = realloc(g_recv_range, (size_t)cap * sizeof(RecvRange));
                    if (grown) {
                        g_recv_range = grown;
                        g_recv_range_cap = cap;
                    }
                }
                if (g_recv_range_n < g_recv_range_cap) {
                    RecvRange *rr = &g_recv_range[g_recv_range_n++];
                    rr->lot = (int)(b - g_batches);
                    rr->first = before;
                    rr->count = b->icount - before;
                    rr->mesh = a->recv_mesh;
                }
            }
            if (box) {
                b->pitbox = (uint8_t)box;
                g_box_mat[box - 1] = 1;
            }
            if (gsign) b->gsign = (uint8_t)gsign;
            if (livery) b->livery = (uint8_t)livery;
            b->pit = a->req->pit;
            b->vis = a->req->vis;
            b->recv = a->req->recv;
            b->dyn = a->dyn >= 0 ? a->dyn + 1 : 0;
            b->glow = a->glow;
            if (sig && !b->sig_n) {
                int n = sig->seq_count > 8 ? 8 : sig->seq_count;
                int k;
                b->sig_kind = (uint8_t)a->req->light;
                b->sig_n = (uint8_t)n;
                for (k = 0; k < n; k++) b->sig[k] = sig->seq[k];
                b->sig_tex[0] = texture_for(sig->texture, 0);
                b->sig_tex[1] = texture_for(sig->texture, 1);
                if (!b->sig_tex[1]) b->sig_tex[1] = b->sig_tex[0];
            }
            if (a->lod) {
                b->lod = 1;
                memcpy(b->lod_c, a->lod_c, sizeof(b->lod_c));
                b->lod_in2 = a->req->lod_in > 0.0f ? a->req->lod_in * a->req->lod_in : 0.0f;
                b->lod_out2 = a->req->lod_out > 0.0f ? a->req->lod_out * a->req->lod_out : 1e30f;
            }
        }
    }
}

void adopt(GmtMesh *mesh, const MeshReq *req, int req_index) {
    Adoption a;
    int *mat_ids;
    int flags = req->flags;
    /* A mesh loaded as a shadow's alone (a ShadowObject without collision): its materials are not the scene's, but for
       the base map of a TEXTURE caster. */
    int shadow_only = req->cast == 2 && !(flags & (MESH_HAT | MESH_COLL)) && req->obj_type < 0;
    int lod = !(flags & MESH_SKY) && (req->lod_in > 0.0f || req->lod_out > 0.0f);
    int dyn = req->dyn;
    float lod_c[3] = {0, 0, 0}, cg[3], *off = 0, msph[4] = {0, 0, 0, 0};
    int i, recv_mesh = -1, oset = 0, glow = 0, path[SCG_PATHS], npath;
    /* The sky's entries (spec_ciel 3, 4): the instances J colours, the clouds, the domes, CLOUDY, and what is shown or
       hidden with a cloud: batches of their own (sky_resolve gave the roles). */
    int cloud = req->sky_own >= 0 || req->sky_under >= 0;
    {
        /* The instance's pose given by Pos / Orient replaces the GMT's own (spec_scene_reflets 2; installed: skies only). */
        float mv[12];
        if (req_move(req, mesh, mv)) mesh_move(mesh, mv);
    }
    sinst_place(req->inst, req_index, mesh->origin);
    if (((g_cur_trigger & TRIGGER_PITOUT) && !(g_exit_have & 1)) || (req->light == 2 && !(g_exit_have & 2))) {
        /* The pit exit's two objects of Autopit's hold under red (spec_stands 8.6): the XPITOUT instance and the exit's
           light, each at its instance's place (its first mesh's pivot). */
        int k2 = (g_cur_trigger & TRIGGER_PITOUT) && !(g_exit_have & 1) ? 0 : 1;
        memcpy(g_exit_obj[k2], mesh->origin, sizeof(g_exit_obj[k2]));
        g_exit_have |= 1 << k2;
    }
    /* A group's instance (spec_scene_reflets 6): its vertices make the group's bounds; a mesh read for that alone stops. */
    scg_points(mesh, req->inst);
    if (req->bounds_only) return;
    if ((req->special2 > 0 || req->light == 1) && g_sounder_count < SOUNDERS) adopt_sounder(mesh, req);
    if (req->obj_type >= 0) {
        dyn = adopt_object(mesh, req, cg);
        if (dyn < 0) return;
        off = cg;
        lod = 0;
    } else if (dyn >= 0) {
        adopt_dyn_mesh(mesh, req, &g_dyn[dyn], lod);
        lod = 0;
    }
    if (lod) lod_centre(mesh, lod_c);
    /* The block of each material, for this call (an adoption can adopt another mesh: the sky's). */
    if (!mat_tables(mesh->material_count)) return;
    mat_ids = malloc((size_t)(mesh->material_count > 0 ? mesh->material_count : 1) * sizeof(int));
    if (!mat_ids) return;
    g_cur_mats = mesh->material_count;
    for (i = 0; i < mesh->material_count; i++) {
        int unmade = shadow_only && !req->shadow.texture && !g_cur_trigger;
        mat_ids[i] = unmade ? -1 : mat_for(&mesh->materials[i], req->depth_push);
        /* Every material of the scene gets its block (spec_circuits 3.3); triangles keep their material's. */
        g_cur_ter[i] = terrain_for(mesh->materials[i].name);
    }
    if (req->cast) caster_add(mesh, req, mat_ids, dyn, off);
    sky_adopt(mesh, req, mat_ids);
    /* The scene's omni lights (spec_eclairage 2): a mesh that asks for them (GMT flag 0x4000000) and that some light can
       reach keeps its set; a Dyn takes its list at each view from its sphere; a glow (NIGHTLIGHT<suffix>GLOW and what is
       in it) is drawn while its lamp is on (spec 5). The sky's meshes, drawn about the camera, take none. */
    if (omni_count() > 0 && (mesh->flags & 0x4000000u) && !(flags & (MESH_SKY | MESH_HIDDEN)) && !cloud) {
        if (dyn >= 0) g_dyn[dyn].omni = 1;
        else oset = oset_for(mesh, req, lod, lod_c);
    }
    if (req->glow[0]) glow = omni_glow_lamp(req->glow) + 1;
    if (dyn < 0 && !(flags & (MESH_SKY | MESH_HIDDEN)) && !cloud && !port_on(PORT_BEAM_PIECES))
        recv_mesh = adopt_receiver(mesh);
    /* The game's search grid (spec_collisions_joueur 25): the box of the instance's meshes of the highest level, and a
       fixed collision instance's entry (its first mesh's sphere). */
    sg_mesh(mesh, req);
    /* The game geometry first, and whatever the lots below answer. */
    if (!req->moveable && (flags & (MESH_HAT | MESH_COLL) || g_cur_trigger)) {
        g_cur_ci = sg_ci_of(req->inst);
        tri_append_mesh(mesh, flags, req->mesh_index);
        g_cur_ci = -1;
        for (i = 0; i < mesh->prim_count; i++) g_cc.got += (unsigned)(mesh->prims[i].icount / 3);
    }
    if (flags & MESH_HIDDEN) {
        free(mat_ids);
        return;
    }
    npath = scg_paths(req->inst, path);
    /* A Reflect mesh (its MeshFile line's Reflect=True: the mask 0x8000000 of the mappers) of a mapper's Reflector
       instance: drawn into that mapper's map too (spec_scene_reflets 5.4), in lots of its own, its sphere tested alone
       (the game tests each mesh's). */
    if (g_rmap_n && (req->reflect > 0 || g_rmap_test)) {
        int had = npath;
        npath += rmap_paths(req->inst, path + npath, SCG_PATHS - npath);
        if (npath > had) mesh_sphere(mesh, msph);
    }
    a = (Adoption){.mesh = mesh, .req = req, .req_index = req_index, .flags = flags, .lod = lod, .dyn = dyn, .cloud = cloud,
                   .glow = glow, .oset = oset, .recv_mesh = recv_mesh, .mat_ids = mat_ids, .path = path, .npath = npath,
                   .lod_c = lod_c, .msph = msph, .off = off};
    for (i = 0; i < mesh->prim_count; i++) adopt_prim(&a, i);
    free(mat_ids);
}

static int opaque(const Batch *b) {
    return !g_mats[b->mat].r.blend;
}

static int merge_block(int cell) {
    return ((cell & 1023) >> MERGE_SHIFT) | (((cell >> 10) >> MERGE_SHIFT) << 10);
}

/* Small opaque batches join the first batch of the same material in their 4x4-cell block: one draw instead of many
   tiny ones. */
static void merge_small(void) {
    int i;
    /* Where each merged lot went, and at which index of the other (the beams' stretches follow, RecvRange). */
    int *recv_to = g_recv_range_n ? malloc((size_t)g_batch_count * sizeof(int)) : 0;
    int *recv_add = g_recv_range_n ? malloc((size_t)g_batch_count * sizeof(int)) : 0;
    if (!recv_to || !recv_add) {
        free(recv_to);
        free(recv_add);
        recv_to = recv_add = 0;
        g_recv_range_n = 0;
    }
    for (i = 0; recv_to && i < g_batch_count; i++) {
        recv_to[i] = i;
        recv_add[i] = 0;
    }
    for (i = 0; i < g_slot_cap; i++) {
        g_batch_slots[i] = -1;
    }
    for (i = 0; i < g_batch_count; i++) {
        Batch *b = &g_batches[i];
        int block;
        unsigned h;
        int probes;
        /* A lot lit by its own set of omni lights stays apart (its list is its own, spec_eclairage 2). */
        if (g_mats[b->mat].r.sky || b->lod || b->pit || b->tex || b->pitbox || b->oset || b->scg || b->region ||
            b->cell < 0 || !opaque(b) || !b->icount || b->vcount >= MERGE_SMALL) {
            continue;
        }
        block = merge_block(b->cell);
        h = batch_hash(block, b->mat) & (unsigned)(g_slot_cap - 1);
        for (probes = 0; probes < g_slot_cap; probes++, h = (h + 1) & (unsigned)(g_slot_cap - 1)) {
            Batch *into;
            size_t stride;
            int k;
            if (g_batch_slots[h] < 0) {
                g_batch_slots[h] = i;
                break;
            }
            into = &g_batches[g_batch_slots[h]];
            if (merge_block(into->cell) != block || into->mat != b->mat || into->oset != b->oset) {
                continue;
            }
            if (into->vcount + b->vcount > 65535) {
                g_batch_slots[h] = i;
                break;
            }
            stride = (size_t)rvert_stride(&g_mats[b->mat].r);
            if (into->vcount + b->vcount > into->vcap) {
                int cap = into->vcount + b->vcount;
                uint8_t *grown = lot_realloc(into->data, (size_t)into->vcap * stride, (size_t)into->vcount * stride, (size_t)cap * stride);
                if (!grown) {
                    /* No room to merge: the lot stays on its own. */
                    g_batch_slots[h] = i;
                    break;
                }
                into->data = grown;
                into->vcap = cap;
            }
            if (into->icount + b->icount > into->icap) {
                int cap = into->icount + b->icount;
                uint16_t *grown = lot_realloc(into->idx, (size_t)into->icap * sizeof(uint16_t), (size_t)into->icount * sizeof(uint16_t),
                                              (size_t)cap * sizeof(uint16_t));
                if (!grown) {
                    g_batch_slots[h] = i;
                    break;
                }
                into->idx = grown;
                into->icap = cap;
            }
            memcpy(into->data + (size_t)into->vcount * stride, b->data, (size_t)b->vcount * stride);
            for (k = 0; k < b->icount; k++) {
                into->idx[into->icount + k] = (uint16_t)(b->idx[k] + into->vcount);
            }
            /* The beams' stretches of the lot follow it into the other (RecvRange), once all are merged. */
            if (recv_to) {
                recv_to[i] = g_batch_slots[h];
                recv_add[i] = into->icount;
            }
            for (k = 0; k < 3; k++) {
                if (b->lo[k] < into->lo[k]) into->lo[k] = b->lo[k];
                if (b->hi[k] > into->hi[k]) into->hi[k] = b->hi[k];
            }
            into->vcount += b->vcount;
            into->icount += b->icount;
            lot_free_sized(b->data, (size_t)b->vcap * stride);
            lot_free_sized(b->idx, (size_t)b->icap * sizeof(uint16_t));
            b->data = 0;
            b->idx = 0;
            b->vcount = b->icount = 0;
            break;
        }
    }
    for (i = 0; recv_to && i < g_recv_range_n; i++) {
        RecvRange *rr = &g_recv_range[i];
        rr->first += recv_add[rr->lot];
        rr->lot = recv_to[rr->lot];
    }
    free(recv_to);
    free(recv_add);
}

/* ~Merge LOD Lots (port.h; PORTING "Large scenes: regions, shared meshes, scaled instances and height grids"): a mesh
   with a LOD range keeps lots of its own (its LOD is its own), so a scene of many small placed models has as many lots
   a frame to test and join. Here the lots of such meshes that share a cell (their LOD centre's), a LOD range, a
   material and VisGroups become one lot; each mesh's stretch of it stays a member with its own LOD centre, so that
   what is drawn is the same: a lot whose members' centres all lie within (or all beyond) the range is drawn whole (or
   not at all), one straddling it has each member tested as its mesh was (visible_sides, LOT_SPLIT). Only opaque and
   alpha-tested lots (the depth test makes their order moot) of the ordinary list, with no lamp, map, group, omni set,
   receiver or pit of their own. */
LotMember *g_member;
int g_member_count;

static int lod_lot_mergeable(const Batch *b) {
    int cls;
    if (!b->lod || !b->icount || b->given_up || b->recv || b->dyn || b->pit || b->tex || b->pitbox || b->oset || b->scg)
        return 0;
    if (b->cloud || b->glow || b->anim || b->score || b->sig_n || b->gsign || b->livery || b->sky_follow || b->sky_dome)
        return 0;
    cls = order_class(b);
    return cls == ORD_OPAQUE || cls == ORD_TESTED;
}

static unsigned float_bits(float f) {
    unsigned u;
    memcpy(&u, &f, sizeof(u));
    return u;
}

static unsigned lod_lot_key(int cell, const Batch *b) {
    return batch_hash(cell, b->mat) ^ float_bits(b->lod_in2) * 2246822519u ^ float_bits(b->lod_out2) * 3266489917u ^
           b->vis * 668265263u ^ (unsigned)b->region * 374761393u;
}

/* merge_lod_lots' tables, one entry a lot (lod_lot_groups). */
typedef struct LodGroups {
    int *group, *next, *tail, *cell, *count, *verts, *idx;
} LodGroups;

static int lod_lot_same(const Batch *a, int cell_a, const Batch *b, int cell_b) {
    return cell_a == cell_b && a->mat == b->mat && a->lod_in2 == b->lod_in2 && a->lod_out2 == b->lod_out2 &&
           a->vis == b->vis && a->region == b->region;
}

/* The groups: group[i] the lot that lot i joins (itself for the first of a group), -1 for a lot that stays apart;
   next[i] the group's following lot (-1 at its end); a group is closed at 65,535 vertices (16-bit indices) and the
   next lot of its key opens another. count[g], verts[g] and idx[g]: a group's lots, vertices and indices. */
static void lod_lot_groups(LodGroups *g) {
    int i;
    for (i = 0; i < g_slot_cap; i++) g_batch_slots[i] = -1;
    for (i = 0; i < g_batch_count; i++) {
        const Batch *b = &g_batches[i];
        unsigned h;
        g->group[i] = g->next[i] = -1;
        g->count[i] = 0;
        if (!lod_lot_mergeable(b)) continue;
        g->cell[i] = cell_of(b->lod_c[0], b->lod_c[2]);
        for (h = lod_lot_key(g->cell[i], b) & (unsigned)(g_slot_cap - 1);; h = (h + 1) & (unsigned)(g_slot_cap - 1)) {
            int into = g_batch_slots[h];
            if (into >= 0 && !lod_lot_same(&g_batches[into], g->cell[into], b, g->cell[i])) continue;
            if (into < 0 || g->verts[into] + b->vcount > 65535) {
                g_batch_slots[h] = into = i;
                g->verts[i] = g->idx[i] = 0;
            } else {
                g->next[g->tail[into]] = i;
            }
            g->group[i] = into;
            g->tail[into] = i;
            g->count[into]++;
            g->verts[into] += b->vcount;
            g->idx[into] += b->icount;
            break;
        }
    }
}

/* Lot b's vertices and indices after those of `into`, as one more member of it. */
static void lod_lot_join(Batch *into, Batch *b) {
    size_t stride = (size_t)rvert_stride(&g_mats[b->mat].r);
    LotMember *m = &g_member[into->mem + into->mem_n++];
    int k;
    memcpy(m->c, b->lod_c, sizeof(m->c));
    for (k = 0; k < 3; k++) {
        m->box.c[k] = (b->lo[k] + b->hi[k]) * 0.5f;
        m->box.e[k] = (b->hi[k] - b->lo[k]) * 0.5f;
    }
    m->first = into->icount;
    m->count = b->icount;
    if (b == into) return;
    memcpy(into->data + (size_t)into->vcount * stride, b->data, (size_t)b->vcount * stride);
    for (k = 0; k < b->icount; k++) into->idx[into->icount + k] = (uint16_t)(b->idx[k] + into->vcount);
    for (k = 0; k < 3; k++) {
        if (b->lo[k] < into->lo[k]) into->lo[k] = b->lo[k];
        if (b->hi[k] > into->hi[k]) into->hi[k] = b->hi[k];
    }
    into->vcount += b->vcount;
    into->icount += b->icount;
    lot_free_sized(b->data, (size_t)b->vcap * stride);
    lot_free_sized(b->idx, (size_t)b->icap * sizeof(uint16_t));
    b->data = 0;
    b->idx = 0;
    b->vcount = b->icount = 0;
}

/* Room in the group's first lot for all its members' vertices and indices; 0 when the heap has none (the group's lots
   then stay apart). */
static int lod_lot_room(Batch *into, int verts, int idx) {
    size_t stride = (size_t)rvert_stride(&g_mats[into->mat].r), two = sizeof(uint16_t);
    if (verts > into->vcap) {
        uint8_t *grown = lot_realloc(into->data, (size_t)into->vcap * stride, (size_t)into->vcount * stride,
                                     (size_t)verts * stride);
        if (!grown) return 0;
        into->data = grown;
        into->vcap = verts;
    }
    if (idx > into->icap) {
        uint16_t *grown = lot_realloc(into->idx, (size_t)into->icap * two, (size_t)into->icount * two,
                                      (size_t)idx * two);
        if (!grown) return 0;
        into->idx = grown;
        into->icap = idx;
    }
    return 1;
}

/* A group's lots joined into its first, one group after the other (the heap holds one group's room at a time), and
   the members' centres' box that visible_sides tests first; 0 when the heap had no room (the lots stay apart). */
static int lod_group_join(Batch *into, const LodGroups *g, int first, int *member_at) {
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    int j, m, a;
    if (!lod_lot_room(into, g->verts[first], g->idx[first])) return 0;
    into->mem = *member_at;
    into->mem_n = 0;
    *member_at += g->count[first];
    for (j = first; j >= 0; j = g->next[j]) lod_lot_join(into, &g_batches[j]);
    for (m = 0; m < into->mem_n; m++) {
        for (a = 0; a < 3; a++) {
            if (g_member[into->mem + m].c[a] < lo[a]) lo[a] = g_member[into->mem + m].c[a];
            if (g_member[into->mem + m].c[a] > hi[a]) hi[a] = g_member[into->mem + m].c[a];
        }
    }
    for (a = 0; a < 3; a++) {
        into->lod_c[a] = 0.5f * (lo[a] + hi[a]);
        into->lod_e[a] = 0.5f * (hi[a] - lo[a]);
    }
    return 1;
}

/* Why a lot of the draw order stays a lot of its own after merge_lod_lots, the first reason of each (the log's "track
   lots apart" line: what a scene's maker can change to have fewer lots a frame). */
enum {
    APART_NO_LOD, APART_ALONE, APART_ALONE_BY_RANGE, APART_BLENDED, APART_LIGHTS, APART_MAP, APART_GROUP,
    APART_RECEIVER, APART_OTHER, APART_KINDS
};

static int lod_lot_apart_reason(const Batch *b) {
    if (!b->lod) return APART_NO_LOD;
    if (b->recv) return APART_RECEIVER;
    if (b->oset || b->glow) return APART_LIGHTS;
    if (b->tex || b->anim || b->score || b->sig_n || b->gsign || b->livery) return APART_MAP;
    if (b->scg) return APART_GROUP;
    if (lod_lot_mergeable(b)) return APART_ALONE;
    if (!b->given_up && !b->pit && !b->pitbox && !b->cloud && !b->sky_dome) return APART_BLENDED;
    return APART_OTHER;
}

/* The lots of the draw order that merge_lod_lots left apart, counted by reason; an alone lot whose cell, material and
   VisGroups another alone lot shares (a partner but for the LOD range) counted apart. */
static void lod_lots_apart_log(const LodGroups *g) {
    int n[APART_KINDS] = {0}, i, cap = 16, total = 0;
    unsigned *slot;
    char line[400];
    while (cap < 2 * g_batch_count) cap *= 2;
    slot = calloc((size_t)cap, sizeof(unsigned));
    for (i = 0; i < g_batch_count; i++) {
        const Batch *b = &g_batches[i];
        int why;
        if (!b->icount || b->dyn || b->sky_follow || (g->group[i] == i && g->count[i] > 1 && b->mem_n)) continue;
        why = lod_lot_apart_reason(b);
        if (why == APART_ALONE && slot) {
            unsigned key = (unsigned)g->cell[i] * 2654435761u ^ (unsigned)b->mat * 40503u ^ b->vis * 668265263u;
            unsigned h = key & (unsigned)(cap - 1), mark = key | 1u;
            while (slot[h] && slot[h] != mark) h = (h + 1) & (unsigned)(cap - 1);
            if (slot[h]) why = APART_ALONE_BY_RANGE;
            slot[h] = mark;
        }
        n[why]++;
        total++;
    }
    free(slot);
    snprintf(line, sizeof(line),
             "track lots apart: %d (without a LOD range %d, alone in their cell and material %d, alone by their LOD "
             "range %d, blended or sky %d, lit by lamps %d, with a map of their own %d, in a group %d, shadow "
             "receivers %d, other %d)",
             total, n[APART_NO_LOD], n[APART_ALONE], n[APART_ALONE_BY_RANGE], n[APART_BLENDED], n[APART_LIGHTS],
             n[APART_MAP], n[APART_GROUP], n[APART_RECEIVER], n[APART_OTHER]);
    glview_log(line);
}

static void merge_lod_lots(void) {
    LodGroups g;
    int *all = malloc((size_t)(g_batch_count + 1) * 7 * sizeof(int)), i, k = 0, lots = 0, made = 0;
    char line[200];
    if (!all) return;
    g.group = all;
    g.next = g.group + g_batch_count + 1;
    g.tail = g.next + g_batch_count + 1;
    g.cell = g.tail + g_batch_count + 1;
    g.count = g.cell + g_batch_count + 1;
    g.verts = g.count + g_batch_count + 1;
    g.idx = g.verts + g_batch_count + 1;
    lod_lot_groups(&g);
    for (i = 0; i < g_batch_count; i++) {
        if (g.group[i] == i && g.count[i] > 1) g_member_count += g.count[i];
    }
    g_member = g_member_count ? malloc((size_t)g_member_count * sizeof(LotMember)) : 0;
    if (!g_member) g_member_count = 0;
    for (i = 0; g_member && i < g_batch_count; i++) {
        if (g.group[i] != i || g.count[i] < 2 || !lod_group_join(&g_batches[i], &g, i, &k)) continue;
        lots += g.count[i];
        made++;
    }
    lod_lots_apart_log(&g);
    free(all);
    snprintf(line, sizeof(line),
             "track LOD lots: %d lots of meshes with a LOD range made %d (~Merge LOD Lots), %d members", lots, made, k);
    glview_log(line);
}

int *g_sig_lot, g_sig_lot_n, *g_lamp_lot, g_lamp_lot_n;

static int lamp_lot(const Batch *b) {
    return b->anim && g_banim[b->anim - 1].lamp;
}

/* The lists of the lots each frame visits by themselves (track_internal.h). */
void frame_lots_make(void) {
    int i, sig = 0, lamp = 0;
    for (i = 0; i < g_batch_count; i++) {
        sig += g_batches[i].sig_n != 0;
        lamp += lamp_lot(&g_batches[i]);
    }
    g_sig_lot = sig ? xmalloc((size_t)sig * sizeof(int)) : 0;
    g_lamp_lot = lamp ? xmalloc((size_t)lamp * sizeof(int)) : 0;
    g_sig_lot_n = g_lamp_lot_n = 0;
    for (i = 0; i < g_batch_count; i++) {
        if (g_batches[i].sig_n) g_sig_lot[g_sig_lot_n++] = i;
        if (lamp_lot(&g_batches[i])) g_lamp_lot[g_lamp_lot_n++] = i;
    }
}

/* What merge_lod_lots and frame_lots_make made, freed at the track's unload. */
void merged_lots_free(void) {
    free(g_member);
    free(g_sig_lot);
    free(g_lamp_lot);
    g_member = 0;
    g_sig_lot = g_lamp_lot = 0;
    g_member_count = g_sig_lot_n = g_lamp_lot_n = 0;
}

int order_class(const Batch *b) {
    const RMat *r = &g_mats[b->mat].r;
    if (r->sky) return r->blend ? ORD_SKY_BLEND : ORD_SKY;
    switch (r->bucket) {
    case 4: return ORD_B4;
    case 5:
    case 6: return ORD_B5;
    case 7: return ORD_B7;
    default: return r->test ? ORD_TESTED : ORD_OPAQUE;
    }
}

int by_program(const void *a, const void *b) {
    const Batch *x = &g_batches[*(const int *)a], *y = &g_batches[*(const int *)b];
    int px = g_mats[x->mat].r.prog, py = g_mats[y->mat].r.prog;
    if (px != py) return px < py ? -1 : 1;
    if (x->mat != y->mat) return x->mat < y->mat ? -1 : 1;
    return *(const int *)a - *(const int *)b;
}

static void build_order(void) {
    int count[ORD_COUNT] = {0};
    int fill[ORD_COUNT];
    int i, k;
    g_order = xmalloc((size_t)(g_batch_count + 1) * sizeof(int));
    for (i = 0; i < g_batch_count; i++) {
        if (g_batches[i].icount && !g_batches[i].dyn && !g_batches[i].sky_follow) count[order_class(&g_batches[i])]++;
    }
    g_order_start[0] = 0;
    for (k = 0; k < ORD_COUNT; k++) {
        g_order_start[k + 1] = g_order_start[k] + count[k];
        fill[k] = g_order_start[k];
    }
    for (i = 0; i < g_batch_count; i++) {
        if (g_batches[i].icount && !g_batches[i].dyn && !g_batches[i].sky_follow) g_order[fill[order_class(&g_batches[i])]++] = i;
    }
    for (k = 0; k < ORD_COUNT; k++) {
        if (count[k] > 1) qsort(g_order + g_order_start[k], (size_t)count[k], sizeof(int), by_program);
    }
    /* The batches drawn with a matrix, by their Dyn. */
    g_dyn_batch = xmalloc((size_t)(g_batch_count + 1) * sizeof(int));
    for (k = 0; k < g_dyn_count; k++) g_dyn[k].count = 0;
    for (i = 0; i < g_batch_count; i++) {
        if (g_batches[i].icount && g_batches[i].dyn) g_dyn[g_batches[i].dyn - 1].count++;
    }
    for (k = 0, i = 0; k < g_dyn_count; k++) {
        g_dyn[k].first = i;
        i += g_dyn[k].count;
        g_dyn[k].count = 0;
    }
    for (i = 0; i < g_batch_count; i++) {
        Dyn *d;
        if (!g_batches[i].icount || !g_batches[i].dyn) continue;
        d = &g_dyn[g_batches[i].dyn - 1];
        g_dyn_batch[d->first + d->count++] = i;
    }
    /* SKYBOXI and its children, drawn where the camera puts them (spec_ciel 2.2, 2.3). */
    sky_list_build();
}

/* The fixed scene's batches into chunks, walking the draw order: the batches of a material follow each other there
   (by program, then material), so each chunk holds one material's batches in their drawing order. */
static unsigned g_ck_undrawn; /* chunks the heap had no room to put together: their lots are not drawn */

static size_t pack_chunks(void) {
    int total = g_order_start[ORD_COUNT], i = 0, at = 0, k;
    size_t bytes = 0, n_idx = 0;
    /* Test word "chunkv=N" (vita3k.txt): chunks of at most N vertices. */
    int vcap = glview_compat_value("chunkv", 65535);
    if (vcap < 1 || vcap > 65535) vcap = 65535;
    memset(&g_ck, 0, sizeof(g_ck));
    for (k = 0; k < total; k++) n_idx += (size_t)g_batches[g_order[k]].icount;
    /* The indices of every lot, kept for the draws. Drawing, not game geometry, but nothing is drawn without them:
       when the heap has no room, lots are given up (not drawn) until they fit, instead of the program stopping
       (xmalloc did, seen in Vita3K with heaphog=56000: "OUT OF MEMORY ... 2948 KiB"). */
    mem_set_relief(lots_give_up);
    g_lot_idx = mem_must((n_idx + 1) * sizeof(uint16_t), "the indices of the track's lots");
    mem_set_relief(0);
    if (!g_lot_idx) g_lot_idx = xmalloc(sizeof(uint16_t));
    g_chunk_vbo = xmalloc((size_t)(total + 1) * sizeof(unsigned));
    g_chunk_ibo = xmalloc((size_t)(total + 1) * sizeof(unsigned));
    g_piece_count = 1; /* 0 is "none" */
    g_chunk_count = 0;
    while (i < total) {
        int mat = g_batches[g_order[i]].mat, j = i, vsum = 0, isum = 0, v = 0, start = at, c, n;
        size_t stride = (size_t)rvert_stride(&g_mats[mat].r);
        uint8_t *vd;
        while (j < total && g_batches[g_order[j]].mat == mat && vsum + g_batches[g_order[j]].vcount <= vcap) {
            vsum += g_batches[g_order[j]].vcount;
            isum += g_batches[g_order[j]].icount;
            j++;
        }
        if (j == i) {
            vsum = g_batches[g_order[i]].vcount;
            isum = g_batches[g_order[i]].icount;
            j = i + 1;
        }
        /* From the lots' block when it has room (the lots already packed have left it), else the heap. */
        vd = lot_realloc(0, 0, 0, (size_t)vsum * stride + 1);
        /* Below the heap's floor when it must be; without room the chunk's lots are not drawn (it was an abort). */
        if (!vd) vd = malloc((size_t)vsum * stride + 1);
        if (!vd) g_ck_undrawn++;
        c = g_chunk_count++;
        if (vsum > g_ck.vmax) g_ck.vmax = vsum;
        if (isum > g_ck.imax) g_ck.imax = isum;
        for (k = i; k < j; k++) {
            Batch *x = &g_batches[g_order[k]];
            if (vd && x->vcount) memcpy(vd + (size_t)v * stride, x->data, (size_t)x->vcount * stride);
            if (x->vcount > g_ck.batch_vmax) g_ck.batch_vmax = x->vcount;
            for (n = 0; n < x->icount; n++) {
                int ix = (int)x->idx[n] + v;
                if (ix > g_ck.idx_max) g_ck.idx_max = ix;
                if ((int)x->idx[n] >= x->vcount || ix >= vsum || ix > 65535) g_ck.idx_bad++;
                g_lot_idx[at + n] = (uint16_t)ix;
            }
            x->chunk = c;
            x->first = at - start;
            x->cpu = at;
            x->vlo = v;
            x->piece = x->piece_n = 0;
            if (x->icount >= 3 * PIECE_IDX) {
                /* Its pieces, from the vertices still at hand (positions lead each vertex, rvert_write). */
                int pn = (x->icount + PIECE_IDX - 1) / PIECE_IDX, p;
                if (g_piece_count + pn > g_piece_cap) {
                    int cap = (g_piece_cap ? g_piece_cap * 2 : 4096) + pn;
                    Piece *np = realloc(g_piece, (size_t)cap * sizeof(Piece));
                    if (np) {
                        g_piece = np;
                        g_piece_cap = cap;
                    }
                }
                if (g_piece_count + pn <= g_piece_cap) {
                    x->piece = g_piece_count;
                    x->piece_n = pn;
                    g_piece_count += pn;
                    for (p = 0; p < pn; p++) {
                        int i0 = p * PIECE_IDX, i1 = i0 + PIECE_IDX < x->icount ? i0 + PIECE_IDX : x->icount, a, q;
                        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
                        Piece *pc = &g_piece[x->piece + p];
                        for (q = i0; q < i1; q++) {
                            const float *pos = (const float *)(const void *)(x->data + (size_t)x->idx[q] * stride);
                            for (a = 0; a < 3; a++) {
                                if (pos[a] < lo[a]) lo[a] = pos[a];
                                if (pos[a] > hi[a]) hi[a] = pos[a];
                            }
                        }
                        for (a = 0; a < 3; a++) {
                            pc->c[a] = 0.5f * (lo[a] + hi[a]);
                            /* A hair more than half the span: the centre's rounding never leaves a vertex outside. */
                            pc->e[a] = 0.5f * (hi[a] - lo[a]) * 1.0001f + 1e-4f;
                        }
                    }
                }
            }
            at += x->icount;
            v += x->vcount;
            lot_free_sized(x->data, (size_t)x->vcap * stride);
            lot_free_sized(x->idx, (size_t)x->icap * sizeof(uint16_t));
            x->data = 0;
            x->idx = 0;
        }
        g_chunk_vbo[c] = g_chunk_ibo[c] = 0;
        if (vd) {
            g_chunk_vbo[c] = gfx_buf_new();
            n = gfx_buf_data(g_chunk_vbo[c], GFX_VERTICES, (size_t)vsum * stride, vd, 0, "track chunk vertices");
            g_chunk_ibo[c] = gfx_buf_new();
            if (n) n = gfx_buf_data(g_chunk_ibo[c], GFX_INDICES, (size_t)isum * sizeof(uint16_t), g_lot_idx + start, 0, "track chunk indices");
            if (n) {
                glview_check_indices(g_lot_idx + start, isum, vsum);
                scene_cache_add(g_chunk_vbo[c], GFX_VERTICES);
                scene_cache_add(g_chunk_ibo[c], GFX_INDICES);
            } else {
                /* No GPU memory left: the chunk's lots are not drawn (draw_range skips a chunk without buffers). */
                gfx_buf_free(&g_chunk_vbo[c]);
                gfx_buf_free(&g_chunk_ibo[c]);
            }
            lot_free_sized(vd, (size_t)vsum * stride + 1);
        }
        bytes += (size_t)vsum * stride + (size_t)isum * 2;
        i = j;
    }
    for (k = 0; k < RUN_RING; k++) {
        /* vitaGL's uncached GPU heaps (RAM, else CDRAM): never the newlib heap, which the CPU caches. */
        int room = port_value(PORT_LOT_RUN_LIST) > 0.0f ? (int)port_value(PORT_LOT_RUN_LIST) * 1024 : RUN_ROOM_START;
        if (g_run_mem[k]) continue;
        g_run_mem[k] = gfx_block_new((size_t)room * sizeof(uint16_t));
        if (g_run_mem[k]) glview_mem_block(g_run_mem[k], (size_t)room * sizeof(uint16_t));
        g_run_room[k] = g_run_mem[k] ? room : 0;
    }
    if (!g_run_ibo) g_run_ibo = gfx_buf_new();
    g_run_frame = ~0u;
    /* A material's visible stretches: at most every batch whole or every piece or member of every batch. */
    g_vis = xmalloc((size_t)(total + g_piece_count + g_member_count + 1) * sizeof(Range));
    {
        char line[160];
        snprintf(line, sizeof(line), "track pieces: %d of %d indices each for the batches of %d indices and more (%u KiB)",
                 g_piece_count - 1, PIECE_IDX, 3 * PIECE_IDX, (unsigned)((size_t)g_piece_count * sizeof(Piece) / 1024u));
        glview_log(line);
    }
    return bytes;
}

static int recv_range_cmp(const void *a, const void *b) {
    const RecvRange *x = a, *y = b;
    if (x->lot != y->lot) return x->lot < y->lot ? -1 : 1;
    return x->first < y->first ? -1 : x->first > y->first;
}

/* The beams' stretches sorted by lot, then in the lot's order; each lot's own. */
static void recv_ranges_by_lot(void) {
    int i;
    for (i = 0; i < g_batch_count; i++) g_batches[i].brecv = g_batches[i].brecv_n = 0;
    if (g_recv_range_n > 1) qsort(g_recv_range, (size_t)g_recv_range_n, sizeof(RecvRange), recv_range_cmp);
    for (i = 0; i < g_recv_range_n; i++) {
        Batch *b = &g_batches[g_recv_range[i].lot];
        if (!b->brecv_n) b->brecv = i;
        b->brecv_n++;
    }
}

void upload_batches(void) {
    int i, k, sky;
    size_t bytes = 0;
    int nomerge = (glview_compat_flags() & GLVIEW_TEST_NOMERGE) != 0;
    if (!nomerge) merge_small();
    if (!nomerge && port_on(PORT_MERGE_LOD_LOTS)) merge_lod_lots();
    frame_lots_make();
    for (i = 0; i < g_batch_count; i++) {
        Batch *b = &g_batches[i];
        b->chunk = -1;
        if (!b->icount) {
            lot_free_sized(b->data, (size_t)b->vcap * (size_t)rvert_stride(&g_mats[b->mat].r));
            lot_free_sized(b->idx, (size_t)b->icap * sizeof(uint16_t));
            b->data = 0;
            b->idx = 0;
            continue;
        }
        for (k = 0; k < 3; k++) {
            b->c[k] = (b->lo[k] + b->hi[k]) * 0.5f;
            b->e[k] = (b->hi[k] - b->lo[k]) * 0.5f;
        }
    }
    build_order();
    recv_ranges_by_lot();
    draw_cells_make();
    /* "nomerge" (vita3k.txt, tests): every lot keeps buffers of its own and is drawn alone. */
    if (nomerge) memset(&g_ck, 0, sizeof(g_ck));
    else bytes = pack_chunks();
    for (i = 0; i < g_batch_count; i++) {
        /* The batches drawn with a Dyn's matrix keep their own buffers. */
        Batch *b = &g_batches[i];
        size_t stride = (size_t)rvert_stride(&g_mats[b->mat].r);
        if (!b->icount || b->chunk >= 0 || !b->data) continue;
        g_ck.own++;
        b->vbo = gfx_buf_new();
        /* A batch the sky writes again keeps its vertices (spec_ciel 3.1, 4). */
        sky = sky_keep(b, stride);
        k = gfx_buf_data(b->vbo, GFX_VERTICES, (size_t)b->vcount * stride, b->data, sky, "track lot vertices");
        b->ibo = gfx_buf_new();
        if (k) k = gfx_buf_data(b->ibo, GFX_INDICES, (size_t)b->icount * sizeof(uint16_t), b->idx, 0, "track lot indices");
        if (k) {
            glview_check_indices(b->idx, b->icount, b->vcount);
            /* the vertices the sky writes again are not the load's: their copy stays with the graphics */
            if (!sky) scene_cache_add(b->vbo, GFX_VERTICES);
            scene_cache_add(b->ibo, GFX_INDICES);
        } else {
            /* No GPU memory left: the lot is not drawn (draw_batch skips a lot without buffers). */
            gfx_buf_free(&b->vbo);
            gfx_buf_free(&b->ibo);
        }
        bytes += (size_t)b->vcount * stride + (size_t)b->icount * 2;
        lot_free_sized(b->data, (size_t)b->vcap * stride);
        lot_free_sized(b->idx, (size_t)b->icap * sizeof(uint16_t));
        b->data = 0;
        b->idx = 0;
    }
    if (g_lot_refused || g_ck_undrawn || g_cc.lots_given) {
        char line[240];
        snprintf(line, sizeof(line), "track lots: for want of heap, %u meshes left out of their lot, %u lots given up for the game geometry or "
                 "the lots' indices (%u KiB), %u chunks not put together: not drawn",
                 g_lot_refused, g_cc.lots_given, g_cc.lots_given_kib, g_ck_undrawn);
        glview_log(line);
        g_lot_refused = 0;
        g_ck_undrawn = 0;
    }
    /* The lots are in the GPU's buffers: their block goes back to the heap. */
    lot_arenas_free(0);
    g_vertex_bytes = bytes;
    gfx_bind_vertices(0);
    gfx_bind_indices(0);
    {
        char line[300];
        g_ck.chunks = g_chunk_count;
        snprintf(line, sizeof(line),
                 "track chunks: %d (largest %d vertices, %d indices; largest lot %d vertices), index max %d, outside their "
                 "chunk %d; lots with their own buffers %d; run lists %d x %d KiB (%s)",
                 g_ck.chunks, g_ck.vmax, g_ck.imax, g_ck.batch_vmax, g_ck.idx_max, g_ck.idx_bad, g_ck.own,
                 RUN_RING, (int)((size_t)g_run_room[0] * sizeof(uint16_t) / 1024u), g_run_mem[0] && g_run_mem[1] && g_run_mem[2] ? "ok" : "missing");
        glview_log(line);
    }
}
