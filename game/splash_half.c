/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* ~Rain Splash Definition 2 (splash.h; docs/PORTING_PC.md "The cheaper versions of the effects"): the splashes, the
   spray and their veil drawn into a picture of half the main view's width and height with one sample, then laid over
   the view; ~Rain Splash One Sample (docs/PORTING_PC.md "The splashes in a picture of one sample"): at definition 1 on
   a screen of several samples, the same picture at the view's own width and height, each of its texels one pixel of
   the view (laid over it by that texel alone). The published technique of the off-screen particles (Cantlay, "High-Speed, Off-Screen Particles", GPU Gems
   3, 2007, chapter 23) with nearest-depth upsampling (Jansen and Bavoil, "Fast rendering of opacity-mapped particles
   using DirectX 11 tessellation and mixed resolutions", NVIDIA, 2011):
   - the half picture holds the light premultiplied by its coverage and the coverage (alpha), each quad blended over
     the others as transparencies combine (one, one less the alpha); cleared to nothing;
   - a texel of it stands for the view's pixel at its centre: the splashes' quads are tested against the screen's depth
     there (its copy, one sample: gfx_screen_depth_copy), the veil reads that depth;
   - laid over the view: each pixel takes the four texels about it by their bilinear weights when their depths are all
     near its own (a tenth of its distance), else the one whose depth is nearest (the edges of a car or a wall keep the
     splashes on their own side), as light + the view x (1 - coverage).
   The PC only (the sky's kinds 12, 13 and 14; the Vita draws them at the screen's definition). */
#include "splash.h"

#include "gfx.h"
#include "glview.h"
#include "port.h"
#include "shaders.h"
#include "sky.h"

#include <stdio.h>
#include <string.h>

static struct {
    GlTarget t;
    int tried, ok, on;    /* on: the half picture bound, between splash_half_begin and splash_half_end */
    int div, said;        /* the picture's division of the view's width and height (2 or 1), the one the log said */
    int vp[4], tw, th;    /* the view's rectangle (x, y from the top, w, h) and the screen's size */
    int hr[4];            /* the view's rectangle in the half picture (x, y from the top, w, h) */
    unsigned depth;       /* the screen's depth copy of this frame */
    float map[4];         /* a half picture's pixel to the view's (Vulkan's rows, from the top): scale x, y, offset x, y */
} g_sh;

/* The kinds' texts (CG syntax, sky_program_text): the splashes' test against the screen's depth at the pixel the texel
   stands for (row 31), their light premultiplied; the half picture laid over the view (rows 0: its rectangle in the
   half picture, x, y, w, h; 1: the half picture's pixel to the view's; 2: the projection's P10, P14, the depths'
   likeness, 1 when the picture is the view's own definition), T0 the half picture, T1 the screen's depth. */
static const char k_half_test[] =
    " if (SKY_FRAG().z > SKY_TEXEL(1u, SKY_FRAG().xy * SKY_ROW(31).xy + SKY_ROW(31).zw).r) discard;\n";
static const char k_half_premul[] = " o.rgb *= o.a;\n";
static const char k_half_lay[] =
    " float2 hp = SKY_ROW(0).xy + (vE.xy * 0.5 + 0.5) * SKY_ROW(0).zw - 0.5;\n"
    " float2 lo = SKY_ROW(0).xy;\n"
    " float2 hi = SKY_ROW(0).xy + SKY_ROW(0).zw - 1.0;\n"
    " float4 o;\n"
    " if (SKY_ROW(2).w > 0.5) {\n"
    "  o = SKY_TEXEL(0u, clamp(floor(hp + 0.5), lo, hi));\n"
    " } else {\n"
    " float2 b = floor(hp);\n"
    " float2 f = hp - b;\n"
    " float zc = SKY_ROW(2).y / ((SKY_TEXEL(1u, SKY_FRAG().xy).r * 2.0 - 1.0) + SKY_ROW(2).x);\n"
    " float4 sum = float4(0.0, 0.0, 0.0, 0.0);\n"
    " float4 near = float4(0.0, 0.0, 0.0, 0.0);\n"
    " float best = 1e30;\n"
    " bool alike = true;\n"
    " for (int j = 0; j < 2; j++) {\n"
    "  for (int i = 0; i < 2; i++) {\n"
    "   float2 t = clamp(b + float2(float(i), float(j)), lo, hi);\n"
    "   float4 c = SKY_TEXEL(0u, t);\n"
    "   float z = SKY_ROW(2).y / ((SKY_TEXEL(1u, (t + 0.5) * SKY_ROW(1).xy + SKY_ROW(1).zw).r * 2.0 - 1.0) + SKY_ROW(2).x);\n"
    "   float d = abs(z - zc);\n"
    "   float w = (i == 0 ? 1.0 - f.x : f.x) * (j == 0 ? 1.0 - f.y : f.y);\n"
    "   sum += c * w;\n"
    "   if (d > SKY_ROW(2).z * abs(zc)) alike = false;\n"
    "   if (d < best) {\n"
    "    best = d;\n"
    "    near = c;\n"
    "   }\n"
    "  }\n"
    " }\n"
    " o = alike ? sum : near;\n"
    " }\n";

size_t splash_half_program_text(int kind, const char *body, char *out, size_t cap) {
    int n;
    if (!out || !cap) return 0;
    if (kind == 14) n = snprintf(out, cap, "%s", k_half_lay);
    else n = snprintf(out, cap, "%s%s%s", kind == 12 ? k_half_test : "", body ? body : "", k_half_premul);
    return n < 0 ? 0 : (size_t)n < cap ? (size_t)n : cap - 1;
}

int splash_half_division(void) {
    if (port_value(PORT_RAIN_SPLASH_DEFINITION) >= 2.0f) return 2;
    return port_on(PORT_RAIN_SPLASH_ONE_SAMPLE) && gfx_screen_samples() > 1 ? 1 : 0;
}

int splash_half_begin(void) {
    static const float none[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    int w, h, k, d = splash_half_division();
    g_sh.on = 0;
    if (!d) return 0;
    if (!g_sh.tried) {
        g_sh.tried = 1;
        g_sh.ok = shader_sky_kind_ready(12) && shader_sky_kind_ready(13) && shader_sky_kind_ready(14) ? 1 : -1;
        if (g_sh.ok <= 0) glview_log("sky: no splashes in a picture of their own on this machine: drawn in the screen");
    }
    if (g_sh.ok <= 0) return 0;
    if (g_sh.said != d) {
        g_sh.said = d;
        glview_log(d == 2 ? "sky: the splashes at half definition (~Rain Splash Definition 2)"
                          : "sky: the splashes in a picture of one sample at the view's definition (~Rain Splash One Sample)");
    }
    g_sh.div = d;
    glview_scene_rect(g_sh.vp, &g_sh.tw, &g_sh.th);
    /* the picture: the screen's half or the screen's size (each view's in its place), a depth too (the pipelines of a
       view of the world into a target, made at the load, have one: gfx_prog_prepare) */
    w = (g_sh.tw + d - 1) / d;
    h = (g_sh.th + d - 1) / d;
    if (g_sh.t.w != w || g_sh.t.h != h || !g_sh.t.tex) {
        glview_target_free(&g_sh.t);
        if (!glview_target_create(&g_sh.t, w, h, GFX_TARGET_WORLD | GFX_TARGET_DEPTH)) {
            g_sh.ok = -1;
            glview_log("sky: no memory for the splashes' half picture: drawn at the screen's definition");
            return 0;
        }
    }
    g_sh.depth = gfx_screen_depth_copy();
    if (!g_sh.depth) return 0;
    for (k = 0; k < 2; k++) {
        g_sh.hr[k] = g_sh.vp[k] / d;
        g_sh.hr[2 + k] = (g_sh.vp[2 + k] + d - 1) / d;
    }
    /* A fragment at the view's -1..1 (nx, ny): on the screen (its viewport turned over: OpenGL's y upwards) at
       x = vx + (nx + 1) / 2 vw, y = vy + (1 - ny) / 2 vh; in the half picture (a target: not turned) at
       x = hx + (nx + 1) / 2 hw, y = hy + (ny + 1) / 2 hh. */
    g_sh.map[0] = (float)g_sh.vp[2] / (float)g_sh.hr[2];
    g_sh.map[1] = -(float)g_sh.vp[3] / (float)g_sh.hr[3];
    g_sh.map[2] = (float)g_sh.vp[0] - (float)g_sh.hr[0] * g_sh.map[0];
    g_sh.map[3] = (float)(g_sh.vp[1] + g_sh.vp[3]) - (float)g_sh.hr[1] * g_sh.map[1];
    glview_target_bind(&g_sh.t, 0);
    gfx_viewport(g_sh.hr[0], g_sh.hr[1], g_sh.hr[2], g_sh.hr[3]);
    gfx_scissor(1, g_sh.hr[0], g_sh.hr[1], g_sh.hr[2], g_sh.hr[3]);
    gfx_clear(GFX_CLEAR_COLOR, none);
    gfx_depth_test(0);
    gfx_depth_write(0);
    g_sh.on = 1;
    return 1;
}

unsigned splash_half_depth(void) {
    return g_sh.on ? g_sh.depth : 0;
}

void splash_half_rows(GfxSkyParams *sp) {
    int k;
    for (k = 0; k < 4; k++) sp->v[31][k] = g_sh.map[k];
}

void splash_half_end(void) {
    GfxSkyParams sp;
    float P[16];
    int k, zone;
    if (!g_sh.on) return;
    g_sh.on = 0;
    glview_target_bind(0, 0);
    glview_scene_restore();
    zone = gfx_gpu_zone(GFX_ZONE_V_SPLASH);
    memset(&sp, 0, sizeof(sp));
    for (k = 0; k < 4; k++) {
        sp.v[0][k] = (float)g_sh.hr[k];
        sp.v[1][k] = g_sh.map[k];
    }
    glview_projection(P);
    sp.v[2][0] = P[10];
    sp.v[2][1] = P[14];
    sp.v[2][2] = 0.1f;
    sp.v[2][3] = g_sh.div == 1 ? 1.0f : 0.0f;
    gfx_depth_test(0);
    gfx_depth_write(0);
    gfx_cull(0);
    gfx_blend(1);
    gfx_blend_func(GFX_ONE, GFX_INV_SRC_ALPHA);
    if (shader_sky_kind_bind(14, &sp, g_sh.t.tex)) {
        shader_sky_map1(g_sh.depth);
        sky_screen_quad();
    }
    shader_unbind();
    gfx_depth_test(1);
    gfx_blend_func(GFX_SRC_ALPHA, GFX_INV_SRC_ALPHA);
    gfx_gpu_zone(zone);
}
