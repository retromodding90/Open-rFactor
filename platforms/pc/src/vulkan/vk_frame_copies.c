/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/*
 * The copies the programs read: the screen's and a render target's pictures (the drops on the screen and on the
 * mirrors, the glass), their depths (~Wet Reflections, ~Wet Mirror View); and the screen read back by the CPU.
 */

#include "vk_frame_internal.h"

/* ---- the screen's depth copy (game/gfx.h gfx_screen_depth_copy: ~Wet Reflections) ----
   An image of the depth's format, one sample: the screen's depth resolved into it by an empty pass (its depth
   attachment's resolve, sample 0) or copied (one sample); two views: both aspects (the resolve's attachment) and the
   depth's (registered in the table, read by the programs). */
VkDepthCopy vk_depth_copy;

/* ---- a render target's depth copy (game/gfx.h gfx_target_depth_copy: ~Wet Mirror View) ----
   An image of the depth's format, one sample, the target's size: the bound target's depth copied into it (a target has
   one sample); its depth view registered in the table, read by the programs. */
static struct {
    VkImage image;
    VkImageView view;
    VkAlloc mem;
    unsigned tex;
    int w, h;
    VkImageLayout layout;
} TDCOPY;

/* ---- the screen's copy (game/gfx.h gfx_screen_copy: the drops on the screen), the glass's (gfx_rain_glass_copy), a
   render target's (gfx_target_copy: the drops on the mirrors) ---- */

VkCopyImage vk_screen_copy, vk_glass_copy, vk_target_copy;

/* Both copies let go of now, their places in the table given back (the device lost, the end): made again when the
   common code asks for them. The depth's copy was kept through a device made again: its image, views and memory, the
   dead device's, were used again as they were (the resolve wrote to the old device's address: the second loss two
   frames later, then the driver's crash; docs/PORTING_PC.md "The crashes of 25 November"). */

void copies_drop(void) {
    pre_free(1);
    ao_free(1);
    page_free(1);
    probe_free_images(1);
    if (vk_screen_copy.tex) vk_tex_unregister(vk_screen_copy.tex);
    if (vk_glass_copy.tex) vk_tex_unregister(vk_glass_copy.tex);
    if (vk_target_copy.tex) vk_tex_unregister(vk_target_copy.tex);
    if (vk_depth_copy.tex) vk_tex_unregister(vk_depth_copy.tex);
    if (TDCOPY.tex) vk_tex_unregister(TDCOPY.tex);
    if (VC.device) {
        if (vk_screen_copy.view) vkDestroyImageView(VC.device, vk_screen_copy.view, 0);
        if (vk_screen_copy.image) vkDestroyImage(VC.device, vk_screen_copy.image, 0);
        if (vk_glass_copy.view) vkDestroyImageView(VC.device, vk_glass_copy.view, 0);
        if (vk_glass_copy.image) vkDestroyImage(VC.device, vk_glass_copy.image, 0);
        if (vk_target_copy.view) vkDestroyImageView(VC.device, vk_target_copy.view, 0);
        if (vk_target_copy.image) vkDestroyImage(VC.device, vk_target_copy.image, 0);
        if (vk_depth_copy.view) vkDestroyImageView(VC.device, vk_depth_copy.view, 0);
        if (vk_depth_copy.att) vkDestroyImageView(VC.device, vk_depth_copy.att, 0);
        if (vk_depth_copy.image) vkDestroyImage(VC.device, vk_depth_copy.image, 0);
        if (TDCOPY.view) vkDestroyImageView(VC.device, TDCOPY.view, 0);
        if (TDCOPY.image) vkDestroyImage(VC.device, TDCOPY.image, 0);
    }
    vk_mem_free_now(&vk_screen_copy.mem);
    memset(&vk_screen_copy, 0, sizeof(vk_screen_copy));
    vk_mem_free_now(&vk_glass_copy.mem);
    memset(&vk_glass_copy, 0, sizeof(vk_glass_copy));
    vk_mem_free_now(&vk_target_copy.mem);
    memset(&vk_target_copy, 0, sizeof(vk_target_copy));
    vk_mem_free_now(&vk_depth_copy.mem);
    memset(&vk_depth_copy, 0, sizeof(vk_depth_copy));
    vk_mem_free_now(&TDCOPY.mem);
    memset(&TDCOPY, 0, sizeof(TDCOPY));
}

static void copy_img_free(VkCopyImage *cp) {
    if (cp->tex) vk_tex_unregister(cp->tex);
    if (cp->image) vk_later_image(cp->image, cp->view);
    if (cp->mem.page) vk_mem_free_later(&cp->mem);
    memset(cp, 0, sizeof(*cp));
}

static unsigned copy_screen(VkCopyImage *cp, const char *name) {
    Target *t = &vk_targets[0];
    VkCommandBuffer cb;
    if (!vk_live() || !t->used || !t->color || vk_frame.cur != 0 || vk_sun.pass) return 0;
    /* (the interface's picture: the world's owed to it first; the world's own copy is its HDR picture's, ~Tone Mapping) */
    if (!vk_world.on && vk_world.pending) {
        rendering_end();
        world_pass();
    }
    if (cp->w != t->w || cp->h != t->h || cp->fmt != t->fmt || !cp->image) {
        copy_img_free(cp);
        if (!vk_image_make(t->w, t->h, vk_color_format(t->fmt),
                           VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT, 1,
                           &cp->image, &cp->view, &cp->mem, name))
            return 0;
        cp->w = t->w;
        cp->h = t->h;
        cp->fmt = t->fmt;
        cp->layout = VK_IMAGE_LAYOUT_UNDEFINED;
        cp->tex = vk_tex_register(cp->image, cp->view, t->w, t->h, 0, 1);
        vk_tex_note(cp->tex, "(the screen's copy)");
        if (!cp->tex) {
            copy_img_free(cp);
            return 0;
        }
    }
    rendering_end();
    cb = cmd_draw();
    if (!cb) return 0;
    vk_barrier(cb, t->color, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, t->clayout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
               VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
               VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    t->clayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    vk_barrier(cb, cp->image, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, cp->layout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
               VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
               VK_ACCESS_2_TRANSFER_WRITE_BIT);
    {
        VkImageSubresourceLayers l;
        memset(&l, 0, sizeof(l));
        l.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        l.layerCount = 1;
        if (t->samples > 1) {
            VkImageResolve r;
            memset(&r, 0, sizeof(r));
            r.srcSubresource = r.dstSubresource = l;
            r.extent.width = (uint32_t)t->w;
            r.extent.height = (uint32_t)t->h;
            r.extent.depth = 1;
            vkCmdResolveImage(cb, t->color, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, cp->image,
                              VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
        } else {
            VkImageCopy c;
            memset(&c, 0, sizeof(c));
            c.srcSubresource = c.dstSubresource = l;
            c.extent.width = (uint32_t)t->w;
            c.extent.height = (uint32_t)t->h;
            c.extent.depth = 1;
            vkCmdCopyImage(cb, t->color, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, cp->image,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
        }
    }
    vk_barrier(cb, cp->image, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
               VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
               VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
               VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    cp->layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    checkpoint(CK_COPY, 0, 0, 0, cb);
    return cp->tex;
}

unsigned vkg_screen_copy(void) {
    return copy_screen(&vk_screen_copy, "screen copy (SCOPY)");
}

/* ~Rain Glass Refraction: the copy the windscreen's water bends (its own image). */
unsigned vkg_rain_glass_copy(void) {
    return copy_screen(&vk_glass_copy, "the glass's copy (GCOPY)");
}

/* ~Rain Mirror Drops: the bound render target's copy (game/gfx.h gfx_target_copy; the rear view's), its own image of the
   target's size and colour. The target is left as its pass's end leaves it (sampled); its next pass opens it again. */
unsigned vkg_target_copy(void) {
    Target *t = &vk_targets[vk_frame.cur];
    VkCopyImage *cp = &vk_target_copy;
    VkCommandBuffer cb;
    VkImageSubresourceLayers l;
    VkImageCopy c;
    int attached;
    if (!vk_live() || vk_frame.cur == 0 || !t->used || !t->color || t->samples > 1 || vk_sun.pass) return 0;
    if (cp->w != t->w || cp->h != t->h || cp->fmt != t->fmt || !cp->image) {
        copy_img_free(cp);
        if (!vk_image_make(t->w, t->h, vk_color_format(t->fmt),
                           VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT, 1,
                           &cp->image, &cp->view, &cp->mem, "a render target's copy (TCOPY)"))
            return 0;
        cp->w = t->w;
        cp->h = t->h;
        cp->fmt = t->fmt;
        cp->layout = VK_IMAGE_LAYOUT_UNDEFINED;
        cp->tex = vk_tex_register(cp->image, cp->view, t->w, t->h, 0, 1);
        vk_tex_note(cp->tex, "(a render target's copy)");
        if (!cp->tex) {
            copy_img_free(cp);
            return 0;
        }
    }
    rendering_end();
    cb = cmd_draw();
    if (!cb) return 0;
    attached = t->clayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    vk_barrier(cb, t->color, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, t->clayout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
               attached ? VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT : VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT,
               attached ? VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT : 0, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    vk_barrier(cb, cp->image, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, cp->layout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
               VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
               VK_ACCESS_2_TRANSFER_WRITE_BIT);
    memset(&l, 0, sizeof(l));
    l.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    l.layerCount = 1;
    memset(&c, 0, sizeof(c));
    c.srcSubresource = c.dstSubresource = l;
    c.extent.width = (uint32_t)t->w;
    c.extent.height = (uint32_t)t->h;
    c.extent.depth = 1;
    vkCmdCopyImage(cb, t->color, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, cp->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   1, &c);
    vk_barrier(cb, cp->image, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
               VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
               VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
               VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    cp->layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vk_barrier(cb, t->color, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
               VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, 0,
               VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT,
               VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    t->clayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    checkpoint(CK_COPY, 0, 0, 0, cb);
    return cp->tex;
}

static void depth_copy_free(void) {
    if (vk_depth_copy.tex) vk_tex_unregister(vk_depth_copy.tex);
    if (vk_depth_copy.image) {
        vk_later_image(vk_depth_copy.image, vk_depth_copy.view);
        if (vk_depth_copy.att) vk_later_image(0, vk_depth_copy.att);
    }
    if (vk_depth_copy.mem.page) vk_mem_free_later(&vk_depth_copy.mem);
    memset(&vk_depth_copy, 0, sizeof(vk_depth_copy));
}

int vkg_screen_samples(void) {
    return vk_targets[0].used && vk_targets[0].samples > 1 ? vk_targets[0].samples : 1;
}

unsigned vkg_screen_depth_copy(void) {
    Target *t = &vk_targets[0];
    VkCommandBuffer cb;
    if (!vk_live() || !t->used || !t->depth || vk_frame.cur != 0 || vk_sun.pass) return 0;
    if (vk_depth_copy.w != t->w || vk_depth_copy.h != t->h || !vk_depth_copy.image) {
        VkImageViewCreateInfo vi;
        depth_copy_free();
        if (!vk_image_make(t->w, t->h, VC.depth_format,
                        VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, 1,
                        &vk_depth_copy.image, &vk_depth_copy.view, &vk_depth_copy.mem, "depth copy (DCOPY)"))
            return 0;
        memset(&vi, 0, sizeof(vi));
        vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        vi.image = vk_depth_copy.image;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = VC.depth_format;
        vi.subresourceRange.aspectMask = depth_aspect();
        vi.subresourceRange.levelCount = 1;
        vi.subresourceRange.layerCount = 1;
        if (vkCreateImageView(VC.device, &vi, 0, &vk_depth_copy.att) != VK_SUCCESS) {
            depth_copy_free();
            return 0;
        }
        vk_depth_copy.w = t->w;
        vk_depth_copy.h = t->h;
        vk_depth_copy.layout = VK_IMAGE_LAYOUT_UNDEFINED;
        vk_depth_copy.tex = vk_tex_register(vk_depth_copy.image, vk_depth_copy.view, t->w, t->h, 0, 1);
        vk_tex_note(vk_depth_copy.tex, "(the depth's copy)");
        if (!vk_depth_copy.tex) {
            depth_copy_free();
            return 0;
        }
    }
    rendering_end();
    cb = cmd_draw();
    if (!cb) return 0;
    if (t->samples > 1) {
        /* an empty pass on the screen whose depth resolves into the copy (sample 0) at its end */
        VkRenderingInfo ri;
        VkRenderingAttachmentInfo ca, da;
        if (t->clayout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL) {
            vk_barrier(cb, t->color, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, t->clayout,
                       VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                       t->clayout == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL ? VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT : VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                       VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT);
            t->clayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        }
        vk_barrier(cb, t->depth, depth_aspect(), 1, 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                   VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                   VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                   VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                   VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
        vk_barrier(cb, vk_depth_copy.image, depth_aspect(), 1, 1, vk_depth_copy.layout,
                   VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                   VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                   VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        memset(&ca, 0, sizeof(ca));
        ca.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        ca.imageView = t->cview;
        ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        ca.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        memset(&da, 0, sizeof(da));
        da.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        da.imageView = t->dview;
        da.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        da.resolveMode = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
        da.resolveImageView = vk_depth_copy.att;
        da.resolveImageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        da.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        da.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        memset(&ri, 0, sizeof(ri));
        ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
        ri.renderArea.extent.width = (uint32_t)t->w;
        ri.renderArea.extent.height = (uint32_t)t->h;
        ri.layerCount = 1;
        ri.colorAttachmentCount = 1;
        ri.pColorAttachments = &ca;
        ri.pDepthAttachment = &da;
        vkCmdBeginRendering(cb, &ri);
        vkCmdEndRendering(cb);
        vk_barrier(cb, vk_depth_copy.image, depth_aspect(), 1, 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                   VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                   VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    } else {
        VkImageCopy c;
        vk_barrier(cb, t->depth, depth_aspect(), 1, 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                   VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                   VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                   VK_ACCESS_2_TRANSFER_READ_BIT);
        vk_barrier(cb, vk_depth_copy.image, depth_aspect(), 1, 1, vk_depth_copy.layout,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                   VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        memset(&c, 0, sizeof(c));
        c.srcSubresource.aspectMask = c.dstSubresource.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        c.srcSubresource.layerCount = c.dstSubresource.layerCount = 1;
        c.extent.width = (uint32_t)t->w;
        c.extent.height = (uint32_t)t->h;
        c.extent.depth = 1;
        vkCmdCopyImage(cb, t->depth, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vk_depth_copy.image,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
        vk_barrier(cb, t->depth, depth_aspect(), 1, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, 0,
                   VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                   VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
        vk_barrier(cb, vk_depth_copy.image, depth_aspect(), 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                   VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                   VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    }
    vk_depth_copy.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    checkpoint(CK_DEPTH_COPY, 0, 0, 0, cb);
    return vk_depth_copy.tex;
}

static void target_depth_copy_free(void) {
    if (TDCOPY.tex) vk_tex_unregister(TDCOPY.tex);
    if (TDCOPY.image) vk_later_image(TDCOPY.image, TDCOPY.view);
    if (TDCOPY.mem.page) vk_mem_free_later(&TDCOPY.mem);
    memset(&TDCOPY, 0, sizeof(TDCOPY));
}

/* ~Wet Mirror View: the bound render target's depth (game/gfx.h gfx_target_depth_copy), copied as the screen's of one
   sample is; the target's pass closed first (its picture sampled from then on), its depth left an attachment. */
unsigned vkg_target_depth_copy(void) {
    Target *t = &vk_targets[vk_frame.cur];
    VkCommandBuffer cb;
    VkImageCopy c;
    if (!vk_live() || vk_frame.cur == 0 || !t->used || !t->depth || t->samples > 1 || vk_sun.pass) return 0;
    if (TDCOPY.w != t->w || TDCOPY.h != t->h || !TDCOPY.image) {
        target_depth_copy_free();
        if (!vk_image_make(t->w, t->h, VC.depth_format, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                           VK_IMAGE_ASPECT_DEPTH_BIT, 1, &TDCOPY.image, &TDCOPY.view, &TDCOPY.mem,
                           "a render target's depth copy (TDCOPY)"))
            return 0;
        TDCOPY.w = t->w;
        TDCOPY.h = t->h;
        TDCOPY.layout = VK_IMAGE_LAYOUT_UNDEFINED;
        TDCOPY.tex = vk_tex_register(TDCOPY.image, TDCOPY.view, t->w, t->h, 0, 1);
        vk_tex_note(TDCOPY.tex, "(a render target's depth copy)");
        if (!TDCOPY.tex) {
            target_depth_copy_free();
            return 0;
        }
    }
    rendering_end();
    cb = cmd_draw();
    if (!cb) return 0;
    vk_barrier(cb, t->depth, depth_aspect(), 1, 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
               VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
               VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
               VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
               VK_ACCESS_2_TRANSFER_READ_BIT);
    vk_barrier(cb, TDCOPY.image, depth_aspect(), 1, 1, TDCOPY.layout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
               VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
               VK_ACCESS_2_TRANSFER_WRITE_BIT);
    memset(&c, 0, sizeof(c));
    c.srcSubresource.aspectMask = c.dstSubresource.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    c.srcSubresource.layerCount = c.dstSubresource.layerCount = 1;
    c.extent.width = (uint32_t)t->w;
    c.extent.height = (uint32_t)t->h;
    c.extent.depth = 1;
    vkCmdCopyImage(cb, t->depth, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, TDCOPY.image,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    vk_barrier(cb, t->depth, depth_aspect(), 1, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
               VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, 0,
               VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
               VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
    vk_barrier(cb, TDCOPY.image, depth_aspect(), 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
               VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
               VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
               VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    TDCOPY.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    checkpoint(CK_DEPTH_COPY, 0, 0, 0, cb);
    return TDCOPY.tex;
}

/* ---- read-back ---- */

VkReadback vk_readback;

void readback_free(void) {
    if (VC.device) {
        if (vk_readback.map) vkUnmapMemory(VC.device, vk_readback.memory);
        if (vk_readback.buffer) vkDestroyBuffer(VC.device, vk_readback.buffer, 0);
        if (vk_readback.memory) vkFreeMemory(VC.device, vk_readback.memory, 0);
    }
    memset(&vk_readback, 0, sizeof(vk_readback));
}

static int readback_buffer(VkDeviceSize size) {
    VkBufferCreateInfo bi;
    VkMemoryRequirements req;
    VkMemoryAllocateInfo ai;
    uint32_t type;
    void *m = 0;
    if (vk_readback.buffer && vk_readback.size >= size) return 1;
    readback_free();
    memset(&bi, 0, sizeof(bi));
    bi.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bi.size = size;
    bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(VC.device, &bi, 0, &vk_readback.buffer) != VK_SUCCESS) return 0;
    vkGetBufferMemoryRequirements(VC.device, vk_readback.buffer, &req);
    type = vk_core_memory_type(req.memoryTypeBits,
                               VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT, 0);
    if (type == UINT32_MAX)
        type = vk_core_memory_type(req.memoryTypeBits,
                                   VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                   VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (type == UINT32_MAX) type = vk_core_memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, 0);
    memset(&ai, 0, sizeof(ai));
    ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = type;
    if (type == UINT32_MAX || vkAllocateMemory(VC.device, &ai, 0, &vk_readback.memory) != VK_SUCCESS) {
        readback_free();
        return 0;
    }
    vkBindBufferMemory(VC.device, vk_readback.buffer, vk_readback.memory, 0);
    vk_core_name(VK_OBJECT_TYPE_DEVICE_MEMORY, (uint64_t)(uintptr_t)vk_readback.memory,
                 "the read-back's buffer (%u KiB)", (unsigned)(req.size >> 10));
    if (vkMapMemory(VC.device, vk_readback.memory, 0, VK_WHOLE_SIZE, 0, &m) != VK_SUCCESS) {
        readback_free();
        return 0;
    }
    vk_readback.map = m;
    vk_readback.size = size;
    vk_readback.coherent = (VC.memprops.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0;
    return 1;
}

int vkg_read_pixels(int x, int y, int w, int h, uint8_t *rgba) {
    /* The screen's pixels (the window's, y from the bottom row) as drawn so far. */
    Target *s = &vk_targets[0];
    VkCommandBuffer cb;
    VkBufferImageCopy rg;
    int row;
    VkImage final;
    if (!vk_frame.ready || !vk_live() || w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > s->w || y + h > s->h) return 0;
    if (!readback_buffer((VkDeviceSize)w * (VkDeviceSize)h * 4u)) return 0;
    cb = cmd_draw();
    if (!cb) return 0;
    rendering_end();
    world_finish();
    final = screen_final(cb);
    memset(&rg, 0, sizeof(rg));
    rg.bufferOffset = 0;
    rg.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    rg.imageSubresource.layerCount = 1;
    rg.imageOffset.x = x;
    rg.imageOffset.y = s->h - (y + h);
    rg.imageExtent.width = (uint32_t)w;
    rg.imageExtent.height = (uint32_t)h;
    rg.imageExtent.depth = 1;
    vkCmdCopyImageToBuffer(cb, final, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vk_readback.buffer, 1, &rg);
    flush_now();
    if (!vk_readback.coherent) {
        VkMappedMemoryRange mr;
        memset(&mr, 0, sizeof(mr));
        mr.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
        mr.memory = vk_readback.memory;
        mr.size = VK_WHOLE_SIZE;
        vkInvalidateMappedMemoryRanges(VC.device, 1, &mr);
    }
    /* rows from the bottom, as OpenGL's glReadPixels */
    for (row = 0; row < h; row++) memcpy(rgba + (size_t)row * (size_t)w * 4,
                                         vk_readback.map + (size_t)(h - 1 - row) * (size_t)w * 4, (size_t)w * 4);
    return 1;
}
