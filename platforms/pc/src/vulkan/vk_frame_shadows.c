/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/*
 * The port's dynamic sun shadows (~Dynamic Shadows, ~Cloud Shadows): the cascades' depth image and their passes, the
 * views' block the lit programs read, the draws into a cascade; and the cars' cover maps (~Rain Car Shelter).
 */

#include "vk_frame_internal.h"

/* ---- the port's dynamic sun shadows (game/gfx.h gfx_sun_*; ~Dynamic Shadows, ~Cloud Shadows) ----
   The cascades: one 32-bit float depth image of n layers, each layer drawn in a pass of its own (depth only, cleared,
   both faces, the depth clamped, a slope-scaled bias), then read by the lit programs through the table's binding 3 with
   the comparing sampler of binding 4. A draw in a cascade's pass takes the depth programs (vk_prog.c): the bound
   program's model-view and vertex position (and its palette, its base map's alpha when tested), the cascade's projection.
   The views' block (GfxSunShadow, SUN_BLOCK bytes in the frame's arena) is pointed to by the frame's block of every program
   (FrameP.sh); without one, a block that reads nothing. */

VkSunShadows vk_sun;

void sun_images_free(void) {
    int k;
    if (VC.device) {
        if (vk_sun.array_view) vkDestroyImageView(VC.device, vk_sun.array_view, 0);
        for (k = 0; k < GFX_SUN_CASCADES; k++) {
            if (vk_sun.layer_view[k]) vkDestroyImageView(VC.device, vk_sun.layer_view[k], 0);
        }
        if (vk_sun.image) vkDestroyImage(VC.device, vk_sun.image, 0);
    }
    vk_mem_free_now(&vk_sun.mem);
    vk_sun.image = 0;
    vk_sun.array_view = 0;
    memset(vk_sun.layer_view, 0, sizeof(vk_sun.layer_view));
    /* the table forgets the view too: a table made again (a device made again) wrote the destroyed view, the dead
       device's, into its binding 3 before the cascades were made again (the programs read it only with vk_sun.image) */
    vk_tex_sun_view(0);
}

/* An image barrier on one layer of the cascades. */
static void sun_barrier(VkCommandBuffer cb, int layer, int count, VkImageLayout from, VkImageLayout to,
                        VkPipelineStageFlags2 src_stage, VkAccessFlags2 src_access, VkPipelineStageFlags2 dst_stage,
                        VkAccessFlags2 dst_access) {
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
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = vk_sun.image;
    b.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    b.subresourceRange.levelCount = 1;
    b.subresourceRange.baseArrayLayer = (uint32_t)layer;
    b.subresourceRange.layerCount = (uint32_t)count;
    memset(&di, 0, sizeof(di));
    di.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    di.imageMemoryBarrierCount = 1;
    di.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cb, &di);
}

/* The cascades' image and views made at vk_sun.side x vk_sun.n, cleared to the far depth (read before any is drawn: lit). */
int sun_images(void) {
    VkImageCreateInfo ci;
    VkImageViewCreateInfo vi;
    VkMemoryRequirements req;
    VkCommandBuffer cb;
    VkClearDepthStencilValue dc;
    VkImageSubresourceRange r;
    int k;
    memset(&ci, 0, sizeof(ci));
    ci.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.format = VK_SUN_DEPTH_FORMAT;
    ci.extent.width = ci.extent.height = (uint32_t)vk_sun.side;
    ci.extent.depth = 1;
    ci.mipLevels = 1;
    ci.arrayLayers = (uint32_t)vk_sun.n;
    ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (vkCreateImage(VC.device, &ci, 0, &vk_sun.image) != VK_SUCCESS) {
        vk_sun.image = 0;
        return 0;
    }
    vk_core_name(VK_OBJECT_TYPE_IMAGE, (uint64_t)(uintptr_t)vk_sun.image, "sun cascades %d of %dx%d", vk_sun.n,
                 vk_sun.side, vk_sun.side);
    vkGetImageMemoryRequirements(VC.device, vk_sun.image, &req);
    if (!vk_mem_image(&req, &vk_sun.mem)) {
        vkDestroyImage(VC.device, vk_sun.image, 0);
        vk_sun.image = 0;
        return 0;
    }
    vkBindImageMemory(VC.device, vk_sun.image, vk_sun.mem.memory, vk_sun.mem.offset);
    memset(&vi, 0, sizeof(vi));
    vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    vi.image = vk_sun.image;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    vi.format = VK_SUN_DEPTH_FORMAT;
    vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    vi.subresourceRange.levelCount = 1;
    vi.subresourceRange.layerCount = (uint32_t)vk_sun.n;
    if (vkCreateImageView(VC.device, &vi, 0, &vk_sun.array_view) != VK_SUCCESS) {
        sun_images_free();
        return 0;
    }
    for (k = 0; k < vk_sun.n; k++) {
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.subresourceRange.baseArrayLayer = (uint32_t)k;
        vi.subresourceRange.layerCount = 1;
        if (vkCreateImageView(VC.device, &vi, 0, &vk_sun.layer_view[k]) != VK_SUCCESS) {
            sun_images_free();
            return 0;
        }
    }
    cb = vk_cmd_upload();
    if (cb) {
        memset(&r, 0, sizeof(r));
        r.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        r.levelCount = 1;
        r.layerCount = (uint32_t)vk_sun.n;
        dc.depth = 1.0f;
        dc.stencil = 0;
        sun_barrier(cb, 0, vk_sun.n, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        vkCmdClearDepthStencilImage(cb, vk_sun.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &dc, 1, &r);
        sun_barrier(cb, 0, vk_sun.n, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    }
    for (k = 0; k < GFX_SUN_CASCADES; k++) {
        vk_sun.layout[k] = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        vk_sun.held[k] = 0;
    }
    vk_tex_sun_view(vk_sun.array_view);
    return 1;
}

int vkg_sun_shadow_make(int side, int n) {
    if (n > GFX_SUN_CASCADES) n = GFX_SUN_CASCADES;
    if (n < 1 || side < 16 || !vk_live()) return 0;
    if (vk_sun.image && vk_sun.side == side && vk_sun.n == n) return 1;
    if (vk_sun.image) {
        vkDeviceWaitIdle(VC.device);
        sun_images_free();
    }
    vk_sun.side = side;
    vk_sun.n = n;
    if (!sun_images()) {
        pc_log("vulkan: no memory for the sun's cascades (%d of %d x %d)", n, side, side);
        vk_sun.side = vk_sun.n = 0;
        return 0;
    }
    pc_log("vulkan: the sun's cascades: %d of %d x %d, 32-bit depth (%.0f MiB), depth clamp %s", n, side, side,
           (double)side * side * 4.0 * n / 1048576.0, VC.depth_clamp ? "on" : "off");
    return 1;
}

int vkg_sun_cascade_begin(int k, const float proj[16], int keep) {
    VkCommandBuffer cb;
    VkRenderingInfo ri;
    VkRenderingAttachmentInfo da;
    VkViewport vp;
    VkRect2D sc;
    VkSpan sp;
    if (!vk_sun.image || k < 0 || k >= vk_sun.n || vk_sun.pass || !vk_live()) return 0;
    rendering_end();
    cb = cmd_draw();
    if (!cb) return 0;
    /* What the layer holds is kept when asked and when its last pass drew it (not made again since). */
    keep = keep && vk_sun.held[k];
    vk_sun.held[k] = 0;
    /* The cascade's frame block: its projection (the depth programs read P only). */
    sp = vk_arena(176, 16);
    if (!sp.map) return 0;
    memset(sp.map, 0, 176);
    memcpy(sp.map, proj, 64);
    vk_sun.fp = sp.addr;
    /* The "perf" lines' zone of this cascade, to the pass's end. */
    vk_sun.zone_was = vkg_gpu_zone(GFX_ZONE_CASCADE0 + k);
    /* Its layer: from the reads of the frames before to the depth written. */
    sun_barrier(cb, k, 1, vk_sun.layout[k], VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
    vk_sun.layout[k] = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    memset(&da, 0, sizeof(da));
    da.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    da.imageView = vk_sun.layer_view[k];
    da.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    da.loadOp = keep ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
    da.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    da.clearValue.depthStencil.depth = 1.0f;
    memset(&ri, 0, sizeof(ri));
    ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    ri.renderArea.extent.width = ri.renderArea.extent.height = (uint32_t)vk_sun.side;
    ri.layerCount = 1;
    ri.pDepthAttachment = &da;
    vkCmdBeginRendering(cb, &ri);
    cmd_forget();
    /* The whole layer, both faces, the depth tested "<=" and written, a slope-scaled bias. */
    vp.x = vp.y = 0.0f;
    vp.width = vp.height = (float)vk_sun.side;
    vp.minDepth = 0.0f;
    vp.maxDepth = 1.0f;
    vkCmdSetViewport(cb, 0, 1, &vp);
    sc.offset.x = sc.offset.y = 0;
    sc.extent.width = sc.extent.height = (uint32_t)vk_sun.side;
    vkCmdSetScissor(cb, 0, 1, &sc);
    vkCmdSetCullMode(cb, VK_CULL_MODE_NONE);
    vkCmdSetFrontFace(cb, VK_FRONT_FACE_COUNTER_CLOCKWISE);
    vkCmdSetDepthTestEnable(cb, VK_TRUE);
    vkCmdSetDepthWriteEnable(cb, VK_TRUE);
    vkCmdSetDepthCompareOp(cb, VK_COMPARE_OP_LESS_OR_EQUAL);
    vkCmdSetDepthBiasEnable(cb, VK_TRUE);
    vkCmdSetDepthBias(cb, 1.0f, 0.0f, 1.75f);
    vk_sun.saved_cur = vk_frame.cur;
    vk_sun.pass = k + 1;
    vk_sun.passes++;
    return keep;
}

/* In a cascade's pass: rectangles of its layer cleared to the far depth (game/gfx.h gfx_sun_cascade_clear). */
void vkg_sun_cascade_clear(const int *rects, int n) {
    VkClearAttachment a;
    VkClearRect cr[16];
    int i, m = 0;
    if (vk_sun.pass <= 0 || !vk_live() || !vk_frame.draw || n <= 0) return;
    memset(&a, 0, sizeof(a));
    a.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    a.clearValue.depthStencil.depth = 1.0f;
    for (i = 0; i < n; i++) {
        const int *q = rects + 4 * i;
        int x0 = q[0] < 0 ? 0 : q[0], y0 = q[1] < 0 ? 0 : q[1], x1 = q[2] > vk_sun.side ? vk_sun.side : q[2], y1 = q[3] > vk_sun.side ? vk_sun.side : q[3];
        if (x1 <= x0 || y1 <= y0) continue;
        memset(&cr[m], 0, sizeof(cr[m]));
        cr[m].rect.offset.x = x0;
        cr[m].rect.offset.y = y0;
        cr[m].rect.extent.width = (uint32_t)(x1 - x0);
        cr[m].rect.extent.height = (uint32_t)(y1 - y0);
        cr[m].layerCount = 1;
        if (++m == 16) {
            vkCmdClearAttachments(vk_frame.draw, 1, &a, (uint32_t)m, cr);
            m = 0;
        }
    }
    if (m) vkCmdClearAttachments(vk_frame.draw, 1, &a, (uint32_t)m, cr);
}

/* In a cascade's pass: the draws that follow kept in a rectangle of its layer, or in all of it (rect 0). */
void vkg_sun_cascade_scissor(const int *rect) {
    VkRect2D sc;
    if (vk_sun.pass <= 0 || !vk_live() || !vk_frame.draw) return;
    sc.offset.x = sc.offset.y = 0;
    sc.extent.width = sc.extent.height = (uint32_t)vk_sun.side;
    if (rect) {
        int x0 = rect[0] < 0 ? 0 : rect[0], y0 = rect[1] < 0 ? 0 : rect[1], x1 = rect[2] > vk_sun.side ? vk_sun.side : rect[2],
            y1 = rect[3] > vk_sun.side ? vk_sun.side : rect[3];
        sc.offset.x = x0;
        sc.offset.y = y0;
        sc.extent.width = (uint32_t)(x1 > x0 ? x1 - x0 : 0);
        sc.extent.height = (uint32_t)(y1 > y0 ? y1 - y0 : 0);
    }
    vkCmdSetScissor(vk_frame.draw, 0, 1, &sc);
}

void vkg_sun_cascade_end(void) {
    int k = vk_sun.pass - 1;
    /* (not the cars' cover map's pass, vk_sun.pass -1: vkg_car_cover_end) */
    if (vk_sun.pass <= 0) return;
    vk_sun.pass = 0;
    if (!vk_live() || !vk_frame.draw) {
        vkg_gpu_zone(vk_sun.zone_was);
        return;
    }
    vkCmdEndRendering(vk_frame.draw);
    vk_sun.held[k] = 1;
    sun_barrier(vk_frame.draw, k, 1, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    vk_sun.layout[k] = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vk_frame.cur = vk_sun.saved_cur;
    /* the state the next passes set again */
    cmd_forget();
    vkg_gpu_zone(vk_sun.zone_was);
}

/* ---- the cars' cover maps (game/gfx.h gfx_car_cover_*; ~Rain Car Shelter) ----
   GFX_COVER_MAPS 32-bit float depth images of the cascades' format (their depth programs draw into them), each drawn in
   a pass of its own as a cascade is (on the frame's command buffer, depth only, cleared, every face, the depth clamped;
   vk_sun.pass -1 while it is open, so that the draws take the depth programs and nothing flushes in it) but without a
   bias; registered in the table, the programs read their depth as a value (texelFetch). COV is the map COVK (the one
   being made, opened or let go of). */
static struct CovMap {
    int side;
    VkImage image;
    VkImageView view;
    VkAlloc mem;
    unsigned tex;
    VkImageLayout layout;
} COVS[GFX_COVER_MAPS];
static int COVK;
#define COV COVS[COVK]

/* Let go of now (the device idle or lost, the end) or once the frames in flight are done (made again at another size). */
static void cover_free_k(int k, int now) {
    COVK = k;
    if (COV.tex) vk_tex_unregister(COV.tex);
    if (now) {
        if (VC.device) {
            if (COV.view) vkDestroyImageView(VC.device, COV.view, 0);
            if (COV.image) vkDestroyImage(VC.device, COV.image, 0);
        }
        vk_mem_free_now(&COV.mem);
    } else {
        if (COV.image) vk_later_image(COV.image, COV.view);
        if (COV.mem.page) vk_mem_free_later(&COV.mem);
    }
    memset(&COV, 0, sizeof(COV));
}

void cover_free(int now) {
    int k;
    for (k = 0; k < GFX_COVER_MAPS; k++) cover_free_k(k, now);
    COVK = 0;
}

int vkg_car_cover_make(int k, int side) {
    VkCommandBuffer cb;
    if (k < 0 || k >= GFX_COVER_MAPS || side < 16 || !vk_live()) return 0;
    COVK = k;
    if (COV.image && COV.side == side) return 1;
    if (COV.image) cover_free_k(k, 0);
    if (!vk_image_make(side, side, VK_SUN_DEPTH_FORMAT,
                    VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, 1,
                    &COV.image, &COV.view, &COV.mem, "cars' cover map (COV)")) {
        pc_log("vulkan: no memory for the cars' cover map (%d x %d)", side, side);
        memset(&COV, 0, sizeof(COV));
        return 0;
    }
    COV.side = side;
    COV.tex = vk_tex_register(COV.image, COV.view, side, side, 0, 1);
    vk_tex_note(COV.tex, "(the cars' cover map)");
    if (!COV.tex) {
        cover_free_k(k, 0);
        return 0;
    }
    /* cleared to the far depth (nothing over any point) before any pass draws it */
    COV.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    cb = vk_cmd_upload();
    if (cb) {
        VkClearDepthStencilValue dc;
        VkImageSubresourceRange r;
        memset(&r, 0, sizeof(r));
        r.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        r.levelCount = 1;
        r.layerCount = 1;
        dc.depth = 1.0f;
        dc.stencil = 0;
        vk_barrier(cb, COV.image, VK_IMAGE_ASPECT_DEPTH_BIT, 1, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_CLEAR_BIT,
                   VK_ACCESS_2_TRANSFER_WRITE_BIT);
        vkCmdClearDepthStencilImage(cb, COV.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &dc, 1, &r);
        vk_barrier(cb, COV.image, VK_IMAGE_ASPECT_DEPTH_BIT, 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_CLEAR_BIT,
                   VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                   VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        COV.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
    pc_log("vulkan: the cars' cover map %d: %d x %d, 32-bit depth (%.0f MiB)", k, side, side,
           (double)side * side * 4.0 / 1048576.0);
    return 1;
}

void vkg_car_cover_begin(int k, const float proj[16]) {
    VkCommandBuffer cb;
    VkRenderingInfo ri;
    VkRenderingAttachmentInfo da;
    VkViewport vp;
    VkRect2D sc;
    VkSpan sp;
    if (k < 0 || k >= GFX_COVER_MAPS || vk_sun.pass) return;
    COVK = k;
    if (!COV.image || !vk_live()) return;
    rendering_end();
    cb = cmd_draw();
    if (!cb) return;
    /* its frame block: the projection (the depth programs read P only) */
    sp = vk_arena(176, 16);
    if (!sp.map) return;
    memset(sp.map, 0, 176);
    memcpy(sp.map, proj, 64);
    vk_sun.fp = sp.addr;
    vk_sun.zone_was = vkg_gpu_zone(GFX_ZONE_COVER);
    vk_barrier(cb, COV.image, VK_IMAGE_ASPECT_DEPTH_BIT, 1, 1, COV.layout, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
               VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
               VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
               VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
    COV.layout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    memset(&da, 0, sizeof(da));
    da.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    da.imageView = COV.view;
    da.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    da.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    da.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    da.clearValue.depthStencil.depth = 1.0f;
    memset(&ri, 0, sizeof(ri));
    ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    ri.renderArea.extent.width = ri.renderArea.extent.height = (uint32_t)COV.side;
    ri.layerCount = 1;
    ri.pDepthAttachment = &da;
    vkCmdBeginRendering(cb, &ri);
    cmd_forget();
    /* the whole map, every face, the depth tested "<=" and written, no bias: the highest surface over each texel */
    vp.x = vp.y = 0.0f;
    vp.width = vp.height = (float)COV.side;
    vp.minDepth = 0.0f;
    vp.maxDepth = 1.0f;
    vkCmdSetViewport(cb, 0, 1, &vp);
    sc.offset.x = sc.offset.y = 0;
    sc.extent.width = sc.extent.height = (uint32_t)COV.side;
    vkCmdSetScissor(cb, 0, 1, &sc);
    vkCmdSetCullMode(cb, VK_CULL_MODE_NONE);
    vkCmdSetFrontFace(cb, VK_FRONT_FACE_COUNTER_CLOCKWISE);
    vkCmdSetDepthTestEnable(cb, VK_TRUE);
    vkCmdSetDepthWriteEnable(cb, VK_TRUE);
    vkCmdSetDepthCompareOp(cb, VK_COMPARE_OP_LESS_OR_EQUAL);
    vkCmdSetDepthBiasEnable(cb, VK_FALSE);
    vk_sun.saved_cur = vk_frame.cur;
    vk_sun.pass = -1;
}

void vkg_car_cover_end(void) {
    if (vk_sun.pass != -1) return;
    vk_sun.pass = 0;
    if (!vk_live() || !vk_frame.draw) {
        vkg_gpu_zone(vk_sun.zone_was);
        return;
    }
    vkCmdEndRendering(vk_frame.draw);
    vk_barrier(vk_frame.draw, COV.image, VK_IMAGE_ASPECT_DEPTH_BIT, 1, 1, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
               VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
               VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
               VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    COV.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vk_frame.cur = vk_sun.saved_cur;
    /* the state the next passes set again */
    cmd_forget();
    vkg_gpu_zone(vk_sun.zone_was);
}

unsigned vkg_car_cover_tex(int k) {
    return k >= 0 && k < GFX_COVER_MAPS && COVS[k].image ? COVS[k].tex : 0;
}

/* The block of no shadow (in this frame's arena). */
static VkDeviceAddress sun_off_block(void) {
    if (vk_sun.off_epoch != vk_arena_epoch || !vk_sun.off_addr || vk_sun.off_light != vk_sun.light_serial) {
        VkSpan sp = vk_arena(SUN_BLOCK, 16);
        if (!sp.map) return 0;
        memset(sp.map, 0, SUN_BLOCK);
        memcpy((float *)sp.map + SUN_LIGHT_AT, vk_sun.light, sizeof(vk_sun.light));
        vk_sun.off_addr = sp.addr;
        vk_sun.off_map = sp.map;
        vk_sun.off_epoch = vk_arena_epoch;
        vk_sun.off_light = vk_sun.light_serial;
    }
    return vk_sun.off_addr;
}

void vkg_scene_light_set(const GfxSceneLight *l) {
    float v[28];
    int a;
    memset(v, 0, sizeof(v));
    if (l && l->on > 0.0f) {
        v[0] = l->on;
        memcpy(v + 1, l->sun, 12);
        for (a = 0; a < 6; a++) memcpy(v + 4 + 4 * a, l->cube[a], 16);
    }
    if (memcmp(v, vk_sun.light, sizeof(v)) != 0) {
        memcpy(vk_sun.light, v, sizeof(v));
        vk_sun.light_serial++;
    }
}

/* The views' block the programs' frame blocks point to now. */
VkDeviceAddress sun_block(void) {
    if (vk_sun.addr && vk_sun.epoch == vk_arena_epoch) return vk_sun.addr;
    return sun_off_block();
}

/* ~Spot Lights (game/gfx.h GfxSpots): the spots' words in the frame's arena, copied once a frame for the same words
   (every view of the frame points to that copy); 0 none, or short of room. */
static VkDeviceAddress spot_words(const GfxSpots *sp) {
    static VkDeviceAddress addr;
    static unsigned serial, epoch;
    VkSpan span;
    if (!sp || sp->side <= 0 || !sp->words || !sp->nwords) return 0;
    if (addr && serial == sp->serial && epoch == vk_arena_epoch) return addr;
    span = vk_arena(sp->nwords * sizeof(uint32_t), 16);
    if (!span.map || !span.addr) return 0;
    memcpy(span.map, sp->words, sp->nwords * sizeof(uint32_t));
    addr = span.addr;
    serial = sp->serial;
    epoch = vk_arena_epoch;
    return addr;
}

/* The spots' part of the views' block: sp (the words' address), sn (the square's side, the records' first word), so
   (the eye from the square's corner, 1 / the cell's side); a side of 0 when none. */
static void spot_block_write(float *f, const GfxSunShadow *s) {
    VkDeviceAddress a = spot_words(s->spots);
    uint32_t *w = (uint32_t *)(f + SUN_SPOT_AT);
    if (!a) return;
    memcpy(w, &a, sizeof(a));
    w[2] = (uint32_t)s->spots->side;
    w[3] = s->spots->rec_at;
    memcpy(f + SUN_SPOT_AT + 4, s->spot_eye, sizeof(s->spot_eye));
}

/* The views' block's values from the frame's sun and shadows: the cascades, the clouds, the wet look, the reflections,
   the mirror, the lamps, the water's maps, the cover maps, the dry line and the spots, with their textures' words. */
static void sun_block_write(float *f, const GfxSunShadow *s) {
    uint32_t *w = (uint32_t *)(f + 120);
    memset(f, 0, SUN_BLOCK);
    memcpy(f, s->m, sizeof(s->m));
    memcpy(f + 80, s->radius, sizeof(s->radius));
    memcpy(f + 88, s->depth, sizeof(s->depth));
    memcpy(f + 96, s->k, 16);
    memcpy(f + 100, s->cloud, 64);
    memcpy(f + 116, s->cl, 16);
    if (!vk_sun.image) f[96] = 0.0f;
    if (s->cl[0] > 0.5f && s->cloud_tex) w[0] = tex_word(s->cloud_tex, 0, 0.0f);
    else f[116] = 0.0f;
    w[1] = (uint32_t)(vk_sun.side > 0 ? vk_sun.side : 1);
    w[2] = (uint32_t)vk_sun.n;
    memcpy(f + 124, s->wet, 16);
    memcpy(f + SUN_LIGHT_AT, vk_sun.light, sizeof(vk_sun.light));
    memcpy(f + 128, s->cam, 16);
    memcpy(f + 132, s->sunc, 16);
    memcpy(f + 136, s->iproj, 64);
    /* ~Wet Reflections, ~Puddles, the lamps (game/gfx.h): rp, rf, rv, pd, hw (the copies' words, the lamps' count),
       lp, lc, ld */
    memcpy(f + 152, s->reproj, 64);
    memcpy(f + 168, s->refl, 16);
    memcpy(f + 172, s->rview, 16);
    memcpy(f + 176, s->puddle, 16);
    if (s->refl[0] > 0.5f && s->hist_color && s->hist_depth) {
        w[60] = tex_word(s->hist_color, 0, 0.0f);
        w[61] = tex_word(s->hist_depth, 0, 0.0f);
    } else {
        f[168] = 0.0f;
    }
    /* ~Wet Mirror View (game/gfx.h): mr, mf, mt (its picture's and its depth's words) */
    memcpy(f + 412, s->mirror, 64);
    memcpy(f + 428, s->mref, 16);
    if (s->mref[0] > 0.5f && s->mirror_color && s->mirror_depth) {
        w[312] = tex_word(s->mirror_color, 0, 0.0f);
        w[313] = tex_word(s->mirror_depth, 0, 0.0f);
    } else {
        f[428] = 0.0f;
    }
    w[62] = (uint32_t)(s->lamps < 0 ? 0 : s->lamps > GFX_LAMPS ? GFX_LAMPS : s->lamps);
    memcpy(f + 184, s->lamp, sizeof(s->lamp));
    memcpy(f + 216, s->lampc, sizeof(s->lampc));
    memcpy(f + 248, s->lampd, sizeof(s->lampd));
    /* ~Puddles and ~Rain Shelter with ~Standing Water's map (game/gfx.h): wm, wm2, wr, ww (the table's and the
       atlas's words) */
    memcpy(f + 280, s->wmap, 16);
    memcpy(f + 284, s->wmap2, 16);
    memcpy(f + 288, s->wroof, 16);
    /* the smallest filter (sf); the pairs' second lamps (lq) */
    memcpy(f + 296, s->filt, 16);
    memcpy(f + 300, s->lamp2, sizeof(s->lamp2));
    /* ~Rain Car Shelter: the cars' cover maps (cv, cy, cw: its word; cv1, cy1, cw1; cv2, cy2, cw2) */
    _Static_assert(GFX_COVER_MAPS == 3, "the views' block holds three cover maps");
    {
        static const int at[GFX_COVER_MAPS] = {332, 352, 364};
        int k;
        for (k = 0; k < GFX_COVER_MAPS; k++) {
            memcpy(f + at[k], s->cover[k], 16);
            memcpy(f + at[k] + 4, s->cover_y[k], 16);
            if (s->cover[k][2] > 0.0f && s->cover_tex[k]) w[at[k] + 8 - 120] = tex_word(s->cover_tex[k], 0, 0.0f);
            else f[at[k] + 2] = 0.0f;
        }
    }
    spot_block_write(f, s);
    /* ~Dry Line: the surface's atlas (ds, dw: its word), through the water's table */
    memcpy(f + 344, s->dry, 16);
    if (s->dry[0] > 0.5f && s->dry_tex && s->water_tex[0] && s->water_tex[1]) w[228] = tex_word(s->dry_tex, 0, 0.0f);
    else f[344] = 0.0f;
    if ((s->puddle[0] > 0.5f || s->wroof[0] > 0.5f || f[344] > 0.5f) && s->water_tex[0] && s->water_tex[1]) {
        w[172] = tex_word(s->water_tex[0], 0, 0.0f);
        w[173] = tex_word(s->water_tex[1], 0, 0.0f);
    } else {
        f[176] = 0.0f;
        f[288] = 0.0f;
    }
}

/* The textures the views' block names, noted for the frame (vk_sun.words). */
static void sun_words_note(const float *f) {
    const uint32_t *w = (const uint32_t *)(f + 120);
    if (f[116] > 0.5f) vk_sun.words[vk_sun.nwords++] = w[0];
    if (f[168] > 0.5f) {
        vk_sun.words[vk_sun.nwords++] = w[60];
        vk_sun.words[vk_sun.nwords++] = w[61];
    }
    if (f[428] > 0.5f) {
        vk_sun.words[vk_sun.nwords++] = w[312];
        vk_sun.words[vk_sun.nwords++] = w[313];
    }
    if (f[176] > 0.0f || f[288] > 0.0f || f[344] > 0.0f) {
        vk_sun.words[vk_sun.nwords++] = w[172];
        vk_sun.words[vk_sun.nwords++] = w[173];
    }
    if (f[334] > 0.0f) vk_sun.words[vk_sun.nwords++] = w[220];
    if (f[354] > 0.0f) vk_sun.words[vk_sun.nwords++] = w[240];
    if (f[366] > 0.0f) vk_sun.words[vk_sun.nwords++] = w[252];
    if (f[344] > 0.0f) vk_sun.words[vk_sun.nwords++] = w[228];
}

/* The wet look's probe (vk_wet_probe): laid on a frame every WETP_US while the wet look is read, shared by its views. */
static void wet_probe_lay(float *f) {
    uint32_t *w = (uint32_t *)(f + 120);
    uint64_t now = thread_now_us();
    if (vk_wet_probe.frame != vk_frame.frame || !vk_frame.open) vk_wet_probe.addr = 0;
    if (!vk_wet_probe.addr && !vk_wet_probe.map[vk_frame.slot] &&
        (!vk_wet_probe.at || now - vk_wet_probe.at >= WETP_US) && vk_targets[0].w > 0 && vk_targets[0].h > 0) {
        uint32_t sh = 4, cols, rows;
        for (;;) {
            cols = ((uint32_t)vk_targets[0].w + (1u << sh) - 1u) >> sh;
            rows = ((uint32_t)vk_targets[0].h + (1u << sh) - 1u) >> sh;
            if (cols * rows <= WETP_POINTS || sh >= 10) break;
            sh++;
        }
        if (cols * rows <= WETP_POINTS) {
            VkSpan ws = vk_arena((VkDeviceSize)cols * rows * 12u, 16);
            if (ws.map && ws.addr) {
                uint32_t *wd = (uint32_t *)ws.map, i;
                for (i = 0; i < cols * rows; i++) {
                    wd[3 * i] = 0xFFFFFFFFu;
                    wd[3 * i + 1] = 0u;
                    wd[3 * i + 2] = 0u;
                }
                vk_wet_probe.map[vk_frame.slot] = (const volatile uint32_t *)ws.map;
                vk_wet_probe.points[vk_frame.slot] = (int)(cols * rows);
                vk_wet_probe.addr = ws.addr;
                vk_wet_probe.shift = sh;
                vk_wet_probe.cols = cols;
                vk_wet_probe.frame = vk_frame.frame;
                vk_wet_probe.at = now;
            }
        }
    }
    if (vk_wet_probe.addr && vk_wet_probe.frame == vk_frame.frame) {
        memcpy(f + 376, &vk_wet_probe.addr, 8);
        w[258] = vk_wet_probe.shift;
        w[259] = vk_wet_probe.cols;
    }
}

/* The views' block's copy with the depth prepass's word (w.w), for the draws of the screen's pass that may skip (one
   sample a pixel); the block itself kept for the probe of the reading at the pass's end. */
static void prepass_block_copy(VkSpan sp) {
    const float *f = (const float *)sp.map;
    vk_prepass.addr = 0;
    if (vk_prepass.armed && vk_prepass.tex && f[96] > 0.5f && vk_targets[0].samples <= 1) {
        vk_prepass.probe_sh = sp.addr;
        vk_prepass.probe_epoch = vk_arena_epoch;
        VkSpan cp = vk_arena(SUN_BLOCK, 16);
        if (cp.map) {
            memcpy(cp.map, sp.map, SUN_BLOCK);
            ((uint32_t *)((float *)cp.map + 120))[3] = tex_word(vk_prepass.tex, 0, 0.0f);
            vk_prepass.addr = cp.addr;
            vk_prepass.map = cp.map;
            vk_prepass.epoch = vk_arena_epoch;
        }
    }
}

void vkg_sun_shadow_set(const GfxSunShadow *s) {
    VkSpan sp;
    float *f;
    vk_sun.addr = 0;
    vk_prepass.addr = 0;
    vk_sun.nwords = 0;
    vk_sun.cpu_epoch++;
    vk_sun.cpu_on = s != 0;
    if (s) vk_sun.cpu = *s;
    if (!s || !vk_live()) return;
    sp = vk_arena(SUN_BLOCK, 16);
    if (!sp.map) return;
    f = (float *)sp.map;
    sun_block_write(f, s);
    sun_words_note(f);
    if (VC.frag_atomics && s->wet[3] > 0.5f) wet_probe_lay(f);
    vk_sun.addr = sp.addr;
    vk_sun.map = sp.map;
    vk_sun.epoch = vk_arena_epoch;
    /* the sky's effects read the main views' (the centre's, drawn last) */
    if (vk_frame.cur == 0) vk_post_sun(sp.addr, vk_arena_epoch);
    prepass_block_copy(sp);
}

/* The draw's viewport as Vulkan takes it (set_dynamic's): x, y, width, height. */
static void draw_viewport(float out[4]) {
    float r[4];
    map_rect(vk_state.vp[0], vk_state.vp[1], vk_state.vp[2], vk_state.vp[3], r);
    out[0] = r[0];
    out[2] = r[2] < 1.0f ? 1.0f : r[2];
    if (vk_frame.cur == 0) {
        out[1] = r[1] + r[3];
        out[3] = -r[3];
    } else {
        out[1] = r[1];
        out[3] = r[3];
    }
    if (out[3] == 0.0f) out[3] = 1.0f;
}

int vk_sun_rows(float rows[RFV_SUN_ROWS * 4], unsigned *epoch) {
    const GfxSunShadow *s = &vk_sun.cpu;
    float *r = rows;
    unsigned w;
    int k;
    *epoch = vk_sun.cpu_epoch;
    memset(rows, 0, RFV_SUN_ROWS * 16);
    if (!vk_sun.cpu_on || !vk_live()) return 0;
    /* rows 0-3 the projection's inverse (columns), 4 the viewport, 5-24 the cascades' matrices (columns), 25 the first
       four reaches, 26 their depth ranges, 27 the fifth's reach and depth range, the cascades' side and count, 28 k
       (read, penumbra, strength, fade), 29-32 the clouds' map's matrix, 33 cl, 34 the clouds' map's place in the table,
       its sampler and the smallest filter */
    memcpy(r, s->iproj, 64);
    draw_viewport(r + 16);
    memcpy(r + 20, s->m, sizeof(s->m));
    memcpy(r + 100, s->radius, 16);
    memcpy(r + 104, s->depth, 16);
    r[108] = s->radius[4];
    r[109] = s->depth[4];
    r[110] = (float)(vk_sun.side > 0 ? vk_sun.side : 1);
    r[111] = (float)vk_sun.n;
    r[138] = s->filt[0];
    /* the texels a cascade's reach spans (its map's side less the margin: game/gfx.h GfxSunShadow filt) */
    r[139] = s->filt[1] > 0.0f ? s->filt[1] : r[110];
    memcpy(r + 112, s->k, 16);
    if (!vk_sun.image) r[112] = 0.0f;
    memcpy(r + 116, s->cloud, 64);
    memcpy(r + 132, s->cl, 16);
    if (s->cl[0] > 0.5f && s->cloud_tex) {
        w = tex_word(s->cloud_tex, 0, 0.0f);
        r[136] = (float)(w & 0xFFFFFu);
        r[137] = (float)(w >> 20);
    } else {
        r[132] = 0.0f;
    }
    for (k = 0; k < RFV_SUN_ROWS * 4; k++) {
        if (!(rows[k] == rows[k])) rows[k] = 0.0f;
    }
    return 1;
}

/* A draw into a cascade: the depth program of the bound program's vertex (or the basic program's), its model-view, the
   cascade's projection, the base map's alpha when its material is tested. Into the cars' cover map (vk_sun.pass -1), a
   blended draw is cut by its base map's alpha too, at COVER_ALPHA: its texels as good as clear (a lamp's glow switched
   off, the clear rim of a pane) cover nothing, the glass does. */
#define COVER_ALPHA (10.0f / 255.0f)
int sun_draw_prepare(int vcount) {
    VkPipeKey key;
    VkBuffer vb = 0;
    VkDeviceSize voff = 0, vstride = 0;
    VkPush pc;
    GfxProg *p = vk_state.prog;
    int v = 0;
    memset(&pc, 0, sizeof(pc));
    memset(&key, 0, sizeof(key));
    key.depth = 2;
    key.samples = 1;
    if (p) {
        const GfxLayout *l = &p->layout;
        size_t base;
        if (!p->layout_set || !buf_storage(vk_state.vbuf, &vb, &voff)) return 0;
        base = l->off[0];
        voff += base;
        vstride = (VkDeviceSize)l->stride;
        key_attr(&key, 0, VK_FMT_F3, 0);
        if (!p->mod && p->key.skin) {
            if (!p->bones_addr || p->bones_epoch != vk_arena_epoch) return 0;
            v |= VK_DEPTH_SKIN;
            key_attr(&key, 1, l->packed ? VK_FMT_SNORM4 : VK_FMT_F3, l->off[1] >= base ? l->off[1] - base : 0);
            key_attr(&key, 9, VK_FMT_UNORM4, l->off[9] >= base ? l->off[9] - base : 0);
            key_attr(&key, 10, VK_FMT_UNORM4, l->off[10] >= base ? l->off[10] - base : 0);
            pc.p2 = p->bones_addr;
        }
        if (!p->mod && (p->key.test || (vk_sun.pass < 0 && vk_state.st.blend)) && p->key.uv[RS_T0] >= 0 &&
            p->key.uv[RS_T0] < 4 && (l->present & (1u << (3 + p->key.uv[RS_T0])))) {
            int unit[RS_COUNT];
            size_t at = l->off[3 + p->key.uv[RS_T0]];
            shader_prog_units(&p->key, unit);
            if (!p->mp_set) return 0;
            if (!p->key.test) {
                /* a blended draw into the cars' cover map: its own reference (the block's [17]) */
                VkSpan sp = vk_arena(80, 16);
                if (!sp.map) return 0;
                memset(sp.map, 0, 80);
                ((float *)sp.map)[17] = COVER_ALPHA;
                pc.p1 = sp.addr;
            } else {
                if (p->mp_epoch != vk_arena_epoch) {
                    size_t mbytes = p->key.f.motion ? VK_MOTION_BYTES : p->key.f.omni ? 304 : 96;
                    VkSpan sp = vk_arena(mbytes, 16);
                    if (!sp.map) return 0;
                    memcpy(sp.map, p->mp, mbytes);
                    p->mp_addr = sp.addr;
                    p->mp_epoch = vk_arena_epoch;
                }
                pc.p1 = p->mp_addr;
            }
            v |= VK_DEPTH_TESTED;
            key_attr(&key, 3, VK_FMT_F2, at >= base ? at - base : 0);
            pc.tex[0] = tex_word(vk_state.unit[unit[RS_T0]], 0, vk_state.bias[unit[RS_T0]]);
        }
        memcpy(pc.mv, p->mv, sizeof(pc.mv));
    } else {
        VkPipeKey bk;
        int cut = vk_sun.pass < 0 && vk_state.st.blend &&
                  !(vk_state.alpha_func == GFX_GEQUAL || vk_state.alpha_func == GFX_GREATER);
        int tested = vk_state.tex_on && (vk_state.arrays & GFX_ARR_UV) && (cut || vk_state.alpha_func == GFX_GEQUAL || vk_state.alpha_func == GFX_GREATER), i;
        if (!basic_vertices(&bk, vcount, &vb, &voff, &vstride)) return 0;
        /* the basic program's position (location 0), its uv (location 3) when its alpha test cuts it */
        for (i = 0; i < bk.nattr; i++) {
            if (bk.attr[i].loc == 0 || (tested && bk.attr[i].loc == 3)) key.attr[key.nattr++] = bk.attr[i];
        }
        if (tested) {
            VkSpan sp = vk_arena(80, 16);
            if (!sp.map) return 0;
            memset(sp.map, 0, 80);
            ((float *)sp.map)[17] = cut ? COVER_ALPHA : vk_state.alpha_ref + (vk_state.alpha_func == GFX_GREATER ? 1e-6f : 0.0f);
            pc.p1 = sp.addr;
            pc.tex[0] = tex_word(vk_state.unit[0], 0, vk_state.bias[0]);
            v |= VK_DEPTH_TESTED;
        }
        memcpy(pc.mv, vk_state.mv, sizeof(pc.mv));
    }
    key.prog = (uint16_t)(VK_DEPTH_PROG | v);
    pc.p0 = vk_sun.fp;
    if (!bind_pipeline(&key, vk_prog_layout())) return 0;
    bind_vertices(vb, voff, vstride);
    push_block(&pc);
    checkpoint(CK_CASCADE, key.prog, p, &pc, 0);
    vk_sun.draws++;
    return 1;
}
