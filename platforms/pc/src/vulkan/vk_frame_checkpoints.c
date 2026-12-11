/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/*
 * The diagnostic option Checkpoints (rfpc.ini, off by default): a mark before each draw, copy and frame's end, the
 * marks the GPU reached last written to the log at a loss of the device, and the port's object at a GPU address.
 */

#include "vk_frame_internal.h"

/* ---- the diagnostic option Checkpoints (rfpc.ini, off by default; VK_NV_device_diagnostic_checkpoints) ----
   Each draw, copy of the screen and frame's end gets a mark in its command buffer, and the CPU keeps what the last
   CK_RING marks stand for (the frame, the pass, its target, the pipeline's program, the push block). At a loss the
   marks the GPU reached last (at the top and the bottom of its pipeline) name the work it was doing (vk_core_lost). A
   tool of the port to find the cause of a loss; without the option nothing of it is made or recorded. */
VkCheckpoints vk_checkpoints;

static void checkpoint_line(const char *what, uint64_t seq);

/* The texture words a mark's draw reads (n of them in w, cube[] whether each names a cube map): its push block's (a
   program's eight, a mod's set's eight; the basic program's and a 2D draw's first; a cascade's first when its material
   is tested, else none) and those of the views' block its frame's block points to (taken at the draw: the clouds' map
   when read, the last frame's copies when the reflections are on, the water's maps when the puddles or the roofs
   are). */
static int mark_words(const CkMark *m, uint32_t w[16], uint8_t cube[16]) {
    int n = 0, k, basic = (m->prog & 0x8000) != 0, depth = (m->prog & VK_DEPTH_PROG) != 0 && !basic;
    int units = m->kind == CK_MOD || (m->kind == CK_DRAW && !basic && !depth) ? 8
                : depth && !(m->prog & VK_DEPTH_TESTED)                       ? 0
                                                                              : 1;
    for (k = 0; k < units; k++) {
        w[n] = m->pc.tex[k];
        cube[n++] = (uint8_t)(m->kind == CK_MOD ? (m->mod_cube >> k) & 1u : k == m->cube_unit);
    }
    for (k = 0; k < m->nview && k < 8; k++) w[n] = m->view[k], cube[n++] = 0;
    return n;
}

/* Their places' writes, as one number; *bad: a word naming a place without a texture of its kind or a sampler not
   made (the table's defaults read in their place). */
static uint32_t mark_gen(const CkMark *m, int *bad) {
    uint32_t w[16], h = 2166136261u;
    uint8_t cube[16];
    int n = mark_words(m, w, cube), k;
    for (k = 0; k < n; k++) {
        int place = (int)(w[k] & 0xFFFFFu), smp = (int)(w[k] >> 20);
        if (bad && (!vk_tex_live(place, cube[k]) || smp >= vk_tex_samplers())) *bad = 1;
        h = (h ^ (uint32_t)place) * 16777619u;
        h = (h ^ vk_tex_gen(place)) * 16777619u;
    }
    return h;
}

/* The addresses a mark's draw pushed, and the views' block its frame's block points to, inside this slot's arena
   (when: "recorded", at the frame's submission; "done", once the slot's fence is waited, before its arena is reset: a
   block written over while the GPU could read it). Writes each address that is not, 20 at most a run. */
static void checkpoints_verify(const char *when, int slot, uint64_t first, uint64_t last, unsigned frame) {
    uint64_t seq;
    if (!vk_checkpoints.ring || !first || last < first || vk_checkpoints.seq - first >= CK_RING) return;
    for (seq = first; seq <= last; seq++) {
        CkMark *m = &vk_checkpoints.ring[seq % CK_RING];
        const uint8_t *fp;
        int basic, depth, bad = 0;
        if (m->frame != frame || (m->kind != CK_DRAW && m->kind != CK_CASCADE && m->kind != CK_2D && m->kind != CK_MOD)) continue;
        basic = (m->prog & 0x8000) != 0;
        depth = (m->prog & VK_DEPTH_PROG) != 0 && !basic;
        if (m->kind != CK_MOD) {
            /* a mod's draw pushes nothing: its set holds its registers' block and its maps (their places checked below) */
            fp = vk_arena_find(slot, m->pc.p0, basic ? 160 : 176);
            if (!fp) bad |= 1;
            if (!basic && !depth) {
                uint64_t sh;
                if (!vk_arena_find(slot, m->pc.p1, 80)) bad |= 2;
                if (fp) {
                    memcpy(&sh, fp + 160, 8);
                    if (!vk_arena_find(slot, (VkDeviceAddress)sh, SUN_BLOCK)) bad |= 4;
                }
            }
            if (m->skin && !vk_arena_find(slot, m->pc.p2, 48)) bad |= 8;
        }
        /* the table's places it reads: named at the draw, not written again since (given back, written for another
           texture) while the frame could read them */
        if (m->badmap) bad |= 16;
        if (mark_gen(m, 0) != m->gen) bad |= 32;
        m->badmap = 0; /* said once */
        vk_checkpoints.checked++;
        if (bad) {
            vk_checkpoints.bad++;
            if (vk_checkpoints.bad <= 40) {
                char what[160];
                snprintf(what, sizeof(what), "%s: %s%s%s%s%s%s", when, bad & 1 ? "p0 outside the arena " : "",
                         bad & 2 ? "p1 outside the arena " : "", bad & 4 ? "sh outside the arena " : "",
                         bad & 8 ? "p2 outside the arena " : "",
                         bad & 16 ? "a map's place without its texture or a sampler not made, at the draw " : "",
                         bad & 32 ? "a map's place written again while the frame could read it" : "");
                checkpoint_line(what, seq);
            }
        }
    }
}

void checkpoints_slot(int opening, int slot) {
    if (!VC.checkpoints || !vk_checkpoints.ring) return;
    if (opening == 2) {
        pc_log("vulkan: checkpoints: %llu marks; the draws' addresses and maps' places checked %llu times (at the submission and once done), "
               "wrong %llu (a block outside the arena, a place not written or written again)",
               (unsigned long long)vk_checkpoints.seq, (unsigned long long)vk_checkpoints.checked, (unsigned long long)vk_checkpoints.bad);
        return;
    }
    if (opening == 3) {
        /* at a loss: each slot's last frame as its arena holds it now (the GPU may not have ended it) */
        int s;
        for (s = 0; s < VK_FRAMES; s++) checkpoints_verify("at the loss", s, vk_checkpoints.first[s],
                                                           vk_checkpoints.last[s], vk_checkpoints.frame[s]);
        return;
    }
    if (opening) {
        /* (after a loss its frames were checked at the loss) */
        if (!VC.lost) checkpoints_verify("done", slot, vk_checkpoints.first[slot], vk_checkpoints.last[slot],
                                         vk_checkpoints.frame[slot]);
        vk_checkpoints.first[slot] = vk_checkpoints.seq + 1;
        vk_checkpoints.last[slot] = 0;
        return;
    }
    vk_checkpoints.last[slot] = vk_checkpoints.seq;
    vk_checkpoints.frame[slot] = vk_frame.frame;
    checkpoints_verify("recorded", slot, vk_checkpoints.first[slot], vk_checkpoints.last[slot], vk_frame.frame);
}

void checkpoint(int kind, unsigned prog, const GfxProg *p, const VkPush *pc, VkCommandBuffer direct) {
    CkMark *m;
    uint64_t seq;
    if (!VC.checkpoints) return;
    if (!vk_checkpoints.ring) {
        vk_checkpoints.ring = calloc(CK_RING, sizeof(CkMark));
        if (!vk_checkpoints.ring) return;
    }
    seq = ++vk_checkpoints.seq;
    m = &vk_checkpoints.ring[seq % CK_RING];
    memset(m, 0, sizeof(*m));
    m->frame = vk_frame.frame;
    m->pass = (uint16_t)vk_record.ord;
    m->target = (uint16_t)vk_frame.cur;
    m->prog = (uint16_t)prog;
    m->kind = (uint8_t)kind;
    if (p) {
        m->id = p->id;
        m->mod = (uint8_t)p->mod;
        m->skin = p->key.skin;
        m->sky = p->key.f.sky;
        m->proj = p->key.f.proj;
        m->shadow = p->key.f.shadow;
        m->light = p->key.f.light;
    }
    m->cube_unit = (int8_t)(p ? p->cube_unit : -1);
    if (pc) m->pc = *pc;
    if (kind == CK_MOD && p) {
        /* a mod's draw: its set, its registers' places in the arena's buffer (vertex, pixel), the places of the maps its
           set holds (vk_hlsl_set: a unit with no texture of its kind holds the default) */
        int s;
        m->pc.p0 = (uint64_t)(uintptr_t)p->set;
        m->pc.p1 = (uint64_t)p->vregs_off | (uint64_t)p->pregs_off << 32;
        for (s = 0; s < 8; s++) {
            int i = vk_tex_index(p->set_tex[s]), cube = p->cube_sampler[s] != 0;
            if (i < 0 || vk_tex[i].cube != cube) i = vk_tex_index(cube ? vk_tex_black_cube() : vk_tex_default(GFX_MAP_WHITE));
            m->pc.tex[s] = i < 0 ? 0u : (uint32_t)i;
            if (cube) m->mod_cube |= (uint8_t)(1u << s);
        }
    }
    memcpy(m->what, vk_checkpoints.what, sizeof(m->what));
    m->car = vk_checkpoints.car;
    m->clock = vk_checkpoints.clock;
    if (kind == CK_DRAW && pc && p && !(prog & 0x8000) && !(prog & VK_DEPTH_PROG) && vk_sun.addr &&
        vk_sun.epoch == vk_arena_epoch && p->fp_sun == vk_sun.addr) {
        /* the views' block its frame's block points to (the block of no shadow names none) */
        m->nview = (uint8_t)vk_sun.nwords;
        memcpy(m->view, vk_sun.words, sizeof(m->view));
    }
    if (pc || (kind == CK_MOD && p)) {
        /* the table's places it reads, as they stand at the draw */
        int bad = 0;
        m->gen = mark_gen(m, &bad);
        m->badmap = (uint8_t)bad;
    }
    if (direct) vk_cmd_checkpoint(direct, (const void *)(uintptr_t)seq);
    else rc_cmd(RC_CHECK, &seq, sizeof(seq));
}

void vkg_mark(const char *what, int car) {
    if (!VC.checkpoints) return;
    if (what) snprintf(vk_checkpoints.what, sizeof(vk_checkpoints.what), "%s", what);
    else vk_checkpoints.what[0] = 0;
    vk_checkpoints.car = car + 3;
}

void vkg_mark_clock(float seconds) {
    if (VC.checkpoints) vk_checkpoints.clock = seconds;
}

/* The devices made again so far: each one cleared every render target (device_remake). */
unsigned vkg_targets_epoch(void) {
    return VC.remade;
}

/* A texture word's file (the name it was made from, vk_tex_name), or its place. */
static void ck_tex(char *out, size_t cap, uint32_t w) {
    const char *n = vk_tex_name((int)(w & 0xFFFFFu));
    if (n && n[0]) snprintf(out, cap, "%s", n);
    else snprintf(out, cap, "#%u", (unsigned)(w & 0xFFFFFu));
}

static void checkpoint_line(const char *what, uint64_t seq) {
    static const char *const kinds[] = {"draw", "cascade draw", "2D draw", "screen copy", "depth copy", "frame end", "mod draw"};
    const CkMark *m;
    char car[24], t0[40], t1[40], t2[40];
    if (!seq || seq > vk_checkpoints.seq || vk_checkpoints.seq - seq >= CK_RING) {
        pc_log("vulkan: checkpoint %s #%llu (no longer kept)", what, (unsigned long long)seq);
        return;
    }
    m = &vk_checkpoints.ring[seq % CK_RING];
    if (m->car == 3) snprintf(car, sizeof(car), "the player's car");
    else if (m->car > 3) snprintf(car, sizeof(car), "AI car %d", m->car - 4);
    else if (m->car == 1) snprintf(car, sizeof(car), "the safety car");
    else snprintf(car, sizeof(car), "no car");
    ck_tex(t0, sizeof(t0), m->pc.tex[0]);
    ck_tex(t1, sizeof(t1), m->pc.tex[1]);
    ck_tex(t2, sizeof(t2), m->pc.tex[2]);
    pc_log("vulkan: checkpoint %s #%llu: session clock %.2f s, frame %u, pass %u, target %u, %s of \"%s\" (%s), pipeline's program 0x%04x "
           "(program %d%s%s, sky %u, proj %u, shadow %u, light %u), maps %s %s %s; %s p0 0x%llx p1 0x%llx p2 0x%llx tex %08x %08x %08x %08x "
           "%08x %08x %08x %08x",
           what, (unsigned long long)seq, (double)m->clock, m->frame, m->pass, m->target, m->kind < 7 ? kinds[m->kind] : "?", m->what, car, m->prog,
           m->id, m->mod ? ", a mod's" : "", m->skin ? ", skin" : "", m->sky, m->proj, m->shadow, m->light, t0, t1, t2,
           m->kind == CK_MOD ? "its set (p0), its registers' places (p1: the vertex's, the pixel's << 32), its maps' places" : "push",
           (unsigned long long)m->pc.p0, (unsigned long long)m->pc.p1, (unsigned long long)m->pc.p2, m->pc.tex[0], m->pc.tex[1], m->pc.tex[2],
           m->pc.tex[3], m->pc.tex[4], m->pc.tex[5], m->pc.tex[6], m->pc.tex[7]);
}

void vk_frame_checkpoints(void) {
    VkCheckpointDataNV d[16];
    uint32_t n = 16, i;
    uint64_t lo = 0, hi = 0, k;
    if (!VC.checkpoints || !vk_checkpoint_data || !vk_checkpoints.ring || !VC.queue) return;
    for (i = 0; i < 16; i++) {
        memset(&d[i], 0, sizeof(d[i]));
        d[i].sType = VK_STRUCTURE_TYPE_CHECKPOINT_DATA_NV;
    }
    vk_checkpoint_data(VC.queue, &n, d);
    pc_log("vulkan: checkpoints: %u reached, %llu marks recorded; draws' addresses and maps' places checked %llu, wrong %llu", n,
           (unsigned long long)vk_checkpoints.seq, (unsigned long long)vk_checkpoints.checked, (unsigned long long)vk_checkpoints.bad);
    for (i = 0; i < n && i < 16; i++) {
        uint64_t seq = (uint64_t)(uintptr_t)d[i].pCheckpointMarker;
        /* a mark precedes its draw: at the top, its draw begun; at the bottom, the work before it done (its own draw may
           not be) */
        const char *stage = d[i].stage == VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT      ? "reached at the top (its draw begun)"
                            : d[i].stage == VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT ? "passed at the bottom (the work before it done)"
                                                                                 : "at a stage";
        checkpoint_line(stage, seq);
        if (!lo || seq < lo) lo = seq;
        if (seq > hi) hi = seq;
    }
    /* the work from the last mark passed at the bottom to the last reached at the top (in flight at the loss, their own
       draws included): all of it (2,048 marks at most between them, a frame's draws) */
    if (lo && hi > lo)
        pc_log("vulkan: checkpoints: %llu draws in flight (those of the marks #%llu to #%llu)",
               (unsigned long long)(hi - lo + 1), (unsigned long long)lo, (unsigned long long)hi);
    if (lo && vk_checkpoints.seq - lo < CK_RING) {
        /* the maps the views' block named for the draw of the last mark passed at the bottom (taken at that draw) */
        const CkMark *m = &vk_checkpoints.ring[lo % CK_RING];
        uint32_t w[16];
        uint8_t cube[16];
        char names[5][40];
        int n = mark_words(m, w, cube), k2;
        for (k2 = 8; k2 < n && k2 < 13; k2++) ck_tex(names[k2 - 8], sizeof(names[0]), w[k2]);
        if (n > 8)
            pc_log("vulkan: checkpoints: the views' block of #%llu names %d maps: %s %s %s %s %s (words %08x %08x %08x %08x %08x)",
                   (unsigned long long)lo, n - 8, names[0], n > 9 ? names[1] : "", n > 10 ? names[2] : "", n > 11 ? names[3] : "",
                   n > 12 ? names[4] : "", w[8], n > 9 ? w[9] : 0u, n > 10 ? w[10] : 0u, n > 11 ? w[11] : 0u, n > 12 ? w[12] : 0u);
    }
    for (k = lo + 1; lo && k < hi && k <= lo + 2048; k++) checkpoint_line("in flight", k);
    /* the frames in flight checked again as their arenas hold them at the loss */
    checkpoints_slot(3, 0);
}

/* The diagnostic option Checkpoints: the port's object at an offset of one of its memories (vk_core_addr_report): the
   page or chunk (vk_mem_addr_owner), then the texture, target, copy, cascades, buffer or block whose piece holds it. */
static int alloc_holds(const VkAlloc *a, VkDeviceMemory memory, VkDeviceSize offset) {
    return a->page && a->memory == memory && offset >= a->offset && offset < a->offset + a->size;
}

void vk_frame_addr_owner(VkDeviceMemory memory, VkDeviceSize offset, char *out, size_t cap) {
    char what[160];
    int i, found = 0;
    size_t len;
    what[0] = 0;
    if (memory == vk_readback.memory && memory) {
        snprintf(out, cap, "the read-back's buffer (%u KiB)", (unsigned)(vk_readback.size >> 10));
        return;
    }
    if (!vk_mem_addr_owner(memory, offset, out, cap)) snprintf(out, cap, "a memory not of the port's pages or chunks");
    for (i = 0; i < VK_TEX_MAX && !found; i++) {
        const char *n;
        if (!alloc_holds(&vk_tex[i].mem, memory, offset)) continue;
        n = vk_tex_name(i);
        snprintf(what, sizeof(what), "texture #%d %s (%dx%d%s%s)", i + 1, n && n[0] ? n : "", vk_tex[i].w, vk_tex[i].h,
                 vk_tex[i].cube ? ", cube" : "", vk_tex[i].used ? "" : ", let go of");
        found = 1;
    }
    for (i = 0; i < TARGETS_MAX && !found; i++) {
        const Target *t = &vk_targets[i];
        const char *part = alloc_holds(&t->cmem, memory, offset)   ? "colour"
                           : alloc_holds(&t->dmem, memory, offset) ? "depth"
                           : alloc_holds(&t->rmem, memory, offset) ? "resolved picture"
                                                                   : 0;
        if (!part) continue;
        snprintf(what, sizeof(what), "%s %d's %s (%dx%d, %d samples%s)", i ? "render target" : "the screen, target", i,
                 part, t->w, t->h, t->samples, t->used ? "" : ", not in use");
        found = 1;
    }
    if (!found && alloc_holds(&vk_screen_copy.mem, memory, offset)) snprintf(what, sizeof(what), "the screen's copy (%dx%d)", vk_screen_copy.w, vk_screen_copy.h), found = 1;
    if (!found && alloc_holds(&vk_target_copy.mem, memory, offset)) snprintf(what, sizeof(what), "a render target's copy (%dx%d)", vk_target_copy.w, vk_target_copy.h), found = 1;
    if (!found && alloc_holds(&vk_depth_copy.mem, memory, offset)) snprintf(what, sizeof(what), "the depth's copy (%dx%d)", vk_depth_copy.w, vk_depth_copy.h), found = 1;
    if (!found && alloc_holds(&vk_sun.mem, memory, offset)) snprintf(what, sizeof(what), "the sun's cascades (%d of %d)", vk_sun.n, vk_sun.side), found = 1;
    for (i = 0; i < vk_buffer_count && !found; i++) {
        if (!vk_buffers[i].used || !alloc_holds(&vk_buffers[i].a, memory, offset)) continue;
        snprintf(what, sizeof(what), "buffer %d (%u KiB)", i + 1, (unsigned)(vk_buffers[i].a.size >> 10));
        found = 1;
    }
    for (i = 0; i < vk_block_count && !found; i++) {
        if (!alloc_holds(&vk_blocks[i].a, memory, offset)) continue;
        snprintf(what, sizeof(what), "block %d the CPU writes (%u KiB)", i, (unsigned)(vk_blocks[i].a.size >> 10));
        found = 1;
    }
    len = strlen(out);
    if (found) snprintf(out + len, cap - len, ": %s", what);
}
