/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/*
 * The screen and the render targets, the passes drawn on them, the views (viewports, scissors, clears and
 * projections) and the world's part of the frame with ~Tone Mapping (its HDR picture brought to the interface's).
 */

#include "vk_frame_internal.h"

VkWorldPart vk_world;

Target vk_targets[TARGETS_MAX];

/* The render targets' places, taken and given back under their lock: the models' load thread takes one too (a
   cockpit's face, vkg_target_create), at the frames' priority while it holds it (plat.h thread_hold_begin). */
static ThreadMutex g_places;
static int g_places_made;

static void places_lock(void) {
    if (!g_places_made && thread_mutex_create(&g_places, "vk targets") == 0) g_places_made = 1;
    thread_hold_begin();
    if (g_places_made) thread_mutex_lock(&g_places);
}

static void places_unlock(void) {
    if (g_places_made) thread_mutex_unlock(&g_places);
    thread_hold_end();
}

/* A free place, taken (used, emptied otherwise); -1 none. */
static int target_place_take(void) {
    int i;
    places_lock();
    for (i = 1; i < TARGETS_MAX && vk_targets[i].used; i++) {
    }
    if (i < TARGETS_MAX) {
        memset(&vk_targets[i], 0, sizeof(vk_targets[i]));
        vk_targets[i].used = 1;
    }
    places_unlock();
    return i < TARGETS_MAX ? i : -1;
}

static void target_place_give(Target *t) {
    places_lock();
    memset(t, 0, sizeof(*t));
    places_unlock();
}

/* ---- the screen and its mapping ---- */

int vk_image_make(int w, int h, VkFormat fmt, VkImageUsageFlags usage, VkImageAspectFlags aspect, int samples,
                  VkImage *image, VkImageView *view, VkAlloc *mem, const char *name) {
    VkImageCreateInfo ci;
    VkImageViewCreateInfo vi;
    VkMemoryRequirements req;
    memset(&ci, 0, sizeof(ci));
    ci.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.format = fmt;
    ci.extent.width = (uint32_t)w;
    ci.extent.height = (uint32_t)h;
    ci.extent.depth = 1;
    ci.mipLevels = 1;
    ci.arrayLayers = 1;
    ci.samples = samples > 1 ? (VkSampleCountFlagBits)samples : VK_SAMPLE_COUNT_1_BIT;
    ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = usage;
    ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateImage(VC.device, &ci, 0, image) != VK_SUCCESS) return 0;
    /* (named before its memory is bound: the driver's report of the binding carries the name, diagnostic option
       Checkpoints) */
    vk_core_name(VK_OBJECT_TYPE_IMAGE, (uint64_t)(uintptr_t)*image, "%s %dx%d", name, w, h);
    vkGetImageMemoryRequirements(VC.device, *image, &req);
    if (!vk_mem_image(&req, mem)) {
        vkDestroyImage(VC.device, *image, 0);
        *image = 0;
        return 0;
    }
    vkBindImageMemory(VC.device, *image, mem->memory, mem->offset);
    if (!view) return 1; /* only copied to and from (the screen's resolved picture): no view */
    memset(&vi, 0, sizeof(vi));
    vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    vi.image = *image;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = fmt;
    vi.subresourceRange.aspectMask = aspect;
    vi.subresourceRange.levelCount = 1;
    vi.subresourceRange.layerCount = 1;
    if (vkCreateImageView(VC.device, &vi, 0, view) != VK_SUCCESS) {
        vkDestroyImage(VC.device, *image, 0);
        vk_mem_free_now(mem);
        *image = 0;
        return 0;
    }
    return 1;
}

/* A target's images let go of now (its size and kind kept). */
void target_images_free(Target *t) {
    if (VC.device) {
        if (t->cview) vkDestroyImageView(VC.device, t->cview, 0);
        if (t->color) vkDestroyImage(VC.device, t->color, 0);
        if (t->dview) vkDestroyImageView(VC.device, t->dview, 0);
        if (t->depth) vkDestroyImage(VC.device, t->depth, 0);
        if (t->rview) vkDestroyImageView(VC.device, t->rview, 0);
        if (t->resolve) vkDestroyImage(VC.device, t->resolve, 0);
        if (t->alt.cview) vkDestroyImageView(VC.device, t->alt.cview, 0);
        if (t->alt.color) vkDestroyImage(VC.device, t->alt.color, 0);
        if (t->alt.rview) vkDestroyImageView(VC.device, t->alt.rview, 0);
        if (t->alt.resolve) vkDestroyImage(VC.device, t->alt.resolve, 0);
    }
    if (t->ptex) vk_tex_unregister(t->ptex);
    if (t->alt.ptex) vk_tex_unregister(t->alt.ptex);
    vk_mem_free_now(&t->cmem);
    vk_mem_free_now(&t->dmem);
    vk_mem_free_now(&t->rmem);
    vk_mem_free_now(&t->alt.cmem);
    vk_mem_free_now(&t->alt.rmem);
    t->color = t->depth = t->resolve = 0;
    t->cview = t->dview = t->rview = 0;
    t->clayout = t->rlayout = VK_IMAGE_LAYOUT_UNDEFINED;
    t->ptex = 0;
    t->depth_ready = 0;
    if (t == &vk_targets[0]) t->fmt = VK_COLOR_LDR; /* (the interface's picture is made in place again) */
    memset(&t->alt, 0, sizeof(t->alt));
}

/* The screen's two pictures exchanged (~Tone Mapping): the one parked comes in place, the other is parked. */
void pic_swap(Target *t) {
    struct TargetPic in;
    in.color = t->color;
    in.resolve = t->resolve;
    in.cview = t->cview;
    in.rview = t->rview;
    in.cmem = t->cmem;
    in.rmem = t->rmem;
    in.clayout = t->clayout;
    in.rlayout = t->rlayout;
    in.fmt = t->fmt;
    in.ptex = t->ptex;
    t->color = t->alt.color;
    t->resolve = t->alt.resolve;
    t->cview = t->alt.cview;
    t->rview = t->alt.rview;
    t->cmem = t->alt.cmem;
    t->rmem = t->alt.rmem;
    t->clayout = t->alt.clayout;
    t->rlayout = t->alt.rlayout;
    t->fmt = t->alt.fmt;
    t->ptex = t->alt.ptex;
    t->alt = in;
}

void target_destroy_now(Target *t) {
    target_images_free(t);
    memset(t, 0, sizeof(*t));
}

/* Clears a new target's images (colour 0, depth 1) with the uploads, and leaves them in their first layouts. */
static void target_init_images(Target *t, int color_to_attachment) {
    VkCommandBuffer cb = vk_cmd_upload();
    VkClearColorValue cc;
    VkClearDepthStencilValue dc;
    VkImageSubresourceRange r;
    if (!cb) return; /* the device lost meanwhile: made again (and cleared) with it */
    memset(&cc, 0, sizeof(cc));
    memset(&r, 0, sizeof(r));
    r.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    r.levelCount = 1;
    r.layerCount = 1;
    vk_barrier(cb, t->color, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, VK_IMAGE_LAYOUT_UNDEFINED,
               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_CLEAR_BIT,
               VK_ACCESS_2_TRANSFER_WRITE_BIT);
    vkCmdClearColorImage(cb, t->color, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &cc, 1, &r);
    t->clayout = color_to_attachment ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vk_barrier(cb, t->color, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, t->clayout,
               VK_PIPELINE_STAGE_2_CLEAR_BIT,
               VK_ACCESS_2_TRANSFER_WRITE_BIT,
               color_to_attachment ? VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT : VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT,
               color_to_attachment ? VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT : VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    if (t->depth) {
        dc.depth = 1.0f;
        dc.stencil = 0;
        r.aspectMask = depth_aspect();
        vk_barrier(cb, t->depth, depth_aspect(), 1, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        vkCmdClearDepthStencilImage(cb, t->depth, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &dc, 1, &r);
        vk_barrier(cb, t->depth, depth_aspect(), 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_CLEAR_BIT,
                   VK_ACCESS_2_TRANSFER_WRITE_BIT,
                   VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                   VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
    }
}

/* The world's HDR picture of the screen (~Tone Mapping, vk_tone.c), parked beside the interface's: at the screen's
   samples (FSAA: the world's edges resolved in floating point, then brought by the curve), its one-sample picture (the
   multisampled one's resolve) in the table for the curve's pass. Cleared at its first pass of each frame. 0 without
   the GPU memory (the world then drawn on the screen as before). */
static int hdr_pic_make(Target *t) {
    VkFormat f = vk_color_format(VK_COLOR_HDR);
    int ms = t->samples > 1;
    struct TargetPic *a = &t->alt;
    memset(a, 0, sizeof(*a));
    if (!vk_image_make(t->w, t->h, f, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                                       (ms ? 0 : VK_IMAGE_USAGE_SAMPLED_BIT),
                    VK_IMAGE_ASPECT_COLOR_BIT, t->samples, &a->color, &a->cview, &a->cmem, "the world's HDR picture") ||
        (ms && !vk_image_make(t->w, t->h, f, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                           VK_IMAGE_ASPECT_COLOR_BIT, 1, &a->resolve, &a->rview, &a->rmem, "the world's HDR picture resolved"))) {
        if (VC.device) {
            if (a->cview) vkDestroyImageView(VC.device, a->cview, 0);
            if (a->color) vkDestroyImage(VC.device, a->color, 0);
        }
        vk_mem_free_now(&a->cmem);
        memset(a, 0, sizeof(*a));
        return 0;
    }
    a->fmt = VK_COLOR_HDR;
    a->clayout = a->rlayout = VK_IMAGE_LAYOUT_UNDEFINED;
    a->ptex = vk_tex_register(ms ? a->resolve : a->color, ms ? a->rview : a->cview, t->w, t->h, 0, 1);
    vk_tex_note(a->ptex, "(the world's HDR picture)");
    return a->ptex != 0;
}

/* The screen at the surface's size (w x h pixels), multisampled as FSAA asks (VC.samples): its colour and depth, and
   then its single-sample picture the frame's end resolves into; with ~Tone Mapping its HDR picture too (hdr_pic_make).
   0 without the GPU memory. */
int screen_make(int w, int h) {
    Target *t = &vk_targets[0];
    int ms = VC.samples > 1;
    if (w <= 0 || h <= 0) return 0;
    if (t->used) target_destroy_now(t);
    t->used = 1;
    t->w = w;
    t->h = h;
    t->samples = ms ? VC.samples : 1;
    t->fmt = VK_COLOR_LDR;
    if (!vk_image_make(w, h, VK_FORMAT_R8G8B8A8_UNORM,
                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT,
                    t->samples, &t->color, &t->cview, &t->cmem, "screen colour") ||
        !vk_image_make(w, h, VC.depth_format, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, depth_aspect(), t->samples,
                    &t->depth, &t->dview, &t->dmem, "screen depth") ||
        (ms && !vk_image_make(w, h, VK_FORMAT_R8G8B8A8_UNORM,
                              VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                              VK_IMAGE_ASPECT_COLOR_BIT, 1, &t->resolve, 0, &t->rmem, "screen resolved"))) {
        pc_log("vulkan: no memory for the screen's images (%dx%d, %d samples)", w, h, t->samples);
        target_destroy_now(t);
        return 0;
    }
    target_init_images(t, 1);
    if (vk_tone_on() && !hdr_pic_make(t))
        pc_log("vulkan: no memory for the world's HDR picture (%dx%d): the world is drawn on the screen as without ~Tone Mapping", w, h);
    pc_log("vulkan: screen %dx%d pixels%s (the surface's: the interface's zone and the 3D views are laid out on it)%s",
           w, h,
           ms ? (VC.samples == 2 ? ", 2 samples" : VC.samples == 4 ? ", 4 samples" : VC.samples == 8 ? ", 8 samples" : ", 16 samples") : "",
           t->alt.color ? (vk_color_format(VK_COLOR_HDR) == VK_FORMAT_B10G11R11_UFLOAT_PACK32 ? "; the world's picture R11G11B10F"
                                                                                               : "; the world's picture RGBA16F")
                        : "");
    return 1;
}

/* Between two frames: the screen follows the surface (plat_surface_size: the window's client area in pixels, 0 x 0
   minimised, which keeps the screen as it is); the swapchain is made again with it. */
void screen_follow_surface(void) {
    int w = 0, h = 0;
    unsigned n;
    if (!vk_live()) return; /* the device made again takes the surface's size then */
    n = plat_surface_size(&w, &h);
    if (n == vk_frame.surface_n) return;
    vk_frame.surface_n = n;
    if (w <= 0 || h <= 0 || (w == vk_targets[0].w && h == vk_targets[0].h)) return;
    vkDeviceWaitIdle(VC.device);
    /* the swapchain too, unless the presentation already made it again at this size (out of date) */
    if (screen_make(w, h) && (VC.extent.width != (uint32_t)w || VC.extent.height != (uint32_t)h)) VC.stale = 1;
}

/* A rectangle of the bound target in OpenGL's terms (from its bottom row for the screen) as Vulkan's (from its top). */
void map_rect(int x, int y, int w, int h, float out[4]) {
    if (vk_frame.cur == 0) {
        out[0] = (float)x;
        out[1] = (float)(vk_targets[0].h - (y + h));
        out[2] = (float)w;
        out[3] = (float)h;
    } else {
        out[0] = (float)x;
        out[1] = (float)y;
        out[2] = (float)w;
        out[3] = (float)h;
    }
}

static VkRect2D rect_clip(const float r[4]) {
    VkRect2D o;
    int tw = vk_targets[vk_frame.cur].w, th = vk_targets[vk_frame.cur].h;
    int x0 = (int)floorf(r[0] + 0.5f), y0 = (int)floorf(r[1] + 0.5f), x1 = (int)floorf(r[0] + r[2] + 0.5f), y1 = (int)floorf(r[1] + r[3] + 0.5f);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > tw) x1 = tw;
    if (y1 > th) y1 = th;
    if (x1 < x0) x1 = x0;
    if (y1 < y0) y1 = y0;
    o.offset.x = x0;
    o.offset.y = y0;
    o.extent.width = (uint32_t)(x1 - x0);
    o.extent.height = (uint32_t)(y1 - y0);
    return o;
}

/* ---- passes ---- */

void rendering_end(void) {
    Target *t;
    if (!vk_frame.rendering) return;
    if (!vk_live()) {
        /* lost since the pass began: its command buffer goes with its pool */
        rc_abandon();
        vk_frame.rendering = 0;
        return;
    }
    if (vk_record.defer) rc_pass_end();
    vkCmdEndRendering(vk_frame.draw);
    vk_record.defer = 0;
    if (vk_record.ord < 64) vk_record.this_draws[vk_record.ord] = vk_record.ndraws - vk_record.ord_draws0;
    vk_record.ord++;
    vk_frame.rendering = 0;
    t = &vk_targets[vk_frame.cur];
    if (vk_frame.cur != 0 && t->used) {
        /* the target is sampled from now on (the rear view in the cockpit, a face on its gauge) */
        vk_barrier(vk_frame.draw, t->color, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                   VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                   VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT,
                   VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        t->clayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
}

void rendering_begin(void) {
    VkCommandBuffer cb;
    Target *t;
    int clear;
    if (vk_frame.rendering) return;
    /* the world's picture brought to the screen before the interface draws over it (~Tone Mapping) */
    if (vk_frame.cur == 0 && vk_world.pending && !vk_world.on) world_pass();
    cb = cmd_draw();
    if (!cb) return; /* the device lost: nothing drawn */
    t = &vk_targets[vk_frame.cur];
    if (!t->used || !t->color) {
        vk_frame.cur = 0;
        t = &vk_targets[0];
        if (!t->used || !t->color) return;
    }
    if (t->clayout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL) {
        VkPipelineStageFlags2 src = t->clayout == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL ? VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT
                                                                                      : VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
        vk_barrier(cb, t->color, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, t->clayout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   src, 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                   VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT);
        t->clayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    } else {
        /* a new pass on the same attachment: its writes before are seen */
        vk_barrier(cb, t->color, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                   VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                   VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT);
    }
    if (t->depth) {
        vk_barrier(cb, t->depth, depth_aspect(), 1, 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                   VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                   VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                   VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                   VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                   VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
    }
    vk_record.ord_draws0 = vk_record.ndraws;
    /* the screen's first pass of the frame clears its colour and depth (the frame's start: the interface's picture);
       the world's HDR picture is cleared at its own first pass (vk_world.clear) */
    clear = 0;
    if (vk_frame.cur == 0) {
        if (vk_frame.clear_next) clear = 3;
        if (vk_world.on && vk_world.clear) clear |= 1;
        vk_frame.clear_next = 0;
        if (vk_world.on) vk_world.clear = 0;
    }
    if ((vk_record.workers > 0 && vk_record.ord < 64 &&
         vk_record.prev_draws[vk_record.ord] >= 2u * (unsigned)vk_record.chunk_draws) || pre_wanted()) {
        /* the pass's commands to the list (rc_put), its beginning recorded at its end with its pieces */
        vk_record.defer = 1;
        vk_record.target = vk_frame.cur;
        vk_record.clear = clear;
        rc_state_reset(&vk_record.cur);
        vk_record.used = 0;
        vk_record.given = 0;
        rc_chunk_new();
        cmd_forget();
        vk_frame.rendering = 1;
        return;
    }
    begin_rendering(cb, vk_frame.cur, clear, 0);
    vk_frame.rendering = 1;
    vk_cmd.vp_set = vk_cmd.sc_set = 0;
}

/* The pass's vkCmdBeginRendering on its target, cleared at its start (clear: 1 its colour, 2 its depth) or loaded;
   flags: its contents in secondaries. */
void begin_rendering(VkCommandBuffer cb, int target, int clear, VkRenderingFlags flags) {
    VkRenderingInfo ri;
    VkRenderingAttachmentInfo ca, da;
    Target *t = &vk_targets[target];
    memset(&ca, 0, sizeof(ca));
    ca.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    ca.imageView = t->cview;
    ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    ca.loadOp = (clear & 1) ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    ca.clearValue.color.float32[3] = 1.0f;
    memset(&da, 0, sizeof(da));
    da.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    da.imageView = t->dview;
    da.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    da.loadOp = (clear & 2) ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    da.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    da.clearValue.depthStencil.depth = 1.0f;
    memset(&ri, 0, sizeof(ri));
    ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    ri.renderArea.extent.width = (uint32_t)t->w;
    ri.renderArea.extent.height = (uint32_t)t->h;
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &ca;
    ri.pDepthAttachment = t->depth ? &da : 0;
    ri.pStencilAttachment = t->depth && depth_has_stencil() ? &da : 0;
    ri.flags = flags;
    vkCmdBeginRendering(cb, &ri);
}

/* ---- passes and views ---- */

void vkg_target_bind(const GlTarget *t) {
    int idx = t ? (int)t->fbo : 0;
    rendering_end();
    if (idx < 0 || idx >= TARGETS_MAX || !vk_targets[idx].used) idx = 0;
    vk_frame.cur = idx;
    vk_state.vp[0] = vk_state.vp[1] = 0;
    vk_state.vp[2] = vk_targets[idx].w;
    vk_state.vp[3] = vk_targets[idx].h;
}

/* A render target's images made (colour sampled as a texture, depth when asked), not cleared yet; 0 without the GPU
   memory (logged). Any thread holding the device (the load thread: vk_load_device_enter). */
static int target_images_alloc(Target *t) {
    char name[2][32];
    snprintf(name[0], sizeof(name[0]), "target %d colour", (int)(t - vk_targets));
    snprintf(name[1], sizeof(name[1]), "target %d depth", (int)(t - vk_targets));
    /* Copied from as well (a reflection mapper's faces into its cube, vkg_cube_from_targets). */
    if (!vk_image_make(t->w, t->h, vk_color_format(t->fmt),
                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                    VK_IMAGE_ASPECT_COLOR_BIT, 1, &t->color, &t->cview, &t->cmem, name[0])) {
        pc_log("render target %dx%d: no GPU memory, not made", t->w, t->h);
        return 0;
    }
    /* its depth copied from too (the wet ground's own view, vkg_target_depth_copy) */
    if (t->has_depth && !vk_image_make(t->w, t->h, VC.depth_format,
                                    VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                                    depth_aspect(), 1, &t->depth, &t->dview, &t->dmem, name[1])) {
        target_images_free(t);
        pc_log("render target %dx%d: no GPU memory for its depth, not made", t->w, t->h);
        return 0;
    }
    t->samples = 1;
    return 1;
}

/* The same, cleared, as the game's restoration of its render targets clears them (spec_finitions_pc 6.3). */
int target_images_make(Target *t) {
    if (!target_images_alloc(t)) return 0;
    target_init_images(t, 0);
    return 1;
}

/* A new target's size and kind (its place taken). */
static void target_shape(Target *t, int w, int h, int with_depth) {
    t->w = w;
    t->h = h;
    t->has_depth = (with_depth & GFX_TARGET_DEPTH) != 0;
    /* a view of the world shown in the world (the rear view) with ~Tone Mapping: floating point, its alpha kept */
    t->fmt = (with_depth & GFX_TARGET_WORLD) && vk_tone_on() ? VK_COLOR_HDR_ALPHA : VK_COLOR_LDR;
    t->samples = 1;
}

/* The caller's handle of target i, its memory counted. */
static int target_handed(GlTarget *gt, int i) {
    const Target *t = &vk_targets[i];
    gt->fbo = (unsigned)i;
    gt->tex = t->tex;
    gt->depth = t->has_depth ? 1u : 0u;
    gt->w = t->w;
    gt->h = t->h;
    glview_acct_add(1, gt->tex,
                    (size_t)t->w * (size_t)t->h * ((t->fmt == VK_COLOR_HDR_ALPHA ? 8u : 4u) + (t->has_depth ? 4u : 0u)));
    return 1;
}

/* The models' load thread's target (a cockpit's face): its images made here, as its textures' (vk_tex.c
   tex_gpu_ahead), its place in the table taken without them; the main thread clears them and gives the place its view
   between two frames (vk_target_load_finish), before the model is drawn (gfx_load_done). Without the device or its
   memory: none (the face is then drawn by the CPU, as without a target). */
static int target_make_ahead(GlTarget *gt, int w, int h, int with_depth) {
    Target *t;
    int i, made = 0;
    if (!vk_load_device_enter()) return 0;
    i = target_place_take();
    if (i > 0) {
        t = &vk_targets[i];
        target_shape(t, w, h, with_depth);
        t->pending = 1;
        made = target_images_alloc(t) && (t->tex = vk_tex_target_place(w, h, i)) != 0;
        if (!made) {
            target_images_free(t);
            target_place_give(t);
        }
    }
    vk_load_device_leave();
    if (!made) return 0;
    vk_load_target(i);
    return target_handed(gt, i);
}

int vkg_target_create(GlTarget *gt, int w, int h, int with_depth) {
    int i;
    Target *t;
    memset(gt, 0, sizeof(*gt));
    if (w < 1 || h < 1 || w > 16384 || h > 16384) return 0;
    if (vk_load_thread()) return target_make_ahead(gt, w, h, with_depth);
    if ((i = target_place_take()) < 0) return 0;
    t = &vk_targets[i];
    target_shape(t, w, h, with_depth);
    /* the device lost: its place and size only, the images made with the device (device_remake) */
    if (vk_live() && !target_images_make(t)) {
        target_place_give(t);
        return 0;
    }
    t->tex = vk_tex_register(t->color, t->cview, w, h, 0, i);
    if (!t->tex) {
        target_images_free(t);
        target_place_give(t);
        return 0;
    }
    return target_handed(gt, i);
}

void vk_target_load_finish(int i) {
    Target *t = i > 0 && i < TARGETS_MAX ? &vk_targets[i] : 0;
    if (!t || !t->used || !t->pending) return;
    t->pending = 0;
    /* (the device lost meanwhile: made again, cleared and in the table already, device_remake) */
    if (!vk_live() || !t->color) return;
    target_init_images(t, 0);
    vk_tex_target_view(t->tex, t->color, t->cview);
    vk_tex_note(t->tex, "(a render target)");
}

void vk_target_load_free(int i) {
    GlTarget gt;
    memset(&gt, 0, sizeof(gt));
    gt.fbo = (unsigned)i;
    vkg_target_free(&gt);
}

void vkg_target_free(GlTarget *gt) {
    int i = gt ? (int)gt->fbo : 0;
    if (vk_load_thread()) {
        /* the load thread's: let go of by the main thread at its turn, after its making (vk_load.c) */
        if (i > 0 && i < TARGETS_MAX) vk_load_target_free(i);
        if (gt) memset(gt, 0, sizeof(*gt));
        return;
    }
    if (i > 0 && i < TARGETS_MAX && vk_targets[i].used) {
        Target *t = &vk_targets[i];
        if (vk_frame.cur == i) {
            rendering_end();
            vk_frame.cur = 0;
        }
        glview_acct_del(1, t->tex);
        vk_tex_unregister(t->tex);
        vk_later_image(t->color, t->cview);
        if (t->depth) vk_later_image(t->depth, t->dview);
        vk_mem_free_later(&t->cmem);
        if (t->depth) vk_mem_free_later(&t->dmem);
        target_place_give(t);
    }
    if (gt) memset(gt, 0, sizeof(*gt));
}

/* ---- the world's part of the frame (~Tone Mapping; game/gfx.h gfx_world, vk_tone.c) ---- */

/* The page under a view drawn over it (gfx_world 2, the showroom): the screen's picture copied (one sample), brought
   into the HDR picture before the view (vk_tone_import). */
static struct {
    VkImage image;
    VkImageView view;
    VkAlloc mem;
    unsigned tex;
    int w, h;
    VkImageLayout layout;
} PAGE;

void page_free(int now) {
    if (PAGE.tex) vk_tex_unregister(PAGE.tex);
    if (now) {
        if (VC.device) {
            if (PAGE.view) vkDestroyImageView(VC.device, PAGE.view, 0);
            if (PAGE.image) vkDestroyImage(VC.device, PAGE.image, 0);
        }
        vk_mem_free_now(&PAGE.mem);
    } else {
        if (PAGE.image) vk_later_image(PAGE.image, PAGE.view);
        if (PAGE.mem.page) vk_mem_free_later(&PAGE.mem);
    }
    memset(&PAGE, 0, sizeof(PAGE));
}

/* The page under a view drawn over it, rect of the screen's picture in place (the interface's: before the swap)
   copied into PAGE (resolved when multisampled). 0 when it cannot (the view then drawn over black). */
static int page_copy(VkCommandBuffer cb, const VkRect2D *r) {
    Target *t = &vk_targets[0];
    VkImageSubresourceLayers l;
    if (PAGE.w != t->w || PAGE.h != t->h || !PAGE.image) {
        page_free(0);
        if (!vk_image_make(t->w, t->h, VK_FORMAT_R8G8B8A8_UNORM,
                           VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT, 1,
                           &PAGE.image, &PAGE.view, &PAGE.mem, "the page under the world (PAGE)"))
            return 0;
        PAGE.w = t->w;
        PAGE.h = t->h;
        PAGE.layout = VK_IMAGE_LAYOUT_UNDEFINED;
        PAGE.tex = vk_tex_register(PAGE.image, PAGE.view, t->w, t->h, 0, 1);
        vk_tex_note(PAGE.tex, "(the page under the world)");
        if (!PAGE.tex) {
            page_free(0);
            return 0;
        }
    }
    vk_barrier(cb, t->color, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, t->clayout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
               VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
               VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    t->clayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    vk_barrier(cb, PAGE.image, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, PAGE.layout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
               VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
               VK_ACCESS_2_TRANSFER_WRITE_BIT);
    memset(&l, 0, sizeof(l));
    l.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    l.layerCount = 1;
    if (t->samples > 1) {
        VkImageResolve rr;
        memset(&rr, 0, sizeof(rr));
        rr.srcSubresource = rr.dstSubresource = l;
        rr.srcOffset.x = rr.dstOffset.x = r->offset.x;
        rr.srcOffset.y = rr.dstOffset.y = r->offset.y;
        rr.extent.width = r->extent.width;
        rr.extent.height = r->extent.height;
        rr.extent.depth = 1;
        vkCmdResolveImage(cb, t->color, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, PAGE.image,
                          VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &rr);
    } else {
        VkImageCopy c;
        memset(&c, 0, sizeof(c));
        c.srcSubresource = c.dstSubresource = l;
        c.srcOffset.x = c.dstOffset.x = r->offset.x;
        c.srcOffset.y = c.dstOffset.y = r->offset.y;
        c.extent.width = r->extent.width;
        c.extent.height = r->extent.height;
        c.extent.depth = 1;
        vkCmdCopyImage(cb, t->color, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, PAGE.image,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    }
    vk_barrier(cb, PAGE.image, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
               VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
               VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
               VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    PAGE.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    return 1;
}

/* The sky's effects of the frame (game/gfx.h gfx_post): kept by vk_post.c for the frame's world pass. */
void vkg_post(const GfxPost *p) {
    if (vk_tone_on()) vk_post_set(p, vk_frame.frame);
}

/* Their passes made at a load's end (game/gfx.h gfx_post_prepare): vk_post.c vk_post_prepare. */
void vkg_post_prepare(const GfxPost *p) {
    if (vk_tone_on()) vk_post_prepare(p);
}

void vkg_world(int on, int x, int y, int w, int h) {
    Target *t = &vk_targets[0];
    int x0, y0, x1, y1, page = 0;
    VkRect2D r;
    if (!vk_tone_on() || !vk_live() || !t->used) return;
    if (!on) {
        if (!vk_world.on) return;
        if (vk_frame.cur == 0) rendering_end();
        pic_swap(t);
        vk_world.on = 0;
        return;
    }
    if (!vk_world.on && !t->alt.color) return; /* no HDR picture (no memory): the world on the screen as before */
    if (on != 2) on = 1;
    /* a part of the other kind still owed: brought to the screen first (one kind a pass) */
    if (vk_world.pending && vk_world.mode != on) {
        if (vk_world.on) {
            if (vk_frame.cur == 0) rendering_end();
            pic_swap(t);
            vk_world.on = 0;
        }
        world_pass();
    }
    /* the rectangle from the screen's bottom row (OpenGL's) as Vulkan's from its top, held to the screen */
    x0 = x < 0 ? 0 : x;
    x1 = x + w > t->w ? t->w : x + w;
    y0 = t->h - (y + h);
    y1 = t->h - y;
    if (y0 < 0) y0 = 0;
    if (y1 > t->h) y1 = t->h;
    if (x1 <= x0 || y1 <= y0) return;
    r.offset.x = x0;
    r.offset.y = y0;
    r.extent.width = (uint32_t)(x1 - x0);
    r.extent.height = (uint32_t)(y1 - y0);
    if (!vk_world.on) {
        if (vk_frame.cur == 0) rendering_end();
        /* drawn over the page: the page copied (the interface's picture, still in place) */
        if (on == 2 && !vk_world.pending) {
            VkCommandBuffer cb = cmd_draw();
            page = cb && page_copy(cb, &r);
        }
        pic_swap(t);
        vk_world.on = 1;
        if (page) {
            /* the page brought into the HDR picture under the view (its first pass of the frame clears it first) */
            VkCommandBuffer cb = cmd_draw();
            if (t->clayout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL) {
                vk_barrier(cb, t->color, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, t->clayout,
                           VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                           VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, 0,
                           VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                           VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT);
                t->clayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            }
            if (vk_tone_import(cb, t->cview, t->samples, PAGE.tex, &r, t->w, t->h, vk_world.clear)) {
                vk_world.clear = 0;
                vk_world.page = 1;
            }
            cmd_forget();
        }
    }
    vk_world.mode = on;
    if (!vk_world.has) {
        vk_world.x0 = x0, vk_world.y0 = y0, vk_world.x1 = x1, vk_world.y1 = y1;
        vk_world.has = 1;
    } else {
        if (x0 < vk_world.x0) vk_world.x0 = x0;
        if (y0 < vk_world.y0) vk_world.y0 = y0;
        if (x1 > vk_world.x1) vk_world.x1 = x1;
        if (y1 > vk_world.y1) vk_world.y1 = y1;
    }
    vk_world.pending = 1;
}

/* The world's picture (parked: the interface's is in place) brought to the screen by the curve over the rectangle the
   world covered: its samples resolved in floating point first (FSAA), then vk_tone.c's pass into the screen's picture.
   With the sky's effects of the frame (gfx_post, vk_post.c): the depth's copy (the air's zone), the air's picture, the
   measure (the exposure's zone), then vk_tone.c's pass of the effects. Outside any pass; the draw state is set again by
   the next draws. */
void world_pass(void) {
    Target *t = &vk_targets[0];
    VkCommandBuffer cb;
    VkRect2D r;
    int was, wants, done;
    unsigned depth = 0;
    VkDeviceAddress post = 0;
    vk_world.pending = 0;
    if (vk_world.on || !vk_world.has || !t->used || !t->alt.color || !t->alt.ptex) {
        vk_world.page = 0;
        vk_world.has = 0;
        return;
    }
    r.offset.x = vk_world.x0;
    r.offset.y = vk_world.y0;
    r.extent.width = (uint32_t)(vk_world.x1 - vk_world.x0);
    r.extent.height = (uint32_t)(vk_world.y1 - vk_world.y0);
    vk_world.has = 0;
    rendering_end();
    cb = cmd_draw();
    if (!cb) {
        vk_world.page = 0;
        return;
    }
    wants = vk_post_wants(vk_frame.frame, vk_world.mode);
    was = vkg_gpu_zone(wants & VK_POST_DEPTH ? GFX_ZONE_AIR : GFX_ZONE_TONE);
    if (wants & VK_POST_DEPTH) {
        depth = vkg_screen_depth_copy();
        cb = cmd_draw();
        if (!cb) {
            vk_world.page = 0;
            vkg_gpu_zone(was);
            return;
        }
        vkg_gpu_zone(GFX_ZONE_TONE);
    }
    if (t->samples > 1) {
        VkImageResolve rr;
        vk_barrier(cb, t->alt.color, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, t->alt.clayout,
                   VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                   VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                   VK_ACCESS_2_TRANSFER_READ_BIT);
        t->alt.clayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        vk_barrier(cb, t->alt.resolve, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, t->alt.rlayout,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                   VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        memset(&rr, 0, sizeof(rr));
        rr.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        rr.srcSubresource.layerCount = 1;
        rr.dstSubresource = rr.srcSubresource;
        rr.srcOffset.x = rr.dstOffset.x = r.offset.x;
        rr.srcOffset.y = rr.dstOffset.y = r.offset.y;
        rr.extent.width = r.extent.width;
        rr.extent.height = r.extent.height;
        rr.extent.depth = 1;
        vkCmdResolveImage(cb, t->alt.color, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t->alt.resolve,
                          VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &rr);
        vk_barrier(cb, t->alt.resolve, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                   VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                   VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        t->alt.rlayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        vk_stats.resolves++;
    } else {
        vk_barrier(cb, t->alt.color, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, t->alt.clayout,
                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                   VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                   VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        t->alt.clayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
    /* the sky's effects: the air, the measure (each in its zone) */
    if (wants) post = vk_post_begin(wants, t->w, t->h, &r, t->alt.ptex, depth);
    if (post && (wants & VK_POST_AIR)) {
        vkg_gpu_zone(GFX_ZONE_AIR);
        vk_post_air(cb);
    }
    if (post && (wants & VK_POST_MEASURE)) {
        vkg_gpu_zone(GFX_ZONE_EXPOSURE);
        vk_post_measure(cb);
    }
    if (post && (wants & VK_POST_BLOOM)) {
        vkg_gpu_zone(GFX_ZONE_BLOOM);
        vk_post_bloom(cb);
    }
    if (post && (wants & (VK_POST_AIR | VK_POST_MEASURE | VK_POST_BLOOM))) vkg_gpu_zone(GFX_ZONE_TONE);
    /* the interface's picture in place, drawn into */
    vk_barrier(cb, t->color, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, t->clayout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
               VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
               VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
               VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT);
    t->clayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    /* drawn over the page: the pixels the world left as the page was keep the page */
    done = post && vk_tone_post_pass(cb, t->cview, t->samples, t->alt.ptex, &r, t->w, t->h, post);
    if (!done) done = vk_tone_pass(cb, t->cview, t->samples, t->alt.ptex, &r, t->w, t->h,
                                   vk_world.mode == 2 && vk_world.page ? PAGE.tex : 0);
    if (done) vk_world.passes++;
    else if (!vk_world.failed++) pc_log("vulkan: the tone curve's pass could not be recorded: the world's picture is not shown (frame %u)", vk_frame.frame);
    vk_world.page = 0;
    cmd_forget();
    vkg_gpu_zone(was);
}

/* The world's part over: the interface's picture in place, the curve's pass made (the frame's end, a read-back). */
void world_finish(void) {
    if (vk_world.on) vkg_world(0, 0, 0, 0, 0);
    if (vk_world.pending) world_pass();
}

void vkg_viewport(int x, int y, int w, int h) {
    vk_state.vp[0] = x;
    vk_state.vp[1] = y;
    vk_state.vp[2] = w;
    vk_state.vp[3] = h;
}

void vkg_scissor(int on, int x, int y, int w, int h) {
    vk_state.sc_on = on;
    if (on) {
        vk_state.sc[0] = x;
        vk_state.sc[1] = y;
        vk_state.sc[2] = w;
        vk_state.sc[3] = h;
    }
}

/* The scissored part of the bound target, Vulkan's rectangle. */
VkRect2D scissor_rect(void) {
    float r[4];
    if (vk_state.sc_on) map_rect(vk_state.sc[0], vk_state.sc[1], vk_state.sc[2], vk_state.sc[3], r);
    else map_rect(0, 0, vk_targets[vk_frame.cur].w, vk_targets[vk_frame.cur].h, r);
    return rect_clip(r);
}

void vkg_clear(unsigned what, const float rgba[4]) {
    VkClearAttachment a[2];
    VkClearRect cr;
    uint32_t n = 0;
    rendering_begin();
    if (!vk_frame.rendering) return;
    cr.rect = scissor_rect();
    cr.baseArrayLayer = 0;
    cr.layerCount = 1;
    if (!cr.rect.extent.width || !cr.rect.extent.height) return;
    if (what & GFX_CLEAR_COLOR) {
        memset(&a[n], 0, sizeof(a[n]));
        a[n].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        if (rgba) memcpy(a[n].clearValue.color.float32, rgba, 4 * sizeof(float));
        n++;
    }
    if ((what & GFX_CLEAR_DEPTH) && vk_targets[vk_frame.cur].depth) {
        memset(&a[n], 0, sizeof(a[n]));
        a[n].aspectMask = depth_aspect();
        a[n].clearValue.depthStencil.depth = 1.0f;
        n++;
    }
    if (n) {
        RcClear c;
        memset(&c, 0, sizeof(c));
        c.n = n;
        memcpy(c.a, a, sizeof(VkClearAttachment) * n);
        c.r = cr;
        rc_cmd(RC_CLEAR, &c, sizeof(c));
    }
}

static void frustum_matrix(const float f[6], float m[16]) {
    float l = f[0], r = f[1], b = f[2], t = f[3], n = f[4], fa = f[5];
    memset(m, 0, 16 * sizeof(float));
    m[0] = 2.0f * n / (r - l);
    m[5] = 2.0f * n / (t - b);
    m[8] = (r + l) / (r - l);
    m[9] = (t + b) / (t - b);
    m[10] = -(fa + n) / (fa - n);
    m[11] = -1.0f;
    m[14] = -2.0f * fa * n / (fa - n);
}

void vkg_view_3d(const GfxView3D *v) {
    static const float depth_only[4] = {0, 0, 0, 0};
    vkg_viewport(v->x, v->y, v->w, v->h);
    vkg_scissor(1, v->x, v->y, v->w, v->h);
    /* a 3D view on the screen: its pass kept in the list with a depth prepass (vk_prepass), from its clear on */
    if (pre_wanted()) {
        rendering_begin();
        if (vk_frame.rendering && vk_record.defer) pre_arm();
        ao_arm(v);
    }
    vkg_clear(GFX_CLEAR_DEPTH, depth_only);
    vk_state.st.depth_test = 1;
    vk_state.st.depth_func = GFX_LEQUAL;
    vk_state.st.cull = 0;
    vk_state.st.blend = 0;
    vk_state.lighting = 1;
    memcpy(vk_state.ambient, v->ambient, sizeof(vk_state.ambient));
    memcpy(vk_state.light_col, v->light_color, sizeof(vk_state.light_col));
    vk_state.color[0] = vk_state.color[1] = vk_state.color[2] = vk_state.color[3] = 1.0f;
    frustum_matrix(v->frustum, vk_state.proj);
    vk_state.front_ccw = v->front_ccw;
    vk_state.front_flip = 0;
    vk_state.depth_far = 0;
    gfx_mat_identity(vk_state.mv);
    vk_state.bdirty = 1;
}

void vkg_view_frustum(const float frustum[6]) {
    frustum_matrix(frustum, vk_state.proj);
    vk_state.bdirty = 1;
}

void vkg_view_2d(int w, int h, float left, float right, float bottom, float top) {
    float *m = vk_state.proj;
    vk_state.sc_on = 0;
    vkg_viewport(0, 0, w, h);
    vk_state.st.depth_test = 0;
    vk_state.lighting = 0;
    vk_state.st.cull = 0;
    vk_state.arrays &= ~(unsigned)(GFX_ARR_POS | GFX_ARR_NRM | GFX_ARR_UV);
    vk_state.st.blend = 1;
    vk_state.st.src = GFX_SRC_ALPHA;
    vk_state.st.dst = GFX_INV_SRC_ALPHA;
    memset(m, 0, 16 * sizeof(float));
    m[0] = 2.0f / (right - left);
    m[5] = 2.0f / (top - bottom);
    m[10] = -1.0f;
    m[12] = -(right + left) / (right - left);
    m[13] = -(top + bottom) / (top - bottom);
    m[15] = 1.0f;
    gfx_mat_identity(vk_state.mv);
    vk_state.color[0] = vk_state.color[1] = vk_state.color[2] = vk_state.color[3] = 1.0f;
    vk_state.bdirty = 1;
}
