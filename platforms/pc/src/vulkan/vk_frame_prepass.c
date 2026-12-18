/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/*
 * The main view's depth prepass (the sun shadows read once per visible pixel, docs/PORTING_PC.md 36), the probe that
 * measures that reading, and the ambient occlusion made from the prepass's depth (~Ambient Occlusion).
 */

#include "vk_frame_internal.h"

/* ---- the main view's depth prepass (the sun shadows' reading once a visible pixel; docs/PORTING_PC.md 36) ---- The
   lit programs read the sun's cascades at every fragment they draw, also the fragments a nearer surface covers later
   (the order of a scene's lots is the game's, by material). The screen's pass of a 3D view (gfx_view_3d) is kept in the
   list, and the depth of its plain opaque draws is drawn first into an image of its own (vk_prepass): the same triangles
   through the depth programs (vk_prog.c, a pipeline of key.depth 3), the same viewport, scissors, faces, depth test,
   function and bias, the same clears; a draw that cuts by its alpha, a mod's program, a projector, a shadow or the
   sky's is left out (its depth is not the depth programs'). That depth is final at the pass's end: no fragment nearer
   than it but those of the draws left out. A lit program whose draw tests the depth with "<", "<=" or "==" and no bias
   then reads its pixel there (SunP w.w, the image's word) and leaves the cascades unread when its fragment is farther
   than it by more than 2^-20: such a fragment is covered by the end of the pass (by the draw that wrote that depth, or
   by an opaque draw nearer still), its colour never seen; the visible one reads them unchanged, the same function, the
   same result. What would break that is stopped: from a blended draw that writes the depth (a window seen through), no
   draw goes into the prepass, and no draw skips after a depth clear or a draw that writes the depth with another
   function (the depth would no longer only come nearer). Option DepthPrepass (rfpc.ini, 1 by default): 0 none. With the
   screen multisampled (FSAA) no draw skips; the pass is made for ~Ambient Occlusion only (its depth at the pixels'
   centres, one sample a pixel). */
VkPrepass vk_prepass;

static void pre_put(int type, const void *p, size_t size) {
    uint32_t t = (uint32_t)type, z = (uint32_t)((size + 7u) & ~(size_t)7u);
    if (vk_prepass.n + 8u + z > vk_prepass.cap) {
        size_t cap = vk_prepass.cap ? vk_prepass.cap : 16384;
        while (cap < vk_prepass.n + 8u + z) cap *= 2;
        vk_prepass.buf = xrealloc(vk_prepass.buf, cap);
        vk_prepass.cap = cap;
    }
    memcpy(vk_prepass.buf + vk_prepass.n, &t, 4);
    memcpy(vk_prepass.buf + vk_prepass.n + 4, &z, 4);
    memcpy(vk_prepass.buf + vk_prepass.n + 8, p, size);
    vk_prepass.n += 8u + z;
}

/* A command of the pass mirrored into its prepass: the state, the buffers, the depth clears, the draws that go there
   with their depth pipeline and push block. */
void pre_mirror(int type, const void *p, size_t size) {
    switch (type) {
    case RC_VP: case RC_SC: case RC_CULL: case RC_FRONT: case RC_DTEST: case RC_DWRITE: case RC_DFUNC: case RC_BIASON: case RC_BIAS:
    case RC_VB: case RC_IB:
        if (!vk_prepass.stopped) pre_put(type, p, size);
        break;
    case RC_CLEAR: {
        const RcClear *c = p;
        uint32_t i;
        for (i = 0; i < c->n; i++) {
            if (!(c->a[i].aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT)) continue;
            if (vk_prepass.stopped) {
                vk_prepass.barrier = 1;
            } else {
                RcClear d;
                memset(&d, 0, sizeof(d));
                d.n = 1;
                d.a[0] = c->a[i];
                d.r = c->r;
                pre_put(RC_CLEAR, &d, sizeof(d));
            }
        }
        break;
    }
    case RC_DRAW: case RC_DRAWI:
        if (vk_prepass.draw_in && !vk_prepass.stopped) {
            RcPush q;
            q.layout = vk_prog_layout();
            q.pc = vk_prepass.pc;
            pre_put(RC_PIPE, &vk_prepass.pipe, sizeof(vk_prepass.pipe));
            pre_put(RC_PUSH, &q, sizeof(q));
            pre_put(type, p, size);
            vk_prepass.draws++;
        }
        vk_prepass.draw_in = 0;
        break;
    default: break;
    }
}

/* ---- the depth prepass (vk_prepass, above) ---- */

void pre_free(int now) {
    if (vk_prepass.tex) vk_tex_unregister(vk_prepass.tex);
    if (now) {
        /* (the device let go: the pass's list goes with it) */
        vk_prepass.armed = 0;
        if (VC.device) {
            if (vk_prepass.view) vkDestroyImageView(VC.device, vk_prepass.view, 0);
            if (vk_prepass.att) vkDestroyImageView(VC.device, vk_prepass.att, 0);
            if (vk_prepass.image) vkDestroyImage(VC.device, vk_prepass.image, 0);
        }
        vk_mem_free_now(&vk_prepass.mem);
    } else {
        if (vk_prepass.image) {
            vk_later_image(vk_prepass.image, vk_prepass.view);
            if (vk_prepass.att) vk_later_image(0, vk_prepass.att);
        }
        if (vk_prepass.mem.page) vk_mem_free_later(&vk_prepass.mem);
    }
    vk_prepass.image = 0;
    vk_prepass.view = vk_prepass.att = 0;
    memset(&vk_prepass.mem, 0, sizeof(vk_prepass.mem));
    vk_prepass.tex = 0;
    vk_prepass.w = vk_prepass.h = 0;
}

/* The screen's pass may have a prepass: the option on, and the sun's cascades made with one sample a pixel (the skips),
   or ~Ambient Occlusion (its depth). */
int pre_wanted(void) {
    Target *t = &vk_targets[0];
    return vk_prepass.on && vk_frame.cur == 0 && t->used && t->depth && vk_live() && ((vk_sun.image && t->samples <= 1) || port_on(PORT_AMBIENT_OCCLUSION));
}

/* The prepass's image at the screen's size, registered in the table (its depth read). */
static int pre_image(void) {
    Target *t = &vk_targets[0];
    VkImageViewCreateInfo vi;
    if (vk_prepass.image && vk_prepass.w == t->w && vk_prepass.h == t->h) return 1;
    pre_free(0);
    if (!vk_image_make(t->w, t->h, VC.depth_format,
                       VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                       VK_IMAGE_ASPECT_DEPTH_BIT, 1, &vk_prepass.image, &vk_prepass.view, &vk_prepass.mem,
                       "depth prepass (PRE)"))
        return 0;
    memset(&vi, 0, sizeof(vi));
    vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    vi.image = vk_prepass.image;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = VC.depth_format;
    vi.subresourceRange.aspectMask = depth_aspect();
    vi.subresourceRange.levelCount = 1;
    vi.subresourceRange.layerCount = 1;
    if (vkCreateImageView(VC.device, &vi, 0, &vk_prepass.att) != VK_SUCCESS) {
        vk_prepass.att = 0;
        pre_free(0);
        return 0;
    }
    vk_prepass.w = t->w;
    vk_prepass.h = t->h;
    vk_prepass.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    vk_prepass.tex = vk_tex_register(vk_prepass.image, vk_prepass.view, t->w, t->h, 0, 1);
    vk_tex_note(vk_prepass.tex, "(the depth prepass)");
    if (!vk_prepass.tex) {
        pre_free(0);
        return 0;
    }
    pc_log("vulkan: the main view's depth prepass: %d x %d (option DepthPrepass)", t->w, t->h);
    return 1;
}

/* The zones' marks of the prepass, kept at its pass's start (the pass's own marks come after them on the card): its
   start (GFX_ZONE_PREPASS), the ambient occlusion's start (GFX_ZONE_AO), the probe's start (GFX_ZONE_SUN_READ) and its
   end (the zone the pass began in); -1 none. */
static int pre_mark[4] = {-1, -1, -1, -1};

/* The probe of the shadows' reading (the "perf" lines): every 2 s on a frame of the zones' sample, after the prepass, a
   pass over the screen (vk_prog.c vk_probe_pipeline) reads the cascades once for each pixel the prepass holds, into
   an R8 image never shown; its time (GFX_ZONE_SUN_READ) is what the lit programs' reading of the visible surfaces
   costs, without their covered fragments, their own shading or the draws the prepass leaves out. */
#define PROBE_US 2000000u
static struct {
    VkImage image;
    VkImageView view;
    VkAlloc mem;
    int w, h;
    uint64_t at;
} PROBE;

void probe_free_images(int now) {
    if (now) {
        if (VC.device) {
            if (PROBE.view) vkDestroyImageView(VC.device, PROBE.view, 0);
            if (PROBE.image) vkDestroyImage(VC.device, PROBE.image, 0);
        }
        vk_mem_free_now(&PROBE.mem);
    } else {
        if (PROBE.image) vk_later_image(PROBE.image, PROBE.view);
        if (PROBE.mem.page) vk_mem_free_later(&PROBE.mem);
    }
    memset(&PROBE, 0, sizeof(PROBE));
}

/* The probe recorded on cb (after the prepass, outside any pass); 0 when it cannot be (its image, its pipeline). */
static int probe_pass(VkCommandBuffer cb) {
    Target *t = &vk_targets[0];
    VkPipeline pipe = vk_probe_pipeline();
    VkRenderingInfo ri;
    VkRenderingAttachmentInfo ca;
    VkViewport vp;
    VkRect2D sc;
    VkPush pc;
    VkSpan sp;
    VkDescriptorSet set = vk_tex_set();
    if (!pipe || !vk_prepass.probe_sh || vk_prepass.probe_epoch != vk_arena_epoch) return 0;
    if (!PROBE.image || PROBE.w != t->w || PROBE.h != t->h) {
        probe_free_images(0);
        if (!vk_image_make(t->w, t->h, VK_FORMAT_R8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
                           VK_IMAGE_ASPECT_COLOR_BIT, 1, &PROBE.image, &PROBE.view, &PROBE.mem,
                           "the sun shadows' probe")) {
            memset(&PROBE, 0, sizeof(PROBE));
            return 0;
        }
        PROBE.w = t->w;
        PROBE.h = t->h;
    }
    /* its frame block: the views' block without the prepass's word (every pixel reads) */
    sp = vk_arena(176, 16);
    if (!sp.map) return 0;
    memset(sp.map, 0, 176);
    memcpy(sp.map + 160, &vk_prepass.probe_sh, 8);
    memset(&pc, 0, sizeof(pc));
    pc.p0 = sp.addr;
    pc.tex[0] = tex_word(vk_prepass.tex, 0, 0.0f);
    vk_barrier(cb, PROBE.image, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, VK_IMAGE_LAYOUT_UNDEFINED,
               VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, 0,
               VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    memset(&ca, 0, sizeof(ca));
    ca.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    ca.imageView = PROBE.view;
    ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    ca.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    memset(&ri, 0, sizeof(ri));
    ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    ri.renderArea.extent.width = (uint32_t)t->w;
    ri.renderArea.extent.height = (uint32_t)t->h;
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &ca;
    vkCmdBeginRendering(cb, &ri);
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, vk_prog_layout(), 0, 1, &set, 0, 0);
    vp.x = vp.y = 0.0f;
    vp.width = (float)t->w;
    vp.height = (float)t->h;
    vp.minDepth = 0.0f;
    vp.maxDepth = 1.0f;
    vkCmdSetViewport(cb, 0, 1, &vp);
    sc.offset.x = sc.offset.y = 0;
    sc.extent.width = (uint32_t)t->w;
    sc.extent.height = (uint32_t)t->h;
    vkCmdSetScissor(cb, 0, 1, &sc);
    vkCmdPushConstants(cb, vk_prog_layout(), VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc),
                       &pc);
    vkCmdDraw(cb, 3, 1, 0, 0);
    vkCmdEndRendering(cb);
    return 1;
}

void pre_arm(void) {
    int s = vk_frame.slot;
    if (vk_prepass.armed) return;
    if (!pre_image()) return;
    vk_prepass.armed = 1;
    vk_prepass.stopped = vk_prepass.barrier = vk_prepass.used = vk_prepass.draws = vk_prepass.draw_in = 0;
    vk_prepass.n = 0;
    vk_prepass.start = vk_record.cur;
    vk_prepass.start.pipe = 0;
    memset(&vk_prepass.start.set, 0, sizeof(vk_prepass.start.set));
    pre_mark[0] = pre_mark[1] = pre_mark[2] = pre_mark[3] = -1;
    if (vk_frame.ts[s] && vk_frame.ts_zoned[s] && vk_frame.ts_n[s] + 4 <= TS_MARKS) {
        pre_mark[0] = vk_frame.ts_n[s];
        vk_frame.ts_zone[s][vk_frame.ts_n[s]++] = (uint8_t)GFX_ZONE_PREPASS;
        pre_mark[1] = vk_frame.ts_n[s];
        vk_frame.ts_zone[s][vk_frame.ts_n[s]++] = (uint8_t)GFX_ZONE_AO;
        pre_mark[2] = vk_frame.ts_n[s];
        vk_frame.ts_zone[s][vk_frame.ts_n[s]++] = (uint8_t)GFX_ZONE_SUN_READ;
        pre_mark[3] = vk_frame.ts_n[s];
        vk_frame.ts_zone[s][vk_frame.ts_n[s]++] = (uint8_t)vk_frame.zone;
    }
}

/* ---- ~Ambient Occlusion (game/port.h PORT_AMBIENT_OCCLUSION; docs/PORTING_PC.md "Ambient occlusion (port choice)")
   The main view's, from its depth prepass: after the prepass, at the screen pass's end and before it, two passes over
   the screen (vk_prog.c vk_ao_pipeline) make the share of the sky each pixel sees (the first) and blur it (the second)
   into R8 pictures of the screen's size; the screen pass's lit programs read the second at their pixel (SunP ao: the
   views' block copied with its word, ao_block, for that pass's draws alone: a mirror, a reflection, a cascade read
   none). It is armed with the prepass, when its pictures and programs are made. */
VkAmbientOcclusion vk_ambient_occlusion;

void ao_free(int now) {
    int k;
    for (k = 0; k < 2; k++) {
        if (vk_ambient_occlusion.tex[k]) vk_tex_unregister(vk_ambient_occlusion.tex[k]);
        if (now) {
            if (VC.device) {
                if (vk_ambient_occlusion.view[k]) vkDestroyImageView(VC.device, vk_ambient_occlusion.view[k], 0);
                if (vk_ambient_occlusion.image[k]) vkDestroyImage(VC.device, vk_ambient_occlusion.image[k], 0);
            }
            vk_mem_free_now(&vk_ambient_occlusion.mem[k]);
        } else {
            if (vk_ambient_occlusion.image[k]) vk_later_image(vk_ambient_occlusion.image[k],
                                                              vk_ambient_occlusion.view[k]);
            if (vk_ambient_occlusion.mem[k].page) vk_mem_free_later(&vk_ambient_occlusion.mem[k]);
        }
        vk_ambient_occlusion.image[k] = 0;
        vk_ambient_occlusion.view[k] = 0;
        memset(&vk_ambient_occlusion.mem[k], 0, sizeof(vk_ambient_occlusion.mem[k]));
        vk_ambient_occlusion.tex[k] = 0;
        vk_ambient_occlusion.layout[k] = VK_IMAGE_LAYOUT_UNDEFINED;
    }
    vk_ambient_occlusion.armed = 0;
    vk_ambient_occlusion.w = vk_ambient_occlusion.h = vk_ambient_occlusion.div = 0;
}

/* The measure's divisor: 2 with ~Ambient Occlusion Half, else 1. */
static int ao_div(void) { return port_on(PORT_AO_HALF) ? 2 : 1; }

/* Its two pictures, registered in the table: the measure's at the screen's size divided by ao_div, the blur's at the
   screen's. */
static int ao_images(void) {
    static const char *const name[2] = {"ambient occlusion (AO, before its blur)", "ambient occlusion (AO)"};
    Target *t = &vk_targets[0];
    int k, div = ao_div();
    if (vk_ambient_occlusion.image[0] && vk_ambient_occlusion.image[1] && vk_ambient_occlusion.w == t->w &&
        vk_ambient_occlusion.h == t->h && vk_ambient_occlusion.div == div)
        return 1;
    ao_free(0);
    for (k = 0; k < 2; k++) {
        int w = k ? t->w : (t->w + div - 1) / div, h = k ? t->h : (t->h + div - 1) / div;
        if (!vk_image_make(w, h, VK_FORMAT_R8_UNORM,
                           VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT,
                           1, &vk_ambient_occlusion.image[k], &vk_ambient_occlusion.view[k],
                           &vk_ambient_occlusion.mem[k], name[k])) {
            vk_ambient_occlusion.image[k] = 0;
            vk_ambient_occlusion.view[k] = 0;
            ao_free(0);
            return 0;
        }
        vk_ambient_occlusion.tex[k] =
            vk_tex_register(vk_ambient_occlusion.image[k], vk_ambient_occlusion.view[k], w, h, 0, 1);
        if (!vk_ambient_occlusion.tex[k]) {
            ao_free(0);
            return 0;
        }
        vk_tex_note(vk_ambient_occlusion.tex[k], k ? "(the ambient occlusion)" : "(the ambient occlusion before its blur)");
    }
    vk_ambient_occlusion.w = t->w;
    vk_ambient_occlusion.h = t->h;
    vk_ambient_occlusion.div = div;
    pc_log("vulkan: the main view's ambient occlusion: %d x %d, its measure %d x %d (~Ambient Occlusion, ~Ambient "
           "Occlusion Half %d)", t->w, t->h, (t->w + div - 1) / div, (t->h + div - 1) / div, div > 1);
    return 1;
}

/* The screen's 3D view with a prepass (vkg_view_3d): its frustum and rectangle kept, the occlusion armed. */
void ao_arm(const GfxView3D *v) {
    vk_ambient_occlusion.armed = 0;
    if (!vk_prepass.armed || !port_on(PORT_AMBIENT_OCCLUSION) || !ao_images() || !vk_ao_pipeline(0) || !vk_ao_pipeline(1)) return;
    memcpy(vk_ambient_occlusion.frustum, v->frustum, sizeof(vk_ambient_occlusion.frustum));
    map_rect(v->x, v->y, v->w, v->h, vk_ambient_occlusion.rect);
    vk_ambient_occlusion.armed = 1;
}

/* The views' block sh with the occlusion's word (a copy, made once an epoch); sh itself when its bytes are not known. */
VkDeviceAddress ao_block(VkDeviceAddress sh) {
    const void *src = 0;
    int i;
    if (vk_ambient_occlusion.epoch != vk_arena_epoch) {
        vk_ambient_occlusion.n = 0;
        vk_ambient_occlusion.epoch = vk_arena_epoch;
    }
    for (i = 0; i < vk_ambient_occlusion.n; i++)
        if (vk_ambient_occlusion.src[i] == sh) return vk_ambient_occlusion.dst[i];
    if (sh == vk_sun.addr && vk_sun.epoch == vk_arena_epoch) src = vk_sun.map;
    else if (sh == vk_prepass.addr && vk_prepass.epoch == vk_arena_epoch) src = vk_prepass.map;
    else if (sh == vk_sun.off_addr && vk_sun.off_epoch == vk_arena_epoch) src = vk_sun.off_map;
    if (!src) return sh;
    {
        VkSpan cp = vk_arena(SUN_BLOCK, 16);
        if (!cp.map) return sh;
        memcpy(cp.map, src, SUN_BLOCK);
        ((uint32_t *)cp.map)[SUN_AO_AT] = tex_word(vk_ambient_occlusion.tex[1], 0, 0.0f);
        ((uint32_t *)cp.map)[SUN_AO_AT + 1] = tex_word(vk_prepass.tex, 0, 0.0f);
        memcpy((uint32_t *)cp.map + SUN_AO_AT + 2, &vk_ambient_occlusion.frustum[4], 2 * sizeof(float));
        i = vk_ambient_occlusion.n < 4 ? vk_ambient_occlusion.n++ : 3;
        vk_ambient_occlusion.src[i] = sh;
        vk_ambient_occlusion.dst[i] = cp.addr;
        return cp.addr;
    }
}

/* Its two passes recorded on cb (after the prepass, outside any pass): the measure into its picture (the screen's size
   divided by div), the blur into the screen's. */
static void ao_pass(VkCommandBuffer cb) {
    Target *t = &vk_targets[0];
    VkDescriptorSet set = vk_tex_set();
    int k, div = vk_ambient_occlusion.div > 1 ? vk_ambient_occlusion.div : 1;
    for (k = 0; k < 2; k++) {
        uint32_t w = (uint32_t)(k ? t->w : (t->w + div - 1) / div), h = (uint32_t)(k ? t->h : (t->h + div - 1) / div);
        VkPipeline pipe = vk_ao_pipeline(k);
        VkRenderingInfo ri;
        VkRenderingAttachmentInfo ca;
        VkViewport vp;
        VkRect2D sc;
        VkPush pc;
        if (!pipe) return;
        vk_barrier(cb, vk_ambient_occlusion.image[k], VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, vk_ambient_occlusion.layout[k],
                   VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        memset(&ca, 0, sizeof(ca));
        ca.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        ca.imageView = vk_ambient_occlusion.view[k];
        ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        ca.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        memset(&ri, 0, sizeof(ri));
        ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
        ri.renderArea.extent.width = w;
        ri.renderArea.extent.height = h;
        ri.layerCount = 1;
        ri.colorAttachmentCount = 1;
        ri.pColorAttachments = &ca;
        vkCmdBeginRendering(cb, &ri);
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
        vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, vk_prog_layout(), 0, 1, &set, 0, 0);
        vp.x = vp.y = 0.0f;
        vp.width = (float)w;
        vp.height = (float)h;
        vp.minDepth = 0.0f;
        vp.maxDepth = 1.0f;
        vkCmdSetViewport(cb, 0, 1, &vp);
        sc.offset.x = sc.offset.y = 0;
        sc.extent.width = w;
        sc.extent.height = h;
        vkCmdSetScissor(cb, 0, 1, &sc);
        memset(&pc, 0, sizeof(pc));
        memcpy(pc.mv, vk_ambient_occlusion.frustum, 6 * sizeof(float));
        pc.mv[6] = port_value(PORT_AO_RADIUS) > 0.05f ? port_value(PORT_AO_RADIUS) : 0.05f;
        pc.mv[7] = port_value(PORT_AO_STRENGTH) > 0.0f ? port_value(PORT_AO_STRENGTH) : 0.0f;
        memcpy(pc.mv + 8, vk_ambient_occlusion.rect, sizeof(vk_ambient_occlusion.rect));
        /* the farthest a pixel looks: an eighth of the view's height (the radius's cost bounded close to the eye) */
        pc.mv[12] = vk_ambient_occlusion.rect[3] * 0.125f;
        pc.mv[13] = (float)t->w;
        pc.mv[14] = (float)t->h;
        pc.mv[15] = (float)div;
        pc.tex[0] = tex_word(vk_prepass.tex, 0, 0.0f);
        pc.tex[1] = tex_word(vk_ambient_occlusion.tex[0], 0, 0.0f);
        vkCmdPushConstants(cb, vk_prog_layout(), VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                           sizeof(pc), &pc);
        vkCmdDraw(cb, 3, 1, 0, 0);
        vkCmdEndRendering(cb);
        vk_barrier(cb, vk_ambient_occlusion.image[k], VK_IMAGE_ASPECT_COLOR_BIT, 1, 1,
                   VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                   VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        vk_ambient_occlusion.layout[k] = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
    vk_ambient_occlusion.passes++;
}

/* At the screen's pass's end, before it: its prepass recorded on the frame's command buffer (when a draw read it), its
   image then read by the pass's fragments. */
void pre_pass(void) {
    VkCommandBuffer cb = vk_frame.draw;
    int s = vk_frame.slot, run;
    if (!vk_prepass.armed) return;
    vk_prepass.armed = 0;
    vk_prepass.frames++;
    /* (with the ambient occlusion armed, always: its programs read what it makes of the depth, the cleared one too) */
    run = ((vk_prepass.used && vk_prepass.draws) || vk_ambient_occlusion.armed) && vk_prepass.image && cb && vk_live();
    vk_prepass.runs += (unsigned)run;
    vk_prepass.sum_draws += (unsigned)vk_prepass.draws;
    vk_prepass.stops += (unsigned)vk_prepass.stopped;
    if (pre_mark[0] >= 0 && cb) vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, vk_frame.qp,
                                                     (uint32_t)s * TS_SLOT + 2u + (uint32_t)pre_mark[0]);
    if (run) {
        VkRenderingInfo ri;
        VkRenderingAttachmentInfo da;
        Target *t = &vk_targets[0];
        vk_barrier(cb, vk_prepass.image, depth_aspect(), 1, 1, vk_prepass.layout,
                   VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                   VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                   VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
        memset(&da, 0, sizeof(da));
        da.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        da.imageView = vk_prepass.att;
        da.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        da.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        da.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        da.clearValue.depthStencil.depth = 1.0f;
        memset(&ri, 0, sizeof(ri));
        ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
        ri.renderArea.extent.width = (uint32_t)t->w;
        ri.renderArea.extent.height = (uint32_t)t->h;
        ri.layerCount = 1;
        ri.pDepthAttachment = &da;
        ri.pStencilAttachment = depth_has_stencil() ? &da : 0;
        vkCmdBeginRendering(cb, &ri);
        rc_prologue(cb, &vk_prepass.start);
        rc_play(cb, vk_prepass.buf, vk_prepass.n);
        vkCmdEndRendering(cb);
        vk_barrier(cb, vk_prepass.image, depth_aspect(), 1, 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                   VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                   VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        vk_prepass.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        cmd_forget();
    }
    if (pre_mark[1] >= 0 && cb) vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, vk_frame.qp,
                                                     (uint32_t)s * TS_SLOT + 2u + (uint32_t)pre_mark[1]);
    /* the ambient occlusion */
    if (run && vk_ambient_occlusion.armed) {
        ao_pass(cb);
        cmd_forget();
    }
    vk_ambient_occlusion.armed = 0;
    if (pre_mark[2] >= 0 && cb) vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, vk_frame.qp,
                                                     (uint32_t)s * TS_SLOT + 2u + (uint32_t)pre_mark[2]);
    /* the probe of the reading, every PROBE_US on a frame of the zones' sample (its views' block: one sample a pixel) */
    if (run && vk_prepass.used && pre_mark[3] >= 0 && (!PROBE.at || vk_frame.t_open - PROBE.at >= PROBE_US)) {
        if (probe_pass(cb)) {
            PROBE.at = vk_frame.t_open;
            vk_frame.ts_probe[s] = 1;
        }
        cmd_forget();
    }
    if (pre_mark[3] >= 0 && cb) vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, vk_frame.qp,
                                                     (uint32_t)s * TS_SLOT + 2u + (uint32_t)pre_mark[3]);
    pre_mark[0] = pre_mark[1] = pre_mark[2] = pre_mark[3] = -1;
    vk_prepass.n = 0;
}

/* The depth functions under which the depth only comes nearer. */
static int pre_monotone(int func) {
    return func == GFX_LESS || func == GFX_LEQUAL || func == GFX_EQUAL;
}

/* A draw of the screen's pass with a prepass may leave the cascades unread where its fragment is covered: its depth
   tested with "<", "<=" or "==", no bias, before the prepass stopped or a barrier. */
int pre_skip_ok(void) {
    return vk_prepass.armed && vk_record.defer && !vk_prepass.stopped && !vk_prepass.barrier && vk_prepass.addr && vk_prepass.epoch == vk_arena_epoch && vk_state.st.depth_test &&
           pre_monotone(vk_state.st.depth_func) && vk_state.st.bias <= 0;
}

/* The draw being prepared (its pipeline's key and push block made): the prepass stopped or barred by it, or its depth
   drawn there too (a plain opaque draw writing the depth through the depth programs: the same position, the same
   model-view and frame block, the same buffer, the skin's palette). */
void pre_draw(const GfxProg *p, const VkPipeKey *key, const VkPush *pc) {
    int dw = vk_state.st.depth_test && vk_state.st.depth_write, i;
    VkPipeKey dk;
    vk_prepass.draw_in = 0;
    if (!vk_prepass.armed || !vk_record.defer || vk_prepass.stopped) return;
    if (dw && !pre_monotone(vk_state.st.depth_func)) {
        vk_prepass.stopped = vk_prepass.barrier = 1;
        return;
    }
    if (dw && vk_state.st.blend) {
        vk_prepass.stopped = 1;
        return;
    }
    if (!dw || vk_state.st.blend) return;
    if (p) {
        /* (a moving material, game/track_motion.h: its depth here would be its still one) */
        if (p->mod || p->key.test || p->key.f.sky || p->key.f.proj || p->key.f.shadow || p->key.f.motion) return;
    } else if (vk_state.alpha_func != 0 && vk_state.alpha_func != GFX_ALWAYS) {
        return;
    }
    memset(&dk, 0, sizeof(dk));
    dk.prog = (uint16_t)(VK_DEPTH_PROG | (p && p->key.skin ? VK_DEPTH_SKIN : 0));
    dk.depth = 3;
    dk.samples = 1;
    for (i = 0; i < key->nattr; i++) {
        int loc = key->attr[i].loc;
        if (loc == 0 || (p && p->key.skin && (loc == 1 || loc == 9 || loc == 10))) dk.attr[dk.nattr++] = key->attr[i];
    }
    vk_prepass.pipe = vk_pipeline(&dk);
    if (!vk_prepass.pipe) return;
    memset(&vk_prepass.pc, 0, sizeof(vk_prepass.pc));
    memcpy(vk_prepass.pc.mv, pc->mv, sizeof(vk_prepass.pc.mv));
    vk_prepass.pc.p0 = pc->p0;
    vk_prepass.pc.p2 = pc->p2;
    vk_prepass.draw_in = 1;
}
