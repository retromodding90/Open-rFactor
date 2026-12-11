/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* ~Sky Cloud Definition 2 or 4 (sky.h; docs/PORTING_PC.md "The cheaper versions of the effects"): the dynamic sky's
   march (its program, kind 1, unchanged: the same volumetric clouds, the same atmosphere) made at half or a quarter of
   the main view's width and height, in a picture of its own drawn before the view opens on the screen (track_draw.c
   sky_picture_view), then laid on the dome by the dome's own meshes (kind 15): each pixel of the dome the bilinear mean
   of the four texels about the place it stands for. The dome is drawn where the sky shows, each sample tested at the
   far plane against the scene's depth (~Sky After The Scene), so that the scene's edges keep the screen's definition
   and samples: only the sky inside them is softer (a reduced-resolution pass upsampled where the depth says it is
   seen: the volumetric clouds' published practice, Schneider and Vos, "The real-time volumetric cloudscapes of Horizon:
   Zero Dawn", SIGGRAPH 2015, render them at a quarter of the screen's resolution). The PC only. */
#include "sky.h"

#include "gfx.h"
#include "glview.h"
#include "port.h"
#include "shaders.h"

#include <stdio.h>
#include <string.h>

static struct {
    GlTarget t;
    int tried, ok;
    int ready;            /* the picture of the view about to be drawn is made */
    float view[4];        /* that view's rectangle on the screen (x, y from the top, w, h) */
    int pr[4];            /* its rectangle in the picture (x, y from the top, w, h) */
} g_pic;

/* The kind 15's text (CG syntax, sky_program_text): rows 0, the screen's pixel to the picture's (scale x, y, offset x,
   y); 1, the view's texels in the picture (first x, y, last x, y); T0 the picture. */
static const char k_lay[] =
    " float2 l = SKY_FRAG().xy * SKY_ROW(0).xy + SKY_ROW(0).zw - 0.5;\n"
    " float2 b = floor(l);\n"
    " float2 f = l - b;\n"
    " float4 c00 = SKY_TEXEL(0u, clamp(b, SKY_ROW(1).xy, SKY_ROW(1).zw));\n"
    " float4 c10 = SKY_TEXEL(0u, clamp(b + float2(1.0, 0.0), SKY_ROW(1).xy, SKY_ROW(1).zw));\n"
    " float4 c01 = SKY_TEXEL(0u, clamp(b + float2(0.0, 1.0), SKY_ROW(1).xy, SKY_ROW(1).zw));\n"
    " float4 c11 = SKY_TEXEL(0u, clamp(b + float2(1.0, 1.0), SKY_ROW(1).xy, SKY_ROW(1).zw));\n"
    " float4 o = lerp(lerp(c00, c10, f.x), lerp(c01, c11, f.x), f.y);\n"
    " o.a = 1.0;\n";

size_t sky_picture_program_text(char *out, size_t cap) {
    int n;
    if (!out || !cap) return 0;
    n = snprintf(out, cap, "%s", k_lay);
    return n < 0 ? 0 : (size_t)n < cap ? (size_t)n : cap - 1;
}

/* The picture's division of the view's width and height: 1 (the view's own definition), 2 or 4. */
static int picture_div(void) {
    float v = port_value(PORT_SKY_CLOUD_DEFINITION);
    return v >= 4.0f ? 4 : v >= 2.0f ? 2 : 1;
}

int sky_picture_begin(float x, float y, float w, float h, int out[4]) {
    static const float none[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    int div = picture_div(), vp[4], sw, sh, pw, ph, k;
    g_pic.ready = 0;
    if (div <= 1) return 0;
    if (!g_pic.tried) {
        g_pic.tried = 1;
        g_pic.ok = shader_sky_kind_ready(1) && shader_sky_kind_ready(15) ? 1 : -1;
        glview_log(g_pic.ok > 0 ? "sky: the clouds marched at a reduced definition (~Sky Cloud Definition)"
                                : "sky: no reduced definition of the clouds on this machine: marched at the screen's");
    }
    if (g_pic.ok <= 0) return 0;
    /* the screen's size (bound now): the picture its division, each view in its place */
    glview_scene_rect(vp, &sw, &sh);
    pw = (sw + div - 1) / div;
    ph = (sh + div - 1) / div;
    if (g_pic.t.w != pw || g_pic.t.h != ph || !g_pic.t.tex) {
        glview_target_free(&g_pic.t);
        /* a depth too: the pipelines of a view of the world into a target, made at the load, have one */
        if (!glview_target_create(&g_pic.t, pw, ph, GFX_TARGET_WORLD | GFX_TARGET_DEPTH)) {
            g_pic.ok = -1;
            glview_log("sky: no memory for the clouds' picture: marched at the screen's definition");
            return 0;
        }
    }
    g_pic.view[0] = x;
    g_pic.view[1] = y;
    g_pic.view[2] = w;
    g_pic.view[3] = h;
    for (k = 0; k < 2; k++) {
        g_pic.pr[k] = (int)(k ? y : x) / div;
        g_pic.pr[2 + k] = ((int)(k ? h : w) + div - 1) / div;
        if (g_pic.pr[2 + k] < 1) g_pic.pr[2 + k] = 1;
        out[k] = g_pic.pr[k];
        out[2 + k] = g_pic.pr[2 + k];
    }
    glview_target_bind(&g_pic.t, 0);
    gfx_scissor(1, g_pic.pr[0], g_pic.pr[1], g_pic.pr[2], g_pic.pr[3]);
    gfx_clear(GFX_CLEAR_COLOR, none);
    return 1;
}

void sky_picture_end(void) {
    glview_target_bind(0, 0);
    g_pic.ready = 1;
}

int sky_picture_bind(void) {
    GfxSkyParams sp;
    float sx, sy;
    if (!g_pic.ready) return 0;
    memset(&sp, 0, sizeof(sp));
    /* a pixel at (x, y) of the view (its rows from the top on the screen as in the picture: a target's projection is
       turned over, glview_begin_scene) stands for the picture's px + (x - vx) pw / vw, likewise in y */
    sx = (float)g_pic.pr[2] / g_pic.view[2];
    sy = (float)g_pic.pr[3] / g_pic.view[3];
    sp.v[0][0] = sx;
    sp.v[0][1] = sy;
    sp.v[0][2] = (float)g_pic.pr[0] - (float)(int)g_pic.view[0] * sx;
    sp.v[0][3] = (float)g_pic.pr[1] - (float)(int)g_pic.view[1] * sy;
    sp.v[1][0] = (float)g_pic.pr[0];
    sp.v[1][1] = (float)g_pic.pr[1];
    sp.v[1][2] = (float)(g_pic.pr[0] + g_pic.pr[2] - 1);
    sp.v[1][3] = (float)(g_pic.pr[1] + g_pic.pr[3] - 1);
    return shader_sky_kind_bind(15, &sp, g_pic.t.tex);
}

void sky_picture_done(void) {
    g_pic.ready = 0;
}
