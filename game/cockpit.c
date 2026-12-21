/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The cockpit's displays (cockpit.h; spec_aiguilles, spec_lcd_tableau): the faces (the textures the gauges and the
   readouts show), the sets of instruments (one per cockpit model), their binding to the materials, the drawing of the
   displays' lists and the mirror's target. The rest is in cockpit_displays.c (what the displays draw) and
   cockpit_raster.c (the needles composed on the processor); cockpit_internal.h is what they share. */
#include "cockpit.h"
#include "rearview.h"
#include "display.h"
#include "hudwidgets.h"
#include "plat.h"
#include "port.h"
#include "prof.h"
#include "scalar.h"

#include "image.h"
#include "lang.h"
#include "loadlock.h"
#include "settings.h"


#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#endif

#include "cockpit_internal.h"

/* The face of a gauge (spec_aiguilles 2.2): the loaded texture named Background (the default below when the cockpitinfo
   gives none), else the first fallback's, else the second's; the fallbacks are tried after the given Background too. A
   name with a dot is compared whole, extension included; one without is compared with the loaded names without their
   extension. */
const char *const k_prefix[G_COUNT] = {"Speedometer", "Tachometer", "WaterTemp", "OilTemp", "OilPressure", "FuelPressure", "FuelLevel"};
static const char *const k_default_bg[G_COUNT] = {"SPEEDO_COCKPIT.TGA",   "TAC_01.TGA",         "WATERTEMP_COCKPIT.TGA", "OILTEMP_COCKPIT.TGA",
                                                  "OILPRESS_COCKPIT.TGA", "FUEL_PRESS_COCKPIT.TGA", "FUEL_LEVEL_COCKPIT.TGA"};
static const char *const k_fallback_bg[G_COUNT][2] = {
    {0, 0}, {"TACH_01.TGA", "TACH_COCKPIT.TGA"}, {0, 0}, {0, 0}, {0, 0}, {"FUEL_COCKPIT.TGA", 0}, {0, 0},
};
static const float k_default_range[G_COUNT][4] = {
    {0, 400, 302, 85}, {0, 10000, 302, 85}, {120, 280, 210, 330}, {120, 280, 210, 330}, {-3, 100, 210, 330}, {0, 12, 210, 330}, {0, 1, 210, 330},
};
static const char *const k_status_led[LED_COUNT - LED_RPM] = {"LEDLF", "LEDPSY", "LEDPSR", "LEDSL", "LEDFR", "LEDFY", "LEDFB"};
static const char *const k_legacy_led[4] = {"LED182", "LED175", "LED170", "LED165"}; /* RPM slots 31..28 */
static const char *const k_digital[D_COUNT] = {"Gears", "Speed", "Place", "Laps", "LCD", "Fuel",
                                               "Gears2", "Speed2", "LapTime2"};
static const char *const k_digital_font[D_COUNT] = {"FONTREAD", "FONTREAD", "FONTREAD", "FONTREAD", "FTIM24HUD",
                                                    "FONTREAD", "FONTREAD", "FONTREAD", "FONTREAD"};
static const char *const k_digital_bg[D_COUNT] = {"READOUT.BMP", "READOUT.BMP", "READOUT.BMP", "READOUT.BMP",
                                                  "LCD00.BMP", "", "", "", ""};
static CockpitSet g_set0;
static CockpitSet *g_sets[COCKPIT_SETS] = {&g_set0};
/* The current set, one for each thread: the models' load thread reads an opponent's instruments into its set while
   the frames draw the player's (spin_async.c). */
PLAT_THREAD_LOCAL CockpitSet *g_cockpit_set = &g_set0;
/* What the load thread falls back on where the main thread takes the player's set: a spare set of its own, so that an
   opponent's load never writes into the player's instruments. */
static CockpitSet g_load_spare;

static CockpitSet *home_set(void) {
    return load_thread() ? &g_load_spare : &g_set0;
}

static int g_inside;
int g_lcd_trace_on; /* tests: keep the LCD's texts with their pixels */
char g_lcd_trace[1600];

static float g_eye[3] = {0, 0.8f, 0};
static float g_mirror_pos[3];
static int g_mirror_given;
/* The scene's texture MIRROR (spec_retros_cockpit 1.8): the game's one registry of textures by base name makes it at the
   first drawn stage, in the load's order, that names a texture MIRROR.*. made: a stage made it (its file loaded); bmp:
   registered as MIRROR.BMP, the name the rear view looks for; target: made a render target; view: the SCN has its
   REARVIEW view. The rear view exists with all four; with bmp alone its map shows the game's grey. */
static struct {
    int made, bmp, target, view;
} g_mtex;
static int g_mirror_w = 1024, g_mirror_h = 64; /* the texture MIRROR's size: the rear view's target */
static GlTarget g_mirror;
static int g_mirror_fill; /* g7: the game's fill is due (cockpit_mirror_fill) */
static int g_mirror_drawing; /* the rear view is being drawn into its map (cockpit_mirror_drawing) */
static GlTex g_mirror_grey;  /* PORT_MIRROR_IN_MIRROR: the game's grey, what a mirror shows inside the rear view */

/* ---- faces ---- */

static void rect_add(int r[4], const int a[4]) {
    if (a[2] <= a[0] || a[3] <= a[1]) return;
    if (r[2] <= r[0] || r[3] <= r[1]) {
        memcpy(r, a, 4 * sizeof(int));
        return;
    }
    if (a[0] < r[0]) r[0] = a[0];
    if (a[1] < r[1]) r[1] = a[1];
    if (a[2] > r[2]) r[2] = a[2];
    if (a[3] > r[3]) r[3] = a[3];
}

void rect_clip(int r[4], int w, int h) {
    if (r[0] < 0) r[0] = 0;
    if (r[1] < 0) r[1] = 0;
    if (r[2] > w) r[2] = w;
    if (r[3] > h) r[3] = h;
}

static int rect_touch(const int a[4], const int b[4]) {
    return a[0] <= b[2] && b[0] <= a[2] && a[1] <= b[3] && b[1] <= a[3];
}

/* a into the list: merged with every rectangle it touches (the merged one is tested again), the whole list folded into
   one when it is full. */
static void rects_add(RectList *l, const int a[4]) {
    int c[4], i;
    if (a[2] <= a[0] || a[3] <= a[1]) return;
    memcpy(c, a, sizeof(c));
    for (i = 0; i < l->n;) {
        if (rect_touch(c, l->r[i])) {
            rect_add(c, l->r[i]);
            memcpy(l->r[i], l->r[--l->n], sizeof(c));
            i = 0;
        } else {
            i++;
        }
    }
    if (l->n == FACE_RECTS) {
        for (i = 1; i < l->n; i++) rect_add(l->r[0], l->r[i]);
        rect_add(l->r[0], c);
        l->n = 1;
        return;
    }
    memcpy(l->r[l->n++], c, sizeof(c));
}

/* A face's render target, made on any thread (the models' load thread's: its images made there, cleared by the main
   thread before the model is drawn; gfx.h gfx_load_*). */
static int face_target_make(GlTarget *t, int w, int h, int mode) {
    if (!glview_target_create(t, w, h, mode)) return 0;
    /* The cockpit's material then samples the target as any of its maps (spec_aiguilles 1.2): wrapped, as every
       material shader of the game (spec_shaders 1.3, the shader's SamplerState; spec_modeles_voiture 4.6), like the CPU
       path's faces (glview_upload_face) and the rear view's target. A target is made clamped (gfx_target_create); the
       Hammer's dials and readouts run outside 0..1 (v from -1 to 0), so clamped they showed the edge of their picture:
       a black face, no needle. */
    gfx_tex_repeat(t->tex, 1);
    return 1;
}

static void face_free(Face *f) {
    int k;
    if (f->target.fbo) glview_target_free(&f->target);
    if (f->bg.tex) glview_free_tex(f->bg.tex);
    for (k = 0; k < FACE_RING; k++) {
        if (f->ring[k].tex) glview_free_tex(f->ring[k].tex);
    }
    free(f->px);
    memset(f, 0, sizeof(*f));
}

/* The face starts as the file's picture (bg, w x h); 0 when no texture could be made. */
static int face_init(Face *f, const uint8_t *bg, int w, int h) {
    int k;
    memset(f, 0, sizeof(*f));
    f->w = w;
    f->h = h;
    if (glview_target_mode() > 0) {
        f->bg = glview_upload_rgba(bg, w, h, 0);
        if (f->bg.tex && face_target_make(&f->target, w, h, glview_target_mode() == 2)) {
            f->gpu = 1;
            f->tex = f->target.tex;
            return 1;
        }
        face_free(f);
        f->w = w;
        f->h = h;
    }
    f->px = xmalloc((size_t)w * (size_t)h * 4);
    memcpy(f->px, bg, (size_t)w * (size_t)h * 4);
    f->mipped = glview_single_level_mode() == 2;
    if (!f->mipped) {
        /* One level, written in place: each ring texture must hold the whole face (a texture the full GPU heaps
           took one level smaller could not take the rectangles); otherwise the face takes the path with mips. */
        for (k = 0; k < FACE_RING; k++) {
            f->ring[k] = glview_upload_face(f->px, w, h);
            if (!f->ring[k].tex || f->ring[k].w != w || f->ring[k].h != h) break;
        }
        if (k == FACE_RING) {
            f->tex = f->ring[0].tex;
            return 1;
        }
        for (k = 0; k < FACE_RING; k++) {
            if (f->ring[k].tex) glview_free_tex(f->ring[k].tex);
            memset(&f->ring[k], 0, sizeof(f->ring[k]));
        }
        f->mipped = 1;
    }
    f->ring[0] = glview_upload_rgba(f->px, w, h, 1);
    f->tex = f->ring[0].tex;
    if (!f->tex) face_free(f);
    return f->tex != 0;
}

/* CPU path: the next free ring texture receives every rectangle it lacks (face_changed) and is shown. */
static void face_flush(Face *f) {
    unsigned now;
    int s, k;
    if (!f->dirty) return;
    if (f->mipped) {
        /* A fresh texture with its mip chain: the former path, kept for comparisons (about 15 ms a face on the
           console). */
        uint64_t t0 = glview_now();
        GlTex neu = glview_upload_rgba(f->px, f->w, f->h, 1);
        glview_count(GLC_FACE_BYTES, f->w * f->h * 4);
        glview_time(GLT_FACE_WRITE, glview_now() - t0);
        if (neu.tex) {
            if (f->ring[0].tex) glview_free_tex(f->ring[0].tex);
            f->ring[0] = neu;
            f->tex = neu.tex;
        }
        f->dirty = 0;
        return;
    }
    /* shown[s] is the frame that replaced it, so its last use was the frame before. With three display buffers,
       while frame M is built the GPU has finished frame M - 3: a texture last drawn in frame M - 3 or earlier is
       free, that is now - shown >= 2 (vitaGL's own per-frame vertex pool counts on the same three frames). A face
       that changes at every frame (the LCD's chrono) thus takes the next texture at every frame. */
    now = glview_frame_number();
    s = (f->cur + 1) % FACE_RING;
    if (now - f->shown[s] < 2u) return; /* the GPU may still read it: next frame */
    for (k = 0; k < f->pend[s].n; k++) {
        const int *r = f->pend[s].r[k];
        glview_write_rect(f->ring[s].tex, f->w, f->h, f->px, r[0], r[1], r[2], r[3]);
    }
    f->pend[s].n = 0;
    f->shown[f->cur] = now;
    f->cur = s;
    f->tex = f->ring[s].tex;
    /* The other two keep their rectangles until their turn. */
    f->dirty = 0;
}

/* CPU path: f->px changed inside r; face_flush then sends it. */
void face_changed(Face *f, const int r[4]) {
    int k;
    for (k = 0; k < FACE_RING; k++) rects_add(&f->pend[k], r);
    f->dirty = 1;
}

/* The background back over r (CPU path). */
static void face_restore(Face *f, const uint8_t *bg, const int r[4]) {
    int y;
    for (y = r[1]; y < r[3]; y++) {
        size_t at = ((size_t)y * (size_t)f->w + (size_t)r[0]) * 4;
        memcpy(f->px + at, bg + at, (size_t)(r[2] - r[0]) * 4);
    }
}

static void strip_ext(const char *in, char *out, size_t cap) {
    char *dot;
    snprintf(out, cap, "%s", in);
    dot = strrchr(out, '.');
    if (dot) *dot = 0;
}

/* The given name against a loaded texture's (in capitals): whole when the given name has a dot, else against the loaded
   name without its extension. */
static int same_name(const char *given, const char *loaded) {
    char y[64];
    if (!given[0]) return 0;
    if (strchr(given, '.')) return strcasecmp(given, loaded) == 0;
    strip_ext(loaded, y, sizeof(y));
    return strcasecmp(given, y) == 0;
}

/* A gauge's face and pictures let go, its cockpitinfo keys kept. */
static void gauge_release(Gauge *g) {
    free(g->bg_px);
    free(g->nd_px);
    free(g->pk_px);
    free(g->span_mem);
    free(g->row_mem);
    face_free(&g->face);
    if (g->nd.tex) glview_free_tex(g->nd.tex);
    if (g->pk.tex) glview_free_tex(g->pk.tex);
    g->bg_px = g->nd_px = g->pk_px = 0;
    g->span_mem = 0;
    g->row_mem = 0;
    memset(&g->nd, 0, sizeof(g->nd));
    memset(&g->pk, 0, sizeof(g->pk));
    memset(&g->face, 0, sizeof(g->face));
    memset(&g->nd_shape, 0, sizeof(g->nd_shape));
    memset(&g->pk_shape, 0, sizeof(g->pk_shape));
    g->bound = g->posted = 0;
    g->tex_name[0] = 0;
}

void cockpit_reset(void) {
    int i;
    for (i = 0; i < G_COUNT; i++) {
        Gauge *g = &g_gauge[i];
        gauge_release(g);
        memset(g, 0, sizeof(*g));
        memcpy(g->range, k_default_range[i], sizeof(g->range));
        g->needle[0] = g->needle[1] = i < 2 ? 1.0f : 0.5f;
        g->center[0] = g->center[1] = 0.5f;
        g->clockwise = 1;
        g->fit = 1.0f;
        snprintf(g->needle_map, sizeof(g->needle_map), "NEEDLE_01.TGA");
    }
    g_relative_tach = 0;
    g_rev_limit = 0;
    for (i = 0; i < D_COUNT; i++) {
        Digital *d = &g_digital[i];
        free(d->bg_px);
        free(d->font.px);
        free(d->items);
        free(d->drawn);
        free(d->ink);
        free(d->ink_drawn);
        face_free(&d->face);
        if (d->font_tex.tex) glview_free_tex(d->font_tex.tex);
        memset(d, 0, sizeof(*d));
        snprintf(d->font_name, sizeof(d->font_name), "%s", k_digital_font[i]);
        snprintf(d->background, sizeof(d->background), "%s", k_digital_bg[i]);
        d->scale[0] = d->scale[1] = 1.0f;
        d->color[0] = d->color[1] = d->color[2] = d->color[3] = 1.0f;
    }
    g_rpm_led[0] = 0;
    memset(g_led_on, 0, sizeof(g_led_on));
    memset(&g_full, 0, sizeof(g_full));
    memset(g_seen, 0, sizeof(g_seen));
    g_tex_seen_n = 0;
    g_lcd_top = 0;
    g_refused[0] = 0;
    memset(&g_val, 0, sizeof(g_val));
    g_cockpit_set->used = 1;
    if (g_cockpit_set != &g_set0) return;
    /* The eye point and the mirror's position: the player's car's (the rear view's texture is the scene's:
       cockpit_mirror_scene). */
    g_eye[0] = 0;
    g_eye[1] = 0.8f;
    g_eye[2] = 0;
    g_mirror_given = 0;
}

/* ---- sets of instruments (one per cockpit model; set 0 the player's) ---- */

int cockpit_set_new(void) {
    int i, got = 0;
    /* (the sets are taken by the main thread and the models' load thread: spin_async.c) */
    load_lock(LOCK_COCKPIT_SETS);
    for (i = 1; i < COCKPIT_SETS && !got; i++) {
        if (g_sets[i] && g_sets[i]->used) continue;
        if (!g_sets[i] && !(g_sets[i] = calloc(1, sizeof(CockpitSet)))) break;
        g_sets[i]->used = 1;
        got = i;
    }
    load_unlock(LOCK_COCKPIT_SETS);
    /* (made empty outside the lock: a set given back was emptied then, cockpit_set_free) */
    if (got) {
        g_cockpit_set = g_sets[got];
        cockpit_reset();
    }
    return got;
}

void cockpit_set_use(int set) {
    g_cockpit_set = set > 0 && set < COCKPIT_SETS && g_sets[set] && g_sets[set]->used ? g_sets[set] : home_set();
}

int cockpit_set_current(void) {
    int i;
    for (i = 1; i < COCKPIT_SETS; i++) {
        if (g_sets[i] == g_cockpit_set) return i;
    }
    return 0;
}

void cockpit_set_free(int set) {
    CockpitSet *was = g_cockpit_set;
    if (set <= 0 || set >= COCKPIT_SETS || !g_sets[set] || !g_sets[set]->used) return;
    /* (emptied while still taken, then given back under the lock: no other thread takes it meanwhile) */
    g_cockpit_set = g_sets[set];
    cockpit_reset();
    load_lock(LOCK_COCKPIT_SETS);
    g_cockpit_set->used = 0;
    load_unlock(LOCK_COCKPIT_SETS);
    g_cockpit_set = was == g_sets[set] ? home_set() : was;
}

/* A handle's set made current for the call (handles of set n > 0 are n x H_SET apart); the local handle, -1 none. */
int handle_set(int handle) {
    int set = handle / H_SET;
    if (handle <= 0) return -1;
    if (set > 0) {
        if (set >= COCKPIT_SETS || !g_sets[set] || !g_sets[set]->used) return -1;
        g_cockpit_set = g_sets[set];
        return handle - set * H_SET;
    }
    g_cockpit_set = home_set();
    return handle;
}

static int handle_of_set(int local) {
    int set = cockpit_set_current();
    return local > 0 && set > 0 ? local + set * H_SET : local;
}

/* key=value with the key matched case-insensitively; the value is trimmed and loses a trailing comment. */
int key_value(const char *line, const char *key, char *out, size_t cap) {
    size_t n = strlen(key);
    const char *p = line;
    char *end;
    while (*p == ' ' || *p == '\t') p++;
    if (strncasecmp(p, key, n) != 0) return 0;
    p += n;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '=') return 0;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    snprintf(out, cap, "%s", p);
    end = strstr(out, "//");
    if (end) *end = 0;
    end = out + strlen(out);
    while (end > out && isspace((unsigned char)end[-1])) *--end = 0;
    return 1;
}

int floats_of(const char *value, float *out, int n) {
    const char *p = value;
    int k = 0;
    while (*p && k < n) {
        char *end;
        float v;
        while (*p && !(isdigit((unsigned char)*p) || *p == '-' || *p == '+' || *p == '.')) p++;
        if (!*p) break;
        v = strtof(p, &end);
        if (end == p) break;
        out[k++] = v;
        p = end;
    }
    return k;
}

void cockpit_parse(const char *text) {
    const char *cursor = text;
    while (cursor && *cursor) {
        char line[256], value[128];
        const char *nl = strchr(cursor, '\n');
        size_t len = nl ? (size_t)(nl - cursor) : strlen(cursor);
        int i;
        if (len >= sizeof(line)) len = sizeof(line) - 1;
        memcpy(line, cursor, len);
        line[len] = 0;
        cursor = nl ? nl + 1 : 0;
        {
            const char *p = line;
            while (*p == ' ' || *p == '\t') p++;
            if (p[0] == '/' && p[1] == '/') continue;
        }
        if (key_value(line, "Eyepoint", value, sizeof(value))) {
            if (g_cockpit_set == &g_set0) floats_of(value, g_eye, 3);
        } else if (key_value(line, "MirrorPos", value, sizeof(value))) {
            if (g_cockpit_set == &g_set0) g_mirror_given = floats_of(value, g_mirror_pos, 3) == 3;
        } else if (key_value(line, "RPMLED", value, sizeof(value))) {
            snprintf(g_rpm_led, sizeof(g_rpm_led), "%s", value);
        } else if (key_value(line, "RelativeTachometer", value, sizeof(value))) {
            g_relative_tach = atoi(value) != 0;
        } else if (full_parse(line)) {
            continue;
        }
        for (i = 0; i < D_COUNT; i++) {
            Digital *d = &g_digital[i];
            char key[48];
            float v[4];
            /* The port's readouts (~Full Cockpit Displays): their keys read only with the choice. */
            if (i >= D_PORT && !full_on()) continue;
            snprintf(key, sizeof(key), "%sFont", k_digital[i]);
            if (key_value(line, key, value, sizeof(value)) && value[0]) snprintf(d->font_name, sizeof(d->font_name), "%s", value);
            snprintf(key, sizeof(key), "%sBackground", k_digital[i]);
            if (key_value(line, key, value, sizeof(value)) && value[0]) snprintf(d->background, sizeof(d->background), "%s", value);
            snprintf(key, sizeof(key), "%sScale", k_digital[i]);
            if (key_value(line, key, value, sizeof(value)) && floats_of(value, v, 2) == 2) memcpy(d->scale, v, 2 * sizeof(float));
            /* AlphaColor packs its four values as ARGB. */
            snprintf(key, sizeof(key), "%sAlphaColor", k_digital[i]);
            if (key_value(line, key, value, sizeof(value)) && floats_of(value, v, 4) == 4) {
                d->color[3] = v[0] / 255.0f;
                d->color[0] = v[1] / 255.0f;
                d->color[1] = v[2] / 255.0f;
                d->color[2] = v[3] / 255.0f;
            }
        }
        for (i = 0; i < G_COUNT; i++) {
            Gauge *g = &g_gauge[i];
            char key[48];
            float v[4];
            snprintf(key, sizeof(key), "%sRange", k_prefix[i]);
            if (key_value(line, key, value, sizeof(value)) && floats_of(value, v, 4) == 4) memcpy(g->range, v, sizeof(v));
            snprintf(key, sizeof(key), "%sNeedle", k_prefix[i]);
            if (key_value(line, key, value, sizeof(value)) && floats_of(value, v, 2) == 2) memcpy(g->needle, v, 2 * sizeof(float));
            snprintf(key, sizeof(key), "%sCenter", k_prefix[i]);
            if (key_value(line, key, value, sizeof(value)) && floats_of(value, v, 2) == 2) memcpy(g->center, v, 2 * sizeof(float));
            snprintf(key, sizeof(key), "%sClockwise", k_prefix[i]);
            if (key_value(line, key, value, sizeof(value))) g->clockwise = atoi(value) != 0;
            snprintf(key, sizeof(key), "%sBackground", k_prefix[i]);
            if (key_value(line, key, value, sizeof(value))) snprintf(g->background, sizeof(g->background), "%s", value);
            snprintf(key, sizeof(key), "%sNeedleMap", k_prefix[i]);
            if (key_value(line, key, value, sizeof(value))) snprintf(g->needle_map, sizeof(g->needle_map), "%s", value);
            snprintf(key, sizeof(key), "%sNeedlePeakMap", k_prefix[i]);
            if (key_value(line, key, value, sizeof(value))) snprintf(g->peak_map, sizeof(g->peak_map), "%s", value);
        }
    }
}

/* The rank of the name a texture answers for this gauge: 0 its Background (or the default), 1 and 2 the fallbacks; -1
   none. */
int gauge_rank(const Gauge *g, int index, const char *texture) {
    int k;
    if (same_name(g->background[0] ? g->background : k_default_bg[index], texture)) return 0;
    for (k = 0; k < 2; k++) {
        if (k_fallback_bg[index][k] && same_name(k_fallback_bg[index][k], texture)) return 1 + k;
    }
    return -1;
}

/* The top of a gauge's scale: Range's max, the tachometer's replaced by the rev limit with RelativeTachometer; a gauge
   whose top is not above 0 is neither reset nor drawn. */
float gauge_max(const Gauge *g) {
    if (g == &g_gauge[G_TACH] && g_relative_tach && g_rev_limit > 0) return g_rev_limit;
    return g->range[1];
}

/* Same name search as the material textures: the given name, then the other extensions. keyed: a needle's picture,
   which the game loads as a keyed texture of one level with a zero key word (the texture flags 0x204, the stage flags
   0x1, so never DXT; spec_aiguilles 2.2): the keys of a keyed stage (spec_materiaux_textures 9.3: its exact magenta and
   its opaque black become transparent black), kept by the texture's format (a 24-bit file is made A8R8G8B8,
   image_format_alpha); otherwise image_decode's own colour key. */
static int decode_named(const CockpitIo *io, const char *name, Image *img, int keyed) {
    char exts[4][8] = {"", ".dds", ".tga", ".bmp"};
    char base[64];
    char *dot;
    int t;
    if (!io || !io->read || !name || !name[0]) return 0;
    str_copy(base, sizeof(base), name);
    dot = strrchr(base, '.');
    if (dot) {
        str_copy(exts[0], sizeof(exts[0]), dot);
        *dot = 0;
    }
    for (t = 0; t < 4; t++) {
        char file[112];
        uint8_t *data = 0;
        size_t size = 0;
        Image tmp;
        snprintf(file, sizeof(file), "%s%s", base, exts[t]);
        if (!io->read(file, &data, &size, io->ctx)) continue;
        memset(&tmp, 0, sizeof(tmp));
        if (keyed ? image_decode_plain(file, data, size, &tmp) : image_decode(file, data, size, &tmp)) {
            if (keyed) {
                int falpha = image_file_alpha(file, data, size);
                image_stage_keys(&tmp, IMAGE_KEY_STAGE | (image_format_alpha(file, data, size, falpha) ? 0 : IMAGE_KEY_OPAQUE), falpha);
            }
            free(data);
            *img = tmp;
            return 1;
        }
        free(data);
    }
    return 0;
}

static uint8_t *scale_rgba(const uint8_t *src, int sw, int sh, int dw, int dh) {
    uint8_t *dst = xmalloc((size_t)dw * (size_t)dh * 4);
    int y, x;
    for (y = 0; y < dh; y++) {
        int sy = y * sh / dh;
        for (x = 0; x < dw; x++) {
            int sx = x * sw / dw;
            memcpy(dst + ((size_t)y * (size_t)dw + x) * 4, src + ((size_t)sy * (size_t)sw + sx) * 4, 4);
        }
    }
    return dst;
}

/* limit caps the stored image at the port's choice PORT_COCKPIT_FACE_MAX_SIZE (port.h: 512 on the Vita, 0 the file's
   size). fit is stored/source on the width, when requested. */
static int store_image(const CockpitIo *io, const char *name, uint8_t **px, int *w, int *h, float *fit, int limit, int keyed) {
    Image img;
    int dw, dh, most = limit ? (int)port_value(PORT_COCKPIT_FACE_MAX_SIZE) : 0;
    if (!decode_named(io, name, &img, keyed)) return 0;
    dw = img.width;
    dh = img.height;
    if (most > 0 && (dw > most || dh > most)) {
        if (dw >= dh) {
            dh = dh * most / dw;
            dw = most;
        } else {
            dw = dw * most / dh;
            dh = most;
        }
        if (dw < 1) dw = 1;
        if (dh < 1) dh = 1;
    }
    if (fit) *fit = img.width > 0 ? (float)dw / (float)img.width : 1.0f;
    if (dw == img.width && dh == img.height) *px = img.rgba;
    else {
        *px = scale_rgba(img.rgba, img.width, img.height, dw, dh);
        image_free(&img);
    }
    *w = dw;
    *h = dh;
    return *px != 0;
}

/* The face is the file's picture in an A8R8G8B8 target (spec_aiguilles 1.1): its alpha stays, and the cockpit material
   reads it like any map, through its own alpha test or blending (spec_materiaux_textures 9: a dial's stage is keyed,
   0x80, and that makes the material's alpha test). The picture is copied in with the keys of a keyed stage
   (spec_materiaux_textures 9.3): an opaque magenta or an opaque black texel becomes transparent black; every other
   texel keeps its colour and alpha. (A stage that is not keyed only loses its magenta; its black stays opaque, which
   the material, then without test, draws black all the same.) SSTR's shared TACHO_COCKPIT.TGA and its kin are wholly
   transparent: the 360 Modena's dials are its interior map's, under the needles. */
static void settle_background(uint8_t *px, int w, int h) {
    int i, n;
    if (!px || w < 1 || h < 1) return;
    n = w * h;
    for (i = 0; i < n; i++) {
        uint8_t *p = px + (size_t)i * 4;
        if (p[3] != 255) continue;
        if ((p[0] == 255 && p[1] == 0 && p[2] == 255) || (p[0] == 0 && p[1] == 0 && p[2] == 0)) p[0] = p[1] = p[2] = p[3] = 0;
    }
}

/* The shape of a needle picture (NeedleShape), port. A sample at texel coordinates (X, Y) (texel centres at integers,
   X = u w - 0.5) blends the texels floor(X) and floor(X) + 1, clamped (sample_bilinear): a texel i weighs more than 0
   only for i - 1 < X < i + 1, so a texel of non-zero alpha reaches the open square of side 2 around its centre (at the
   picture's edges the clamped samples fall in the same squares). Rows of such texels are grouped in bands while their
   box wastes at most two texels a row on average (the thin shaft of a needle is one band, its round hub a few); a
   band of rows j0..j1 whose texels lie in columns L..H reaches (L - 1, H + 1) x (j0 - 1, j1 + 1). Past SHAPE_BANDS,
   the two neighbours whose joined box adds the least area are joined. */
static void needle_shape(NeedleShape *s, const uint8_t *px, int w, int h) {
    int(*band)[4], *lo, *hi, n = 0, j, i;
    memset(s, 0, sizeof(*s));
    if (!px || w < 1 || h < 1) return;
    lo = xmalloc(sizeof(int) * 2 * (size_t)h);
    hi = lo + h;
    band = xmalloc(sizeof(*band) * (size_t)h);
    for (j = 0; j < h; j++) {
        const uint8_t *row = px + (size_t)j * (size_t)w * 4;
        lo[j] = -1;
        hi[j] = -1;
        for (i = 0; i < w; i++) {
            if (!row[i * 4 + 3]) continue;
            if (lo[j] < 0) lo[j] = i;
            hi[j] = i;
        }
    }
    for (j = 0; j < h;) {
        int j1 = j, L = lo[j], H = hi[j], sum;
        if (lo[j] < 0) {
            j++;
            continue;
        }
        sum = H - L + 1;
        while (j1 + 1 < h && lo[j1 + 1] >= 0) {
            int nl = lo[j1 + 1] < L ? lo[j1 + 1] : L, nh = hi[j1 + 1] > H ? hi[j1 + 1] : H, rows = j1 + 2 - j;
            int nsum = sum + hi[j1 + 1] - lo[j1 + 1] + 1;
            if ((nh - nl + 1) * rows - nsum > 2 * rows) break;
            L = nl;
            H = nh;
            sum = nsum;
            j1++;
        }
        band[n][0] = L;
        band[n][1] = j;
        band[n][2] = H;
        band[n][3] = j1;
        n++;
        j = j1 + 1;
    }
    while (n > SHAPE_BANDS) {
        int best = 0, k;
        long best_add = -1;
        for (k = 0; k + 1 < n; k++) {
            const int *a = band[k], *b = band[k + 1];
            long ab = (long)((a[2] > b[2] ? a[2] : b[2]) - (a[0] < b[0] ? a[0] : b[0]) + 1) * (b[3] - a[1] + 1);
            long add = ab - (long)(a[2] - a[0] + 1) * (a[3] - a[1] + 1) - (long)(b[2] - b[0] + 1) * (b[3] - b[1] + 1);
            if (best_add < 0 || add < best_add) {
                best = k;
                best_add = add;
            }
        }
        if (band[best + 1][0] < band[best][0]) band[best][0] = band[best + 1][0];
        if (band[best + 1][2] > band[best][2]) band[best][2] = band[best + 1][2];
        band[best][3] = band[best + 1][3];
        memmove(band[best + 1], band[best + 2], sizeof(*band) * (size_t)(n - best - 2));
        n--;
    }
    for (i = 0; i < n; i++) {
        s->box[i][0] = ((float)band[i][0] - 0.5f) / (float)w;
        s->box[i][1] = ((float)band[i][1] - 0.5f) / (float)h;
        s->box[i][2] = ((float)band[i][2] + 1.5f) / (float)w;
        s->box[i][3] = ((float)band[i][3] + 1.5f) / (float)h;
    }
    s->n = n;
    free(lo);
    free(band);
}

/* Bound whatever its Range (the game binds it even with max 0: the frame's update tests it). */
static int bind_gauge(int index, const char *texture, const CockpitIo *io) {
    Gauge *g = &g_gauge[index];
    if (g->bound) return 1;
    g->fit = 1.0f;
    if (!store_image(io, texture, &g->bg_px, &g->bg_w, &g->bg_h, &g->fit, 1, 0)) return 0;
    settle_background(g->bg_px, g->bg_w, g->bg_h);
    if (g->needle_map[0]) store_image(io, g->needle_map, &g->nd_px, &g->nd_w, &g->nd_h, 0, 0, 1);
    if (g->peak_map[0]) store_image(io, g->peak_map, &g->pk_px, &g->pk_w, &g->pk_h, 0, 0, 1);
    if (!face_init(&g->face, g->bg_px, g->bg_w, g->bg_h)) {
        free(g->bg_px);
        free(g->nd_px);
        free(g->pk_px);
        g->bg_px = g->nd_px = g->pk_px = 0;
        return 0;
    }
    if (g->face.gpu) {
        /* The needle pictures as textures, clamped (spec_aiguilles: quads drawn over the face). */
        if (g->nd_px) g->nd = glview_upload_rgba(g->nd_px, g->nd_w, g->nd_h, 0);
        if (g->pk_px) g->pk = glview_upload_rgba(g->pk_px, g->pk_w, g->pk_h, 0);
    } else {
        Spans *s[5];
        int k;
        needle_shape(&g->nd_shape, g->nd_px, g->nd_w, g->nd_h);
        needle_shape(&g->pk_shape, g->pk_px, g->pk_w, g->pk_h);
        g->span_mem = xmalloc(sizeof(int16_t) * 10 * (size_t)g->bg_h);
        g->row_mem = xmalloc(sizeof(float) * 2 * (size_t)g->bg_h);
        s[0] = &g->sn;
        s[1] = &g->sp;
        s[2] = &g->tn;
        s[3] = &g->tp;
        s[4] = &g->redo;
        for (k = 0; k < 5; k++) {
            s[k]->y0 = s[k]->y1 = 0;
            s[k]->lo = g->span_mem + (size_t)(2 * k) * (size_t)g->bg_h;
            s[k]->hi = g->span_mem + (size_t)(2 * k + 1) * (size_t)g->bg_h;
        }
    }
    g->bound = 1;
    g->posted = 0;
    g->prev = 0;
    g->peak = -3.4e38f;
    str_copy(g->tex_name, sizeof(g->tex_name), texture);
    return 1;
}

/* Key colours sit on the second row from the bottom: grid line (last pixel), background, end-of-glyph marker; all
   three turn transparent. Cell sizes include the one-pixel grid line. */
static int load_font(Font *f, const char *name, const CockpitIo *io) {
    char file[72];
    uint8_t *data = 0;
    size_t size = 0;
    Image img;
    uint32_t grid, back, mark;
    int x, y, g;
    memset(f, 0, sizeof(*f));
    snprintf(file, sizeof(file), "%s%s", name, strchr(name, '.') ? "" : ".BMP");
    if (!io->read || !io->read(file, &data, &size, io->ctx)) return 0;
    memset(&img, 0, sizeof(img));
    if (!image_decode(file, data, size, &img) || img.width < 8 || img.height < 8) {
        free(data);
        return 0;
    }
    free(data);
    grid = image_rgb_at(&img, img.width - 1, img.height - 2);
    back = image_rgb_at(&img, img.width - 2, img.height - 2);
    mark = image_rgb_at(&img, img.width - 3, img.height - 2);
    for (x = 1; x < img.width && image_rgb_at(&img, x, 1) != grid; x++) {}
    for (y = 1; y < img.height && image_rgb_at(&img, 1, y) != grid; y++) {}
    f->cell_w = x;
    f->cell_h = y;
    if (f->cell_w < 2 || f->cell_h < 2 || f->cell_w >= img.width || f->cell_h >= img.height) {
        image_free(&img);
        return 0;
    }
    f->cols = img.width / f->cell_w;
    f->count = f->cols * (img.height / f->cell_h);
    if (f->count > 224) f->count = 224;
    for (g = 0; g < f->count; g++) {
        int ox = (g % f->cols) * f->cell_w + 1, oy = (g / f->cols) * f->cell_h + 1;
        f->advance[g] = (unsigned char)(f->cell_w - 1);
        for (x = 0; x < f->cell_w - 1; x++) {
            if (image_rgb_at(&img, ox + x, oy) == mark) {
                f->advance[g] = (unsigned char)x;
                break;
            }
        }
    }
    for (y = 0; y < img.height; y++) {
        for (x = 0; x < img.width; x++) {
            uint32_t c = image_rgb_at(&img, x, y);
            uint8_t *p = img.rgba + ((size_t)y * img.width + x) * 4;
            if (c == grid || c == back || c == mark) {
                p[0] = p[1] = p[2] = p[3] = 0;
            } else {
                p[3] = 255;
            }
        }
    }
    /* Low Detail UI: the digital displays' fonts as the game's 16-bit font textures (display.h). */
    display_ui_font(img.rgba, img.width, img.height);
    f->px = img.rgba;
    f->w = img.width;
    f->h = img.height;
    img.rgba = 0;
    image_free(&img);
    return f->px != 0;
}

/* Whether a texture is a render target: the first material that loads it decides (the textures are shared by name). */
static int texture_target(const char *texture, int target) {
    int i;
    if (!texture[0]) return 0;
    for (i = 0; i < g_tex_seen_n; i++) {
        if (strcasecmp(g_tex_seen[i].name, texture) == 0) return g_tex_seen[i].target;
    }
    if (g_tex_seen_n < TEX_SEEN) {
        str_copy(g_tex_seen[g_tex_seen_n].name, sizeof(g_tex_seen[0].name), texture);
        g_tex_seen[g_tex_seen_n].target = (unsigned char)(target != 0);
        g_tex_seen_n++;
    }
    return target != 0;
}

static int bind_digital(int index, const char *texture, const CockpitIo *io) {
    Digital *d = &g_digital[index];
    if (d->bound) return 1;
    if (!store_image(io, texture, &d->bg_px, &d->bg_w, &d->bg_h, 0, 1, 0)) return 0;
    /* A font that cannot be found: the display is bound all the same and draws its pictures without text (the game's
       text call finds no font; page 3 keeps its damage picture, page 4 its icons). */
    if (!load_font(&d->font, d->font_name, io)) memset(&d->font, 0, sizeof(d->font));
    if (!face_init(&d->face, d->bg_px, d->bg_w, d->bg_h)) {
        free(d->bg_px);
        free(d->font.px);
        d->bg_px = d->font.px = 0;
        return 0;
    }
    if (d->face.gpu && d->font.px) d->font_tex = glview_upload_rgba(d->font.px, d->font.w, d->font.h, 0);
    d->cap = index == D_LCD ? LCD_ITEMS : READOUT_ITEMS;
    d->items = xmalloc(sizeof(FaceItem) * (size_t)d->cap);
    d->drawn = xmalloc(sizeof(FaceItem) * (size_t)d->cap);
    d->ink = xmalloc(sizeof(*d->ink) * (size_t)d->cap);
    d->ink_drawn = xmalloc(sizeof(*d->ink_drawn) * (size_t)d->cap);
    d->n_items = d->n_drawn = 0;
    d->bound = 1;
    d->posted = 0;
    return 1;
}

static int bind_local(const char *material, const char *texture, int target, const CockpitIo *io);

int cockpit_bind(const char *material, const char *texture, int target, const CockpitIo *io) {
    /* The handle in the current set (cockpit_set_new / cockpit_set_use). */
    return handle_of_set(bind_local(material, texture, target, io));
}

static int bind_local(const char *material, const char *texture, int target, const CockpitIo *io) {
    int i;
    if (!material) material = "";
    if (!texture) texture = "";
    target = texture_target(texture, target);
    /* A readout's background: the material named by its key, whole and in capitals, whose first stage's texture was
       made a render target (spec_lcd_tableau 1.2, 5). The port's readouts need none: the game, which does not read
       them, would show a target it never draws in (cockpit_full.c). */
    for (i = 0; i < D_COUNT; i++) {
        if (!material[0] || strcasecmp(g_digital[i].background, material) != 0) continue;
        int port = i >= D_PORT;
        if ((target || port) && io && io->read && texture[0] && bind_digital(i, texture, io)) return H_DIGITAL + i;
        if (!target && !g_digital[i].bound && !strstr(g_refused, material)) {
            size_t n = strlen(g_refused);
            snprintf(g_refused + n, sizeof(g_refused) - n, " %s(%s)", material, texture);
        }
    }
    for (i = 0; i < LED_COUNT - LED_RPM; i++) {
        if (strcasecmp(material, k_status_led[i]) == 0) return H_LED + LED_RPM + i;
    }
    if (g_rpm_led[0]) {
        size_t n = strlen(g_rpm_led);
        if (strncasecmp(material, g_rpm_led, n) == 0 && isdigit((unsigned char)material[n]) && isdigit((unsigned char)material[n + 1]) &&
            !material[n + 2]) {
            int slot = (material[n] - '0') * 10 + (material[n + 1] - '0');
            if (slot < 32) return H_LED + slot;
        }
    }
    for (i = 0; i < 4; i++) {
        if (strcasecmp(material, k_legacy_led[i]) == 0) return H_LED + 31 - i;
    }
    i = full_bind(material);
    if (i) return i;
    /* A gauge's face: only a texture made a render target (bit 0x2 of its first material's stage, spec_aiguilles 1.1,
       2.2: the game draws into no other); the best name wins whatever the loading order. */
    for (i = 0; i < G_COUNT && texture[0] && target && io && io->read; i++) {
        Gauge *g = &g_gauge[i];
        int r = gauge_rank(g, i, texture);
        if (r < 0) continue;
        if (g->bound && strcasecmp(g->tex_name, texture) == 0) return H_GAUGE(i, g->rank);
        if (g->bound && r >= g->rank) continue;
        if (g->bound) gauge_release(g);
        if (bind_gauge(i, texture, io)) {
            g->rank = r;
            return H_GAUGE(i, r);
        }
    }
    return 0;
}

/* A gauge's handle: its index, or -1; the rank its material found is *rank. */
int gauge_of(int handle, int *rank) {
    if (handle < 1 || handle >= H_LED) return -1;
    *rank = (handle - 1) % G_RANKS;
    return (handle - 1) / G_RANKS;
}

static unsigned texture_local(int handle, unsigned tex) {
    int r, gi = gauge_of(handle, &r);
    if (gi >= 0) {
        const Gauge *g = &g_gauge[gi];
        g_seen[H_GAUGE(gi, 0)] = glview_frame_number() + 1u;
        return g->bound && g->rank == r && g->face.tex ? g->face.tex : tex;
    }
    if (handle > 0 && handle < H_ALL) g_seen[handle] = glview_frame_number() + 1u;
    if (handle == H_MIRROR) return cockpit_mirror_shown(tex);
    if (handle >= H_DIGITAL && handle < H_DIGITAL + D_COUNT && g_digital[handle - H_DIGITAL].face.tex) {
        return g_digital[handle - H_DIGITAL].face.tex;
    }
    return tex;
}

unsigned cockpit_texture(int handle, unsigned tex) {
    CockpitSet *was = g_cockpit_set;
    int h = handle_set(handle);
    unsigned out = h > 0 ? texture_local(h, tex) : tex;
    g_cockpit_set = was;
    return out;
}

int cockpit_is_mirror(int handle) {
    return handle > 0 && handle % H_SET == H_MIRROR;
}

int cockpit_frame(int handle) {
    CockpitSet *was = g_cockpit_set;
    int h = handle_set(handle), on = -1;
    if (h >= H_LED && h < H_LED + LED_COUNT) on = g_led_on[h - H_LED];
    else if (h >= H_WORD) on = full_frame(h);
    g_cockpit_set = was;
    return on;
}

/* ---------- drawing the displays' lists ---------- */

/* A face is redrawn while it is seen: in the cockpit camera, or when its material was drawn last frame (any camera). */
static int face_wanted(int handle) {
    unsigned now = glview_frame_number() + 1u;
    return g_inside || (handle > 0 && handle < H_ALL && g_seen[handle] && now - g_seen[handle] <= 1u);
}

/* The pixels an item covers: those whose sample point (x, y) lies in [x0, x1) x [y0, y1). */
static void item_box(const FaceItem *it, int r[4]) {
    r[0] = (int)ceilf(it->x0);
    r[1] = (int)ceilf(it->y0);
    r[2] = (int)ceilf(it->x1);
    r[3] = (int)ceilf(it->y1);
}

/* The picture an item samples: the display's font, the HUD's atlas or a damage layer (hud_art). */
static const uint8_t *item_pixels(const Digital *d, const FaceItem *it, int *w, int *h) {
    const uint8_t *px = 0;
    switch (it->kind) {
    case FI_GLYPH:
        *w = d->font.w;
        *h = d->font.h;
        return d->font.px;
    case FI_ATLAS: return hud_art(HUD_ART_ATLAS, &px, w, h) ? px : 0;
    case FI_DAMAGE: return hud_art(HUD_ART_DAMAGE + it->layer, &px, w, h) ? px : 0;
    default: return 0;
    }
}
static struct {
    const uint8_t *src;
    int reg[4], box[4];
} g_ink[INK_CACHE];

static void ink_texels(const uint8_t *src, int sw, const int reg[4], int box[4]) {
    /* Glyph cells differ by a few bits of two numbers: every word is mixed before the slot is cut from the top. */
    unsigned h = (unsigned)(uintptr_t)src * 2654435761u, slot;
    int x, y, k;
    for (k = 0; k < 4; k++) h = (h ^ (unsigned)reg[k]) * 2654435761u;
    slot = h >> 23;
    if (face_test() & FACE_TEST_INKS) {
        /* "faceinks": the cache as it was before (64 places, one each), to compare the costs. */
        slot = (((unsigned)(uintptr_t)src >> 4) ^ (unsigned)reg[0] * 31u ^ (unsigned)reg[1] * 131u ^ (unsigned)reg[2] * 521u ^
                (unsigned)reg[3] * 2053u) % 64u;
        if (g_ink[slot].src == src && !memcmp(g_ink[slot].reg, reg, sizeof(g_ink[slot].reg))) {
            memcpy(box, g_ink[slot].box, sizeof(g_ink[slot].box));
            return;
        }
        g_ink[slot].src = 0;
    }
    for (k = 0; k < 2 && !(face_test() & FACE_TEST_INKS); k++) {
        unsigned s = (slot + (unsigned)k) % INK_CACHE;
        if (g_ink[s].src == src && !memcmp(g_ink[s].reg, reg, sizeof(g_ink[s].reg))) {
            memcpy(box, g_ink[s].box, sizeof(g_ink[s].box));
            return;
        }
    }
    /* The second place when the first is taken by another region. */
    if (g_ink[slot].src) slot = (slot + 1u) % INK_CACHE;
    glview_count(GLC_FACE_SCANS, 1);
    box[0] = box[1] = 1 << 30;
    box[2] = box[3] = -1;
    for (y = reg[1]; y <= reg[3]; y++) {
        const uint8_t *row = src + (size_t)y * (size_t)sw * 4;
        for (x = reg[0]; x <= reg[2]; x++) {
            if (!row[x * 4 + 3]) continue;
            if (x < box[0]) box[0] = x;
            if (x > box[2]) box[2] = x;
            if (y < box[1]) box[1] = y;
            box[3] = y;
        }
    }
    g_ink[slot].src = src;
    memcpy(g_ink[slot].reg, reg, sizeof(g_ink[slot].reg));
    memcpy(g_ink[slot].box, box, sizeof(g_ink[slot].box));
}

/* The ink of an item (port): the pixels it can change, within its box (an item's glyph cell holds its glyph and much
   transparent room). raster_item reads at pixel x the texel columns floor(X) and floor(X) + 1, clamped, with X =
   (u0 + (x - x0) du) w - 0.5, and leaves the pixel when its four texels have no alpha. If the texels with alpha among
   those the box reads lie in columns L..R, only X in [L - 1, R + 1) can reach them (no bound on a side where they
   reach the picture's edge: the clamped samples beyond it read them); the same for the rows; one pixel more on each
   side for the rounding. An item that reads no alpha changes nothing (an empty ink). */
static void item_ink(const Digital *d, const FaceItem *it, int r[4]) {
    const uint8_t *src;
    float org[2], t0[2], dt[2], size[2];
    int sw = 0, sh = 0, reg[4], box[4], k;
    item_box(it, r);
    if (it->kind == FI_FRAME || it->kind == FI_RECT || r[2] <= r[0] || r[3] <= r[1]) return;
    /* The damage picture changes under the same item: its whole box. */
    if (it->kind == FI_DAMAGE && it->layer == DMG_PICTURE_LAYER) return;
    src = item_pixels(d, it, &sw, &sh);
    if (!src || sw < 1 || sh < 1 || it->x1 <= it->x0 || it->y1 <= it->y0) return;
    for (k = 0; k < 2; k++) {
        int n = k ? sh : sw;
        float xa, xb, lo, hi;
        org[k] = k ? it->y0 : it->x0;
        t0[k] = k ? it->v0 : it->u0;
        dt[k] = ((k ? it->v1 : it->u1) - t0[k]) / ((k ? it->y1 : it->x1) - org[k]);
        size[k] = (float)n;
        xa = (t0[k] + ((float)r[k] - org[k]) * dt[k]) * size[k] - 0.5f;
        xb = (t0[k] + ((float)(r[k + 2] - 1) - org[k]) * dt[k]) * size[k] - 0.5f;
        lo = fminf(xa, xb);
        hi = fmaxf(xa, xb);
        if (!(lo > -1e6f && hi < 1e6f)) return;
        reg[k] = (int)floorf(lo) - 1;
        reg[k + 2] = (int)floorf(hi) + 2;
        if (reg[k] < 0) reg[k] = 0;
        if (reg[k] > n - 1) reg[k] = n - 1;
        if (reg[k + 2] < 0) reg[k + 2] = 0;
        if (reg[k + 2] > n - 1) reg[k + 2] = n - 1;
    }
    ink_texels(src, sw, reg, box);
    if (box[0] > box[2]) {
        r[2] = r[0];
        r[3] = r[1];
        return;
    }
    for (k = 0; k < 2; k++) {
        int n = k ? sh : sw, open_lo = box[k] == 0, open_hi = box[k + 2] == n - 1;
        float lo = (float)box[k] - 1.0f, hi = (float)box[k + 2] + 1.0f, pa, pb;
        if (dt[k] == 0.0f) continue; /* the whole box reads the same texels */
        /* The pixels where X = lo and X = hi. */
        pa = org[k] + ((lo + 0.5f) / size[k] - t0[k]) / dt[k];
        pb = org[k] + ((hi + 0.5f) / size[k] - t0[k]) / dt[k];
        if (dt[k] < 0.0f) {
            float s = pa;
            int o = open_lo;
            pa = pb;
            pb = s;
            open_lo = open_hi;
            open_hi = o;
        }
        if (!open_lo && pa > (float)r[k]) r[k] = (int)floorf(pa) - 1 > r[k] ? (int)floorf(pa) - 1 : r[k];
        if (!open_hi && pb < (float)r[k + 2]) r[k + 2] = (int)ceilf(pb) + 2 < r[k + 2] ? (int)ceilf(pb) + 2 : r[k + 2];
        if (r[k + 2] < r[k]) r[k + 2] = r[k];
    }
}

static unsigned item_texture(const Digital *d, const FaceItem *it) {
    switch (it->kind) {
    case FI_GLYPH: return d->font_tex.tex;
    case FI_ATLAS: return hud_art(HUD_ART_ATLAS, 0, 0, 0);
    case FI_DAMAGE: return hud_art(HUD_ART_DAMAGE + it->layer, 0, 0, 0);
    default: return 0;
    }
}

/* CPU path: an item drawn into the face's picture over the pixels of clip only, the way the GPU draws it: texture
   coordinates interpolated at each pixel's sample point, bilinear and clamped, times the colour, the alpha test (> 0),
   then SRC_ALPHA / INV_SRC_ALPHA on the colour and on the alpha. The frame is written as is, its alpha too. Returns
   the pixels visited. fast: the four channels of a pixel at once on the NEON unit, the same integer operations (each
   division by 255 of a value up to 255 x 255 + 127 as a product by 0x8081 shifted by 23, the same quotient for every
   value up to 65535; an alpha of 0 leaves the pixel as it is there too, (255 p + 127) / 255 = p); 0: the reference,
   channel by channel ("facecheck", "faceold"). */
static int raster_item(uint8_t *dst, int dw, int dh, const int clip[4], const FaceItem *it, const uint8_t *src, int sw, int sh, int fast) {
    static int col_a[512], col_b[512], col_f[512];
    unsigned ca = it->color >> 24, cr = (it->color >> 16) & 255u, cg = (it->color >> 8) & 255u, cb = it->color & 255u;
    int r[4], x, y, visited;
    float du, dv;
    item_box(it, r);
    if (r[0] < clip[0]) r[0] = clip[0];
    if (r[1] < clip[1]) r[1] = clip[1];
    if (r[2] > clip[2]) r[2] = clip[2];
    if (r[3] > clip[3]) r[3] = clip[3];
    rect_clip(r, dw, dh);
    if (r[2] <= r[0] || r[3] <= r[1]) return 0;
    visited = (r[2] - r[0]) * (r[3] - r[1]);
    if (it->kind == FI_FRAME || it->kind == FI_RECT) {
        if (it->kind == FI_RECT && ca == 0) return 0;
        for (y = r[1]; y < r[3]; y++) {
            uint8_t *p = dst + ((size_t)y * (size_t)dw + (size_t)r[0]) * 4;
            for (x = r[0]; x < r[2]; x++, p += 4) {
                if (it->kind == FI_FRAME) {
                    p[0] = (uint8_t)cr;
                    p[1] = (uint8_t)cg;
                    p[2] = (uint8_t)cb;
                    p[3] = (uint8_t)ca;
                } else {
                    p[0] = (uint8_t)((cr * ca + p[0] * (255u - ca) + 127u) / 255u);
                    p[1] = (uint8_t)((cg * ca + p[1] * (255u - ca) + 127u) / 255u);
                    p[2] = (uint8_t)((cb * ca + p[2] * (255u - ca) + 127u) / 255u);
                    p[3] = (uint8_t)((ca * ca + p[3] * (255u - ca) + 127u) / 255u);
                }
            }
        }
        return visited;
    }
    if (!src || sw < 1 || sh < 1 || r[2] - r[0] > 512 || it->x1 <= it->x0 || it->y1 <= it->y0) return 0;
    du = (it->u1 - it->u0) / (it->x1 - it->x0);
    dv = (it->v1 - it->v0) / (it->y1 - it->y0);
    /* Texel columns and weights (1/256) of each pixel column. */
    for (x = r[0]; x < r[2]; x++) {
        float s = (it->u0 + ((float)x - it->x0) * du) * (float)sw - 0.5f, fl = floorf(s);
        int i = x - r[0], a = (int)fl;
        col_f[i] = (int)((s - fl) * 256.0f + 0.5f);
        col_a[i] = a < 0 ? 0 : a >= sw ? sw - 1 : a;
        col_b[i] = a + 1 < 0 ? 0 : a + 1 >= sw ? sw - 1 : a + 1;
    }
    for (y = r[1]; y < r[3]; y++) {
        float t = (it->v0 + ((float)y - it->y0) * dv) * (float)sh - 0.5f, fl = floorf(t);
        int b = (int)fl, fy = (int)((t - fl) * 256.0f + 0.5f);
        int ya = b < 0 ? 0 : b >= sh ? sh - 1 : b, yb = b + 1 < 0 ? 0 : b + 1 >= sh ? sh - 1 : b + 1;
        const uint8_t *ra = src + (size_t)ya * (size_t)sw * 4, *rb = src + (size_t)yb * (size_t)sw * 4;
        uint8_t *p = dst + ((size_t)y * (size_t)dw + (size_t)r[0]) * 4;
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
        if (fast) {
            static const int32_t k_rgba_shift[4] = {-16, -8, 0, -24};
            const uint32x4_t col = vandq_u32(vshlq_u32(vdupq_n_u32(it->color), vld1q_s32(k_rgba_shift)), vdupq_n_u32(255u));
            const uint32x4_t r127 = vdupq_n_u32(127u), r255 = vdupq_n_u32(255u), r32768 = vdupq_n_u32(32768u);
            for (x = r[0]; x < r[2]; x++, p += 4) {
                int i = x - r[0], fx = col_f[i];
                const uint8_t *p00 = ra + col_a[i] * 4, *p10 = ra + col_b[i] * 4, *p01 = rb + col_a[i] * 4, *p11 = rb + col_b[i] * 4;
                uint16x8_t t16, b16;
                uint16x4_t wa, wb, o16;
                uint32x4_t top, bot, c, q, av;
                if (!(p00[3] | p10[3] | p01[3] | p11[3])) continue;
                t16 = vmovl_u8(vreinterpret_u8_u32(vld1_lane_u32((const uint32_t *)(const void *)p10, vld1_dup_u32((const uint32_t *)(const void *)p00), 1)));
                b16 = vmovl_u8(vreinterpret_u8_u32(vld1_lane_u32((const uint32_t *)(const void *)p11, vld1_dup_u32((const uint32_t *)(const void *)p01), 1)));
                wa = vdup_n_u16((uint16_t)(256 - fx));
                wb = vdup_n_u16((uint16_t)fx);
                top = vmlal_u16(vmull_u16(vget_low_u16(t16), wa), vget_high_u16(t16), wb);
                bot = vmlal_u16(vmull_u16(vget_low_u16(b16), wa), vget_high_u16(b16), wb);
                c = vshrq_n_u32(vaddq_u32(vmlaq_n_u32(vmulq_n_u32(top, (uint32_t)(256 - fy)), bot, (uint32_t)fy), r32768), 16);
                /* (c x colour + 127) / 255: the colour's three channels, then in lane 3 the alpha a. */
                q = vshrq_n_u32(vmulq_n_u32(vmlaq_u32(r127, c, col), 0x8081u), 23);
                av = vdupq_lane_u32(vget_high_u32(q), 1);
                /* (q a + d (255 - a) + 127) / 255 on the four channels (lane 3: a a + d (255 - a)). */
                q = vmlaq_u32(vmlaq_u32(r127, q, av), vmovl_u16(vget_low_u16(vmovl_u8(vreinterpret_u8_u32(vld1_dup_u32((const uint32_t *)(const void *)p))))),
                              vsubq_u32(r255, av));
                o16 = vmovn_u32(vshrq_n_u32(vmulq_n_u32(q, 0x8081u), 23));
                vst1_lane_u32((uint32_t *)(void *)p, vreinterpret_u32_u8(vmovn_u16(vcombine_u16(o16, o16))), 0);
            }
            continue;
        }
#else
        (void)fast;
#endif
        for (x = r[0]; x < r[2]; x++, p += 4) {
            int i = x - r[0], fx = col_f[i], k;
            const uint8_t *p00 = ra + col_a[i] * 4, *p10 = ra + col_b[i] * 4, *p01 = rb + col_a[i] * 4, *p11 = rb + col_b[i] * 4;
            unsigned c[4], a, s3;
            if (!(p00[3] | p10[3] | p01[3] | p11[3])) continue;
            for (k = 0; k < 4; k++) {
                unsigned top = p00[k] * (unsigned)(256 - fx) + p10[k] * (unsigned)fx;
                unsigned bot = p01[k] * (unsigned)(256 - fx) + p11[k] * (unsigned)fx;
                c[k] = (top * (unsigned)(256 - fy) + bot * (unsigned)fy + 32768u) >> 16;
            }
            a = (c[3] * ca + 127u) / 255u;
            if (!a) continue;
            s3 = 255u - a;
            p[0] = (uint8_t)((((c[0] * cr + 127u) / 255u) * a + p[0] * s3 + 127u) / 255u);
            p[1] = (uint8_t)((((c[1] * cg + 127u) / 255u) * a + p[1] * s3 + 127u) / 255u);
            p[2] = (uint8_t)((((c[2] * cb + 127u) / 255u) * a + p[2] * s3 + 127u) / 255u);
            p[3] = (uint8_t)((a * a + p[3] * s3 + 127u) / 255u);
        }
    }
    return visited;
}

/* "facecheck": a display's face composed again from its picture, every item over the whole face, and compared. */
static void digital_check(const Digital *d) {
    const int all[4] = {0, 0, d->bg_w, d->bg_h};
    uint8_t *ref;
    int k;
    if (!d->face.px) return;
    ref = check_buffer(d->bg_w, d->bg_h);
    memcpy(ref, d->bg_px, (size_t)d->bg_w * (size_t)d->bg_h * 4);
    for (k = 0; k < d->n_items; k++) {
        const FaceItem *it = &d->items[k];
        int sw = 0, sh = 0;
        const uint8_t *src = item_pixels(d, it, &sw, &sh);
        raster_item(ref, d->bg_w, d->bg_h, all, it, src, sw, sh, 0);
    }
    check_face(G_COUNT + (int)(d - g_digital), k_digital[d - g_digital], d->face.px, ref, d->bg_w, d->bg_h);
}

/* GPU path: the face reset to its picture, then the list. Direct3D 9 samples a pixel at its integer coordinates and GL
   at its centre: the quads move by half a pixel to land on the same texels (spec_aiguilles 7.2). */
static void digital_gpu(Digital *d) {
    int k;
    float mv[16];
    face_open(&d->face);
    gfx_mat_identity(mv);
    gfx_mat_translate(mv, 0.5f, 0.5f, 0.0f);
    gfx_basic_modelview(mv);
    for (k = 0; k < d->n_items; k++) {
        const FaceItem *it = &d->items[k];
        unsigned a = it->color >> 24, r = (it->color >> 16) & 255u, g = (it->color >> 8) & 255u, b = it->color & 255u;
        if (it->kind == FI_RECT) {
            glview_rect(it->x0, it->y0, it->x1 - it->x0, it->y1 - it->y0, RGBA8(r, g, b, a));
        } else if (it->kind == FI_FRAME) {
            glview_flush();
            gfx_blend(0);
            gfx_basic_alpha_test(0, 0.0f);
            glview_rect(it->x0, it->y0, it->x1 - it->x0, it->y1 - it->y0, RGBA8(r, g, b, a));
            glview_flush();
            gfx_blend(1);
            gfx_basic_alpha_test(GFX_GREATER, 0.0f);
        } else {
            unsigned tex = item_texture(d, it);
            if (tex) glview_draw_sub(tex, it->x0, it->y0, it->x1 - it->x0, it->y1 - it->y0, it->u0, it->v0, it->u1, it->v1, RGBA8(r, g, b, a));
        }
    }
    face_close();
    gfx_mat_identity(mv);
    gfx_basic_modelview(mv);
}

/* The pixels where this frame's list and the face's differ (the inks of the items that changed, old and new, inside
   the face): apart where they lie apart. */
static int list_changes(const Digital *d, RectList *l) {
    int i, n = d->n_items > d->n_drawn ? d->n_items : d->n_drawn, any = 0, b[4];
    l->n = 0;
    for (i = 0; i < n; i++) {
        if (i < d->n_items && i < d->n_drawn && !memcmp(&d->items[i], &d->drawn[i], sizeof(FaceItem))) continue;
        any = 1;
        if (i < d->n_drawn) {
            memcpy(b, d->ink_drawn[i], sizeof(b));
            rect_clip(b, d->bg_w, d->bg_h);
            rects_add(l, b);
        }
        if (i < d->n_items) {
            memcpy(b, d->ink[i], sizeof(b));
            rect_clip(b, d->bg_w, d->bg_h);
            rects_add(l, b);
        }
    }
    return any;
}

/* A display whose list changed: the GPU draws it all again; the CPU only the pixels that changed, rectangle by
   rectangle (the background put back there, then every item over them, each only over its ink). "faceold": the inks
   are the items' boxes (as before). 1 when the face was redrawn. */
static int digital_render(Digital *d) {
    RectList ch;
    int i, k, old = (face_test() & FACE_TEST_OLD) != 0, whole = !d->posted || d->serial != hud_art_serial();
    uint64_t ti = glview_now();
    if (whole) memset(g_ink, 0, sizeof(g_ink)); /* new pictures */
    for (k = 0; k < d->n_items; k++) {
        if (old) item_box(&d->items[k], d->ink[k]);
        /* Port: an item the face already shows, with the same pictures, reads the same texels: its ink is the one found
           then (measured on the console: the inks of every item of the three readouts found again at every frame cost
           up to 8 ms a frame, the composition itself 0.7). */
        else if (!whole && !(face_test() & FACE_TEST_INKS) && k < d->n_drawn && !memcmp(&d->items[k], &d->drawn[k], sizeof(FaceItem)))
            memcpy(d->ink[k], d->ink_drawn[k], sizeof(d->ink[k]));
        else item_ink(d, &d->items[k], d->ink[k]);
    }
    if (whole) {
        const int all[4] = {0, 0, d->bg_w, d->bg_h};
        ch.n = 0;
        rects_add(&ch, all);
    } else if (!list_changes(d, &ch)) {
        glview_time(GLT_FACE_INK, glview_now() - ti);
        return 0;
    }
    glview_time(GLT_FACE_INK, glview_now() - ti);
    if (d->face.gpu) {
        digital_gpu(d);
    } else {
        uint64_t tc = glview_now();
        int drawn = 0, copied = 0, neon = old ? 0 : pick_neon(PICK_ITEMS);
        for (i = 0; i < ch.n; i++) {
            const int *r = ch.r[i];
            face_restore(&d->face, d->bg_px, r);
            copied += (r[2] - r[0]) * (r[3] - r[1]);
            for (k = 0; k < d->n_items; k++) {
                const FaceItem *it = &d->items[k];
                const int *ink = d->ink[k];
                int sw = 0, sh = 0, c[4];
                const uint8_t *src;
                c[0] = r[0] > ink[0] ? r[0] : ink[0];
                c[1] = r[1] > ink[1] ? r[1] : ink[1];
                c[2] = r[2] < ink[2] ? r[2] : ink[2];
                c[3] = r[3] < ink[3] ? r[3] : ink[3];
                if (c[2] <= c[0] || c[3] <= c[1]) continue;
                src = item_pixels(d, it, &sw, &sh);
                drawn += raster_item(d->face.px, d->bg_w, d->bg_h, c, it, src, sw, sh, !old && neon);
            }
            face_changed(&d->face, r);
        }
        glview_count(GLC_FACE_DRAWN, drawn);
        glview_count(GLC_FACE_COPIED, copied);
        tc = glview_now() - tc;
        glview_time(GLT_FACE_COMPOSE, tc);
        if (!old && !whole) pick_done(PICK_ITEMS, tc, drawn);
        face_cost(G_COUNT + (int)(d - g_digital), k_digital[d - g_digital], tc, drawn);
        if (face_test() & FACE_TEST_CHECK) digital_check(d);
        face_flush(&d->face);
    }
    memcpy(d->drawn, d->items, sizeof(FaceItem) * (size_t)d->n_items);
    memcpy(d->ink_drawn, d->ink, sizeof(*d->ink) * (size_t)d->n_items);
    d->n_drawn = d->n_items;
    d->serial = hud_art_serial();
    d->posted = 1;
    return 1;
}

int cockpit_lcd_dump(const char *path) {
    const Digital *d = &g_digital[D_LCD];
    if (!d->bound || !d->face.px || d->bg_w < 1 || d->bg_h < 1) return 0;
    return tga_write(path, d->face.px, d->bg_w, d->bg_h);
}

int cockpit_lcd_trace(char *out, size_t cap) {
    if (!g_lcd_trace_on) {
        g_lcd_trace_on = 1;
        g_lcd_trace[0] = 0;
    }
    if (!g_lcd_trace[0]) return 0;
    str_copy(out, cap, g_lcd_trace);
    return 1;
}

int cockpit_report(char *out, size_t cap) {
    size_t n;
    int i, any = 0;
    snprintf(out, cap, "cockpit displays:");
    for (i = 0; i < D_COUNT; i++) {
        const Digital *d = &g_digital[i];
        if (!d->bound) continue;
        any = 1;
        n = strlen(out);
        snprintf(out + n, cap - n, " %s %s %dx%d font %s cell %dx%d scale %.2f,%.2f colour %08X %s;", k_digital[i], d->background,
                 d->bg_w, d->bg_h, d->font_name, d->font.cell_w, d->font.cell_h, d->scale[0], d->scale[1], digital_argb(d),
                 d->face.gpu ? "GPU" : d->face.mipped ? "CPU with mips" : "CPU one level");
    }
    if (!any) {
        n = strlen(out);
        snprintf(out + n, cap - n, " none");
    }
    /* The gauges bound, with the path of their faces. */
    for (i = 0; i < G_COUNT; i++) {
        const Gauge *g = &g_gauge[i];
        if (!g->bound) continue;
        n = strlen(out);
        snprintf(out + n, cap - n, " gauge %s %s (name %d) %dx%d %s range %g..%g at %g..%g deg%s;", k_prefix[i], g->tex_name, g->rank,
                 g->bg_w, g->bg_h, g->face.gpu ? "GPU" : g->face.mipped ? "CPU with mips" : "CPU one level", g->range[0], g->range[1],
                 g->range[2], g->range[3], g->clockwise ? "" : " anticlockwise");
    }
    if (g_refused[0]) {
        n = strlen(out);
        snprintf(out + n, cap - n, " not render targets:%s", g_refused);
    }
    full_report(out, cap);
    return 1;
}

/* Every frame the game resets each face to its file picture and draws the peak needle, then the needle (gauges), or
   the glyphs (readouts). A face whose needle quads land on the same pixels as last time, or whose text has not
   changed, would come out the same: it is left as it is (no change in the picture). On the CPU only the rectangle the
   old and new needles or texts cover is composed again. Outside any scene, before the 3D views. */
void cockpit_render(int inside) {
    static const float needle_uv[8] = {0, 0, 1, 0, 1, 1, 0, 1};
    static unsigned targets_epoch;
    uint64_t t0 = glview_now();
    int i, opened = 0;
    g_inside = inside;
    if (gfx_targets_epoch() != targets_epoch) {
        /* The targets' pictures lost (the PC's device made again: cleared): every face the GPU draws is drawn whole
           again, as the game draws them every frame; else a readout whose value stays (the place, the gear) stays
           black. */
        targets_epoch = gfx_targets_epoch();
        for (i = 0; i < G_COUNT; i++) {
            if (g_gauge[i].face.gpu) g_gauge[i].posted = 0;
        }
        for (i = 0; i < D_COUNT; i++) {
            if (g_digital[i].face.gpu) g_digital[i].posted = 0;
        }
    }
    for (i = 0; i < G_COUNT; i++) {
        Gauge *g = &g_gauge[i];
        float qn[8] = {0}, qp[8] = {0};
        if (!g->bound || !g->face.tex) continue;
        face_flush(&g->face);
        /* A scale whose top is not above 0: the game neither resets nor draws the face. */
        if (!(gauge_max(g) > 0)) continue;
        if (g->posted && !face_wanted(H_GAUGE(i, 0))) continue;
        /* The peak's quad has the needle's size, and neither is drawn without the needle's picture. */
        if (g->pk_px && g->nd_px && g->peak >= 0) needle_quad(g, g->nd_w, g->nd_h, g->range[0] + g->peak, qp);
        if (g->nd_px) needle_quad(g, g->nd_w, g->nd_h, g->value, qn);
        if (g->posted && !memcmp(qn, g->quad_n, sizeof(qn)) && !memcmp(qp, g->quad_p, sizeof(qp))) continue;
        if (g->face.gpu) {
            face_open(&g->face);
            opened = 1;
            if (g->pk.tex) glview_draw_quad(g->pk.tex, qp, needle_uv, RGBA8(255, 255, 255, 255));
            if (g->nd.tex) glview_draw_quad(g->nd.tex, qn, needle_uv, RGBA8(255, 255, 255, 255));
            face_close();
        } else if (face_test() & FACE_TEST_OLD) {
            /* The former composition: the box of the old and new quads, every pixel of each quad's box visited. */
            uint64_t tc = glview_now();
            int r[4] = {0, 0, 0, 0}, b[4], drawn = 0;
            if (!g->posted) {
                r[2] = g->bg_w;
                r[3] = g->bg_h;
            } else {
                quad_box(g->quad_n, b);
                rect_add(r, b);
                quad_box(g->quad_p, b);
                rect_add(r, b);
            }
            quad_box(qn, b);
            rect_add(r, b);
            quad_box(qp, b);
            rect_add(r, b);
            rect_clip(r, g->bg_w, g->bg_h);
            if (r[2] > r[0] && r[3] > r[1]) {
                face_restore(&g->face, g->bg_px, r);
                glview_count(GLC_FACE_COPIED, (r[2] - r[0]) * (r[3] - r[1]));
                if (g->pk_px) {
                    raster_quad_ref(g->face.px, g->bg_w, g->bg_h, r, qp, g->pk_px, g->pk_w, g->pk_h);
                    drawn += box_area(qp, r, g->bg_w, g->bg_h);
                }
                if (g->nd_px) {
                    raster_quad_ref(g->face.px, g->bg_w, g->bg_h, r, qn, g->nd_px, g->nd_w, g->nd_h);
                    drawn += box_area(qn, r, g->bg_w, g->bg_h);
                }
                glview_count(GLC_FACE_DRAWN, drawn);
                face_changed(&g->face, r);
            }
            tc = glview_now() - tc;
            glview_time(GLT_FACE_COMPOSE, tc);
            face_cost(i, k_prefix[i], tc, drawn);
            face_flush(&g->face);
        } else {
            uint64_t tc;
            int drawn, was_posted = g->posted;
            pick_neon(PICK_NEEDLES);
            tc = glview_now();
            drawn = gauge_compose(g, qn, qp);
            tc = glview_now() - tc;
            glview_time(GLT_FACE_COMPOSE, tc);
            pick_done(PICK_NEEDLES, tc, was_posted ? drawn : 0);
            face_cost(i, k_prefix[i], tc, drawn);
            face_flush(&g->face);
        }
        if (!g->face.gpu && (face_test() & FACE_TEST_CHECK)) gauge_check(g, i, qn, qp);
        memcpy(g->quad_n, qn, sizeof(qn));
        memcpy(g->quad_p, qp, sizeof(qp));
        g->posted = 1;
        glview_count(GLC_FACES, 1);
        prof_count(PROFC_UPLOADS, 1);
    }
    for (i = 0; i < D_COUNT; i++) {
        Digital *d = &g_digital[i];
        if (!d->bound || !d->face.tex) continue;
        face_flush(&d->face);
        if (d->posted && !face_wanted(H_DIGITAL + i)) continue;
        if (!digital_render(d)) continue;
        if (d->face.gpu) opened = 1;
        glview_count(GLC_FACES, 1);
        prof_count(PROFC_UPLOADS, 1);
    }
    if (opened) glview_target_bind(0, 0);
    glview_time(GLT_FACES, glview_now() - t0);
}

/* The rear view's target, made (or remade at a new size) and logged. It belongs to the essentials of the GPU memory
   budget. A cockpit whose MIRROR map has another size gets a new target; when that one finds no room the one in place
   stays (before: it was freed first, and the refused one asked for again at every frame, each try costing the probes
   of the GPU heaps: 16 to 37 ms a frame on the console). A refusal is asked again only for another size, or after 600
   frames. */
static int mirror_target(void) {
    static int refused_w, refused_h;
    static unsigned refused_frame;
    char line[200];
    GlTarget neu;
    int was, want_w = g_mirror_w, want_h = g_mirror_h;
    {
        /* Port choice (the game renders at the texture's size whatever it is): a target wider than the limit is halved
           both ways until it fits, its shape kept (the view's horizontal field comes from that shape). The limit is
           the screen's width rounded up to a power of two, 1024: the mirrors of a cockpit together span less than the
           960 pixels of the screen, so a wider band only adds texels the screen cannot show, and pixels the GPU must
           fill (a 2048 x 128 band is half a screen more to fill in every frame; MIRROR.BMP of the game is 1024 x 64).
           ~Rearview Target Limit="0" (rfvita_options.ini) keeps the game's size. */
        int limit = (int)port_value(PORT_REARVIEW_TARGET_LIMIT), n = hudw_mirror_eighths(), cap;
        while (limit >= 64 && want_w > limit && want_h > 16) {
            want_w /= 2;
            want_h /= 2;
        }
        /* Port choice ~HUD Widgets: the virtual mirror widget enlarged (hudwidgets.h) gets a target as many times
           larger, in eighths (x 1: the size above, to the pixel), up to 3 times and 4096 pixels across, and never past
           the limit above (the PS Vita's 1024: its mirror stays 1024 x 64). */
        cap = limit >= 64 && limit < 4096 ? limit : 4096;
        if (n > 8) {
            int w = want_w * n / 8 <= cap ? want_w * n / 8 : cap > want_w ? cap : want_w;
            want_h = (int)((long)want_h * w / want_w);
            want_w = w;
        }
    }
    if (g_mirror.fbo && g_mirror.w == want_w && g_mirror.h == want_h) return 1;
    if (refused_w == want_w && refused_h == want_h && glview_frame_number() - refused_frame < 600u) return g_mirror.fbo != 0;
    was = glview_mem_category(GLM_ESSENTIAL);
    /* a view of the world, shown in the world (GFX_TARGET_WORLD: the PC's ~Tone Mapping draws it in floating point) */
    if (!glview_target_create(&neu, want_w, want_h, GFX_TARGET_DEPTH | GFX_TARGET_WORLD)) {
        glview_mem_category(was);
        refused_w = want_w;
        refused_h = want_h;
        refused_frame = glview_frame_number();
        if (g_mirror.fbo) {
            snprintf(line, sizeof(line), "rear view target %dx%d: no room, the %dx%d one stays", want_w, want_h, g_mirror.w, g_mirror.h);
            glview_log(line);
        }
        return g_mirror.fbo != 0;
    }
    glview_mem_category(was);
    refused_w = refused_h = 0;
    if (g_mirror.fbo) glview_target_free(&g_mirror);
    g_mirror = neu;
    /* g7: a new map shows the game's fill until the rear view is drawn in it (spec_retros_cockpit 1.1). */
    g_mirror_fill = 1;
    /* Sampled wrapped like every material's map (Direct3D's default): the mirrors' UVs run outside 0..1 (rTrainer: u
       from -0.47 to 0.50, v from -1 to 0). Clamped, the console showed one stretched row and one texel. */
    gfx_tex_repeat(g_mirror.tex, 1);
    if (g_mirror.w > g_mirror_w)
        snprintf(line, sizeof(line), "rear view target %dx%d, wrapped (the texture MIRROR is %dx%d: the virtual mirror "
                 "widget enlarged, ~HUD Widgets)", g_mirror.w, g_mirror.h, g_mirror_w, g_mirror_h);
    else if (g_mirror.w != g_mirror_w)
        snprintf(line, sizeof(line), "rear view target %dx%d, wrapped (the texture MIRROR is %dx%d: ~Rearview Target Limit)",
                 g_mirror.w, g_mirror.h, g_mirror_w, g_mirror_h);
    else snprintf(line, sizeof(line), "rear view target %dx%d, wrapped", g_mirror.w, g_mirror.h);
    glview_log(line);
    return 1;
}

void cockpit_reserve_mirror(void) {
    /* Before a track and its cars are loaded: the rear view's target at its usual size (1024 x 64, MIRROR.BMP), so a
       heavy track or car never leaves it without room; and again once the player's car is in (race.c), for a texture
       MIRROR of another size, before the opponents load. The game's MIRROR.BMP is a target whatever Rearview says: it
       shows the game's fill while the rear view is off (spec_retros_cockpit 1.1). */
    mirror_target();
}

/* g7: the game's fill of the rear view's map (the address 0x00686B75 taken as a colour, alpha 0), once, when the map
   is made and when the rear view is switched off (spec_retros_cockpit 1.1). */
void cockpit_mirror_off(void) {
    g_mirror_fill = 1;
}

void cockpit_mirror_fill(void) {
    static const float grey[4] = {RV_CLEAR_R, RV_CLEAR_G, RV_CLEAR_B, 0.0f};
    if (!g_mirror_fill || !g_mirror.fbo) return;
    g_mirror_fill = 0;
    glview_target_bind(&g_mirror, 0);
    glview_ortho();
    gfx_clear(GFX_CLEAR_COLOR, grey);
    glview_target_bind(0, 0);
}

/* The rear view exists (spec_retros_cockpit 1.8): the scene's texture MIRROR registered as MIRROR.BMP, made a render
   target, and the SCN's REARVIEW view; whatever the cockpit of the car watched. */
static int mirror_exists(void) {
    return g_mtex.made && g_mtex.bmp && g_mtex.target && g_mtex.view;
}

void cockpit_mirror_scene(void) {
    memset(&g_mtex, 0, sizeof(g_mtex));
    g_mirror_w = 1024;
    g_mirror_h = 64;
}

void cockpit_mirror_view(void) {
    g_mtex.view = 1;
}

/* The registry's key of a stage's texture is its name cut at its last dot, without case: 1 for MIRROR. */
static int mirror_base(const char *name) {
    const char *dot = strrchr(name, '.');
    size_t n = dot ? (size_t)(dot - name) : strlen(name);
    return n == 6 && strncasecmp(name, "MIRROR", 6) == 0;
}

int cockpit_mirror_stage(const GmtStage *g) {
    /* Stages without a file (9 the power table, 14 the cube normaliser, 15 none) make no texture; an animated one is
       registered with 00 added, a stage flagged 0x100 under a name of its own (spec_materiaux_textures 1.2, 2.1). */
    if (!g || g->type == 9 || g->type == 14 || g->type == 15 || g->type == 99) return 0;
    if (g->frames > 1 || (g->flags & 0x100u)) return 0;
    return mirror_base(g->texture);
}

/* A DDS file in a DXTn format: a render target refuses it (spec_aiguilles 1.1, "CANNOT be a DXTn format"). */
static int dds_dxt(const uint8_t *data, size_t size) {
    return size >= 88 && memcmp(data, "DDS ", 4) == 0 && memcmp(data + 84, "DXT", 3) == 0;
}

/* The texture MIRROR a stage made (cockpit_mirror_note): its file, its material, its name's kind and its size (0: the
   size before kept). */
typedef struct MirrorMade {
    char file[80];
    const char *material;
    int bmp, target, w, h;
} MirrorMade;

/* The scene's MIRROR kept, on the main thread (the rear view reads it while the frames go on; a model loaded on the
   load thread may be the first to name it). */
static void mirror_keep(void *arg) {
    const MirrorMade *n = arg;
    char line[200];
    if (g_mtex.made) return;
    g_mtex.bmp = n->bmp;
    g_mtex.target = n->target;
    if (n->w) {
        g_mirror_w = n->w;
        g_mirror_h = n->h;
    }
    __atomic_store_n(&g_mtex.made, 1, __ATOMIC_RELEASE);
    snprintf(line, sizeof(line), "rear view: texture MIRROR made from %s of material %s (%s, %s render target, %dx%d)%s", n->file,
             n->material, g_mtex.bmp ? "MIRROR.BMP" : "not MIRROR.BMP: no rear view", g_mtex.target ? "a" : "not a", g_mirror_w,
             g_mirror_h, g_mtex.bmp && !g_mtex.target ? ": no rear view, the game's grey" : "");
    glview_log(line);
}

void cockpit_mirror_note(const GmtMaterial *m, const CockpitIo *io) {
    int s, end;
    MirrorMade made;
    if (__atomic_load_n(&g_mtex.made, __ATOMIC_ACQUIRE) || !m || m->level < 0 || m->level > 2) return;
    end = m->levels[m->level].first + m->levels[m->level].count;
    if (end > m->stage_count) end = m->stage_count;
    for (s = m->levels[m->level].first; s >= 0 && s < end; s++) {
        const GmtStage *g = &m->stages[s];
        const char *dot;
        char base[64], ext[16], file[80];
        uint8_t *data = 0;
        size_t size = 0;
        int target, dds = 0, k;
        Image img;
        if (!cockpit_mirror_stage(g)) continue;
        /* The texture is made here: <base>.DDS first, then the stage's own name with its extension in capitals (.BMP
           without one); registered under the name of the file loaded, in capitals. */
        target = (g->flags & GMT_STAGE_TARGET) && g->type != 4 && g->type != 10 && g->type != 11;
        dot = strrchr(g->texture, '.');
        str_copy(base, sizeof(base), g->texture);
        if (dot) base[dot - g->texture] = 0;
        str_copy(ext, sizeof(ext), dot ? dot : ".BMP");
        for (k = 0; ext[k]; k++) ext[k] = (char)toupper((unsigned char)ext[k]);
        if (!io || !io->read) return;
        snprintf(file, sizeof(file), "%s.DDS", base);
        if (io->read(file, &data, &size, io->ctx)) {
            dds = 1;
        } else {
            snprintf(file, sizeof(file), "%s%s", base, ext);
            if (!io->read(file, &data, &size, io->ctx)) {
                /* No file: the game's load fails and nothing is registered; a later stage tries again. */
                continue;
            }
        }
        if (target && dds && dds_dxt(data, size)) {
            free(data);
            continue;
        }
        memset(&made, 0, sizeof(made));
        str_copy(made.file, sizeof(made.file), file);
        made.material = m->name;
        made.bmp = !dds && strcmp(ext, ".BMP") == 0;
        made.target = target;
        memset(&img, 0, sizeof(img));
        if (image_decode(file, data, size, &img)) {
            /* The rear view renders at the texture's own size (spec_perf 1.2, 1.5; a target is never reduced). */
            if (img.width >= 8 && img.height >= 8 && img.width <= 2048 && img.height <= 2048) {
                made.w = img.width;
                made.h = img.height;
            }
            image_free(&img);
        }
        free(data);
        load_on_main("the scene's MIRROR kept", mirror_keep, &made);
        return;
    }
}

int cockpit_bind_mirror(void) {
    /* The scene's one texture, whatever car or set: set 0's handle. */
    return H_MIRROR;
}

void cockpit_mirror_drawing(int on) {
    g_mirror_drawing = on != 0;
}

unsigned cockpit_mirror_shown(unsigned tex) {
    if (!g_mtex.made || !g_mtex.bmp || !g_mirror.fbo) return tex;
    if (g_mirror_drawing && port_on(PORT_MIRROR_IN_MIRROR)) {
        /* PORT_MIRROR_IN_MIRROR: the map cannot be read while it is drawn into (the game's Direct3D reads it all the
           same, an undefined picture); the game's grey instead. */
        if (!g_mirror_grey.tex) {
            const uint8_t px[4] = {0x68, 0x6B, 0x75, 0xFF};
            g_mirror_grey = glview_upload_rgba(px, 1, 1, 1);
        }
        return g_mirror_grey.tex ? g_mirror_grey.tex : tex;
    }
    return g_mirror.tex;
}

/* g7: the rear view's map for the virtual mirrors (0 without the rear view, spec_retros_cockpit 1.8, 2.1). */
unsigned cockpit_mirror_tex(void) {
    return mirror_exists() && g_mirror.fbo ? g_mirror.tex : 0;
}

int cockpit_mirror(GlTarget **target, float pos[3]) {
    if (!mirror_exists()) return 0;
    if (!mirror_target()) return 0;
    if (g_mirror_given) {
        memcpy(pos, g_mirror_pos, sizeof(g_mirror_pos));
    } else {
        pos[0] = g_eye[0];
        pos[1] = g_eye[1] - 0.09f;
        pos[2] = g_eye[2] - 0.95f;
    }
    *target = &g_mirror;
    return 1;
}

int cockpit_has_mirror(void) {
    return mirror_exists();
}

void cockpit_mirror_clear(void) {
    /* The game's clear of the map is its grey fill (spec_retros_cockpit 1.1: the colour word 0x00686B75), done by
       cockpit_mirror_fill. */
    cockpit_mirror_off();
}

void cockpit_eyepoint(float out[3]) {
    memcpy(out, g_eye, sizeof(g_eye));
}
