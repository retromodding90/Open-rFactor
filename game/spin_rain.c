/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The rain on the car (rainfx.h): the survey of its parts, their exposure to the sky, the body's box, the driver's
   eye and the roof over the cockpit, the glass. */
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

static void rsv_reset(void) {
    g_rsv.made = g_rsv.open = g_rsv.glass_model = 0;
    g_rsv.cock_mean = 0.0f;
    g_rsv.roof = -1;
    g_rsv.eye_own = 0;
    g_rsv.n = 0;
}

static RsvGroup *rsv_group(int mat) {
    int i;
    for (i = 0; i < g_rsv.n; i++)
        if (g_rsv.g[i].mat == mat) return &g_rsv.g[i];
    if (g_rsv.n >= g_rsv.cap) {
        int c = g_rsv.cap ? g_rsv.cap * 2 : 64;
        RsvGroup *grown = realloc(g_rsv.g, (size_t)c * sizeof(RsvGroup));
        if (!grown) return 0;
        g_rsv.g = grown;
        g_rsv.cap = c;
    }
    memset(&g_rsv.g[g_rsv.n], 0, sizeof(RsvGroup));
    g_rsv.g[g_rsv.n].mat = mat;
    g_rsv.g[g_rsv.n].inside_only = 1;
    return &g_rsv.g[g_rsv.n++];
}

static void rain_survey_parts(const uint8_t *expo, const int *first) {
    float blo[3], bhi[3], mid;
    int p, t, v;
    rain_body_box(blo, bhi);
    mid = 0.5f * (blo[1] + bhi[1]);
    g_rsv.made = 1;
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        const SpinInstance *in = part->instance >= 0 && part->instance < g_inst_count ? &g_inst[part->instance] : 0;
        RsvGroup *g;
        float area = 0.0f, up = 0.0f, y = 0.0f;
        int top = 0, inside_only = in && in->show == SHOW_COCKPIT;
        if (part->scene || !part->verts || part->vcount <= 0 || part->icount <= 0 || part->lod_in > 0.0f) continue;
        g = rsv_group(part->mat);
        if (!g) return;
        for (t = 0; t + 2 < part->icount; t += 3) {
            const float *a = part->verts + (size_t)part->indices[t] * 8, *b = part->verts + (size_t)part->indices[t + 1] * 8,
                        *c = part->verts + (size_t)part->indices[t + 2] * 8;
            float e1[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, e2[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
            float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
            float s = 0.5f * sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            area += s;
            /* its facing up: the vertices' normals (the file's, outward), weighted by the triangle's area */
            up += s * (a[4] + b[4] + c[4]) / 3.0f;
        }
        for (v = 0; v < part->vcount; v++) {
            int e = expo[(size_t)(first[p] + v) * 2];
            y += part->verts[(size_t)v * 8 + 1];
            if (e > top) top = e;
            g->expo_sum += (float)e / 127.0f;
        }
        y /= (float)part->vcount;
        g->parts++;
        g->light |= part->rx_cls == GFX_RAIN_LIGHT;
        g->src = part->src_blend;
        g->dst = part->dst_blend;
        g->test = part->alpha_test;
        g->verts += part->vcount;
        g->area += area;
        g->inside_only &= inside_only;
        g->kind = g_rsv_mat && part->mat >= 0 && part->mat < g_rsv_mat_cap ? g_rsv_mat[part->mat].kind : -1;
        g->mod = g_rsv_mat && part->mat >= 0 && part->mat < g_rsv_mat_cap ? g_rsv_mat[part->mat].mod : 0;
        if (top == 0) {
            g->dry++;
            g->area_dry += area;
            /* an outside surface facing up over the body's middle, dry: the sky over it hidden by the model itself */
            if (!inside_only && area > 0.0f && up / area > 0.5f && y > mid) {
                float h = (y - blo[1]) / (bhi[1] - blo[1] > 1e-3f ? bhi[1] - blo[1] : 1e-3f);
                g->up_dry++;
                g->area_up_dry += area;
                if (h > g->up_h) g->up_h = h;
            }
        }
        if (part->dst_blend != GFX_ZERO && !part->corner && y > mid &&
            !(in && (strncasecmp(in->name, "WIPER", 5) == 0 || in->light != LIGHT_NONE))) {
            g->glass_cab++;
            g->unwrap += part->rg_at > 0;
        }
    }
}

/* The rain on the cars' lines of the race model just loaded; out its counts (0 when no exposure was made). */
int spin_rain_report(void (*log)(const char *line), const char *car, SpinRainSurvey *out) {
    char line[4096], roof[400];
    size_t n;
    int i, pass;
    memset(out, 0, sizeof(*out));
    if (!g_rsv.made) {
        snprintf(line, sizeof(line), "matrain   %s: no exposure made (~Rain Car Wetness off, or a renderer without the rain on the cars)", car);
        log(line);
        return 0;
    }
    out->made = 1;
    out->open = g_rsv.open;
    out->cock_mean = g_rsv.cock_mean;
    out->glass_model = g_rsv.glass_model;
    for (i = 0; i < g_rsv.n; i++) {
        const RsvGroup *g = &g_rsv.g[i];
        out->mats++;
        out->parts += g->parts;
        out->area += g->area;
        if (g->light) {
            out->light_mats++;
        } else if (g->kind <= 0) {
            out->none_mats++;
            out->none_area += g->area;
        } else if (g->kind == 2) {
            if (g->mod) out->over_mod_mats++;
            else out->over_unlit_mats++;
            out->over_area += g->area;
        } else {
            out->own_mats++;
        }
        if (g->inside_only) out->dry_in_parts += g->dry;
        else {
            out->dry_out_parts += g->dry;
            out->dry_out_area += g->area_dry;
        }
        out->dry_up_parts += g->up_dry;
        out->dry_up_area += g->area_up_dry;
        out->glass_parts += g->glass_cab;
        out->glass_water += g->unwrap;
        if (g->glass_cab && g->kind == 2 && g->mod) out->glass_mod += g->unwrap;
    }
    /* the sky over the driver's eye (rain_roof_over_cockpit; sought when the view's parts see the sky, with the
       windscreen's water) */
    if (g_rsv.roof >= 0) {
        char reach[120];
        if (g_rsv.sky.shell)
            snprintf(reach, sizeof(reach), ", beyond a shell around the eye (every direction met within %.2f m; %d counting it)",
                     (double)g_rsv.sky.reach, g_rsv.sky.cover_all);
        else if (g_rsv.sky.reach >= 0.0f)
            snprintf(reach, sizeof(reach), " (every direction down to the horizon met within %.2f m)", (double)g_rsv.sky.reach);
        else
            snprintf(reach, sizeof(reach), " (a direction down to the horizon meets nothing)");
        snprintf(roof, sizeof(roof), "; the sky over the driver's eye (%.2f %.2f %.2f, %s) covered in %d of %d directions within 30 "
                 "degrees of the vertical%s", (double)g_rsv.eye[0], (double)g_rsv.eye[1], (double)g_rsv.eye[2],
                 g_rsv.eye_own ? "its cockpit camera's" : "the wheels' centre + 0.75 m", g_rsv.sky.cover, ROOF_CONE, reach);
    } else
        roof[0] = 0;
    snprintf(line, sizeof(line),
             "matrain   %s: %d materials, %d parts of its nearest level, %.2f m2; lights (a lamp's glow, a part adding its light: no "
             "water) %d; by their programs: their own %d, the rain drawn over them %d (a mod's shader %d, the port's unlit %d; %.2f m2), "
             "none %d (%.2f m2); dry by their exposure: outside %d parts "
             "(%.2f m2, facing up over the body's middle %d, %.2f m2), the cockpit's view only %d; the cockpit %s (its view's mean "
             "exposure %.2f%s); the cabin's glass %d parts, %d with the windscreen's water (%d drawn by a mod's shader)%s",
             car, out->mats, out->parts, out->area, out->light_mats, out->own_mats, out->over_mod_mats + out->over_unlit_mats, out->over_mod_mats,
             out->over_unlit_mats, out->over_area, out->none_mats, out->none_area, out->dry_out_parts, out->dry_out_area, out->dry_up_parts,
             out->dry_up_area, out->dry_in_parts, out->open ? "open" : "closed", out->cock_mean, roof, out->glass_parts, out->glass_water,
             out->glass_mod, port_on(PORT_RAIN_WINDSCREEN) && !out->glass_model ? "; no glass's unwrap" : "");
    log(line);
    /* the materials of each cause */
    for (pass = 0; pass < 4; pass++) {
        static const char *const head[4] = {"no rain (no program, or one that reads none)", "the rain drawn over them",
                                            "outside, facing up over the body's middle, dry by their exposure", "the cabin's glass without the windscreen's water"};
        int k = 0;
        n = (size_t)snprintf(line, sizeof(line), "matrain   %s: %s:", car, head[pass]);
        for (i = 0; i < g_rsv.n && n + 120 < sizeof(line); i++) {
            const RsvGroup *g = &g_rsv.g[i];
            const RsvMat *m = g->mat >= 0 && g->mat < g_rsv_mat_cap ? &g_rsv_mat[g->mat] : 0;
            int in = pass == 0   ? !g->light && g->kind <= 0
                     : pass == 1 ? !g->light && g->kind == 2
                     : pass == 2 ? g->up_dry > 0
                                 : port_on(PORT_RAIN_WINDSCREEN) && g->glass_cab > g->unwrap;
            if (!in) continue;
            k++;
            n += (size_t)snprintf(line + n, sizeof(line) - n, " %s (%s%s, %d parts, %.2f m2, %s %d/%d%s, exposure %.2f", m ? m->name : "?",
                                  m ? m->drawn : "?", g->mod ? ", a mod's" : "", pass == 3 ? g->glass_cab - g->unwrap : g->parts,
                                  pass == 2 ? g->area_up_dry : g->area, g->dst == GFX_ZERO ? "opaque" : "blended", g->src, g->dst,
                                  g->test ? ", tested" : "", g->verts ? g->expo_sum / (float)g->verts : 0.0f);
            if (pass == 2 && n < sizeof(line)) n += (size_t)snprintf(line + n, sizeof(line) - n, ", the highest at %.2f of the body's height", g->up_h);
            if (n < sizeof(line)) n += (size_t)snprintf(line + n, sizeof(line) - n, "%s)", g->inside_only ? ", the cockpit's view only" : "");
        }
        if (k) log(line);
    }
    return 1;
}

/* The port's rain on the cars (rainfx.h rainfx_expo_model, ~Rain Car Wetness, read at the load): the model's parts
   with their vertices, the occluding ones its opaque parts of the nearest level of detail; the heat of its wheels (each
   tyre's box centre, 0.3 x 0.5 x 0.5 m, 0.5) and of its exhausts (BACKFIRE's meshes: an ellipsoid of 0.3 x 0.3 x 0.6 m
   reaching 0.3 m forward of their centre, a sphere of 0.15 m at it, 0.5 each); each part's class: a tyre rough, a
   blended part glass, the rest paint. The glass shelters the parts the cockpit's view draws (the cockpit's model, the
   steering wheel...), not the outside's. With ~Rain Windscreen, the glass's unwrap (rain_glass_prepare). */
static void rain_glass_prepare(const char *veh_path, const char *name, const uint8_t *expo, const int *expo_first);

void rain_expo_prepare(const char *veh_path) {
    RainExpoPart *pp;
    RainExpoIn in;
    uint8_t *expo = 0;
    int *first, p, k, c;
    float lo[5][3], hi[5][3];
    int has[5] = {0, 0, 0, 0, 0};
    GlTex t;
    const char *slash = strrchr(veh_path, '/');
    if (g_m->rx_tex) {
        gfx_tex_free(g_m->rx_tex);
        g_m->rx_tex = 0;
    }
    if (g_m->rg) {
        rainfx_glass_free(g_m->rg);
        g_m->rg = 0;
    }
    rainfx_drips_model_free(g_m->rd);
    g_m->rd = 0;
    g_m->rg_own_done = g_m->rg_own_n = 0;
    for (p = 0; p < g_part_count; p++) g_parts[p].rx_at = g_parts[p].rg_at = 0;
    rsv_reset();
    if (!load_port_on(PORT_RAIN_CAR_WET) || !gfx_rain_able() || g_part_count <= 0) return;
    pp = calloc((size_t)g_part_count, sizeof(*pp));
    first = calloc((size_t)g_part_count, sizeof(*first));
    if (!pp || !first) {
        free(pp);
        free(first);
        return;
    }
    memset(&in, 0, sizeof(in));
    memset(lo, 0, sizeof(lo));
    memset(hi, 0, sizeof(hi));
    memset(g_m->rx_wheel, 0, sizeof(g_m->rx_wheel));
    for (k = 0; k < 3; k++) {
        g_m->rx_lo[k] = 1e30f;
        g_m->rx_hi[k] = -1e30f;
    }
    for (p = 0; p < g_part_count; p++) {
        SpinPart *part = &g_parts[p];
        int b = -1, v;
        if (part->scene || !part->verts || part->vcount <= 0 || part->icount <= 0) continue;
        if (part->lod_in <= 0.0f)
            for (v = 0; v < part->vcount; v++)
                for (k = 0; k < 3; k++) {
                    float x = part->verts[(size_t)v * 8 + k];
                    if (x < g_m->rx_lo[k]) g_m->rx_lo[k] = x;
                    if (x > g_m->rx_hi[k]) g_m->rx_hi[k] = x;
                }
        pp[p].verts = part->verts;
        pp[p].vcount = part->vcount;
        pp[p].idx = part->indices;
        pp[p].icount = part->icount;
        /* (a mesh never drawn, the collision hull, is neither a roof nor a glass) */
        pp[p].occluder = part->dst_blend == GFX_ZERO && part->lod_in <= 0.0f && part_drawn(part);
        pp[p].glass = part->dst_blend != GFX_ZERO && part->lod_in <= 0.0f && part_drawn(part);
        pp[p].inside = part->instance >= 0 && part->instance < g_inst_count && (g_inst[part->instance].show & SHOW_COCKPIT);
        pp[p].wheel = part->corner >= 1 && part->corner <= 4;
        /* a lamp's glow (a blended part of an instance the game switches as a light) or a part blended by adding its
           light (its destination's factor one: a flare, a glare) is light, not a surface: no water on it */
        part->rx_cls = (uint8_t)(part->corner >= 1 && part->corner <= 4 ? GFX_RAIN_ROUGH
                                 : part->dst_blend == GFX_ONE ||
                                         (part->dst_blend != GFX_ZERO && part->instance >= 0 && part->instance < g_inst_count && g_inst[part->instance].light != LIGHT_NONE)
                                     ? GFX_RAIN_LIGHT
                                 : part->dst_blend != GFX_ZERO ? GFX_RAIN_GLASS
                                                               : GFX_RAIN_PAINT);
        if (part->corner >= 1 && part->corner <= 4 && part->lod_in <= 0.0f) b = part->corner - 1;
        else if (part->instance >= 0 && part->instance < g_inst_count && g_inst[part->instance].backfire) b = 4;
        if (b < 0) continue;
        for (v = 0; v < part->vcount; v++) {
            for (k = 0; k < 3; k++) {
                float x = part->verts[(size_t)v * 8 + k];
                if (!has[b] || x < lo[b][k]) lo[b][k] = x;
                if (!has[b] || x > hi[b][k]) hi[b][k] = x;
            }
            has[b] = 1;
        }
    }
    for (c = 0; c < 4; c++) {
        static const float r[3] = {0.3f, 0.5f, 0.5f};
        if (!has[c]) continue;
        for (k = 0; k < 3; k++) {
            in.heat[in.nheat][k] = g_m->rx_wheel[c][k] = 0.5f * (lo[c][k] + hi[c][k]);
            in.heat[in.nheat][3 + k] = r[k];
        }
        in.heat[in.nheat++][6] = 0.5f;
    }
    if (has[4]) {
        for (k = 0; k < 3; k++) in.heat[in.nheat][k] = in.heat[in.nheat + 1][k] = 0.5f * (lo[4][k] + hi[4][k]);
        /* (forward is -z in the car's frame) */
        in.heat[in.nheat][2] -= 0.3f;
        in.heat[in.nheat][3] = 0.3f;
        in.heat[in.nheat][4] = 0.3f;
        in.heat[in.nheat][5] = 0.6f;
        in.heat[in.nheat++][6] = 0.5f;
        for (k = 3; k < 6; k++) in.heat[in.nheat][k] = 0.15f;
        in.heat[in.nheat++][6] = 0.5f;
    }
    in.name = slash ? slash + 1 : veh_path;
    in.parts = pp;
    in.nparts = g_part_count;
    /* (the rain survey is a test tool of the main thread's loads) */
    in.keep = port_on(PORT_RAIN_WINDSCREEN) || (g_rsv_on && !load_thread()) ? &expo : 0;
    t = rainfx_expo_model(&in, first);
    if (t.tex) {
        g_m->rx_tex = t.tex;
        for (p = 0; p < g_part_count; p++)
            if (pp[p].verts) g_parts[p].rx_at = first[p] + 1;
        if (expo && port_on(PORT_RAIN_WINDSCREEN)) rain_glass_prepare(veh_path, in.name, expo, first);
        if (expo && g_rsv_on && !load_thread()) rain_survey_parts(expo, first);
        /* ~Rain Car Drips: its drops' sources, its wheels (each tyre's box: its centre, half its height) */
        {
            float wh[4][4];
            memset(wh, 0, sizeof(wh));
            for (c = 0; c < 4; c++) {
                if (!has[c]) continue;
                for (k = 0; k < 3; k++) wh[c][k] = 0.5f * (lo[c][k] + hi[c][k]);
                wh[c][3] = 0.5f * (hi[c][1] - lo[c][1]);
            }
            g_m->rd = rainfx_drips_model(&in, (const float(*)[4])wh, g_m->rx_lo[1]);
        }
    }
    free(expo);
    free(pp);
    free(first);
}

/* The body's box for rain_glass_prepare: along each axis its nearest level's vertices from the 0.1 % lowest to the 0.1 %
   highest, 5 cm wider each way (within the whole box), so that a stray piece of a mod (the Golf of Shift_Street: a
   triangle 4 m up in its cockpit) moves neither the middle of its height (its windows are told by it) nor the centre
   its glass's outward side is taken from (rainfx_glass_model: lifted 1.9 m, the windscreen's outside turned in, no
   drop landed). */
void rain_body_box(float lo[3], float hi[3]) {
    enum { BINS = 1024 };
    static unsigned hist[3][BINS];
    float y0[3], span[3];
    size_t total = 0, cut, run;
    int p, v, b, k;
    memset(hist, 0, sizeof(hist));
    for (k = 0; k < 3; k++) {
        lo[k] = g_m->rx_lo[k];
        hi[k] = g_m->rx_hi[k];
        y0[k] = lo[k];
        span[k] = hi[k] - lo[k];
        if (!(span[k] > 0.0f)) return;
    }
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        if (part->scene || !part->verts || part->vcount <= 0 || part->icount <= 0 || part->lod_in > 0.0f) continue;
        for (v = 0; v < part->vcount; v++) {
            for (k = 0; k < 3; k++) {
                b = (int)((part->verts[(size_t)v * 8 + k] - y0[k]) / span[k] * (float)BINS);
                hist[k][b < 0 ? 0 : b >= BINS ? BINS - 1 : b]++;
            }
            total++;
        }
    }
    cut = total / 1000;
    for (k = 0; k < 3; k++) {
        float l = lo[k], h = hi[k];
        for (b = 0, run = 0; b < BINS; b++) {
            run += hist[k][b];
            if (run > cut) {
                l = y0[k] + span[k] * (float)b / (float)BINS - 0.05f;
                break;
            }
        }
        for (b = BINS - 1, run = 0; b >= 0; b--) {
            run += hist[k][b];
            if (run > cut) {
                h = y0[k] + span[k] * (float)(b + 1) / (float)BINS + 0.05f;
                break;
            }
        }
        lo[k] = l > lo[k] ? l : lo[k];
        hi[k] = h < hi[k] ? h : hi[k];
    }
}

/* The driver's eye for the sky over the driver (rain_roof_over_cockpit), in the car's frame where the game draws it: the
   cockpit camera's at rest (race_cameras.c race_vehicle_eye: the cockpit info's Eyepoint plus the COCKPIT camera's
   PositionOffset); a vehicle that gives neither, the game's base point without a cockpit file: the centre of its wheels
   (the tyres' boxes) + (0, 0.75, 0) (spec_cameras 4.1). 1 when the eye is the vehicle's own. */
static int rain_driver_eye(const char *veh_path, float eye[3]) {
    int c, k, n = 0;
    const BodyAsk *a = fill_ask();
    if (a && a->main_read) {
        /* read when the model was asked for (body_ask_main_reads): the cameras' files are the main thread's */
        memcpy(eye, a->eye, sizeof(a->eye));
        if (a->eye_own) return 1;
    } else if (race_vehicle_eye(veh_path, g_body_load != 0, eye)) {
        return 1;
    }
    eye[0] = eye[1] = eye[2] = 0.0f;
    for (c = 0; c < 4; c++) {
        if (!g_wheel_found[c]) continue;
        for (k = 0; k < 3; k++) eye[k] += g_m->wheel_centre[c][k];
        n++;
    }
    for (k = 0; k < 3 && n > 0; k++) eye[k] /= (float)n;
    eye[1] += 0.75f;
    return 0;
}

/* The sky over the driver (rain_glass_prepare): directions from the driver's eye (rain_driver_eye) every 7.5 degrees
   from the vertical down to the horizon, rings of 1, 6, 12 ... 72 (469 directions; the first 61 lie within 30 degrees
   of the vertical), each meeting the triangles of the body's nearest level (opaque or glass) above the eye; each part
   laid out where the game draws it (SpinPart.lay: the eye's frame), none of a wheel's corner (its tyre, its spindle) or
   of the driver's own instances (HELMET, BODY or DRIVER, ARMS). A roof covers the sky over the driver: three quarters
   or more of the 61 directions within 30 degrees meet the body (a closed car's roof and windows: all of them; a
   windscreen's frame ahead of the eye, a roll hoop or an airbox: half of them at most). The eye inside a shell, every
   direction down to the horizon met within ROOF_SHELL of it: the head the camera sits in, modelled with the body or the
   cockpit but not as the game's driver, or a piece of the body around a camera set behind the driver; its surfaces are
   no roof, which is sought beyond them: a surface farther than the farthest of the directions' nearest ones, or one of
   a mesh that does not close every direction within ROOF_SHELL by itself (the shell's meshes: those that do). */
static void rain_roof_over_cockpit(const float eye[3], RoofSky *out) {
    float dir[ROOF_DIRS][3], near_t[ROOF_DIRS], far_t[ROOF_CONE], mesh_t[ROOF_DIRS];
    uint8_t other[ROOF_CONE]; /* met by a mesh that is not a shell by itself */
    int ring, a, p, t, j, k, d, nd = 0, mesh_at = -1;
    for (ring = 0; ring < ROOF_RINGS; ring++) {
        int m = ring ? 6 * ring : 1;
        float th = (float)ring * 7.5f * (3.14159265f / 180.0f);
        for (a = 0; a < m && nd < ROOF_DIRS; a++) {
            float ph = 6.2831853f * ((float)a + 0.5f * (float)(ring & 1)) / (float)m;
            dir[nd][0] = sinf(th) * cosf(ph);
            dir[nd][1] = cosf(th);
            dir[nd][2] = sinf(th) * sinf(ph);
            if (nd < ROOF_CONE) {
                far_t[nd] = 0.0f;
                other[nd] = 0;
            }
            near_t[nd++] = 1e30f;
        }
    }
    /* a mesh's parts follow each other (adopt_mesh): each mesh's nearest surfaces, then whether it closes every
       direction by itself */
    for (p = 0; p <= g_part_count; p++) {
        const SpinPart *part = p < g_part_count ? &g_parts[p] : 0;
        const float *l;
        if (mesh_at >= 0 && (!part || part->instance != g_parts[mesh_at].instance || part->mesh_no != g_parts[mesh_at].mesh_no)) {
            int closes = 1;
            for (d = 0; d < nd && closes; d++) closes = mesh_t[d] <= ROOF_SHELL;
            for (d = 0; d < ROOF_CONE && !closes; d++) other[d] |= mesh_t[d] < 1e29f;
            mesh_at = -1;
        }
        if (!part) break;
        if (part->scene || !part->verts || part->vcount <= 0 || part->icount <= 0 || part->lod_in > 0.0f || part->corner) continue;
        if (!part_drawn(part)) continue;
        if (part->instance >= 0 && part->instance < g_inst_count && g_inst[part->instance].driver) continue;
        if (mesh_at < 0) {
            mesh_at = p;
            for (d = 0; d < nd; d++) mesh_t[d] = 1e30f;
        }
        l = part->lay > 0 && part->lay <= g_m->lay_n ? g_m->lay[part->lay - 1] : 0;
        for (t = 0; t + 2 < part->icount; t += 3) {
            float v[3][3], e1[3], e2[3], s[3];
            for (j = 0; j < 3; j++) {
                const float *q = part->verts + (size_t)part->indices[t + j] * 8;
                /* (the layout's rows: v' = v A + t), from the eye */
                for (k = 0; k < 3; k++) v[j][k] = (l ? q[0] * l[k] + q[1] * l[3 + k] + q[2] * l[6 + k] + l[9 + k] : q[k]) - eye[k];
            }
            if (v[0][1] < 0.0f && v[1][1] < 0.0f && v[2][1] < 0.0f) continue;
            for (k = 0; k < 3; k++) {
                e1[k] = v[1][k] - v[0][k];
                e2[k] = v[2][k] - v[0][k];
                s[k] = -v[0][k];
            }
            /* each direction against the triangle (Moller and Trumbore, 1997) */
            for (d = 0; d < nd; d++) {
                const float *D = dir[d];
                float h[3], q[3], det, f, u, w, dist;
                h[0] = D[1] * e2[2] - D[2] * e2[1];
                h[1] = D[2] * e2[0] - D[0] * e2[2];
                h[2] = D[0] * e2[1] - D[1] * e2[0];
                det = e1[0] * h[0] + e1[1] * h[1] + e1[2] * h[2];
                if (fabsf(det) < 1e-12f) continue;
                f = 1.0f / det;
                u = f * (s[0] * h[0] + s[1] * h[1] + s[2] * h[2]);
                if (u < 0.0f || u > 1.0f) continue;
                q[0] = s[1] * e1[2] - s[2] * e1[1];
                q[1] = s[2] * e1[0] - s[0] * e1[2];
                q[2] = s[0] * e1[1] - s[1] * e1[0];
                w = f * (D[0] * q[0] + D[1] * q[1] + D[2] * q[2]);
                if (w < 0.0f || u + w > 1.0f) continue;
                dist = f * (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]);
                if (dist <= 0.0f) continue;
                if (dist < near_t[d]) near_t[d] = dist;
                if (dist < mesh_t[d]) mesh_t[d] = dist;
                if (d < ROOF_CONE && dist > far_t[d]) far_t[d] = dist;
            }
        }
    }
    out->cover = out->cover_all = 0;
    out->shell = 1;
    out->reach = 0.0f;
    for (d = 0; d < nd; d++) {
        if (near_t[d] > ROOF_SHELL) out->shell = 0;
        if (out->reach >= 0.0f) out->reach = near_t[d] < 1e29f ? (near_t[d] > out->reach ? near_t[d] : out->reach) : -1.0f;
    }
    /* in a shell, a direction meets the roof when it meets a surface beyond the shell's farthest one or a mesh that is
       not a shell by itself */
    for (d = 0; d < ROOF_CONE; d++) {
        out->cover_all += near_t[d] < 1e29f;
        out->cover += out->shell ? far_t[d] > out->reach || other[d] : near_t[d] < 1e29f;
    }
}

/* ~Rain Windscreen (rainfx.h rainfx_glass_model): the glass the water lives on, the model's blended parts of its
   nearest level of detail whose middle stands above half its body's height (the cabin's windows; the lamps' covers
   below keep the drops of ~Rain Car Drops), not a wheel's, a wiper's or a lamp's (an instance the game switches as a
   light: its glow's quads are blended too); the cockpit's view's parts marked. An open
   cockpit: the opaque parts drawn in that view (its model, the steering wheel...) under the open sky, their mean
   exposure over 0.25 (a closed one's inside sees none: the glass and the roof shelter it), and no roof over the
   driver (rain_roof_over_cockpit). The body's box: rain_body_box. */
/* The port's own finding of the rain's glass (rain_glass_prepare): a blended part of the nearest level of detail, not a
   wheel's, a wiper's or a lamp's (an instance the game switches as a light), its middle above mid (half the body's
   height). A part is the unit: one primitive of a mesh (its faces of one material), taken or left whole. */
int glass_auto(const SpinPart *part, float mid) {
    float y = 0.0f;
    int v;
    if (part->dst_blend == GFX_ZERO || part->lod_in > 0.0f || !part_drawn(part) || part->corner || part->vcount <= 0)
        return 0;
    if (part->instance >= 0 && part->instance < g_inst_count &&
        (strncasecmp(g_inst[part->instance].name, "WIPER", 5) == 0 || g_inst[part->instance].light != LIGHT_NONE))
        return 0;
    for (v = 0; v < part->vcount; v++) y += part->verts[(size_t)v * 8 + 1];
    return y / (float)part->vcount > mid;
}

/* A part a wiper file's [Glass] may give the rain (the wiper tool's Glass step lists them): blended, of the nearest
   level of detail, not a wheel's nor a blade's (a wiper's instance, a piece a wiper file detached). */
int glass_candidate(const SpinPart *part) {
    if (part->scene || !part->verts || part->vcount <= 0 || part->icount <= 0 || part->dst_blend == GFX_ZERO || part->lod_in > 0.0f || part->corner ||
        part->wt_blade || !part_drawn(part))
        return 0;
    return !(part->instance >= 0 && part->instance < g_inst_count &&
             (strncasecmp(g_inst[part->instance].name, "WIPER", 5) == 0 || wslot_of_name(g_inst[part->instance].name) >= 0));
}

static void rain_glass_prepare(const char *veh_path, const char *name, const uint8_t *expo, const int *expo_first) {
    RainGlassPart *gp;
    RainGlassIn in;
    int *gfirst, *map, p, n = 0, k, cock_n = 0, open = 0, hand = 0;
    float blo[3], bhi[3], mid;
    double cock = 0.0;
    rain_body_box(blo, bhi);
    mid = 0.5f * (blo[1] + bhi[1]);
    gp = calloc((size_t)g_part_count, sizeof(*gp));
    gfirst = calloc((size_t)g_part_count, sizeof(*gfirst));
    map = calloc((size_t)g_part_count, sizeof(*map));
    if (!gp || !gfirst || !map) {
        free(gp);
        free(gfirst);
        free(map);
        return;
    }
    memset(&in, 0, sizeof(in));
    for (p = 0; p < g_part_count; p++) {
        SpinPart *part = &g_parts[p];
        int inside = part->instance >= 0 && part->instance < g_inst_count && (g_inst[part->instance].show & SHOW_COCKPIT), v;
        if (part->scene || !part->verts || part->vcount <= 0 || part->icount <= 0) continue;
        if (inside && part->dst_blend == GFX_ZERO && part->lod_in <= 0.0f) {
            for (v = 0; v < part->vcount; v++) cock += expo[(size_t)(expo_first[p] + v) * 2];
            cock_n += part->vcount;
        }
        /* the wiper file's [Glass] first (a part left dry; one given the rain among the transparent ones), else the
           port's own finding */
        if (part->wf_glass == 2) {
            hand++;
            continue;
        }
        if (part->wf_glass == 1 && glass_candidate(part)) hand++;
        else if (!glass_auto(part, mid)) continue;
        gp[n].verts = part->verts;
        gp[n].vcount = part->vcount;
        gp[n].idx = part->indices;
        gp[n].icount = part->icount;
        gp[n].inside = inside;
        gp[n].expo_first = expo_first[p];
        map[n++] = p;
    }
    /* open: its view's parts under the open sky and no roof over the driver (rain_roof_over_cockpit) */
    if (cock_n > 0 && cock / (127.0 * cock_n) > 0.25) {
        float eye[3];
        RoofSky sky;
        int own = rain_driver_eye(veh_path, eye);
        rain_roof_over_cockpit(eye, &sky);
        open = sky.cover * 4 < ROOF_CONE * 3;
        g_rsv.sky = sky;
        g_rsv.roof = 1;
        g_rsv.eye_own = own;
        memcpy(g_rsv.eye, eye, sizeof(eye));
        v3_copy(in.eye, eye);
    }
    if (n > 0) {
        in.name = name;
        in.parts = gp;
        in.nparts = n;
        in.expo = expo;
        for (k = 0; k < 3; k++) {
            in.lo[k] = blo[k];
            in.hi[k] = bhi[k];
        }
        in.open = open;
        g_m->rg = rainfx_glass_model(&in, gfirst);
        if (g_m->rg)
            for (k = 0; k < n; k++)
                if (gfirst[k] >= 0) {
                    SpinPart *part = &g_parts[map[k]];
                    part->rg_at = gfirst[k] + 1;
                    part->rg_over = part->src_blend == GFX_SRC_ALPHA && part->dst_blend == GFX_INV_SRC_ALPHA;
                }
    }
    if (hand) {
        char line[200];
        snprintf(line, sizeof(line), "rain on the cars: %s: %d part(s) of its glass chosen by its wiper file's [Glass]", name, hand);
        glview_log(line);
    }
    /* (the survey: matsurvey with "matrain", spin_rain_report) */
    g_rsv.open = open;
    g_rsv.cock_mean = cock_n > 0 ? (float)(cock / (127.0 * cock_n)) : 0.0f;
    g_rsv.glass_model = g_m->rg != 0;
    free(gp);
    free(gfirst);
    free(map);
}
