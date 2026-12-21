/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/*
 * The Vulkan renderer's frames, passes and draws (gfx.h; docs/PORTING_PC.md "Rendering (step C)"):
 *
 *   - Frames: two in flight. A frame's recording opens at its first command (the cockpit's faces and the rear view are
 *     drawn before glview_begin): its slot's fence is waited, what that slot's frame had given back is freed, its
 *     command pool, arena and staging are reset. Each frame has an upload command buffer (copies into new textures and
 *     buffers, layout changes) submitted before its draw command buffer. Too much staging between two frames (a load)
 *     runs and waits for what was recorded so far. Per thread one command pool per slot is made (step E records on
 *     several cores); only the main thread records today.
 *   - The screen: an image of the surface's size in pixels (the window's client area, plat_surface_size), RGBA8 with
 *     a depth buffer (the game's D24X8), multisampled when FSAA asks it (spec_pc_video 1.5, 7.2: resolved at the
 *     frame's end), copied (blit) into the swapchain's picture. Its size is gfx_screen_size: the common code lays the
 *     game's 2D out on it (display.c: the interface's zone, the menus' 800 x 600, the HUD) and the 3D takes all of it;
 *     it is made again when the surface changes, only between two frames (after a frame's presentation), never inside
 *     one. Presentation: VSync (FIFO, else MAILBOX or IMMEDIATE), Delay Video Swap (FIFO: a frame is dropped while the
 *     card still waits to show the one before, as the game's presentation "without waiting").
 *   - OpenGL's conventions of the interface are kept: viewports and scissors from the bottom of the screen, a target's
 *     row 0 at v = 0, depth from -1 to 1 (the programs map it to Vulkan's 0..1), the faces' winding as OpenGL sees it.
 *   - Render targets: an RGBA8 colour image sampled as a texture (the rear view, the cockpit's faces), a depth buffer
 *     when asked; at the game's size (no limit: ~Rearview Target Limit 0).
 *   - States: the pipelines hold the blend and the vertex layout; faces, depth test, write, comparison, bias, viewport,
 *     scissor and the vertex stride are Vulkan 1.3's dynamic states.
 *   - The basic program (the fixed function of old: a map times a colour, the sun on the normal, the fog, the alpha
 *     test) is a GLSL program of its own, its state kept here as OpenGL kept it.
 */
#include "vk_frame_internal.h"

#include <SDL3/SDL.h>

VkStats vk_stats;

VkFrameState vk_frame;

int vk_frame_slot(void) {
    return vk_frame.slot;
}

unsigned vk_frame_now(void) {
    return vk_frame.frame;
}

/* ---- barriers ---- */

/* The barrier of levels base .. base + levels - 1 and layers 0 .. layers - 1 of an image (vk_barrier,
   vk_barrier_levels). */
static void image_barrier(VkCommandBuffer cb, VkImage image, VkImageAspectFlags aspect, uint32_t base, uint32_t levels,
                          uint32_t layers, VkImageLayout from, VkImageLayout to, VkPipelineStageFlags2 src_stage,
                          VkAccessFlags2 src_access, VkPipelineStageFlags2 dst_stage, VkAccessFlags2 dst_access) {
    VkImageMemoryBarrier2 b;
    VkDependencyInfo di;
    memset(&b, 0, sizeof(b));
    b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    b.srcStageMask = src_stage;
    b.srcAccessMask = src_access;
    b.dstStageMask = dst_stage;
    b.dstAccessMask = dst_access;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange.aspectMask = aspect;
    b.subresourceRange.baseMipLevel = base;
    b.subresourceRange.levelCount = levels;
    b.subresourceRange.layerCount = layers;
    memset(&di, 0, sizeof(di));
    di.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    di.imageMemoryBarrierCount = 1;
    di.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cb, &di);
}

void vk_barrier(VkCommandBuffer cb, VkImage image, VkImageAspectFlags aspect, uint32_t levels, uint32_t layers,
                VkImageLayout from, VkImageLayout to, VkPipelineStageFlags2 src_stage, VkAccessFlags2 src_access,
                VkPipelineStageFlags2 dst_stage, VkAccessFlags2 dst_access) {
    image_barrier(cb, image, aspect, 0, levels, layers, from, to, src_stage, src_access, dst_stage, dst_access);
}

void vk_barrier_levels(VkCommandBuffer cb, VkImage image, uint32_t base, uint32_t levels, VkImageLayout from,
                       VkImageLayout to, VkPipelineStageFlags2 src_stage, VkAccessFlags2 src_access,
                       VkPipelineStageFlags2 dst_stage, VkAccessFlags2 dst_access) {
    image_barrier(cb, image, VK_IMAGE_ASPECT_COLOR_BIT, base, levels, 1, from, to, src_stage, src_access, dst_stage,
                  dst_access);
}

VkImageAspectFlags depth_aspect(void) {
    return vk_depth_has_stencil() ? VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_DEPTH_BIT;
}

int depth_has_stencil(void) {
    return vk_depth_has_stencil();
}

/* ---- command buffers ---- */

static VkCommandBuffer cb_new(void) {
    ThreadCtx *t = &vk_frame.ctx[vk_frame.slot][0];
    VkCommandBufferBeginInfo bi;
    VkCommandBuffer cb;
    if (t->used >= t->n) {
        VkCommandBufferAllocateInfo ai;
        if (t->n >= 64) return 0;
        memset(&ai, 0, sizeof(ai));
        ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        ai.commandPool = t->pool;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = 1;
        if (vkAllocateCommandBuffers(VC.device, &ai, &t->cbs[t->n]) != VK_SUCCESS) return 0;
        t->n++;
    }
    cb = t->cbs[t->used++];
    memset(&bi, 0, sizeof(bi));
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cb, &bi);
    return cb;
}

static void read_timestamps(int slot);

/* ---- the wet look's probe (game/gfx.h gfx_wet_stats; vk_prog_glsl.c sun_wet, wst_put) ----
   Every WETP_US while the main view reads the wet look, the frame's views' block points to three words for every
   2^k-th pixel of every 2^k-th row (k from 4, WETP_POINTS of them at most) in that frame's arena: the nearest depth its
   fragments brought (all ones first: an atomic minimum), what the fragment that lowered it found (0 first: nothing
   with the wet look drew there) and how its marches ended (0 first: none traced; the last picture's in bits 0-3, the
   wet ground's own view's in bits 4-7). They are read when the frame's slot comes back (frame_open, its fence reached:
   nothing waits), in one copy out of the GPU's memory, and summed until gfx_wet_stats takes them. */
VkWetProbe vk_wet_probe;

static void wetp_read(int slot) {
    const volatile uint32_t *px = vk_wet_probe.map[slot];
    GfxWetStats *a = &vk_wet_probe.acc;
    int i, n = vk_wet_probe.points[slot];
    vk_wet_probe.map[slot] = 0;
    if (!px || n <= 0 || n > WETP_POINTS) return;
    if (!vk_wet_probe.copy) vk_wet_probe.copy = malloc(WETP_POINTS * 3 * sizeof(uint32_t));
    if (!vk_wet_probe.copy) return;
    memcpy(vk_wet_probe.copy, (const void *)px, (size_t)n * 3 * sizeof(uint32_t));
    a->frames++;
    for (i = 0; i < n; i++) {
        uint32_t w = vk_wet_probe.copy[3 * i + 1], k = w & 15u, x = vk_wet_probe.copy[3 * i + 2], xm = x & 15u, xv = (x >> 4) & 15u;
        a->samples++;
        if (!(w & 0x80000000u)) {
            a->unread++;
        } else if (k == 6) {
            a->vertical++;
        } else if (k == 7) {
            a->dry++;
        } else if (k <= 5 || k == 8) {
            /* k 8: the wet ground's own view's hit (found[6]) */
            a->pixels++;
            a->found[k == 8 ? 6 : k]++;
            a->march[xm <= 4u ? xm : 0u]++;
            a->mirror[xv <= 6u ? xv : 0u]++;
            if (w & 16u) a->puddle++;
            if (w & 32u) a->road++;
            a->lum_surface += (double)((w >> 6) & 511u) / 128.0;
            a->lum_mirror += (double)((w >> 15) & 511u) / 128.0;
            a->lum_reflected += (double)((w >> 24) & 127u) / 1024.0;
            if (k >= 2 && k <= 5) {
                a->fallback++;
                a->lum_fallback += (double)((w >> 15) & 511u) / 128.0;
            }
        }
    }
}

void vkg_wet_stats(GfxWetStats *out) {
    *out = vk_wet_probe.acc;
    memset(&vk_wet_probe.acc, 0, sizeof(vk_wet_probe.acc));
}

int vkg_prog_reads_wet(const GfxProgDesc *k) {
    return vk_prog_reads_wet(k);
}

int vkg_prog_reads_rain(const GfxProgDesc *k) {
    return vk_prog_reads_rain(k);
}

/* The frame's recording, opened at its first command. */
static void frame_open(void) {
    int s;
    /* the device lost: nothing is recorded until it is made again (the frame's end) */
    if (vk_frame.open || !vk_frame.ready || !vk_live()) return;
    s = vk_frame.slot;
    if (vk_frame.submitted[s]) {
        /* the processor waits for the card here when the card sets the pace (the "perf" lines' wait) */
        uint64_t t0 = thread_now_us();
        vk_core_lost(vkWaitForFences(VC.device, 1, &vk_frame.fence[s], VK_TRUE, UINT64_MAX), "a frame's fence",
                     vk_frame.frame);
        vk_frame.gpu.wait_us += thread_now_us() - t0;
        read_timestamps(s);
        wetp_read(s);
        vk_post_journal_read(s, 1);
        vk_frame.submitted[s] = 0;
    }
    /* a probe of a frame never submitted goes with the arena, and so does the exposure journal's copy */
    vk_wet_probe.map[s] = 0;
    vk_post_journal_read(s, 0);
    checkpoints_slot(1, s);
    vk_mem_release(vk_frame.frame, 0);
    vk_arena_reset(s);
    vk_staging_reset(s);
    vk_hlsl_frame(s);
    {
        int k;
        for (k = 0; k < vk_frame.threads; k++) {
            vkResetCommandPool(VC.device, vk_frame.ctx[s][k].pool, 0);
            vk_frame.ctx[s][k].used = 0;
            vk_frame.ctx[s][k].usedsec = 0;
        }
        memset(vk_record.lane_given, 0, sizeof(vk_record.lane_given));
        vk_record.seq = 0;
        memcpy(vk_record.prev_draws, vk_record.this_draws, sizeof(vk_record.prev_draws));
        memset(vk_record.this_draws, 0, sizeof(vk_record.this_draws));
        vk_record.ord = 0;
        if (vk_record.want >= 0) {
            /* the test command "recthreads N", between two frames: 0 every command straight to the frame's buffer */
            int max = vk_record.jobs ? jobs_workers(vk_record.jobs) : 0;
            unsigned nf = vk_record.acc_frames;
            if (nf)
                pc_log("vulkan: with %d recording thread(s): %u frames, recording %.3f ms a frame (main thread), its wait at the passes' "
                       "ends %.3f ms, %.1f secondaries a frame",
                       vk_record.workers, nf, (double)vk_record.acc_us / 1000.0 / nf, (double)vk_record.acc_wait / 1000.0 / nf, (double)vk_record.acc_chunks / nf);
            vk_record.acc_us = vk_record.acc_wait = 0;
            vk_record.acc_frames = vk_record.acc_chunks = 0;
            vk_record.workers = vk_record.want < max ? vk_record.want : max;
            pc_log("vulkan: passes recorded by %d thread(s) beside the main one from frame %u (test command)",
                   vk_record.workers, vk_frame.frame);
            vk_record.want = -1;
        }
    }
    vk_frame.open = 1;
    vk_frame.t_open = thread_now_us();
    vk_frame.upload = cb_new();
    vkCmdResetQueryPool(vk_frame.upload, vk_frame.qp, (uint32_t)s * TS_SLOT, TS_SLOT);
    vkCmdWriteTimestamp2(vk_frame.upload, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, vk_frame.qp, (uint32_t)s * TS_SLOT);
    vk_frame.ts[s] = 1;
    vk_frame.ts_n[s] = 0;
    vk_frame.ts_probe[s] = 0;
    /* a frame starts in the rest (gfx.h GFX_ZONE_OTHER): the last frame's interface ends with it */
    vk_frame.zone = GFX_ZONE_OTHER;
    vk_frame.ts_zone0[s] = (uint8_t)vk_frame.zone;
    vk_frame.ts_zoned[s] = vk_frame.zone_every || !vk_frame.ts_zone_at || vk_frame.t_open - vk_frame.ts_zone_at >= TS_ZONE_US;
    if (vk_frame.ts_zoned[s]) vk_frame.ts_zone_at = vk_frame.t_open;
    vk_state.bdirty = 1;
    /* the models' load thread's part of this frame (vk_load.c), its wait for the card behind it */
    vk_load_frame_opened();
}

void vk_frame_open(void) {
    frame_open();
}

VkCommandBuffer vk_cmd_upload(void) {
    frame_open();
    if (!vk_frame.open || !vk_live()) return 0;
    if (!vk_frame.upload) vk_frame.upload = cb_new();
    return vk_frame.upload;
}

VkCommandBuffer cmd_draw(void) {
    frame_open();
    if (!vk_frame.open || !vk_live()) return 0;
    if (!vk_frame.draw) {
        vk_frame.draw = cb_new();
        cmd_forget();
    }
    return vk_frame.draw;
}

/* Submits what was recorded (uploads first), with the fence given (0: a fence of its own, waited for). */
static void submit(int final, uint32_t image) {
    VkSubmitInfo si;
    VkCommandBuffer cbs[2];
    uint32_t n = 0;
    VkPipelineStageFlags wait = VK_PIPELINE_STAGE_TRANSFER_BIT;
    uint64_t t0 = thread_now_us();
    if (!vk_live()) {
        /* lost since the recording opened: nothing is submitted (the command buffers go with their pools) */
        rc_abandon();
        vk_frame.rendering = 0;
        vk_frame.upload = vk_frame.draw = 0;
        return;
    }
    rendering_end();
    if (vk_frame.upload) {
        vkEndCommandBuffer(vk_frame.upload);
        cbs[n++] = vk_frame.upload;
    }
    if (vk_frame.draw) {
        vkEndCommandBuffer(vk_frame.draw);
        cbs[n++] = vk_frame.draw;
    }
    memset(&si, 0, sizeof(si));
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.commandBufferCount = n;
    si.pCommandBuffers = cbs;
    if (final) {
        if (image != UINT32_MAX) {
            si.waitSemaphoreCount = 1;
            si.pWaitSemaphores = &vk_frame.acquired[vk_frame.slot];
            si.pWaitDstStageMask = &wait;
            si.signalSemaphoreCount = 1;
            si.pSignalSemaphores = &VC.rendered[image];
        }
        checkpoints_slot(0, vk_frame.slot);
        vkResetFences(VC.device, 1, &vk_frame.fence[vk_frame.slot]);
        vk_core_lost(vkQueueSubmit(VC.queue, 1, &si, vk_frame.fence[vk_frame.slot]), "the frame's submission",
                     vk_frame.frame);
        vk_frame.submitted[vk_frame.slot] = 1;
    } else {
        uint64_t tw;
        vk_core_lost(vkQueueSubmit(VC.queue, 1, &si, vk_frame.flush_fence), "a flush's submission", vk_frame.frame);
        tw = thread_now_us();
        vk_core_lost(vkWaitForFences(VC.device, 1, &vk_frame.flush_fence, VK_TRUE, UINT64_MAX), "a flush's fence",
                     vk_frame.frame);
        vk_frame.gpu.wait_us += thread_now_us() - tw;
        vkResetFences(VC.device, 1, &vk_frame.flush_fence);
        vk_staging_reset(vk_frame.slot);
        vk_stats.flushes++;
    }
    vk_frame.upload = vk_frame.draw = 0;
    vk_stats.submit_us += thread_now_us() - t0;
}

/* Runs what the frame recorded so far and waits for it (the frame stays open). Never inside a sun cascade's pass: that
   pass is begun on the frame's command buffer itself (vkg_sun_cascade_begin, not rendering_begin) and its draws go on
   recording into it, so a flush there would end the command buffer inside the pass and leave the pass's next draws
   without one (the F1 2000 series' cars loaded at their first draw into the cascades filled the staging past its bound;
   the next draw's vkCmdBindVertexBuffers2 on no command buffer ended the process in the driver). The staging then grows
   until the pass ends; the next staging after it flushes. */
void flush_now(void) {
    if (!vk_frame.open || !vk_live() || vk_sun.pass) return;
    submit(0, UINT32_MAX);
}

VkDeviceSize vk_staging_used(int slot); /* vk_mem.c */

void vk_staging_check(VkDeviceSize more) {
    if (vk_frame.open && !vk_sun.pass && vk_staging_used(vk_frame.slot) + more > (256ull << 20) && vk_staging_used(vk_frame.slot) > 0) flush_now();
}

/* The slot's timestamps, its fence reached (frame_open waits for it before it records the slot again): nothing waits
   here. The time between two marks is the zone's the first one opened (from the start: the slot's first zone; to the
   end: its last). */
static void read_timestamps(int slot) {
    uint64_t t[TS_SLOT];
    int n = vk_frame.ts_n[slot] < TS_MARKS ? vk_frame.ts_n[slot] : TS_MARKS, zone = vk_frame.ts_zone0[slot], i;
    if (!vk_frame.ts[slot]) return;
    vk_frame.ts[slot] = 0;
    if (vkGetQueryPoolResults(VC.device, vk_frame.qp, (uint32_t)slot * TS_SLOT, (uint32_t)(2 + n),
                              sizeof(uint64_t) * (size_t)(2 + n), t, sizeof(uint64_t),
                              VK_QUERY_RESULT_64_BIT) == VK_SUCCESS && t[1] > t[0]) {
        uint64_t ns = (uint64_t)((double)(t[1] - t[0]) * vk_frame.ts_period), prev = t[0];
        vk_stats.gpu_ns += ns;
        if (ns > vk_stats.gpu_ns_max) vk_stats.gpu_ns_max = ns;
        vk_stats.frames_timed++;
        vk_frame.gpu.frames++;
        vk_frame.gpu.ns += ns;
        if (ns > vk_frame.gpu.ns_max) vk_frame.gpu.ns_max = ns;
        if (!vk_frame.ts_zoned[slot]) return;
        vk_frame.gpu.zone_frames++;
        for (i = 0; i < n; i++) {
            uint64_t m = t[2 + i];
            if (m < prev) m = prev;
            if (m > t[1]) m = t[1];
            vk_frame.gpu.zone_ns[zone] += (uint64_t)((double)(m - prev) * vk_frame.ts_period);
            if (zone == GFX_ZONE_SUN_READ && vk_frame.ts_probe[slot]) vk_frame.gpu.read_ns += (uint64_t)((double)(m - prev) * vk_frame.ts_period);
            prev = m;
            zone = vk_frame.ts_zone[slot][i];
        }
        if (vk_frame.ts_probe[slot]) vk_frame.gpu.reads++;
        vk_frame.gpu.zone_ns[zone] += (uint64_t)((double)(t[1] - prev) * vk_frame.ts_period);
    }
}

/* gfx_gpu_zone: on a frame of the zones' sample, a mark where the zone changes, on the frame's command buffer between
   passes and in a cascade's pass, in the pass's list when its commands are recorded by several threads (rc_cmd: the
   mark keeps its place among them). Before the frame's first command, the frame starts in the zone (frame_open). */
int vkg_gpu_zone(int zone) {
    int was = vk_frame.zone, s = vk_frame.slot;
    uint32_t q;
    if (zone < 0 || zone >= GFX_ZONES || zone == was) return was;
    vk_frame.zone = zone;
    if (!vk_frame.open || !vk_live() || !vk_frame.ts[s] || !vk_frame.ts_zoned[s]) return was;
    if (vk_frame.ts_n[s] >= TS_MARKS) {
        /* no mark left: the last zone keeps the rest of the frame (said once) */
        if (vk_frame.ts_n[s] == TS_MARKS) {
            if (!vk_frame.ts_full++)
                pc_log("vulkan: frame %u changed zone more than %d times: its last zone keeps the rest of it (the perf lines)", vk_frame.frame,
                       TS_MARKS);
            vk_frame.ts_n[s]++;
        }
        return was;
    }
    q = (uint32_t)s * TS_SLOT + 2u + (uint32_t)vk_frame.ts_n[s];
    if (vk_frame.rendering && !vk_sun.pass) {
        rc_cmd(RC_TS, &q, sizeof(q));
    } else {
        VkCommandBuffer cb = cmd_draw();
        if (!cb) return was;
        vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, vk_frame.qp, q);
    }
    vk_frame.ts_zone[s][vk_frame.ts_n[s]++] = (uint8_t)zone;
    return was;
}

void vkg_gpu_take(GfxGpuTimes *t) {
    *t = vk_frame.gpu;
    memset(&vk_frame.gpu, 0, sizeof(vk_frame.gpu));
}

/* ---- the machine and the frame ---- */

static void on_exit_shutdown(void);

/* The frames' objects: a command pool per thread and frame, the semaphores, the fences, the timestamps' pool. */
static int frame_objects_make(void) {
    int s, k;
    VkSemaphoreCreateInfo si;
    VkFenceCreateInfo fi;
    VkQueryPoolCreateInfo qi;
    for (s = 0; s < VK_FRAMES; s++) {
        for (k = 0; k < vk_frame.threads; k++) {
            /* One pool per thread and frame (step E records on several cores; the main thread only, today). */
            VkCommandPoolCreateInfo pci;
            memset(&pci, 0, sizeof(pci));
            pci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
            pci.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
            pci.queueFamilyIndex = VC.family;
            if (vkCreateCommandPool(VC.device, &pci, 0, &vk_frame.ctx[s][k].pool) != VK_SUCCESS) return 0;
            vk_frame.ctx[s][k].n = vk_frame.ctx[s][k].used = 0;
        }
    }
    memset(&si, 0, sizeof(si));
    si.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    memset(&fi, 0, sizeof(fi));
    fi.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    for (s = 0; s < VK_FRAMES; s++) {
        if (vkCreateSemaphore(VC.device, &si, 0, &vk_frame.acquired[s]) != VK_SUCCESS || vkCreateFence(VC.device, &fi, 0, &vk_frame.fence[s]) != VK_SUCCESS) return 0;
    }
    if (vkCreateFence(VC.device, &fi, 0, &vk_frame.flush_fence) != VK_SUCCESS) return 0;
    memset(&qi, 0, sizeof(qi));
    qi.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
    qi.queryCount = TS_SLOT * VK_FRAMES;
    if (vkCreateQueryPool(VC.device, &qi, 0, &vk_frame.qp) != VK_SUCCESS) return 0;
    vk_frame.ts_period = (double)VC.props.limits.timestampPeriod;
    return 1;
}

static void frame_objects_free(void) {
    int s, k;
    rc_abandon();
    for (s = 0; s < VK_FRAMES; s++) {
        for (k = 0; k < vk_frame.threads; k++) {
            if (vk_frame.ctx[s][k].pool && VC.device) vkDestroyCommandPool(VC.device, vk_frame.ctx[s][k].pool, 0);
            memset(&vk_frame.ctx[s][k], 0, sizeof(vk_frame.ctx[s][k]));
        }
        if (vk_frame.acquired[s] && VC.device) vkDestroySemaphore(VC.device, vk_frame.acquired[s], 0);
        if (vk_frame.fence[s] && VC.device) vkDestroyFence(VC.device, vk_frame.fence[s], 0);
        vk_frame.acquired[s] = 0;
        vk_frame.fence[s] = 0;
        vk_frame.submitted[s] = 0;
        vk_frame.ts[s] = 0;
    }
    if (vk_frame.flush_fence && VC.device) vkDestroyFence(VC.device, vk_frame.flush_fence, 0);
    if (vk_frame.qp && VC.device) vkDestroyQueryPool(VC.device, vk_frame.qp, 0);
    vk_frame.flush_fence = 0;
    vk_frame.qp = 0;
    vk_frame.open = 0;
    vk_frame.upload = vk_frame.draw = 0;
    vk_frame.rendering = 0;
    vk_frame.cur = 0;
    vk_frame.presented = 0;
}

int vkg_init(void) {
    SDL_Window *w;
    const DisplayKeys *keys = display_keys();
    int sw = 0, sh = 0;
    /* Validation=1: the Khronos layer with its synchronisation checks; 2: with its GPU-assisted checks (the bindless
       table's reads and the buffer addresses checked by the shaders themselves; slow, for a search). */
#ifdef RFPC_DEBUG
    int validation = pc_setting_int("Validation", 1);
#else
    int validation = pc_setting_int("Validation", 0);
#endif
    /* Each part a part of the start's step (pc_watch_substep): a crash names it. The Vulkan layers the loader adds by
       itself (the overlays of other programs) first, written to log.txt, all off with the option NoOverlays. */
    pc_watch_substep("the Vulkan layers");
    pc_vk_layers_start();
    pc_watch_substep("the window");
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        pc_log("rfpc: SDL video: %s", SDL_GetError());
        return 0;
    }
    /* The window of rfpc.ini (pc_window_open), Vulkan with the game's display keys: FSAA, VSync (Config.ini, read over
       by rfpc.ini in gfx_init) and the option Tearing. */
    w = pc_window_open();
    if (!w) return 0;
    if (!vk_core_init(w, validation, keys->vsync != 0, pc_setting_int("Tearing", 0) != 0, keys->fsaa)) return 0;
    /* The exclusive full screen: its display mode set only now, Vulkan made whole and its first picture shown */
    if (pc_window_exclusive_pending()) vk_core_exclusive_start();
    pc_watch_substep("the renderer's own objects");
    memset(&vk_frame, 0, sizeof(vk_frame));
    memset(&vk_state, 0, sizeof(vk_state));
    memset(vk_targets, 0, sizeof(vk_targets));
    vk_frame.threads = thread_core_count() < VK_THREADS_MAX ? thread_core_count() : VK_THREADS_MAX;
    if (vk_frame.threads < 1) vk_frame.threads = 1;
    if (!frame_objects_make()) return 0;
    if (!vk_mem_init()) return 0;
    rc_setup();
    /* Tests (the measures of a span of frames, the test word "perfspan="): ZoneEveryFrame=1 (rfpc.ini or
       --ZoneEveryFrame 1) puts every frame in the zones' sample (its marks then cost every frame what they cost one
       in 250 ms: docs/PORTING_PC.md 43). */
    vk_frame.zone_every = pc_setting_int("ZoneEveryFrame", 0) != 0;
    /* the main view's depth prepass (vk_prepass): DepthPrepass=0 none (a test) */
    vk_prepass.on = pc_setting_int("DepthPrepass", 1) != 0;
    if (vk_frame.zone_every) pc_log("vulkan: ZoneEveryFrame 1: every frame timed by zone (a test)");
    vk_frame.ready = 1;
    /* ~Tone Mapping read before the screen is made (its HDR picture, vk_tone.c) */
    if (!vk_tone_init() || !vk_tex_init() || !vk_prog_init() || !vk_hlsl_init()) return 0;
    /* the screen's images, at the surface's size (a window shown minimised: its asked size until it has one) */
    vk_frame.surface_n = plat_surface_size(&sw, &sh);
    if (sw <= 0 || sh <= 0) pc_surface_default(&sw, &sh);
    if (!screen_make(sw, sh)) return 0;
    frame_open();
    /* OpenGL's first state */
    vk_state.color[0] = vk_state.color[1] = vk_state.color[2] = vk_state.color[3] = 1.0f;
    gfx_mat_identity(vk_state.mv);
    gfx_mat_identity(vk_state.proj);
    vk_state.st.depth_func = GFX_LESS;
    vk_state.st.depth_write = 1;
    vk_state.st.src = GFX_ONE;
    vk_state.st.dst = GFX_ZERO;
    vk_state.front_ccw = 1;
    vk_state.vp[2] = vk_targets[0].w;
    vk_state.vp[3] = vk_targets[0].h;
    vk_state.bdirty = 1;
    snprintf(vk_frame.report, sizeof(vk_frame.report),
             "render: PC, Vulkan %u.%u (%s), screen %dx%d pixels (the surface's)%s, FSAA %d: %d samples, VSync %d%s, %s%s; cockpit faces and rear "
             "view on the GPU at the game's size",
             VK_API_VERSION_MAJOR(VC.api), VK_API_VERSION_MINOR(VC.api), VC.device_name, vk_targets[0].w, vk_targets[0].h,
             (SDL_GetWindowFlags(w) & SDL_WINDOW_FULLSCREEN) ? ", full screen" : "", VC.fsaa, VC.samples, VC.vsync,
             VC.tearing ? " (option Tearing)" : "", VC.present_fifo ? "vertical sync" : "no vertical sync", VC.validation ? ", validation layer" : "");
    if (vk_tone_on()) {
        size_t n = strlen(vk_frame.report);
        snprintf(vk_frame.report + n, sizeof(vk_frame.report) - n, "; ~Tone Mapping: the world in %s, GT7's curve",
                 vk_color_format(VK_COLOR_HDR) == VK_FORMAT_B10G11R11_UFLOAT_PACK32 ? "R11G11B10F" : "RGBA16F");
    }
    pc_on_exit(on_exit_shutdown);
    return 1;
}

void vkg_shutdown(void) {
    int k;
    if (!vk_frame.ready) return;
    checkpoints_slot(2, 0);
    if (VC.device) {
        vkDeviceWaitIdle(VC.device);
        vk_tone_shutdown();
        vk_post_shutdown();
        vk_rain_shutdown();
        vk_glass_shutdown();
        vk_hlsl_shutdown();
        vk_prog_shutdown();
    } else {
        /* the device lost and not made again: only the CPU's side is left */
        vk_prog_shutdown();
    }
    for (k = 0; k < TARGETS_MAX; k++) {
        if (vk_targets[k].used) target_destroy_now(&vk_targets[k]);
    }
    sun_images_free();
    readback_free();
    copies_drop();
    cover_free(1);
    for (k = 0; k < vk_block_count; k++) vk_mem_free_now(&vk_blocks[k].a);
    for (k = 0; k < vk_buffer_count; k++) {
        free(vk_buf_at(k)->cpu);
        vk_buf_at(k)->cpu = 0;
    }
    vk_tex_shutdown();
    vk_mem_shutdown();
    frame_objects_free();
    vk_frame.ready = 0;
    vk_core_shutdown();
}

static void on_exit_shutdown(void) {
    vkg_shutdown();
}

const char *vkg_report(void) {
    return vk_frame.report;
}

void vkg_screen_size(int *w, int *h) {
    if (w) *w = vk_targets[0].w;
    if (h) *h = vk_targets[0].h;
}

void vkg_frame_begin(void) {
    /* The screen, cleared black (colour and depth), all of it. */
    rendering_end();
    /* the interface's picture in place (the world's HDR picture cleared at its first pass) */
    if (vk_world.on && vk_targets[0].used) pic_swap(&vk_targets[0]);
    memset(&vk_world, 0, sizeof(vk_world));
    vk_world.clear = 1;
    vk_frame.cur = 0;
    frame_open();
    vk_frame.clear_next = 1;
    vk_state.vp[0] = vk_state.vp[1] = 0;
    vk_state.vp[2] = vk_targets[0].w;
    vk_state.vp[3] = vk_targets[0].h;
    rendering_begin();
}

/* A capture asked: capture.txt in the run folder (its text names the picture, written to captures/NAME.png there),
   checked every 30 frames. */
static void capture_poll(void) {
    FILE *f;
    char path[1024];
    if (pc_capture_take(vk_frame.capture_name, sizeof(vk_frame.capture_name))) {
        if (!vk_frame.capture_name[0]) snprintf(vk_frame.capture_name, sizeof(vk_frame.capture_name), "frame_%u",
                                                vk_frame.frame);
        vk_frame.capture_wait = 1;
        return;
    }
    if (vk_frame.frame % 30u != 0u) return;
    snprintf(path, sizeof(path), "%s/capture.txt", plat_port_dir());
    f = fopen(path, "rb");
    if (!f) return;
    {
        size_t n = fread(vk_frame.capture_name, 1, sizeof(vk_frame.capture_name) - 1, f);
        vk_frame.capture_name[n] = 0;
        while (n > 0 && (vk_frame.capture_name[n - 1] == '\n' || vk_frame.capture_name[n - 1] == '\r' || vk_frame.capture_name[n - 1] == ' ')) vk_frame.capture_name[--n] = 0;
    }
    fclose(f);
    remove(path);
    if (!vk_frame.capture_name[0]) snprintf(vk_frame.capture_name, sizeof(vk_frame.capture_name), "frame_%u",
                                            vk_frame.frame);
    vk_frame.capture_wait = 1;
}

/* The screen's single-sample picture, left as a transfer's source: its colour, or (multisampled) resolved into its
   picture. */
VkImage screen_final(VkCommandBuffer cb) {
    Target *s = &vk_targets[0];
    VkImageResolve rr;
    vk_barrier(cb, s->color, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, s->clayout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
               VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
               VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    s->clayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    if (s->samples <= 1) return s->color;
    vk_barrier(cb, s->resolve, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, VK_IMAGE_LAYOUT_UNDEFINED,
               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, 0,
               VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    memset(&rr, 0, sizeof(rr));
    rr.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    rr.srcSubresource.layerCount = 1;
    rr.dstSubresource = rr.srcSubresource;
    rr.extent.width = (uint32_t)s->w;
    rr.extent.height = (uint32_t)s->h;
    rr.extent.depth = 1;
    vkCmdResolveImage(cb, s->color, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, s->resolve,
                      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &rr);
    vk_barrier(cb, s->resolve, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
               VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
               VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    vk_stats.resolves++;
    return s->resolve;
}

static void device_after_frame(void);

/* The frame done: the next one's number and slot. */
static void frame_advance(void) {
    rc_abandon();
    vk_frame.capture_wait = 0;
    vk_frame.open = 0;
    vk_frame.rendering = 0;
    vk_frame.cur = 0;
    vk_frame.upload = vk_frame.draw = 0;
    vk_frame.frame++;
    vk_frame.slot = (int)(vk_frame.frame % VK_FRAMES);
    vk_stats.frames++;
}

/* The screen's picture copied to a buffer the CPU reads, when a capture waits; an empty span otherwise. */
static VkSpan capture_copy(VkCommandBuffer cb, const Target *s, VkImage final) {
    VkSpan shot;
    VkBufferImageCopy rg;
    memset(&shot, 0, sizeof(shot));
    if (!vk_frame.capture_wait) return shot;
    shot = vk_arena((VkDeviceSize)s->w * (VkDeviceSize)s->h * 4u, 16);
    if (!shot.map) return shot;
    memset(&rg, 0, sizeof(rg));
    rg.bufferOffset = shot.offset;
    rg.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    rg.imageSubresource.layerCount = 1;
    rg.imageExtent.width = (uint32_t)s->w;
    rg.imageExtent.height = (uint32_t)s->h;
    rg.imageExtent.depth = 1;
    vkCmdCopyImageToBuffer(cb, final, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, shot.buffer, 1, &rg);
    return shot;
}

/* The swapchain's picture for this frame, or UINT32_MAX: frame dropped, surface lost, swapchain stale or window
   minimised (*minimised then set). */
static uint32_t swapchain_acquire(int *minimised) {
    uint32_t image = UINT32_MAX;
    VkResult r;
    uint64_t t0;
    int no_wait;
    *minimised = 0;
    t0 = thread_now_us();
    /* Delay Video Swap (player file, spec_pc_video 1.6, 7.2): with the vertical sync, the presentation does not wait.
       While the card is still busy with the frame presented before (its fence not reached: with FIFO it waits for the
       display) or no picture of the swapchain is free, this frame is dropped and the next one shows, as the game's
       presentation "without waiting" (Direct3D's "still drawing"). MAILBOX and IMMEDIATE never wait: nothing to do.
       Only a main loop's frame: the game presents its other pictures (loading screens, still pictures) waiting
       (display_swap_may_drop, spec_pc_video 9.9). */
    no_wait = VC.present_fifo && display_swap_may_drop();
    if (no_wait && vk_frame.presented == vk_frame.frame &&
        vkGetFenceStatus(VC.device, vk_frame.fence[(vk_frame.frame - 1u) % VK_FRAMES]) == VK_NOT_READY) {
        vk_stats.dropped++;
    } else if (VC.test_surface_lost) {
        /* test command "surfacelost": this acquisition answers VK_ERROR_SURFACE_LOST_KHR */
        VC.test_surface_lost = 0;
        pc_log("vulkan: VK_ERROR_SURFACE_LOST_KHR at the acquisition (test command surfacelost), frame %u",
               vk_frame.frame);
        VC.surface_lost = 1;
    } else if (vk_core_swapchain_ready()) {
        r = vkAcquireNextImageKHR(VC.device, VC.swapchain, no_wait ? 0 : UINT64_MAX, vk_frame.acquired[vk_frame.slot], 0, &image);
        if (r == VK_ERROR_SURFACE_LOST_KHR) {
            /* the window's surface gone: it and the swapchain are made again at the frame's end */
            pc_log("vulkan: VK_ERROR_SURFACE_LOST_KHR at the acquisition, frame %u", vk_frame.frame);
            VC.surface_lost = 1;
            image = UINT32_MAX;
        } else if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT) {
            /* The exclusive full screen lost (Alt-Tab): the swapchain made again, the mode asked again with the focus. */
            if (r == VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT) vk_core_fse_lost();
            VC.stale = 1;
            image = UINT32_MAX;
        } else if (r == VK_NOT_READY || r == VK_TIMEOUT) {
            image = UINT32_MAX;
            vk_stats.dropped++;
        } else if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) {
            vk_core_lost(r, "the acquisition", vk_frame.frame);
            image = UINT32_MAX;
        }
    } else {
        *minimised = !VC.surface_lost && vk_live();
    }
    vk_stats.acquire_us += thread_now_us() - t0;
    return image;
}

/* The screen's picture blitted to the swapchain's, left ready to present. */
static void swapchain_blit(VkCommandBuffer cb, const Target *s, VkImage final, uint32_t image) {
    VkImageBlit b;
    VkImage dst = VC.images[image];
    int same;
    vk_barrier(cb, dst, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, VK_IMAGE_LAYOUT_UNDEFINED,
               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
               VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, 0, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    memset(&b, 0, sizeof(b));
    b.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    b.srcSubresource.layerCount = 1;
    b.srcOffsets[1].x = s->w;
    b.srcOffsets[1].y = s->h;
    b.srcOffsets[1].z = 1;
    b.dstSubresource = b.srcSubresource;
    b.dstOffsets[1].x = (int32_t)VC.extent.width;
    b.dstOffsets[1].y = (int32_t)VC.extent.height;
    b.dstOffsets[1].z = 1;
    /* (RenderScale: the surface larger or smaller than the window, filtered) */
    same = (uint32_t)s->w == VC.extent.width && (uint32_t)s->h == VC.extent.height;
    vkCmdBlitImage(cb, final, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b,
                   same ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
    vk_barrier(cb, dst, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
               VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
               VK_PIPELINE_STAGE_2_NONE, 0);
}

/* The swapchain's picture presented; a lost surface, a lost exclusive full screen or a stale swapchain noted for the
   frame's end. */
static void swapchain_present(uint32_t image) {
    VkPresentInfoKHR pi;
    VkResult r;
    uint64_t t0;
    t0 = thread_now_us();
    memset(&pi, 0, sizeof(pi));
    pi.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    pi.waitSemaphoreCount = 1;
    pi.pWaitSemaphores = &VC.rendered[image];
    pi.swapchainCount = 1;
    pi.pSwapchains = &VC.swapchain;
    pi.pImageIndices = &image;
    r = vkQueuePresentKHR(VC.queue, &pi);
    if (VC.test_lost && r == VK_SUCCESS) {
        /* test command "devicelost": the presentation answers VK_ERROR_DEVICE_LOST (the frame itself went through),
           and everything follows as after a reset by the driver */
        VC.test_lost = 0;
        VC.simulated = 1;
        vk_core_lost(VK_ERROR_DEVICE_LOST, "the presentation (test command devicelost)", vk_frame.frame);
        VC.simulated = 0;
    }
    vk_core_lost(r, "the presentation", vk_frame.frame);
    if (r == VK_ERROR_SURFACE_LOST_KHR) {
        pc_log("vulkan: VK_ERROR_SURFACE_LOST_KHR at the presentation, frame %u", vk_frame.frame);
        VC.surface_lost = 1;
    }
    if (r == VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT) vk_core_fse_lost();
    if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR || r == VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT) VC.stale = 1;
    vk_stats.present_us += thread_now_us() - t0;
    vk_frame.presented = vk_frame.frame + 1u;
}

/* The captured picture written to captures/NAME.png of the run folder, once the frame's fence is reached. */
static void capture_write(const Target *s, VkSpan shot) {
    char path[1024];
    int y;
    uint8_t *rgba = malloc((size_t)s->w * (size_t)s->h * 4);
    if (vk_live()) vk_core_lost(vkWaitForFences(VC.device, 1, &vk_frame.fence[vk_frame.slot], VK_TRUE, UINT64_MAX),
                                "a capture's fence", vk_frame.frame);
    if (rgba && vk_live()) {
        for (y = 0; y < s->h; y++) {
            uint8_t *row = rgba + (size_t)y * (size_t)s->w * 4;
            int x;
            memcpy(row, shot.map + (size_t)y * (size_t)s->w * 4, (size_t)s->w * 4);
            for (x = 0; x < s->w; x++) row[x * 4 + 3] = 255;
        }
        snprintf(path, sizeof(path), "%s/captures", plat_port_dir());
        plat_mkdir(path);
        snprintf(path, sizeof(path), "%s/captures/%s.png", plat_port_dir(), vk_frame.capture_name);
        pc_log("rfpc: capture %s (%dx%d) %s", path, s->w, s->h,
               gfx_pc_write_png(path, rgba, s->w, s->h) ? "written" : "NOT written");
    }
    free(rgba);
}

void vkg_frame_end(int system_dialog) {
    uint32_t image = UINT32_MAX;
    Target *s = &vk_targets[0];
    VkCommandBuffer cb;
    VkSpan shot;
    VkImage final;
    int minimised = 0;
    (void)system_dialog;
    if (!vk_frame.ready) return;
    capture_poll();
    if (!vk_live()) {
        /* The device lost (during this frame or before): nothing is shown, the screen keeps its last picture and the
           game goes on, as the game's presentation while its device is lost (spec_finitions_pc 6.3); the device is made
           again here, at the frame's end. */
        frame_advance();
        device_after_frame();
        return;
    }
    cb = cmd_draw();
    rendering_end();
    /* the world's picture brought to the screen (~Tone Mapping), the interface's in place */
    world_finish();
    cb = cmd_draw();
    if (!cb) {
        frame_advance();
        device_after_frame();
        return;
    }
    /* the screen's picture (resolved when multisampled) to the swapchain's */
    final = screen_final(cb);
    shot = capture_copy(cb, s, final);
    image = swapchain_acquire(&minimised);
    if (image != UINT32_MAX) swapchain_blit(cb, s, final, image);
    checkpoint(CK_FRAME_END, 0, 0, 0, cb);
    vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, vk_frame.qp, (uint32_t)vk_frame.slot * TS_SLOT + 1u);
    vk_stats.record_us += thread_now_us() - vk_frame.t_open;
    vk_record.acc_us += thread_now_us() - vk_frame.t_open;
    vk_record.acc_frames++;
    submit(1, image);
    if (image != UINT32_MAX) {
        swapchain_present(image);
    } else if (minimised) {
        /* minimised: no picture to show, a frame's time instead */
        SDL_Delay(16);
    }
    if (vk_frame.capture_wait && shot.map) capture_write(s, shot);
    vk_prog_frame_end();
    frame_advance();
    /* between this frame and the next: the screen follows the surface; a surface or a device lost is made again */
    screen_follow_surface();
    device_after_frame();
}
unsigned vkg_frame_number(void) {
    return vk_frame.frame;
}

void vkg_finish(void) {
    if (!vk_live()) return;
    if (vk_frame.open) flush_now();
    else vkQueueWaitIdle(VC.queue);
}

/* ---- the card awake for the first frames (gfx.h gfx_warm_up; docs/PORTING_PC.md "The card awake for the first
   frames") ----
   A load leaves the card little to do, and its driver lowers its clocks (the author's card at 210 to 300 MHz for its
   cores and 405 MHz for its memory, against 2,820 and 10,501 MHz while racing); the first frames after the load then
   ran at those clocks, 90 to 350 ms each, until the driver raised them. At a load's end, rounds of copies within a
   scratch buffer of the device are run, each the same work timed by the card's own clock, until the card is awake: a
   round within a quarter of the run's fastest so far, or, at the run's first load (no fastest known yet), rounds that
   got WARM_SPEEDUP times faster than the first and then held; WARM_MAX_US at most. The rounds have their own command
   pool (the frame's command buffers are counted, cb_new) and run alone on the queue; nothing drawn, nothing kept; the
   frame's clock starts again after them, so that the frame's timings leave them out. */
#define WARM_HALF (8u << 20) /* the scratch buffer's halves, copied to each other */
#define WARM_COPIES 64       /* a round: about 1.2 ms of the author's card at its working clocks */
#define WARM_MAX_US 300000
#define WARM_SPEEDUP 3
static uint64_t g_warm_best; /* the run's fastest round (us), 0 before the first warm-up */

/* The warm-up's own objects: its command pool and buffer, the two timestamps around a round, the scratch buffer. */
typedef struct {
    VkCommandPool pool;
    VkCommandBuffer cb;
    VkQueryPool qp;
    VkAlloc a;
    int has_a;
} WarmKit;

static void warm_kit_free(WarmKit *k) {
    if (k->has_a) vk_mem_free_now(&k->a);
    if (k->qp) vkDestroyQueryPool(VC.device, k->qp, 0);
    if (k->pool) vkDestroyCommandPool(VC.device, k->pool, 0);
    memset(k, 0, sizeof(*k));
}

static int warm_kit_make(WarmKit *k) {
    VkCommandPoolCreateInfo pci;
    VkCommandBufferAllocateInfo ai;
    VkQueryPoolCreateInfo qi;
    int ok;
    memset(k, 0, sizeof(*k));
    memset(&pci, 0, sizeof(pci));
    pci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pci.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    pci.queueFamilyIndex = VC.family;
    memset(&ai, 0, sizeof(ai));
    ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    memset(&qi, 0, sizeof(qi));
    qi.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
    qi.queryCount = 2;
    ok = vkCreateCommandPool(VC.device, &pci, 0, &k->pool) == VK_SUCCESS;
    ai.commandPool = k->pool;
    ok = ok && vkAllocateCommandBuffers(VC.device, &ai, &k->cb) == VK_SUCCESS;
    ok = ok && vkCreateQueryPool(VC.device, &qi, 0, &k->qp) == VK_SUCCESS;
    ok = ok && (k->has_a = vk_mem_buffer(VK_POOL_DEVICE_BUF, 2 * WARM_HALF, &k->a)) != 0;
    if (!ok) warm_kit_free(k);
    return ok;
}

static void warm_round(VkCommandBuffer cb, const VkAlloc *a) {
    VkBufferCopy c;
    VkMemoryBarrier2 mb;
    VkDependencyInfo di;
    int i;
    memset(&mb, 0, sizeof(mb));
    mb.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    mb.srcStageMask = mb.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
    memset(&di, 0, sizeof(di));
    di.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    di.memoryBarrierCount = 1;
    di.pMemoryBarriers = &mb;
    for (i = 0; i < WARM_COPIES; i++) {
        c.srcOffset = a->offset + (i & 1 ? WARM_HALF : 0);
        c.dstOffset = a->offset + (i & 1 ? 0 : WARM_HALF);
        c.size = WARM_HALF;
        vkCmdCopyBuffer(cb, a->buffer, a->buffer, 1, &c);
        vkCmdPipelineBarrier2(cb, &di);
    }
}

/* One round recorded into the warm-up's own command buffer between two timestamps, submitted alone and waited for
   (the flushes' fence, free between two flushes): its time on the card's clock in microseconds (1 at least), 0 when
   the device is lost or the time is not read. */
static uint64_t warm_round_run(WarmKit *k) {
    VkCommandBufferBeginInfo bi;
    VkSubmitInfo si;
    uint64_t t[2];
    vkResetCommandPool(VC.device, k->pool, 0);
    memset(&bi, 0, sizeof(bi));
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(k->cb, &bi);
    vkCmdResetQueryPool(k->cb, k->qp, 0, 2);
    vkCmdWriteTimestamp2(k->cb, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, k->qp, 0);
    warm_round(k->cb, &k->a);
    vkCmdWriteTimestamp2(k->cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, k->qp, 1);
    vkEndCommandBuffer(k->cb);
    memset(&si, 0, sizeof(si));
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &k->cb;
    vk_core_lost(vkQueueSubmit(VC.queue, 1, &si, vk_frame.flush_fence), "the card's warm-up", vk_frame.frame);
    if (!vk_live()) return 0;
    vk_core_lost(vkWaitForFences(VC.device, 1, &vk_frame.flush_fence, VK_TRUE, UINT64_MAX), "the card's warm-up",
                 vk_frame.frame);
    vkResetFences(VC.device, 1, &vk_frame.flush_fence);
    if (!vk_live() || vkGetQueryPoolResults(VC.device, k->qp, 0, 2, sizeof(t), t, sizeof(uint64_t),
                                            VK_QUERY_RESULT_64_BIT) != VK_SUCCESS || t[1] <= t[0])
        return 0;
    return (uint64_t)((double)(t[1] - t[0]) * vk_frame.ts_period / 1000.0) + 1;
}

/* The open frame's clock started again (its first timestamp, its zones, its recording's start), as frame_open sets
   them: the warm-up's rounds left out of the frame's timings. */
static void frame_clock_restart(void) {
    VkCommandBuffer cb = vk_cmd_upload();
    uint32_t s = (uint32_t)vk_frame.slot;
    if (!cb) return;
    vkCmdResetQueryPool(cb, vk_frame.qp, s * TS_SLOT, TS_SLOT);
    vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, vk_frame.qp, s * TS_SLOT);
    vk_frame.ts_n[s] = 0;
    vk_frame.t_open = thread_now_us();
}

/* The rounds until the card is awake (the section's rule above); their count, the first's and the last's times. */
static int warm_rounds(WarmKit *k, uint64_t *first, uint64_t *last) {
    uint64_t t0 = thread_now_us(), prev = 0, best = 0, t;
    int rounds = 0, known = g_warm_best != 0;
    while (thread_now_us() - t0 < WARM_MAX_US && (t = warm_round_run(k)) != 0) {
        if (!rounds++) *first = t;
        *last = t;
        if (!best || t < best) best = t;
        if (known && t * 4 <= g_warm_best * 5) break; /* within a quarter of the run's fastest: awake */
        if (!known && rounds >= 3 && t * WARM_SPEEDUP <= *first && t * 10 >= prev * 9) break; /* faster, then held */
        prev = t;
    }
    if (best && (!g_warm_best || best < g_warm_best)) g_warm_best = best;
    return rounds;
}

void vkg_warm_up(void) {
    WarmKit k;
    uint64_t t0 = thread_now_us(), first = 0, last = 0;
    int rounds = 0;
    if (!vk_live() || vk_sun.pass) return;
    flush_now(); /* the frame's work so far run first: the rounds are timed alone */
    if (warm_kit_make(&k)) {
        rounds = warm_rounds(&k, &first, &last);
        warm_kit_free(&k);
    }
    frame_clock_restart();
    pc_log("vulkan: the card awake at the load's end: %d round(s) in %.1f ms (the first %.2f ms, the last %.2f ms, the "
           "run's fastest %.2f ms, the card's clock)",
           rounds, (double)(thread_now_us() - t0) / 1000.0, (double)first / 1000.0, (double)last / 1000.0,
           (double)g_warm_best / 1000.0);
}

/* ---- the device lost, made again (spec_finitions_pc 6.3) ----
   The game under Direct3D 9: at each presentation while its device is lost, TestCooperativeLevel; once a Reset is
   possible, its video memory let go of, Reset with the same parameters, its render targets made again and cleared, its
   buffers filled again from its own copies, Direct3D 9 restoring its managed textures; the session never stops. rfpc:
   at the end of the frame that met VK_ERROR_DEVICE_LOST, everything of the device is let go of (device_drop) and made
   again (device_remake: the device and its swapchain on the same instance, surface and GPU, as Reset keeps the
   Direct3D 9 object; everything from the instance on when that device is refused; then every texture from its CPU copy,
   every buffer from its, the render targets cleared, the programs from their SPIR-V; the pipelines as draws ask for
   them). Every handle the common code holds (textures, buffers, targets, programs, the blocks it writes) stays valid.
   When the device cannot be made yet (the driver still resetting), the game goes on without pictures and it is tried
   again every second (port's choice: the game asks Direct3D at each presentation, cheaply; a device is made in tens
   of ms). */

static void device_drop(void) {
    int k;
    vk_load_device_hold(1); /* the models' load thread out of the device meanwhile */
    if (VC.device) vkDeviceWaitIdle(VC.device); /* lost: at once; else (a test) the work in flight ends first */
    readback_free();
    vk_mem_release(0, 1);
    vk_tone_drop();
    vk_post_drop();
    vk_rain_drop();
    vk_glass_drop();
    vk_hlsl_drop();
    vk_prog_drop();
    /* the sun's cascades (made again at their size) and the screen's copies, its picture's and its depth's (made again
       when asked) */
    sun_images_free();
    vk_sun.pass = 0;
    copies_drop();
    /* the cars' cover map (made again when asked) */
    cover_free(1);
    /* the diagnostic's marks of the frames in flight: their arenas go with the device, nothing left to check */
    memset(vk_checkpoints.first, 0, sizeof(vk_checkpoints.first));
    memset(vk_checkpoints.last, 0, sizeof(vk_checkpoints.last));
    for (k = 0; k < TARGETS_MAX; k++) {
        if (vk_targets[k].used) target_images_free(&vk_targets[k]);
    }
    for (k = 0; k < vk_buffer_count; k++) {
        if (vk_buf_at(k)->used && vk_buf_at(k)->a.page) vk_mem_free_now(&vk_buf_at(k)->a);
        if (vk_buf_at(k)->ahead) buf_ahead_drop(vk_buf_at(k));
    }
    vk_tex_drop();
    frame_objects_free();
    /* the wet look's probes in flight: their counters go with the arenas */
    memset((void *)vk_wet_probe.map, 0, sizeof(vk_wet_probe.map));
    vk_wet_probe.addr = 0;
    vk_mem_drop();
    vk_core_drop();
    cmd_forget();
    vk_state.baddr = 0;
    vk_state.bdirty = 1;
    /* (the screen made again with the interface's picture in place) */
    memset(&vk_world, 0, sizeof(vk_world));
    vk_load_device_hold(0);
}

/* Counts of what was made again, for the log line. */
typedef struct Remade {
    int targets, buffers, buffers_failed, buffers_owned;
    uint64_t core_us, tex_us, prog_us, rest_us; /* the time of each part */
} Remade;

static int device_remake(Remade *n) {
    int k, sw = 0, sh = 0;
    uint64_t t0 = thread_now_us();
    memset(n, 0, sizeof(*n));
    if (!vk_core_remake()) return 0;
    n->core_us = thread_now_us() - t0;
    t0 = thread_now_us();
    if (!frame_objects_make() || !vk_mem_remake() || !vk_tex_remake()) return 0;
    n->tex_us = thread_now_us() - t0;
    t0 = thread_now_us();
    if (!vk_prog_remake() || !vk_hlsl_init()) return 0;
    n->prog_us = thread_now_us() - t0;
    t0 = thread_now_us();
    /* the screen at the surface's size, the render targets at theirs, cleared (as the game's restoration) */
    vk_frame.surface_n = plat_surface_size(&sw, &sh);
    if (sw <= 0 || sh <= 0) {
        sw = vk_targets[0].w;
        sh = vk_targets[0].h;
    }
    if (!screen_make(sw, sh)) return 0;
    if (vk_sun.side > 0 && vk_sun.n > 0 && !sun_images()) vk_sun.side = vk_sun.n = 0;
    for (k = 1; k < TARGETS_MAX; k++) {
        Target *t = &vk_targets[k];
        if (!t->used) continue;
        if (target_images_make(t)) {
            vk_tex_target_view(t->tex, t->color, t->cview);
            n->targets++;
        }
    }
    /* the buffers from their CPU copies; those whose owner keeps the bytes (gfx_buf_drop_copy) left empty, not drawn
       until the owner fills them again (the scene cache, as gfx_targets_epoch moves) */
    for (k = 0; k < vk_buffer_count; k++) {
        Buf *b = vk_buf_at(k);
        /* (one the models' load thread filled is made at the main thread's turn: vk_buf_load_finish) */
        if (!b->used || b->block || !b->stored || b->a.page || b->pending) continue;
        if (b->nocopy && !b->cpu) n->buffers_owned++;
        else if (buf_upload(b, b->cpu_bytes, b->cpu)) n->buffers++;
        else n->buffers_failed++;
    }
    cmd_forget();
    vk_state.baddr = 0;
    vk_state.bdirty = 1;
    n->rest_us = thread_now_us() - t0;
    return 1;
}

static void device_after_frame(void) {
    uint64_t now = thread_now_us(), t0;
    Remade n;
    int made;
    if (VC.surface_lost && vk_live() && !vk_frame.dropped) {
        if (!vk_core_surface_remake() && !VC.lost) return; /* tried again at the next frame */
    }
    if (!VC.lost && !vk_frame.dropped) return;
    if (vk_frame.remake_refused) return;
    if (!vk_frame.dropped) {
        if (!vk_mem_can_remake()) {
            /* without VK_EXT_external_memory_host the blocks the CPU writes die with the device, and the common code
               keeps their addresses: the device is not made again (the session goes on without pictures, as before) */
            pc_log("vulkan: the device is not made again: the GPU has no VK_EXT_external_memory_host (the CPU-written blocks would be lost)");
            vk_frame.remake_refused = 1;
            return;
        }
        t0 = thread_now_us();
        device_drop();
        vk_frame.dropped = 1;
        vk_frame.retry_at = 0;
        pc_log("vulkan: the lost device let go of in %.1f ms", (double)(thread_now_us() - t0) / 1000.0);
    }
    if (now < vk_frame.retry_at) return;
    t0 = thread_now_us();
    vk_load_device_hold(1);
    made = device_remake(&n);
    vk_load_device_hold(0);
    if (!made) {
        static unsigned fails;
        device_drop();
        vk_frame.retry_at = thread_now_us() + 1000000u;
        if (fails++ % 10u == 0u) pc_log("vulkan: the device cannot be made again yet (try %u): tried again in 1 s, the session goes on", fails);
        return;
    }
    vk_frame.dropped = 0;
    VC.remade++;
    {
        unsigned tn;
        uint64_t tb, priv = 0, gpu = 0;
        vk_tex_figures(&tn, &tb);
        vk_mem_process(&priv, &gpu);
        pc_log("vulkan: the device made again (loss %u, %u made again) in %.1f ms at frame %u (device to swapchain %.1f, textures %.1f, programs "
               "%.1f, targets and buffers %.1f): %u textures (%u MiB) from their copies, %d buffers (%d failed; %d left to their owner), "
               "%d render targets cleared, %d programs; process memory %u MiB, GPU memory used %u MiB",
               VC.losses, VC.remade, (double)(thread_now_us() - t0) / 1000.0, vk_frame.frame, (double)n.core_us / 1000.0, (double)n.tex_us / 1000.0,
               (double)n.prog_us / 1000.0, (double)n.rest_us / 1000.0, tn, (unsigned)(tb >> 20), n.buffers, n.buffers_failed, n.buffers_owned,
               n.targets + 1,
               vk_prog_count(), (unsigned)(priv >> 20), (unsigned)(gpu >> 20));
    }
}

/* Test command "gpuaddr" (window.txt, plat_pc_input.c): what held a GPU address, as at a loss; 0: the ranges bound
   now (with Checkpoints, vk_core.c). */
void pc_gfx_test_addr(unsigned long long addr) {
    if (addr) vk_core_addr_report((uint64_t)addr, 1, "test command");
    else vk_core_addr_list();
}

/* Test commands (window.txt, plat_pc_input.c): "devicelost" makes the next presentation answer VK_ERROR_DEVICE_LOST,
   "surfacelost" the next acquisition VK_ERROR_SURFACE_LOST_KHR; the port then does what it does after a real loss. */
void pc_gfx_test_lost(int surface) {
    if (surface) VC.test_surface_lost = 1;
    else VC.test_lost = 1;
}

/* Test command "recthreads N" (window.txt): the passes recorded by N workers from the next frame (0: none; at most
   those RecordThreads made), to compare the two ways on one frozen picture. */
void pc_gfx_test_record(int workers) {
    vk_record.want = workers < 0 ? 0 : workers;
}

/* ---- memory and counts ---- */

uint64_t vkg_mem_free(void) {
    uint64_t used[VK_POOLS], pages[VK_POOLS], heap = 0;
    uint32_t i;
    for (i = 0; i < VC.memprops.memoryHeapCount; i++) {
        if ((VC.memprops.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) &&
            VC.memprops.memoryHeaps[i].size > heap)
            heap = VC.memprops.memoryHeaps[i].size;
    }
    vk_mem_figures(used, pages);
    return heap > pages[0] + pages[2] ? heap - pages[0] - pages[2] : 0;
}

void vkg_mem_heaps(char *out, size_t cap) {
    uint64_t used[VK_POOLS], pages[VK_POOLS], tb, priv = 0, gpu = 0;
    unsigned tn;
    vk_mem_figures(used, pages);
    vk_tex_figures(&tn, &tb);
    /* The process's private memory and the programs alive: what a change of series must leave as a start would
       (~Series Refresh, docs/PORTING.md "Change of series (port choice)"). */
    vk_mem_process(&priv, &gpu);
    snprintf(out, cap,
             "gpu: vertex and index buffers %u MiB in %u MiB of pages, CPU-written blocks %u KiB in %u MiB, images %u MiB in %u MiB (%u textures, "
             "%u MiB), %u MiB of the GPU free; programs %d; process %u MiB",
             (unsigned)(used[0] >> 20), (unsigned)(pages[0] >> 20), (unsigned)(used[1] >> 10), (unsigned)(pages[1] >> 20), (unsigned)(used[2] >> 20),
             (unsigned)(pages[2] >> 20), tn, (unsigned)(tb >> 20), (unsigned)(vkg_mem_free() >> 20), vk_prog_alive(), (unsigned)(priv >> 20));
}

void vkg_stats_lines(void (*log)(const char *line)) {
    char line[600];
    unsigned n = vk_stats.frames ? vk_stats.frames : 1, nt = vk_stats.frames_timed ? (unsigned)vk_stats.frames_timed : 1;
    snprintf(line, sizeof(line),
             "prof vk: %u frames; CPU: recording %.2f ms a frame (from its first command to its submission), submit %.2f ms, acquire %.2f ms, present "
             "%.2f ms; GPU %.2f ms a frame (max %.2f); %.0f draws, %.0f pipeline binds a frame; pipelines made %u, mod descriptor sets %.0f a frame; "
             "uploads %u (%.1f MiB), staging %.1f MiB, flushes %u; arena %.0f KiB a frame; screen %dx%d, %d samples (%u resolves), frames dropped "
             "(Delay Video Swap) %u",
             vk_stats.frames, (double)vk_stats.record_us / 1000.0 / n, (double)vk_stats.submit_us / 1000.0 / n, (double)vk_stats.acquire_us / 1000.0 / n,
             (double)vk_stats.present_us / 1000.0 / n, (double)vk_stats.gpu_ns / 1e6 / nt, (double)vk_stats.gpu_ns_max / 1e6,
             (double)vk_stats.draws / n, (double)vk_stats.pipeline_binds / n, vk_stats.pipelines_made, (double)vk_stats.sets / n, vk_stats.uploads,
             (double)vk_stats.upload_bytes / 1048576.0, (double)vk_staging_total / 1048576.0, vk_stats.flushes,
             (double)vk_arena_used(vk_frame.slot ^ 1) / 1024.0, vk_targets[0].w, vk_targets[0].h, vk_targets[0].samples, vk_stats.resolves, vk_stats.dropped);
    if (log) log(line);
    if (VC.validation) {
        snprintf(line, sizeof(line), "prof vk: validation so far: %u errors, %u warnings", VC.errors, VC.warnings);
        if (log) log(line);
    }
    if (VC.lost) {
        /* The GPU timings stop with it (no fence reached, no timestamp read: "GPU 0.00 ms a frame (max 0.00)"). */
        snprintf(line, sizeof(line), "prof vk: the device is lost since frame %u (VK_ERROR_DEVICE_LOST): nothing is drawn%s", VC.lost_frame,
                 vk_frame.remake_refused ? " (not made again)" : ", made again as soon as it can be");
        if (log) log(line);
    }
    {
        char pl[300];
        vk_pipeline_stats(pl, sizeof(pl));
        snprintf(line, sizeof(line), "prof vk: %s; passes cut %u, secondaries %u, the main thread's wait %.2f ms (RecordThreads: %d workers)", pl,
                 vk_stats.rec_passes, vk_stats.rec_chunks, (double)vk_stats.rec_wait_us / 1000.0, vk_record.workers);
        if (log) log(line);
    }
    {
        char ld[200], pages[240];
        vk_load_line(ld, sizeof(ld));
        vk_mem_pages_line(pages, sizeof(pages));
        snprintf(line, sizeof(line), "prof vk: %s; %s", ld, pages);
        if (log) log(line);
    }
    if (VC.losses) {
        snprintf(line, sizeof(line), "prof vk: devices lost %u, made again %u", VC.losses, VC.remade);
        if (log) log(line);
    }
    if (vk_index_past) {
        snprintf(line, sizeof(line), "prof vk: draws reading indices past their buffer (left out) %u so far",
                 vk_index_past);
        if (log) log(line);
    }
    if (vk_prepass.frames) {
        /* the depth prepass (vk_prepass): its passes, their draws, the lit draws that took its word */
        snprintf(line, sizeof(line),
                 "prof vk: the depth prepass: %llu screen passes with a 3D view, %llu drawn (%.0f draws each), %llu stopped by a blended draw writing "
                 "the depth; lit draws of those passes %llu, %llu of them reading it",
                 (unsigned long long)vk_prepass.frames, (unsigned long long)vk_prepass.runs, vk_prepass.runs ? (double)vk_prepass.sum_draws / (double)vk_prepass.frames : 0.0,
                 (unsigned long long)vk_prepass.stops, (unsigned long long)vk_prepass.all_draws, (unsigned long long)vk_prepass.skips_draws);
        if (log) log(line);
        vk_prepass.frames = vk_prepass.runs = vk_prepass.sum_draws = vk_prepass.stops = vk_prepass.all_draws = vk_prepass.skips_draws = 0;
    }
    if (vk_rain_over.draws || vk_glass_over.draws || vk_rain_over.armed) {
        /* the rain on the cars drawn over the parts whose programs do not read it (vk_rain_over), the windscreen's water (vk_glass_over) */
        snprintf(line, sizeof(line), "prof vk: the rain over the cars' parts whose programs do not read it %.1f draws a frame (%.1f asked), the windscreen's water %.1f",
                 (double)vk_rain_over.draws / n, (double)vk_rain_over.armed / n, (double)vk_glass_over.draws / n);
        if (log) log(line);
        vk_rain_over.draws = vk_glass_over.draws = vk_rain_over.armed = 0;
    }
    {
        unsigned made = vk_stats.pipelines_made;
        memset(&vk_stats, 0, sizeof(vk_stats));
        vk_stats.pipelines_made = made;
        vk_staging_total = 0;
    }
}

void vkg_stats_tail(char *out, size_t cap) {
    unsigned tn;
    uint64_t tb;
    vk_tex_figures(&tn, &tb);
    snprintf(out, cap, "Vulkan textures %u (%u MiB)", tn, (unsigned)(tb >> 20));
}

/* ---- programs (vk_prog.c) and textures (vk_tex.c) behind the table ---- */

GfxProg *vk_prog_make(const GfxProgDesc *d, const char *what); /* vk_prog.c */
void vk_prog_status(char *out, size_t cap);
int vk_prog_cache_hits(void);
void vk_prog_limits(char *out, size_t cap);

GfxProg *vkg_prog_make(const GfxProgDesc *d, const char *what) {
    return vk_prog_make(d, what);
}
GfxProg *vkg_prog_make_mod(const struct HlslShader *s) {
    return vk_hlsl_make(s);
}
void vkg_prog_free(GfxProg *p) {
    /* no longer the program bound */
    if (p && vk_state.prog == p) vk_state.prog = 0;
    vk_prog_free(p);
}
void vkg_prog_status(char *out, size_t cap) {
    vk_prog_status(out, cap);
}
int vkg_prog_cache_hits(void) {
    return vk_prog_cache_hits();
}
void vkg_prog_limits(char *out, size_t cap) {
    vk_prog_limits(out, cap);
}
GlTex vkg_tex_rgba_mips(const uint8_t *rgba, int w, int h, int repeat, int mips) {
    return vk_tex_rgba_mips(rgba, w, h, repeat, mips);
}
GlTex vkg_tex_file(const char *name, const uint8_t *data, size_t size, int repeat, int mip_mode, int skip, int plain,
                   uint32_t key) {
    return vk_tex_file(name, data, size, repeat, mip_mode, skip, plain, key);
}
GlTex vkg_tex_stage(const char *name, const uint8_t *data, size_t size, int skip, int mip_mode, uint32_t key) {
    return vk_tex_stage(name, data, size, skip, mip_mode, key);
}
GlTex vkg_tex_stage_rgba(const char *name, uint8_t **rgba, int w, int h, int skip) {
    return vk_tex_stage_rgba(name, rgba, w, h, skip);
}
unsigned vkg_tex_cube(const uint8_t *data, size_t size) {
    return vk_tex_cube(data, size);
}
/* A reflection mapper's cube (gfx.h): the six faces' pictures copied into the cube's layers by the GPU, in the frame's
   order (after the faces were drawn, before the views that read the cube). */
unsigned vkg_cube_from_targets(unsigned cube, const GlTarget faces[6], int n) {
    VkCommandBuffer cb;
    VkImageCopy reg[6];
    VkImage dst;
    int i, ci;
    if (!cube) cube = vk_tex_cube_blank(n);
    /* the device lost: nothing copied (the cube is made again cleared with it, as the faces) */
    if (!cube || !faces || !vk_live()) return cube;
    ci = vk_tex_index(cube);
    if (ci < 0 || !vk_tex[ci].cube || vk_tex[ci].w != n || !vk_tex[ci].image) return cube;
    for (i = 0; i < 6; i++) {
        int t = (int)faces[i].fbo;
        if (t <= 0 || t >= TARGETS_MAX || !vk_targets[t].used || !vk_targets[t].color || vk_targets[t].w != n || vk_targets[t].h != n) return cube;
    }
    rendering_end();
    cb = vk_frame.open ? cmd_draw() : vk_cmd_upload();
    if (!cb) return cube;
    dst = vk_tex[ci].image;
    memset(reg, 0, sizeof(reg));
    for (i = 0; i < 6; i++) {
        Target *t = &vk_targets[faces[i].fbo];
        vk_barrier(cb, t->color, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, t->clayout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                   VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        t->clayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        reg[i].srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        reg[i].srcSubresource.layerCount = 1;
        reg[i].dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        reg[i].dstSubresource.baseArrayLayer = (uint32_t)i;
        reg[i].dstSubresource.layerCount = 1;
        reg[i].extent.width = (uint32_t)n;
        reg[i].extent.height = (uint32_t)n;
        reg[i].extent.depth = 1;
    }
    vk_barrier(cb, dst, VK_IMAGE_ASPECT_COLOR_BIT, 1, 6, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
               VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
               VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    for (i = 0; i < 6; i++) {
        Target *t = &vk_targets[faces[i].fbo];
        vkCmdCopyImage(cb, t->color, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                       &reg[i]);
    }
    vk_barrier(cb, dst, VK_IMAGE_ASPECT_COLOR_BIT, 1, 6, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
               VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
               VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
               VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    for (i = 0; i < 6; i++) {
        Target *t = &vk_targets[faces[i].fbo];
        vk_barrier(cb, t->color, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                   VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        t->clayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
    return cube;
}
GlTex vkg_tex_face(const uint8_t *rgba, int w, int h) {
    return vk_tex_face(rgba, w, h);
}
int vkg_tex_write_rect(unsigned tex, int w, int h, const uint8_t *rgba, int x0, int y0, int x1, int y1) {
    return vk_tex_write_rect(tex, w, h, rgba, x0, y0, x1, y1);
}
void vkg_tex_repeat(unsigned tex, int repeat) {
    vk_tex_repeat(tex, repeat);
}
void vkg_tex_free(unsigned tex) {
    int i;
    if (vk_load_thread()) {
        /* given back by the main thread, after what the load thread asked of it before (vk_load.c) */
        vk_load_tex_free(tex);
        return;
    }
    for (i = 0; i < 8; i++) {
        if (vk_state.unit[i] == tex) vk_state.unit[i] = 0;
    }
    vk_tex_free(tex);
}
uint32_t vkg_tex_texel(unsigned tex, int w, int x, int y) {
    (void)tex, (void)w, (void)x, (void)y;
    return 0;
}

const GfxBackend gfx_vk_backend = {
    "vulkan",
#define GFX_ENTRY(ret, name, params, args) vkg_##name,
    GFX_BACKEND_API(GFX_ENTRY)
#undef GFX_ENTRY
};
