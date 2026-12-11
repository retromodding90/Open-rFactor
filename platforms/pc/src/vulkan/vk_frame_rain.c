/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/*
 * The port's rain drawn on the cars: each car's and part's block (~Rain Car Wetness), the water drawn over the active
 * car's glass (~Rain Windscreen) and over the parts whose own program does not draw it.
 */

#include "vk_frame_internal.h"

/* ---- the port's rain on the cars (game/gfx.h gfx_rain_car, ~Rain Car Wetness) ----
   The car's block copied into the frame's arena once per car drawn; each part drawn with it a block of its own
   (vk_prog_glsl.c RainD: the car's block, the exposure texture's word, the part's first vertex in it, its class), whose
   address goes in VkPush.p2 (the palette's place in the animated men's programs, free in the others). */
VkRainCar vk_rain_car;

/* A word of the part's block written: into the arena for the card and into its copy for the draws that read it (the
   arena's memory is the card's, write-combined: a read of it by the processor waits for the bus). */
static void rain_part_word(int i, uint32_t v) {
    vk_rain_car.words[i] = v;
    vk_rain_car.dmap[i] = v;
}

void vkg_rain_car(const GfxRainCar *car) {
    VkSpan sp;
    int i;
    vk_rain_car.car = 0;
    vk_rain_car.d = 0;
    vk_rain_car.wet = 0;
    if (!car) return;
    vk_rain_car.wet = car->k[0] > 0.0f || car->d[0] > 0.0f;
    for (i = 0; i < 256 && !vk_rain_car.wet; i++) vk_rain_car.wet = car->map[i] != 0;
    sp = vk_arena(sizeof(*car), 16);
    if (!sp.map) return;
    memcpy(sp.map, car, sizeof(*car));
    memcpy(sp.map + offsetof(GfxRainCar, tx), vk_rain_car.maps, sizeof(vk_rain_car.maps));
    memcpy(sp.map + offsetof(GfxRainCar, g), vk_rain_car.g, sizeof(vk_rain_car.g));
    memcpy(sp.map + offsetof(GfxRainCar, gx), vk_rain_car.gx, sizeof(vk_rain_car.gx));
    vk_rain_car.car = sp.addr;
    vk_rain_car.epoch = vk_arena_epoch;
}

void vkg_rain_part(unsigned tex, int first, int cls) {
    VkSpan sp;
    uint32_t w[12];
    vk_rain_car.d = 0;
    vk_rain_car.dmap = 0;
    if (!vk_rain_car.car || vk_rain_car.epoch != vk_arena_epoch || !tex || first < 0 || vk_tex_index(tex) < 0) return;
    sp = vk_arena(sizeof(w), 16);
    if (!sp.map) return;
    memset(w, 0, sizeof(w));
    memcpy(w, &vk_rain_car.car, 8);
    w[2] = tex_word(tex, 0, 0.0f);
    w[3] = (uint32_t)first;
    w[4] = (uint32_t)cls;
    memcpy(sp.map, w, sizeof(w));
    memcpy(vk_rain_car.words, w, sizeof(w));
    vk_rain_car.d = sp.addr;
    vk_rain_car.dmap = (uint32_t *)sp.map;
    vk_rain_car.cover_uv = -1;
}

/* The share of the part's surface its material draws (game/gfx.h gfx_rain_part_cover), for the rain drawn over it
   (vk_rain_over): the part's block takes its base map's word, the test's flag (bit 0) and its reference (vk_prog_glsl.c
   RainD ct, cf, cref); the alpha's weight (bit 1) is the draw's, set when it is armed. */
void vkg_rain_part_cover(unsigned map, int uv, float ref) {
    if (!vk_rain_car.d || !vk_rain_car.dmap || vk_rain_car.epoch != vk_arena_epoch) return;
    uint32_t ref_bits;
    rain_part_word(9, 0);
    rain_part_word(10, 0);
    vk_rain_car.cover_uv = -1;
    if (!map || vk_tex_index(map) < 0 || uv < 0 || uv > 3) return;
    memcpy(&ref_bits, &ref, 4);
    rain_part_word(9, tex_word(map, 0, 0.0f));
    rain_part_word(10, ref >= 0.0f ? 1u : 0u);
    rain_part_word(11, ref_bits);
    vk_rain_car.cover_uv = uv;
}

/* ~Rain Windscreen: the part's block (vkg_rain_part, just made) takes the glass's words (vk_prog_glsl.c RainD: the
   atlas places' texture, the part's first vertex in it, the flags, the copy's word). Recorded before the draw that
   reads it: the arena's words are read when the frame runs. */
void vkg_rain_glass_part(unsigned tex, int first, int flags, unsigned copy) {
    if (!vk_rain_car.d || !vk_rain_car.dmap || vk_rain_car.epoch != vk_arena_epoch || !tex || first < 0 || vk_tex_index(tex) < 0 || !vk_rain_car.gx[0]) return;
    rain_part_word(5, tex_word(tex, 0, 0.0f));
    rain_part_word(6, (uint32_t)first);
    rain_part_word(7, (uint32_t)flags);
    rain_part_word(8, 0);
    if ((flags & 2) && copy && vk_tex_index(copy) >= 0)
        rain_part_word(8, VK_TEX_WORD(vk_tex_index(copy), VK_SAMPLER(0, 0)));
    else
        rain_part_word(7, vk_rain_car.words[7] & ~2u);
}

/* The windscreen's passes of the frame (vk_glass.c), outside the views, in the rain's zone; its words for the blocks. */
void vkg_rain_glass(const GfxRainGlass *g) {
    VkCommandBuffer cb;
    uint32_t w[4];
    int was;
    if (!g || vk_sun.pass || !vk_live()) return;
    memset(vk_rain_car.gx, 0, sizeof(vk_rain_car.gx));
    if (!g->maps[0]) {
        vk_glass_frame(0, g, w);
        return;
    }
    rendering_end();
    cb = cmd_draw();
    if (!cb) return;
    was = vkg_gpu_zone(GFX_ZONE_RAIN);
    if (vk_glass_frame(cb, g, w)) {
        memcpy(vk_rain_car.gx, w, sizeof(vk_rain_car.gx));
        vk_rain_car.g[0] = g->s;
        vk_rain_car.g[1] = sqrtf(g->D < 1.0f ? 1.0f - g->D : 0.0f);
        vk_rain_car.g[2] = g->I;
        vk_rain_car.g[3] = 1.0f;
    }
    cmd_forget();
    vkg_gpu_zone(was);
}

/* ~Rain Car Drips: the open glass's drops read back (vk_glass.c). */
int vkg_rain_glass_escaped(float *out, int cap) {
    return vk_glass_escaped(out, cap);
}

/* The tiled maps' steps of the frame (vk_rain.c), outside the views, in their zone; their words for the cars' blocks. */
void vkg_rain_maps(const GfxRainMaps *m) {
    VkCommandBuffer cb;
    uint32_t w[3];
    int was, fi;
    if (!m || vk_sun.pass || !vk_live()) return;
    rendering_end();
    cb = cmd_draw();
    if (!cb) return;
    was = vkg_gpu_zone(GFX_ZONE_RAIN);
    if (vk_rain_maps(cb, m, w)) {
        vk_rain_car.maps[0] = w[0];
        vk_rain_car.maps[1] = w[1];
    } else {
        vk_rain_car.maps[0] = vk_rain_car.maps[1] = 0;
    }
    fi = m->fixed ? vk_tex_index(m->fixed) : -1;
    vk_rain_car.maps[2] = fi >= 0 && vk_rain_car.maps[0] ? VK_TEX_WORD(fi, VK_SAMPLER(1, 2)) : 0;
    cmd_forget();
    vkg_gpu_zone(was);
}

int vkg_rain_able(void) {
    return 1;
}

/* ~Rain Windscreen: the water drawn over each draw of the active car's glass (vk_prog.c VK_GLASS_PROG), whatever the
   material's program (not a mod's own shader: its position's place in the vertex is its own): right after the draw,
   the same vertices and indices, the part's model-view and frame block (the basic program's draw: the last game
   program's frame block of the pass), premultiplied over, the depth tested as the glass's, not written, two steps
   nearer (the glass's own depth when it writes it: another program's sums). The glass's part block (vk_rain_car.d) carries its
   places in the atlas and its flags (vkg_rain_glass_part). */
VkGlassOver vk_glass_over;

void glass_over_arm(const VkPipeKey *key, const float *mv, VkDeviceAddress fp) {
    int i;
    vk_glass_over.on = 0;
    if (!fp || !vk_rain_car.d || !vk_rain_car.dmap || vk_rain_car.epoch != vk_arena_epoch || !(vk_rain_car.words[7] & 1u) || !vk_rain_car.gx[0] || !vk_glass_prog_ready()) return;
    memset(&vk_glass_over.key, 0, sizeof(vk_glass_over.key));
    vk_glass_over.key.prog = VK_GLASS_PROG;
    vk_glass_over.key.blend = 1;
    vk_glass_over.key.src = GFX_ONE;
    vk_glass_over.key.dst = GFX_INV_SRC_ALPHA;
    vk_glass_over.key.depth = key->depth;
    vk_glass_over.key.samples = key->samples;
    vk_glass_over.key.fmt = key->fmt;
    for (i = 0; i < key->nattr; i++) {
        if (key->attr[i].loc == 0) vk_glass_over.key.attr[vk_glass_over.key.nattr++] = key->attr[i];
    }
    if (!vk_glass_over.key.nattr) return;
    memset(&vk_glass_over.pc, 0, sizeof(vk_glass_over.pc));
    memcpy(vk_glass_over.pc.mv, mv, sizeof(vk_glass_over.pc.mv));
    vk_glass_over.pc.p0 = fp;
    vk_glass_over.pc.p2 = vk_rain_car.d;
    vk_glass_over.on = 1;
}

/* The same over a mod's draw of the glass: its vertex's arrays are placed by its own shader (prog_vertices), the
   position read here from the layout's first array, at the vertex's start. */
void glass_over_mod_arm(const VkPipeKey *key, const float *mv, VkDeviceAddress fp) {
    VkPipeKey k = *key;
    k.nattr = 0;
    k.attr[k.nattr++] = (VkAttr){0, VK_FMT_F3, 0};
    glass_over_arm(&k, mv, fp);
}

/* The water's pipelines made at a load's end (vk_frame_draw.c vkg_prog_prepared_wait), not by the first glass drawn
   with its water, in the race: the water's own passes (vk_glass_prepare), then, by the threads, its programs made and
   its key as glass_over_arm builds it (the glass's position only, at its vertex's start) in each picture the glass is
   drawn into (prepare_in_pictures). Nothing when the choice is off; a key already made is not given again. */
void glass_over_prepare(void) {
    VkPipeKey k;
    if (!port_on(PORT_RAIN_WINDSCREEN)) return;
    vk_glass_prepare();
    if (!vk_pipeline_ahead_on() || !vk_glass_prog_ready()) return;
    memset(&k, 0, sizeof(k));
    k.prog = VK_GLASS_PROG;
    k.blend = 1;
    k.src = GFX_ONE;
    k.dst = GFX_INV_SRC_ALPHA;
    k.depth = 1;
    k.attr[k.nattr++] = (VkAttr){0, VK_FMT_F3, 0};
    prepare_in_pictures(&k);
}

/* The key of the rain over a part (rain_over_arm): the rain's program over the part's depth (depth: the part's key's),
   premultiplied, the part's position and its base map's uv pair at uv_off from it (0: the cover not read); the
   caller sets the picture (samples, colour). */
static void rain_over_key(VkPipeKey *k, int depth, size_t uv_off) {
    memset(k, 0, sizeof(*k));
    k->prog = VK_RAIN_OVER_PROG;
    k->blend = 1;
    k->src = GFX_ONE;
    k->dst = GFX_INV_SRC_ALPHA;
    k->depth = (uint8_t)depth;
    k->attr[k->nattr++] = (VkAttr){0, VK_FMT_F3, 0};
    k->attr[k->nattr++] = (VkAttr){3, VK_FMT_F2, (uint16_t)(uv_off > 4095 ? 0 : uv_off)};
}

/* The rain over the parts of program p (rain_over_arm) made by the threads with p's own pipelines (vkg_prog_prepare,
   layout l, its blending), not by the race's first picture: its programs made, then its keys in each picture the
   world is drawn into, one for each uv pair of l the base map may be read at and one without. The keys do not name
   the part's program: most programs give keys already made, which are not given again. */
void rain_over_prepare(const GfxProg *p, const GfxLayout *l, int blend, int dst) {
    VkPipeKey k;
    int n;
    if (vk_prog_reads_rain(&p->key) != 2 || (blend && dst == GFX_ONE) || !vk_rain_over_prog_ready()) return;
    for (n = -1; n < 4; n++) {
        size_t uv_off = 0;
        if (n >= 0) {
            if (!(l->present & (1u << (3 + n))) || l->off[3 + n] < l->off[0]) continue;
            uv_off = l->off[3 + n] - l->off[0];
        }
        rain_over_key(&k, 1, uv_off);
        prepare_in_pictures(&k);
    }
}

/* The water's draw after the glass's (type RC_DRAWI, its indices still bound); the state it changes noted in C, which
   the next draw sets back. */
void glass_over_draw(int type, const RcDraw *d) {
    int v;
    if (!vk_glass_over.on) return;
    vk_glass_over.on = 0;
    if (!bind_pipeline(&vk_glass_over.key, vk_prog_layout())) return;
    if (vk_cmd.dwrite) {
        v = 0;
        rc_cmd(RC_DWRITE, &v, sizeof(v));
        vk_cmd.dwrite = 0;
    }
    if (!vk_cmd.bias_on) {
        v = 1;
        rc_cmd(RC_BIASON, &v, sizeof(v));
        vk_cmd.bias_on = 1;
    }
    if (vk_cmd.bias != 2) {
        float b = -2.0f;
        rc_cmd(RC_BIAS, &b, sizeof(b));
        vk_cmd.bias = 2;
    }
    push_block(&vk_glass_over.pc);
    rc_cmd(type, d, sizeof(*d));
    vk_glass_over.draws++;
}

/* ~Rain Car Wetness drawn over each draw of a car's part whose program does not read it (vk_prog.c VK_RAIN_OVER_PROG,
   vk_prog_reads_rain 2: a mod's own shader, a program of the port's lit by no light): right after the draw, the same
   vertices and indices, the part's model-view, the view's frame block (a mod's program takes it too: vkg_prog_frame),
   the part's block (vk_rain_car.d: its exposure's texture, first vertex and class), premultiplied over, the depth tested as the
   part's, not written, two steps nearer (another program's sums: a mod's vertex shader makes its position from its
   own registers). Where the material draws (gfx_rain_part_cover): its base map's alpha cut by the material's test as
   its program cuts it, and, on a blended part, the water's share weighted by it as the blend weights the lit programs'
   own water. A lamp's glow or a part that adds its light (GFX_RAIN_LIGHT) takes none. Only while the weather leaves the
   cars wet or the drops fall (the car's block's k.x, its mean wetness, or its rain d.x): in the dry it costs no draw.
   Its state is noted in C as the glass's water's. */
VkRainOver vk_rain_over;

void rain_over_arm(const VkPipeKey *key, const GfxProg *p, const float *mv, VkDeviceAddress fp) {
    const GfxLayout *l = &p->layout;
    size_t uv_off = 0;
    vk_rain_over.on = 0;
    if (!fp || !vk_rain_car.d || !vk_rain_car.dmap || !vk_rain_car.car || !vk_rain_car.wet || vk_rain_car.epoch != vk_arena_epoch || !p->layout_set) return;
    if (vk_rain_car.words[4] == GFX_RAIN_LIGHT || (key->blend && key->dst == GFX_ONE)) return;
    vk_rain_over.armed++;
    if (!vk_rain_over_prog_ready()) return;
    /* the base map's uv pair at its place in the vertex (none: the cover not read) */
    if (vk_rain_car.cover_uv >= 0 && (l->present & (1u << (3 + vk_rain_car.cover_uv))) && l->off[3 + vk_rain_car.cover_uv] >= l->off[0]) uv_off = l->off[3 + vk_rain_car.cover_uv] - l->off[0];
    else rain_part_word(9, 0);
    /* the water's share weighted by the alpha on a blended part */
    rain_part_word(10, (vk_rain_car.words[10] & 1u) | (key->blend && key->dst != GFX_ZERO ? 2u : 0u));
    rain_over_key(&vk_rain_over.key, key->depth, uv_off);
    vk_rain_over.key.samples = key->samples;
    vk_rain_over.key.fmt = key->fmt;
    memset(&vk_rain_over.pc, 0, sizeof(vk_rain_over.pc));
    memcpy(vk_rain_over.pc.mv, mv, sizeof(vk_rain_over.pc.mv));
    vk_rain_over.pc.p0 = fp;
    vk_rain_over.pc.p2 = vk_rain_car.d;
    vk_rain_over.on = 1;
}

void rain_over_draw(int type, const RcDraw *d) {
    int v;
    if (!vk_rain_over.on) return;
    vk_rain_over.on = 0;
    if (!bind_pipeline(&vk_rain_over.key, vk_prog_layout())) return;
    if (vk_cmd.dwrite) {
        v = 0;
        rc_cmd(RC_DWRITE, &v, sizeof(v));
        vk_cmd.dwrite = 0;
    }
    if (!vk_cmd.bias_on) {
        v = 1;
        rc_cmd(RC_BIASON, &v, sizeof(v));
        vk_cmd.bias_on = 1;
    }
    if (vk_cmd.bias != 2) {
        float b = -2.0f;
        rc_cmd(RC_BIAS, &b, sizeof(b));
        vk_cmd.bias = 2;
    }
    push_block(&vk_rain_over.pc);
    rc_cmd(type, d, sizeof(*d));
    vk_rain_over.draws++;
}
