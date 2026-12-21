/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/*
 * The models' load thread on the Vulkan renderer (game/gfx.h gfx_load_*; docs/PORTING_PC.md "The models' load thread
 * and the GPU"). On that thread a texture, a buffer, a render target or a program gets its handle and its CPU part at
 * once (its copy, its images, its SPIR-V, its place in the tables, each table behind its own small lock); what touches
 * the device's queue, the frames' command buffers, the bindless table and the pipelines' table is noted here and done
 * by the main thread between two frames (vkg_load_pump), in the order asked, within a time a frame: the frames' own
 * upload command buffer carries the copies, so no submission and no wait is added, and the main thread never waits for
 * the GPU on a load's account.
 */
#include "vk_frame_internal.h"

#include "plat.h"

#include <stdlib.h>
#include <string.h>

/* What the main thread does for the load thread, in the order asked. */
typedef enum LoadKind {
    LOAD_TEX,            /* a texture's image made from its copy, its descriptor written (vk_tex_load_finish) */
    LOAD_TEX_FREE,       /* a texture given back (vkg_tex_free) */
    LOAD_BUF,            /* a buffer's storage filled from the bytes kept here (vk_buf_load_finish) */
    LOAD_BUF_FREE,       /* a buffer given back (vkg_buf_free) */
    LOAD_PROG,           /* a new program's known pipelines given to the background threads (vk_pipeline_prewarm) */
    LOAD_PREPARE,        /* a program's pipeline for the world's passes prepared (vkg_prog_prepare) */
    LOAD_PREPARE_TARGET, /* the same for a render target (vkg_prog_prepare_target) */
    LOAD_BLOCK_FREE,     /* a block given back (vkg_block_free) */
    LOAD_TARGET,         /* a render target's images cleared, its view given to its place (vk_target_load_finish) */
    LOAD_TARGET_FREE,    /* a render target given back (vk_target_load_free) */
    LOAD_KINDS
} LoadKind;

static const char *const k_kind_name[LOAD_KINDS] = {"texture", "texture freed", "buffer", "buffer freed", "program",
                                                    "pipeline", "target's pipeline", "block freed", "render target",
                                                    "render target freed"};

typedef struct LoadItem {
    LoadKind kind;
    unsigned id;
    GfxProg *prog;
    void *bytes; /* LOAD_BUF: its data (0: storage without data), given to the buffer; LOAD_BLOCK_FREE: the block */
    size_t n;
    GfxLayout layout;
    int blend, src, dst, flags;
} LoadItem;

static struct {
    ThreadMutex lock;
    int made;
    LoadItem *item; /* [head, count) not done yet */
    int head, count, cap;
    unsigned asked;           /* items asked so far (the load thread's tickets) */
    unsigned done;            /* items done (read by the main thread only) */
    /* the main thread's time on them, for the log: in all, the most in a frame, the most in a frame of the game (a
       budget under 2 ms, not a loading screen's), the longest item of each kind */
    uint64_t pump_us, most_us, most_game_us, item_most_us[LOAD_KINDS];
    unsigned budget_us; /* the frame's pump asked, run when the frame opens (vk_load_frame_opened) */
    int running;        /* items being run (gfx_load_settle): the frame's opening runs none meanwhile */
} L;

static PLAT_THREAD_LOCAL int g_on_load;

/* The device's use by the load thread, against its loss (vk_load_device_enter). */
static ThreadMutex g_device_lock;
static int g_device_lock_made;

int vk_load_thread(void) {
    return g_on_load;
}

int vkg_load_able(void) {
    if (!L.made && thread_mutex_create(&L.lock, "vk load") == 0) L.made = 1;
    if (!g_device_lock_made && thread_mutex_create(&g_device_lock, "vk device use") == 0) g_device_lock_made = 1;
    return L.made && g_device_lock_made;
}

/* (the load thread at the frames' priority while it uses the device: the driver's own locks are the frames' too,
   plat.h thread_hold_begin) */
int vk_load_device_enter(void) {
    if (!g_device_lock_made) return 0;
    thread_hold_begin();
    thread_mutex_lock(&g_device_lock);
    if (vk_live()) return 1;
    thread_mutex_unlock(&g_device_lock);
    thread_hold_end();
    return 0;
}

void vk_load_device_leave(void) {
    thread_mutex_unlock(&g_device_lock);
    thread_hold_end();
}

void vk_load_device_hold(int on) {
    if (!g_device_lock_made) return;
    if (on) thread_mutex_lock(&g_device_lock);
    else thread_mutex_unlock(&g_device_lock);
}

void vkg_load_thread_begin(void) {
    g_on_load = 1;
}

void vkg_load_thread_end(void) {
    g_on_load = 0;
}

static void queue_add(const LoadItem *it) {
    thread_hold_begin();
    thread_mutex_lock(&L.lock);
    if (L.head > 0 && L.head * 2 >= L.count) {
        /* the items done given back (at most once per as many items as are left) */
        memmove(L.item, L.item + L.head, (size_t)(L.count - L.head) * sizeof(*L.item));
        L.count -= L.head;
        L.head = 0;
    }
    if (LIST_ROOM(L.item, L.cap, L.count + 1)) {
        L.item[L.count++] = *it;
        L.asked++;
    }
    thread_mutex_unlock(&L.lock);
    thread_hold_end();
}

void vk_load_tex(int slot) {
    LoadItem it = {LOAD_TEX};
    it.id = (unsigned)slot;
    queue_add(&it);
}

void vk_load_tex_free(unsigned tex) {
    LoadItem it = {LOAD_TEX_FREE};
    it.id = tex;
    queue_add(&it);
}

void vk_load_target(int target) {
    LoadItem it = {LOAD_TARGET};
    it.id = (unsigned)target;
    queue_add(&it);
}

void vk_load_target_free(int target) {
    LoadItem it = {LOAD_TARGET_FREE};
    it.id = (unsigned)target;
    queue_add(&it);
}

void vk_load_buf(unsigned id, void *bytes, size_t n) {
    LoadItem it = {LOAD_BUF};
    it.id = id;
    it.bytes = bytes;
    it.n = n;
    queue_add(&it);
}

void vk_load_buf_free(unsigned id) {
    LoadItem it = {LOAD_BUF_FREE};
    it.id = id;
    queue_add(&it);
}

void vk_load_block_free(void *block) {
    LoadItem it = {LOAD_BLOCK_FREE};
    it.bytes = block;
    queue_add(&it);
}

void vk_load_prog(GfxProg *p) {
    LoadItem it = {LOAD_PROG};
    it.prog = p;
    queue_add(&it);
}

void vk_load_prepare(GfxProg *p, const GfxLayout *l, int blend, int src, int dst, int target, int flags) {
    LoadItem it = {target ? LOAD_PREPARE_TARGET : LOAD_PREPARE};
    it.prog = p;
    it.layout = *l;
    it.blend = blend;
    it.src = src;
    it.dst = dst;
    it.flags = flags;
    queue_add(&it);
}

unsigned vkg_load_flush(void) {
    unsigned t;
    thread_mutex_lock(&L.lock);
    t = L.asked;
    thread_mutex_unlock(&L.lock);
    return t;
}

int vkg_load_done(unsigned ticket) {
    return (int)(L.done - ticket) >= 0;
}

/* The main thread: one item done. */
static void item_run(LoadItem *it) {
    switch (it->kind) {
    case LOAD_TEX: vk_tex_load_finish((int)it->id); break;
    case LOAD_TEX_FREE: vkg_tex_free(it->id); break;
    case LOAD_BUF: vk_buf_load_finish(it->id, it->bytes, it->n); break;
    case LOAD_BUF_FREE: vkg_buf_free(&it->id); break;
    case LOAD_PROG: vk_pipeline_prewarm(it->prog); break;
    case LOAD_PREPARE: vkg_prog_prepare(it->prog, &it->layout, it->blend, it->src, it->dst); break;
    case LOAD_PREPARE_TARGET:
        vkg_prog_prepare_target(it->prog, &it->layout, it->blend, it->src, it->dst, it->flags);
        break;
    case LOAD_BLOCK_FREE: vkg_block_free(it->bytes); break;
    case LOAD_TARGET: vk_target_load_finish((int)it->id); break;
    case LOAD_TARGET_FREE: vk_target_load_free((int)it->id); break;
    case LOAD_KINDS: break;
    }
}

/* The next item, taken off the list (0 none). */
static int item_take(LoadItem *out) {
    int got = 0;
    thread_mutex_lock(&L.lock);
    if (L.head < L.count) {
        *out = L.item[L.head++];
        got = 1;
    }
    thread_mutex_unlock(&L.lock);
    return got;
}

/* One item done, its time kept by kind; the clock after it. */
static uint64_t item_timed(LoadItem *it, uint64_t t) {
    uint64_t now;
    item_run(it);
    L.done++;
    now = thread_now_us();
    if (now - t > L.item_most_us[it->kind]) L.item_most_us[it->kind] = now - t;
    return now;
}

static void pump_run(unsigned budget_us) {
    uint64_t t0, t, us;
    LoadItem it;
    L.running = 1;
    t = t0 = thread_now_us();
    while (item_take(&it)) {
        t = item_timed(&it, t);
        if (t - t0 >= budget_us) break;
    }
    L.running = 0;
    us = t - t0;
    L.pump_us += us;
    if (us > L.most_us) L.most_us = us;
    if (budget_us < 2000 && us > L.most_game_us) L.most_game_us = us;
}

/* The frame's part is run once the frame is open: opening it waits for the card's frame before last (and gives back
   what that frame read), which the frame does at its first command after the steps; a pump before the steps that
   opened it would put that wait before them, and the frame would be longer by the steps. */
void vkg_load_pump(unsigned budget_us) {
    if (!L.made || g_on_load) return;
    if (vk_frame.open) pump_run(budget_us);
    else L.budget_us = budget_us;
}

void vk_load_frame_opened(void) {
    unsigned budget = L.budget_us;
    if (!budget || L.running || g_on_load) return;
    L.budget_us = 0;
    pump_run(budget);
}

void vkg_load_settle(void) {
    uint64_t t = thread_now_us();
    LoadItem it;
    if (!L.made || g_on_load) return;
    L.running = 1;
    while (item_take(&it)) t = item_timed(&it, t);
    L.running = 0;
}

void vk_load_line(char *out, size_t cap) {
    int k, worst = 0;
    for (k = 1; k < LOAD_KINDS; k++)
        if (L.item_most_us[k] > L.item_most_us[worst]) worst = k;
    snprintf(out, cap,
             "the load thread's GPU work: %u pieces done by the main thread in %.1f ms, the longest frame's share %.2f ms "
             "(%.2f ms in a frame of the game), the longest piece %.2f ms (a %s)",
             L.done, (double)L.pump_us / 1000.0, (double)L.most_us / 1000.0, (double)L.most_game_us / 1000.0,
             (double)L.item_most_us[worst] / 1000.0, k_kind_name[worst]);
}
