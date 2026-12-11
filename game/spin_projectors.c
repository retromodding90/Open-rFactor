/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The headlights' projectors (spec_phares): the beams' stencil and colour, the projected textures and blots. */
#include "spin.h"
#include "common.h"
#include "scalar.h"
#include "soft.h"
#include "unionfind.h"
#include "vec3.h"

#include "apps.h"
#include "cockpit.h"
#include "glview.h"
#include "gmt.h"
#include "gmtcrypt.h"
#include "fsutil.h"
#include "image.h"
#include "lights.h"
#include "physics.h"
#include "mas.h"
#include "occl.h"
#include "omni.h"
#include "plat.h"
#include "port.h"
#include "prof.h"
#include "race.h"
#include "rainfx.h"
#include "rearview.h"
#include "rfm.h"
#include "settings.h"
#include "shaders.h"
#include "shadows.h"
#include "simthread.h"
#include "texcache.h"
#include "texanim.h"
#include "track.h"
#include "upfile.h"
#include "matreg.h"
#include "modfs.h"
#include "wiperfile.h"


#include <ctype.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "spin_internal.h"

/* ~Beam Light's stencil (port choice; PORTING "Headlight beams as light (port choice)"): the beam as a light takes the
   projected picture's shape, its brightness held to 1 from 0.3 up (smoothstep 0 .. 0.3). Steepened three times after
   the GPU's filtering, the picture's own steps came out: the 5- and 6-bit end points of a DXT block (a brightness of
   0 .. 0.3 has 10 levels of red and blue, 19 of green, each a step of up to 0.15 of the stencil) and the 4 x 4 blocks,
   a staircase along the beam's edge, and the straight segments of the texels' bilinear filtering. So the stencil is
   made once at the load, from the picture as the file stores it (its first level decoded): the brightness max(r, g, b)
   low-passed by a box of the compression's block (4 texels) applied twice (a tent of 7 texels; the block's period and
   its harmonics removed, the edge widened by about a texel), then held to 1 from 0.3 up, in 8 bits, with its mips
   (read trilinear: the far beam no longer flickers at a grazing angle). The same rule for every picture, compressed or
   not. */
static unsigned beam_stencil(const char *file, const uint8_t *data, size_t size, const char *key) {
    Image img;
    float *m, *t, *u;
    uint8_t *rgba;
    int w, h, x, y, k, ok;
    double dev2 = 0.0;
    float dev_max = 0.0f;
    int band = 0;
    GlTex tex;
    char line[200];
    memset(&img, 0, sizeof(img));
    ok = size >= 4 && memcmp(data, "DDS ", 4) == 0 ? image_dds_decode(data, size, 0, &img) : image_decode_plain(file, data, size, &img);
    if (!ok || !img.rgba || img.width <= 0 || img.height <= 0) {
        image_free(&img);
        return 0;
    }
    w = img.width;
    h = img.height;
    m = malloc((size_t)w * (size_t)h * sizeof(float));
    t = malloc((size_t)w * (size_t)h * sizeof(float));
    u = malloc((size_t)w * (size_t)h * sizeof(float));
    rgba = malloc((size_t)w * (size_t)h * 4);
    if (!m || !t || !u || !rgba) {
        free(m);
        free(t);
        free(u);
        free(rgba);
        image_free(&img);
        return 0;
    }
    {
        /* the picture's brightness; and the mean colour of its lit texels (where the stencil is 1: 0.3 up), for
           ~Beam Colour From The Mod (beam_colour) */
        double sum[3] = {0.0, 0.0, 0.0};
        int lit = 0;
        for (k = 0; k < w * h; k++) {
            const uint8_t *p = img.rgba + (size_t)k * 4;
            int v = p[0] > p[1] ? p[0] : p[1];
            m[k] = (float)(v > p[2] ? v : p[2]) / 255.0f;
            if (m[k] >= 0.3f) {
                sum[0] += p[0];
                sum[1] += p[1];
                sum[2] += p[2];
                lit++;
            }
        }
        for (k = 0; k < 3; k++) g_proj.pic_mean[k] = lit ? (float)(sum[k] / (255.0 * lit)) : 0.0f;
        g_proj.pic_lit = lit;
    }
    image_free(&img);
    /* the tent (1 2 3 4 3 2 1) / 16 across, then down, the picture's edges clamped */
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            float s = 0.0f;
            int d;
            for (d = -3; d <= 3; d++) {
                int xx = x + d < 0 ? 0 : x + d >= w ? w - 1 : x + d;
                s += (float)(4 - (d < 0 ? -d : d)) * m[(size_t)y * (size_t)w + (size_t)xx];
            }
            t[(size_t)y * (size_t)w + (size_t)x] = s / 16.0f;
        }
    }
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            float s = 0.0f;
            int d;
            for (d = -3; d <= 3; d++) {
                int yy = y + d < 0 ? 0 : y + d >= h ? h - 1 : y + d;
                s += (float)(4 - (d < 0 ? -d : d)) * t[(size_t)yy * (size_t)w + (size_t)x];
            }
            u[(size_t)y * (size_t)w + (size_t)x] = s / 16.0f;
        }
    }
    for (k = 0; k < w * h; k++) {
        /* the stencil before (the picture's own brightness) and after, held to 1 from 0.3 up */
        float a = m[k] / 0.3f, b = u[k] / 0.3f;
        int v;
        a = a > 1.0f ? 1.0f : a;
        b = b > 1.0f ? 1.0f : b;
        m[k] = a * a * (3.0f - 2.0f * a);
        u[k] = b * b * (3.0f - 2.0f * b);
        v = (int)(u[k] * 255.0f + 0.5f);
        rgba[(size_t)k * 4] = rgba[(size_t)k * 4 + 1] = rgba[(size_t)k * 4 + 2] = (uint8_t)v;
        rgba[(size_t)k * 4 + 3] = 255;
    }
    /* Port tool: what the copy takes away along the beam's edge (where it rises, 0.02 to 0.98): the stencil the picture
       gave minus the copy, its root mean square and its largest (the staircase's steps). */
    for (k = 0; k < w * h; k++) {
        float d;
        if (!(u[k] > 0.02f && u[k] < 0.98f)) continue;
        d = fabsf(m[k] - u[k]);
        dev2 += (double)d * (double)d;
        if (d > dev_max) dev_max = d;
        band++;
    }
    free(m);
    free(t);
    free(u);
    tex = glview_upload_rgba_mips(rgba, w, h, 0, 1);
    free(rgba);
    snprintf(line, sizeof(line), "lamps: ~Beam Light's stencil of %s (%d x %d, %s): along its edge (%d texels) the picture's own differs from the copy by %.3f rms, %.3f at most",
             file, w, h, size >= 4 && memcmp(data, "DDS ", 4) == 0 ? "DDS" : "picture", band, band ? sqrt(dev2 / band) : 0.0, (double)dev_max);
    glview_log(line);
    return keep_tex(key, tex.tex);
}

/* How far a colour (read as sRGB) is from a grey, in the CIE 1976 u'v' chromaticity diagram: a white light's tolerance
   is about 0.006 (ANSI C78.377's Duv, about a 7-step MacAdam ellipse). */
static float tint_uv(const float c[3]) {
    float lin[3], X, Y, Z, d, u, v;
    int k;
    for (k = 0; k < 3; k++) lin[k] = c[k] <= 0.04045f ? c[k] / 12.92f : powf((c[k] + 0.055f) / 1.055f, 2.4f);
    X = 0.4124f * lin[0] + 0.3576f * lin[1] + 0.1805f * lin[2];
    Y = 0.2126f * lin[0] + 0.7152f * lin[1] + 0.0722f * lin[2];
    Z = 0.0193f * lin[0] + 0.1192f * lin[1] + 0.9505f * lin[2];
    d = X + 15.0f * Y + 3.0f * Z;
    if (!(d > 0.0f)) return 0.0f;
    u = 4.0f * X / d - 0.19784f;
    v = 9.0f * Y / d - 0.46832f;
    return sqrtf(u * u + v * v);
}

/* The mean colour of a glow's "on" file (beam_colour): its lit texels' (0.3 up), weighted by their alpha, x its
   material's emissive colour; the weight summed in *w. */
static void glow_mean(const LampGlow *g, double sum[3], double *w) {
    char base[64], stem[80], files[2][224], ext[16] = "";
    char *dot;
    int n, t;
    str_copy(base, sizeof(base), g->tex);
    dot = strrchr(base, '.');
    if (dot) {
        str_copy(ext, sizeof(ext), dot);
        *dot = 0;
    }
    snprintf(stem, sizeof(stem), "%s%02d", base, g->file);
    n = texture_files(stem, ext, files);
    for (t = 0; t < n; t++) {
        uint8_t *data = 0;
        size_t size = 0;
        Image img;
        int ok, k;
        if (!pull_named(files[t], &data, &size)) continue;
        memset(&img, 0, sizeof(img));
        ok = size >= 4 && memcmp(data, "DDS ", 4) == 0 ? image_dds_decode(data, size, 0, &img) : image_decode_plain(files[t], data, size, &img);
        free(data);
        if (!ok || !img.rgba) {
            image_free(&img);
            continue;
        }
        for (k = 0; k < img.width * img.height; k++) {
            const uint8_t *p = img.rgba + (size_t)k * 4;
            int v = p[0] > p[1] ? p[0] : p[1];
            if ((v > p[2] ? v : p[2]) >= 77) {
                double a = p[3] / 255.0;
                int c;
                for (c = 0; c < 3; c++) sum[c] += a * p[c] / 255.0 * (g->emis[c] > 0.0f ? g->emis[c] : 1.0f);
                *w += a;
            }
        }
        image_free(&img);
        return;
    }
}

/* ~Beam Colour From The Mod (port choice; PORTING "Headlight beams as light (port choice)"): the colour of the car's
   beam light, read once at the load. The game's beam is its projector picture's colour laid on what it reaches (spec_phares
   6.5): the mod paints its lamps' colour there against the stock white HEADLIGHT1.DDS (HEADLIGHT3.DDS pale yellow,
   HEADLIGHT2.DDS a xenon's blue). The mean colour of the picture's lit texels (where its brightness is 0.3 or more, the
   stencil's lit area; beam_stencil) is a white when it lies within 0.006 of the grey in u'v' (tint_uv: HEADLIGHT1.DDS
   0.003): the lamps keep the warm white. Otherwise its tint (the mean over its own luminance: a grey 1, 1, 1) colours the
   warm white, as the picture's tint stands against the stock white picture in the game, and the result is brought back
   to the warm white's luminance (the lamps' intensity kept). The head lamps' glows (the materials switched with them,
   their "on" image x their emissive colour) are measured too, for the log only: their textures are the lamp's face as
   seen (a lens, a flare's halo), not the light on the road. */
static void beam_colour(void) {
    static const float k_warm[3] = {1.0f, 0.93f, 0.80f};
    double gs[3] = {0.0, 0.0, 0.0}, gw = 0.0;
    float glow[3] = {0.0f, 0.0f, 0.0f}, dp = 0.0f, dg = 0.0f, lw, lp;
    char line[320];
    int i, tinted;
    for (i = 0; i < 3; i++) g_proj.colour[i] = k_warm[i];
    for (i = 0; i < g_glow_n; i++) glow_mean(&g_glow[i], gs, &gw);
    if (gw > 0.0) {
        for (i = 0; i < 3; i++) glow[i] = (float)(gs[i] / gw);
        dg = tint_uv(glow);
    }
    if (g_proj.pic_lit > 0) dp = tint_uv(g_proj.pic_mean);
    lw = 0.2126f * k_warm[0] + 0.7152f * k_warm[1] + 0.0722f * k_warm[2];
    lp = 0.2126f * g_proj.pic_mean[0] + 0.7152f * g_proj.pic_mean[1] + 0.0722f * g_proj.pic_mean[2];
    tinted = port_on(PORT_BEAM_COLOUR) && g_proj.pic_lit > 0 && dp > 0.006f && lp > 0.0f;
    if (tinted) {
        float c[3], lc;
        for (i = 0; i < 3; i++) c[i] = k_warm[i] * g_proj.pic_mean[i] / lp;
        lc = 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2];
        for (i = 0; i < 3; i++) g_proj.colour[i] = lc > 0.0f ? c[i] * lw / lc : k_warm[i];
    }
    snprintf(line, sizeof(line),
             "lamps: colour %.3f %.3f %.3f (%s): the picture's lit texels %.3f %.3f %.3f (%d texels, %.4f from the grey in u'v'), the "
             "glows' %.3f %.3f %.3f (%d files, %.4f)",
             (double)g_proj.colour[0], (double)g_proj.colour[1], (double)g_proj.colour[2], tinted ? "the warm white tinted as the picture" : "the warm white",
             (double)g_proj.pic_mean[0], (double)g_proj.pic_mean[1], (double)g_proj.pic_mean[2], g_proj.pic_lit, (double)dp,
             (double)glow[0], (double)glow[1], (double)glow[2], g_glow_n, (double)dg);
    glview_log(line);
}

/* The projector's picture as the game makes it (spec_phares 14, read to its end): a stage of one level, keyed (flag
   0x80: its magenta and opaque black texels made transparent black, a picture only), its key word 0, type 1. One level:
   the detail's reduction never runs on it (its loop needs two levels or more), whatever Texture Detail or the car's
   detail. With Compressed Textures, a picture that is not DXT already (a 32-bit TGA) is made DXT5 (a 24-bit one DXT1)
   at its whole size, one level; without, the file's format. A DDS keeps its format, its first level (the pass samples
   without mips, 6.5). Clamped (repeat 0): its black edges end the beam (spec_phares 6.5). */
#define PROJ_STAGE_FLAGS 0x80u
static GlTex projector_texture(const char *file, const uint8_t *data, size_t size) {
    uint32_t key = image_stage_key(PROJ_STAGE_FLAGS, 1, 0);
    size_t n = 0;
    uint8_t *dds = glview_auto_dxt(file, data, size, PROJ_STAGE_FLAGS, 1, key, 0, 0, 0, 0, &n);
    GlTex tex;
    if (dds) {
        tex = glview_upload_encoded(file, dds, n, 0);
        free(dds);
        return tex;
    }
    return gfx_tex_file(file, data, size, 0, 0, 0, 1, glview_file_key(file, data, size, PROJ_STAGE_FLAGS, key, 0));
}

/* The scene's projector pictures by name (spec_materiaux_textures 2: one registry of textures by base name, the first
   creation serving every later stage that names it): the picture's size (the projection's half-texel, spec_phares 6.2)
   and, for ~Beam Light, what its stencil's copy read of it (beam_stencil: the lit texels' mean and count), kept beside
   the registry's entries "m:<name>#p" (the game's texture) and "m:<name>#ps" (the stencil) while a model holds them. */
typedef struct ProjPic {
    char name[80];
    int w, h;
    float mean[3];
    int lit;
} ProjPic;
static ProjPic g_projpic[128];
static int g_projpic_n;

static ProjPic *projpic_of(const char *name, int make) {
    int i;
    for (i = 0; i < g_projpic_n; i++) {
        if (strcasecmp(g_projpic[i].name, name) == 0) return &g_projpic[i];
    }
    if (!make) return 0;
    i = g_projpic_n < (int)(sizeof(g_projpic) / sizeof(g_projpic[0])) ? g_projpic_n++ : (int)(sizeof(g_projpic) / sizeof(g_projpic[0])) - 1;
    memset(&g_projpic[i], 0, sizeof(g_projpic[i]));
    str_copy(g_projpic[i].name, sizeof(g_projpic[i].name), name);
    return &g_projpic[i];
}

void upload_projector(void) {
    char base[64], ext[16] = "", files[2][224], key[96], skey[96], id[80];
    char *dot;
    int t, n, light = port_value(PORT_BEAM_LIGHT) > 0.0f;
    ProjPic *pic;
    if (!g_proj.valid || !g_proj.texmap[0]) {
        return;
    }
    str_copy(base, sizeof(base), g_proj.texmap);
    dot = strrchr(base, '.');
    if (dot) {
        str_copy(ext, sizeof(ext), dot);
        *dot = 0;
    }
    /* A name already made by a model of the scene: its texture, never read again (spec_materiaux_textures 2.1). With
       ~Projector Per Car the picture's name is the file this car's window finds (the first candidate it holds: its
       archive and member, or its loose path), so a car whose picture differs keeps its own, and its colour. */
    n = texture_files(base, ext[0] ? ext : ".BMP", files);
    str_copy(id, sizeof(id), base);
    if (port_on(PORT_PROJECTOR_PER_CAR)) {
        for (t = 0; t < n; t++) {
            MasWhere where;
            if (mas_search_where(&g_search, files[t], &where)) {
                uint32_t hsh = 2166136261u;
                const char *s;
                for (s = where.path; *s; s++) hsh = (hsh ^ (uint8_t)tolower((unsigned char)*s)) * 16777619u;
                hsh = (hsh ^ (uint8_t)'|') * 16777619u;
                for (s = where.member; *s; s++) hsh = (hsh ^ (uint8_t)tolower((unsigned char)*s)) * 16777619u;
                snprintf(id, sizeof(id), "%.50s@%08x", base, (unsigned)hsh); /* the registry's keys hold 71 */
                break;
            }
        }
    }
    snprintf(key, sizeof(key), "m:%s#p", id);
    snprintf(skey, sizeof(skey), "m:%s#ps", id);
    str_tolower(key);
    str_tolower(skey);
    pic = projpic_of(id, 0);
    if (pic && (g_proj.tex = cached_tex(key)) != 0) {
        g_proj.tex_w = pic->w;
        g_proj.tex_h = pic->h;
        if (light && (g_proj.stencil = cached_tex(skey)) != 0) {
            memcpy(g_proj.pic_mean, pic->mean, sizeof(g_proj.pic_mean));
            g_proj.pic_lit = pic->lit;
        }
    }
    /* Else the file, looked for as any stage's texture (spec_modeles_voiture 5.1): <name>.DDS first, then the name with
       its own extension (.BMP when it has none), nothing else. The ten GENs that name headlight1.tga with a
       HEADLIGHT1.TGA in their own MAS all find HEADLIGHT1.DDS first (their STEX.MAS). The candidates: files[],
       above. */
    for (t = 0; t < n && (!g_proj.tex || (light && !g_proj.stencil)); t++) {
        uint8_t *data = 0;
        size_t size = 0;
        if (pull_named(files[t], &data, &size)) {
            int had = g_proj.tex != 0;
            if (!had) {
                GlTex tex;
                /* The picture's size as stored (the projection's half-texel offset, spec_phares 6.2): DDS, TGA or BMP. */
                if (size >= 20 && memcmp(data, "DDS ", 4) == 0) {
                    g_proj.tex_h = (int)(data[12] | data[13] << 8 | data[14] << 16 | (uint32_t)data[15] << 24);
                    g_proj.tex_w = (int)(data[16] | data[17] << 8 | data[18] << 16 | (uint32_t)data[19] << 24);
                } else if (size >= 26 && data[0] == 'B' && data[1] == 'M') {
                    g_proj.tex_w = (int)(data[18] | data[19] << 8);
                    g_proj.tex_h = (int)(data[22] | data[23] << 8);
                } else if (size >= 18) {
                    g_proj.tex_w = (int)(data[12] | data[13] << 8);
                    g_proj.tex_h = (int)(data[14] | data[15] << 8);
                }
                tex = projector_texture(files[t], data, size);
                g_proj.tex = keep_tex(key, tex.tex);
                {
                    char line[200];
                    int dxt = image_auto_dxt_format(files[t], data, size);
                    snprintf(line, sizeof(line), "lamps: the projector's picture %s (%d x %d), as the game makes it: one level, keyed, %s", files[t],
                             g_proj.tex_w, g_proj.tex_h,
                             dxt == DDS_NONE ? "in its file's DXT format"
                             : settings_value("Compressed Textures", 1.0f) < 0.5f ? "its file's texels (Compressed Textures 0)"
                             : dxt == DDS_DXT5 ? "made DXT5 (Compressed Textures)"
                                               : "made DXT1 (Compressed Textures)");
                    glview_log(line);
                }
            }
            /* ~Beam Light's stencil, from the same bytes (beam_stencil). */
            if (light && !g_proj.stencil) {
                g_proj.stencil = beam_stencil(files[t], data, size, skey);
            }
            free(data);
            if (g_proj.tex && (pic = projpic_of(id, 1)) != 0 && !had) {
                pic->w = g_proj.tex_w;
                pic->h = g_proj.tex_h;
            }
            if (g_proj.stencil && pic) {
                memcpy(pic->mean, g_proj.pic_mean, sizeof(pic->mean));
                pic->lit = g_proj.pic_lit;
            }
        }
    }
    if (light) beam_colour();
}

/* The fixed blot of the model's shadow (spec_ombres 6.5): its file, clamped (its clear edges end it). */
void upload_blot(void) {
    static const char *const exts[] = {"", ".dds", ".tga", ".bmp"};
    SpinModelShadow *s = &g_m->shadow;
    char base[64];
    char *dot;
    int t;
    if (!s->valid || !s->blot[0] || s->spec.blot) return;
    str_copy(base, sizeof(base), s->blot);
    dot = strrchr(base, '.');
    if (dot) *dot = 0;
    for (t = 0; t < 4 && !s->spec.blot; t++) {
        char file[72];
        uint8_t *data = 0;
        size_t size = 0;
        snprintf(file, sizeof(file), "%s%s", t ? base : s->blot, exts[t]);
        if (pull_named(file, &data, &size)) {
            s->spec.blot = upload_bytes("p:blot", file, data, size, 0);
            free(data);
        }
    }
}
