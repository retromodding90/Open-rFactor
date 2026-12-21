/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The port's dynamic sun shadows (~Dynamic Shadows): the cascades from the sun, their casters kept, and what every
   view's programs read of the sun and of the scene's light. */
#include "track.h"
#include "cockpit.h"
#include "common.h"
#include "crew.h"
#include "hash.h"
#include "mat4.h"
#include "matreg.h"
#include "image.h"
#include "physics.h"
#include "prof.h"

#include "fsutil.h"
#include "gamerand.h"
#include "glview.h"
#include "gmt.h"
#include "hat.h"
#include "lights.h"
#include "loadbar.h"
#include "mas.h"
#include "modfs.h"
#include "objects.h"
#include "omni.h"
#include "occl.h"
#include "particles.h"
#include "plat.h"
#include "movie.h"
#include "nethash.h"
#include "port.h"
#include "rainfx.h"
#include "rfm.h"
#include "settings.h"
#include "shaders.h"
#include "shadows.h"
#include "simthread.h"
#include "sky.h"
#include "spots.h"
#include "spin.h"
#include "pylon.h"
#include "texanim.h"
#include "water.h"

#include <ctype.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <strings.h>

#include "track_internal.h"

/* ---- the port's dynamic sun shadows (~Dynamic Shadows; PORTING "Dynamic sun shadows, cloud shadows and raindrops (the
   port's own)") ----
   Once a frame, before the main view: GFX_SUN_CASCADES orthographic maps from the sun, each about the main view's eye
   (a sphere of its reach: every direction of the view and of its side views is covered, and turning the camera
   changes nothing). Each map's texels lie on a lattice of the sun's plane that stays put in the world (Valient,
   "Stable Rendering of Cascaded Shadow Maps", ShaderX6, 2008; Microsoft, "Common Techniques to Improve Shadow Depth
   Maps"): its centre moves only by whole texels, and the lattice is anchored near the eye rather than at the world's
   origin, so that the sun turning with the hour turns it about the eye (a point of the map slides by its distance to
   the eye times the turn: 0.0025 texel a frame at most at the game's pace and 60 frames a second, where it slid 0.15
   texel a frame a kilometre from the origin), and the shadows' edges neither crawl nor shimmer when the camera, the
   car or the hour moves. Each is drawn
   at every frame with the track's opaque and alpha-tested lots, its free objects, the pit crew and the cars of the
   main view (race.c), culled by the map's box (its four sides and its side away from the sun; toward the sun the
   casters are taken as far as the hills), at the main view's LOD. The main view's programs then read them
   (gfx_sun_shadow_set). */
SunShadows g_sun;

/* The casters' reach toward the sun beyond a cascade's sphere (m): the hills and the tall buildings far away. */
#define SUN_REACH 4000.0f

int sun_cascades_made(void) {
    return g_sun.made > 0;
}

int track_sun_shadows_on(void) {
    return g_scene_loaded && port_on(PORT_DYNAMIC_SHADOWS) && g_sun.made >= 0;
}

/* m = OpenGL's glOrtho(l, r, b, t, n, f), column-major. */
void ortho_matrix(float l, float r, float b, float t, float n, float f, float m[16]) {
    memset(m, 0, 16 * sizeof(float));
    m[0] = 2.0f / (r - l);
    m[5] = 2.0f / (t - b);
    m[10] = -2.0f / (f - n);
    m[12] = -(r + l) / (r - l);
    m[13] = -(t + b) / (t - b);
    m[14] = -(f + n) / (f - n);
    m[15] = 1.0f;
}

/* GL column-major m = a x b, in double. */
static void mat4_mul_d(const double *a, const double *b, double *m) {
    int r, c;
    for (c = 0; c < 4; c++) {
        for (r = 0; r < 4; r++) {
            m[c * 4 + r] = a[r] * b[c * 4] + a[4 + r] * b[c * 4 + 1] + a[8 + r] * b[c * 4 + 2] + a[12 + r] * b[c * 4 + 3];
        }
    }
}

/* The sun's cascades kept from one frame to the next (perf/sun-shadows). Their fixed casters (the track's lots but
   those with an animated map or a signal lamp's own map) are drawn into a cascade's map once, with its sun's camera,
   and kept there while that camera may stay: the eye within the map's margin (each map spans its reach plus a
   sixteenth, SUN_MARGIN: the eye may move that much from where the map was centred, by whole texels of the same lattice
   as before, and every point the programs read keeps the texels a map about the eye would give it), the sun turned by
   less than SUN_KEEP_TURN texels over the map's span (its shadows move by less than that fraction of a texel for a
   caster within the map's box), the same fixed lots drawn with the same stretches (their signature: the LOD about the
   eye, the session's and the day's VisGroups, the lamps' glows), the same reach and side (measured, RTX 4090, Bryce
   Canyon at 19:00 and time scale 10, the sun turning as at 60 frames a second: a quarter texel kept the cascades at
   0.55 ms a frame, half a texel 0.38, a texel 0.26, from 1.9 drawn at every frame). At each frame the moving casters
   are drawn over what the map keeps: the cars, the pit crew, the free objects and the moving lots, always at their
   place of this frame; where they were drawn the frame before (their spheres, SUN_RECTS rectangles at most), the fixed
   casters are drawn again first, cleared and clipped to those rectangles (the same lots, the same texels: a depth map
   holds the nearest of what is drawn in it, whatever the order). A map whose turn the sun calls for is drawn again
   whole; the sun's calls are spread one map a frame (the one it turned the most) until a map's turn reaches the bound.
   The maps are SUN_MARGIN wider than the cascades' side (its texels the same size). */
#define SUN_MARGIN 16
#define SUN_KEEP_TURN 0.5
#define SUN_FP_MAX 256
SunKept g_sk[GFX_SUN_CASCADES];
/* The moving casters drawn into the cascade being drawn (fp_add): their rectangles (texels), and too many. */
static int g_fp[SUN_FP_MAX][4], g_fp_n, g_fp_over, g_fp_k, g_fp_side;

void sun_keep_forget(void) {
    int k;
    for (k = 0; k < GFX_SUN_CASCADES; k++) g_sk[k].ok = 0;
}

/* A moving caster's sphere drawn into cascade g_fp_k: its rectangle of the map, two texels wider each way (the
   rasterisation's rounding, the slope's bias does not move a texel). */
void fp_add(const float c[3], float radius) {
    const double *w = g_sk[g_fp_k].world;
    double x = (w[0] * c[0] + w[4] * c[1] + w[8] * c[2] + w[12]) * g_fp_side, y = (w[1] * c[0] + w[5] * c[1] + w[9] * c[2] + w[13]) * g_fp_side;
    /* its radius in texels: the map's x row is the sun's right over the map's span (2 Rm) */
    double rt = (double)radius * (double)g_fp_side * sqrt(w[0] * w[0] + w[4] * w[4] + w[8] * w[8]);
    int x0, y0, x1, y1;
    x0 = (int)floor(x - rt) - 2;
    x1 = (int)ceil(x + rt) + 2;
    y0 = (int)floor(y - rt) - 2;
    y1 = (int)ceil(y + rt) + 2;
    if (x1 <= 0 || y1 <= 0 || x0 >= g_fp_side || y0 >= g_fp_side) return;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > g_fp_side) x1 = g_fp_side;
    if (y1 > g_fp_side) y1 = g_fp_side;
    {
        /* a car's parts follow its own sphere: one inside a rectangle noted lately adds nothing */
        int i;
        for (i = g_fp_n - 1; i >= 0 && i >= g_fp_n - 8; i--) {
            const int *q = g_fp[i];
            if (x0 >= q[0] && y0 >= q[1] && x1 <= q[2] && y1 <= q[3]) return;
        }
    }
    if (g_fp_n >= SUN_FP_MAX) {
        g_fp_over = 1;
        return;
    }
    g_fp[g_fp_n][0] = x0 < 0 ? 0 : x0;
    g_fp[g_fp_n][1] = y0 < 0 ? 0 : y0;
    g_fp[g_fp_n][2] = x1 > g_fp_side ? g_fp_side : x1;
    g_fp[g_fp_n][3] = y1 > g_fp_side ? g_fp_side : y1;
    g_fp_n++;
}

static double rect_area(const int *a) {
    return (double)(a[2] - a[0]) * (double)(a[3] - a[1]);
}

/* The moving casters' rectangles of cascade k merged into SUN_RECTS at most (the two whose union adds the least first);
   when they would cover a third of the map, the next frame draws it whole. */
static void fp_keep(int k) {
    int n = g_fp_n, i, j, merged = 1;
    double total = 0.0;
    /* the ones that overlap or touch merged first (passes until none do) */
    while (merged && n > 1) {
        merged = 0;
        for (i = 0; i < n; i++) {
            for (j = i + 1; j < n; j++) {
                int *a = g_fp[i], *c = g_fp[j];
                if (c[0] > a[2] || a[0] > c[2] || c[1] > a[3] || a[1] > c[3]) continue;
                if (c[0] < a[0]) a[0] = c[0];
                if (c[1] < a[1]) a[1] = c[1];
                if (c[2] > a[2]) a[2] = c[2];
                if (c[3] > a[3]) a[3] = c[3];
                memmove(g_fp[j], g_fp[n - 1], sizeof(g_fp[0]));
                n--;
                j = i;
                merged = 1;
            }
        }
    }
    while (n > SUN_RECTS) {
        int bi = -1, bj = -1;
        double best = 1e300;
        for (i = 0; i < n; i++) {
            for (j = i + 1; j < n; j++) {
                int u[4];
                double add;
                u[0] = g_fp[i][0] < g_fp[j][0] ? g_fp[i][0] : g_fp[j][0];
                u[1] = g_fp[i][1] < g_fp[j][1] ? g_fp[i][1] : g_fp[j][1];
                u[2] = g_fp[i][2] > g_fp[j][2] ? g_fp[i][2] : g_fp[j][2];
                u[3] = g_fp[i][3] > g_fp[j][3] ? g_fp[i][3] : g_fp[j][3];
                add = rect_area(u) - rect_area(g_fp[i]) - rect_area(g_fp[j]);
                if (add < best) best = add, bi = i, bj = j;
            }
        }
        if (g_fp[bj][0] < g_fp[bi][0]) g_fp[bi][0] = g_fp[bj][0];
        if (g_fp[bj][1] < g_fp[bi][1]) g_fp[bi][1] = g_fp[bj][1];
        if (g_fp[bj][2] > g_fp[bi][2]) g_fp[bi][2] = g_fp[bj][2];
        if (g_fp[bj][3] > g_fp[bi][3]) g_fp[bi][3] = g_fp[bj][3];
        memmove(g_fp[bj], g_fp[n - 1], sizeof(g_fp[0]));
        n--;
    }
    for (i = 0; i < n; i++) {
        memcpy(g_sk[k].rect[i], g_fp[i], sizeof(g_fp[0]));
        total += rect_area(g_fp[i]);
    }
    g_sk[k].nrect = n;
    g_sk[k].full_next = g_fp_over || total * 3.0 > (double)g_fp_side * (double)g_fp_side;
}

/* track_sun_shadows' sun for its cascades: the eye, the light, the sun's camera's axes, the turns since the kept
   maps. */
typedef struct SunView {
    const float *eye;
    double L[3];             /* toward the sun */
    double f[3], r[3], u[3]; /* the sun's camera: along the light, its right and its up */
    double turn[GFX_SUN_CASCADES], bound;
    float range;
    int side, mside, sun_pick;
    TrackExtra cars;
    void *ctx;
} SunView;

/* The box of cascade k's map as a frustum: its four sides and its far side (away from the sun). */
static void sun_box(Frustum *fr, int k, float Rm) {
    int j;
    for (j = 0; j < 3; j++) {
        fr->n[0][j] = (float)g_sk[k].r[j];
        fr->n[1][j] = (float)-g_sk[k].r[j];
        fr->n[2][j] = (float)g_sk[k].u[j];
        fr->n[3][j] = (float)-g_sk[k].u[j];
        fr->n[4][j] = (float)-g_sk[k].f[j];
    }
    fr->d[0] = (float)-(g_sk[k].cx - Rm);
    fr->d[1] = (float)(g_sk[k].cx + Rm);
    fr->d[2] = (float)-(g_sk[k].cy - Rm);
    fr->d[3] = (float)(g_sk[k].cy + Rm);
    fr->d[4] = (float)(g_sk[k].cz + Rm);
}

/* Whether the fixed lots cascade k's kept map would draw now are the ones it was drawn with. */
static int sun_lots_same(int k, float Rm, const float eye[3], DrawState *st) {
    Frustum fr;
    uint64_t sig = 0xCBF29CE484222325ull;
    sun_box(&fr, k, Rm);
    g_live_fr = fr;
    g_live_on = 1;
    g_whole_lots = k >= 2;
    g_lot_pick = 1;
    g_sig = &sig;
    g_sig_dry = 1;
    draw_classes(ORD_OPAQUE, ORD_TESTED + 1, &fr, eye, st);
    g_sig = 0;
    g_sig_dry = 0;
    g_lot_pick = 0;
    return sig == g_sk[k].sig;
}

/* A new map of cascade k about the eye: the anchor taken along the light to the eye's depth, its centre, its camera
   and its projection. */
static void sun_new_map(const SunView *sv, int k, float R, float Rm) {
    const double *A = g_sun.anchor[k];
    double d[3], C[3], md[16], Pd[16], B[16], PB[16], world[16], cx, cy, cz, df;
    float P[16], m[16];
    int j;
    for (j = 0; j < 3; j++) d[j] = (double)sv->eye[j] - A[j];
    df = sv->f[0] * d[0] + sv->f[1] * d[1] + sv->f[2] * d[2];
    for (j = 0; j < 3; j++) C[j] = A[j] + sv->f[j] * df;
    cx = sv->r[0] * C[0] + sv->r[1] * C[1] + sv->r[2] * C[2];
    cy = sv->u[0] * C[0] + sv->u[1] * C[1] + sv->u[2] * C[2];
    cz = sv->f[0] * C[0] + sv->f[1] * C[1] + sv->f[2] * C[2];
    /* The sun's camera at C looking along f (OpenGL's: -z forward), x along r, y along u. */
    memset(md, 0, sizeof(md));
    md[0] = sv->r[0], md[4] = sv->r[1], md[8] = sv->r[2];
    md[1] = sv->u[0], md[5] = sv->u[1], md[9] = sv->u[2];
    md[2] = -sv->f[0], md[6] = -sv->f[1], md[10] = -sv->f[2];
    md[12] = -cx;
    md[13] = -cy;
    md[14] = cz;
    md[15] = 1.0;
    for (j = 0; j < 16; j++) m[j] = (float)md[j];
    /* Along the light, the depth range of a map about the eye (2 R + SUN_REACH: the same depths, the same
       precision) moved by the margin away from the sun: from SUN_REACH less the margin toward the sun beyond
       the reach (a caster farther than that is held at depth 0 as before: SUN_REACH is far past any
       penumbra's bound) to the reach and the margin beyond (the box's far side). */
    ortho_matrix(-Rm, Rm, -Rm, Rm, -(R + SUN_REACH) + (Rm - R), Rm, P);
    /* world -> the map: x, y and z from -1..1 to 0..1 (a target's row 0 at v = 0), in double (the main view's
       programs read it through the view's inverse: sun_view_params). */
    memset(Pd, 0, sizeof(Pd));
    Pd[0] = Pd[5] = 1.0 / Rm;
    Pd[10] = -2.0 / (2.0 * R + SUN_REACH);
    Pd[14] = (SUN_REACH - 2.0 * ((double)Rm - R)) / (2.0 * R + SUN_REACH);
    Pd[15] = 1.0;
    memset(B, 0, sizeof(B));
    B[0] = B[5] = B[10] = 0.5;
    B[12] = B[13] = B[14] = 0.5;
    B[15] = 1.0;
    mat4_mul_d(B, Pd, PB);
    mat4_mul_d(PB, md, world);
    g_sk[k].ok = 0;
    g_sk[k].R = R;
    g_sk[k].side = sv->side;
    memcpy(g_sk[k].md, md, sizeof(md));
    memcpy(g_sk[k].world, world, sizeof(world));
    memcpy(g_sk[k].m, m, sizeof(m));
    memcpy(g_sk[k].P, P, sizeof(P));
    memcpy(g_sk[k].C, C, sizeof(C));
    memcpy(g_sk[k].f, sv->f, sizeof(sv->f));
    memcpy(g_sk[k].r, sv->r, sizeof(sv->r));
    memcpy(g_sk[k].u, sv->u, sizeof(sv->u));
    g_sk[k].cx = cx;
    g_sk[k].cy = cy;
    g_sk[k].cz = cz;
    g_sk[k].nrect = 0;
    g_sk[k].full_next = 0;
}

/* The port's animated pit crews into a cascade. */
static void sun_crews(const float eye[3], Frustum *fr, DrawState *st) {
    CrewDrawCtx cc;
    memset(&cc, 0, sizeof(cc));
    cc.view_mv = g_view_mv;
    cc.ffp_view = g_ffp_view;
    cc.eye = eye;
    cc.visible = crew_visible;
    cc.lod_ok = crew_lod_ok;
    g_crew_fr = fr;
    crew_draw(&cc);
    g_crew_fr = 0;
    state_reset(st);
}

/* Cascade k of the sun's shadows: kept, or drawn again about the eye, then its moving casters. */
static void sun_cascade(const SunView *sv, int k) {
    /* The reaches of the cascades, shares of ~Dynamic Shadow Range: a ratio of about 3 from one to the next (Zhang et
       al., "Parallel-Split Shadow Maps", 2006: a texel of each about as large on the screen at its far end as the
       next one's at its own), the first one 8 m about the eye at 800 m (4 mm a texel at 4,096: the car and its
       surroundings in a chase or a cockpit view). */
    static const float k_share[GFX_SUN_CASCADES] = {0.01f, 0.03f, 0.09f, 0.3f, 1.0f};
    /* Rm: the map's half span (its reach and the margin), texels of the same size as the cascade's side gives */
    float R = sv->range * k_share[k], texel = 2.0f * R / (float)sv->side, Rm = R * (float)sv->mside / (float)sv->side;
    float P[16], m[16];
    double *A = g_sun.anchor[k], d[3];
    uint64_t tk = prof_now();
    int j, keep, kept, why = -1;
    DrawState st;
    Frustum fr;
    /* The lattice: its anchor moved by whole texels of the sun's plane to within half a texel of the eye (a move
       along the light changes no texel); set at the eye the first time, or when the texel changed. */
    if (g_sun.anchor_texel[k] != texel) {
        for (j = 0; j < 3; j++) A[j] = sv->eye[j];
        g_sun.anchor_texel[k] = texel;
        g_sk[k].ok = 0;
    }
    for (j = 0; j < 3; j++) d[j] = (double)sv->eye[j] - A[j];
    {
        double nr = floor((sv->r[0] * d[0] + sv->r[1] * d[1] + sv->r[2] * d[2]) / texel + 0.5);
        double nu = floor((sv->u[0] * d[0] + sv->u[1] * d[1] + sv->u[2] * d[2]) / texel + 0.5);
        for (j = 0; j < 3; j++) A[j] += (sv->r[j] * nr + sv->u[j] * nu) * texel;
    }
    /* Kept? The eye within the margin of the kept map's centre (its sphere of reach inside the map's box), the sun's
       turn short of the bound and not called back, the same reach and side, the moving casters of the frame before
       not over a third of it. */
    if (!g_sk[k].ok || g_sk[k].R != R || g_sk[k].side != sv->side) why = 4;
    else if (g_sk[k].full_next) why = 3;
    else if (sv->turn[k] >= sv->bound || k == sv->sun_pick) why = 1;
    keep = why < 0;
    state_reset(&st);
    if (keep) {
        double e[3], m_r, m_u, m_f, room = (double)(Rm - R) - (double)texel;
        for (j = 0; j < 3; j++) e[j] = (double)sv->eye[j] - g_sk[k].C[j];
        m_r = fabs(e[0] * g_sk[k].r[0] + e[1] * g_sk[k].r[1] + e[2] * g_sk[k].r[2]);
        m_u = fabs(e[0] * g_sk[k].u[0] + e[1] * g_sk[k].u[1] + e[2] * g_sk[k].u[2]);
        m_f = fabs(e[0] * g_sk[k].f[0] + e[1] * g_sk[k].f[1] + e[2] * g_sk[k].f[2]);
        if (m_r > room || m_u > room || m_f > room) keep = 0, why = 0;
    }
    if (keep && !sun_lots_same(k, Rm, sv->eye, &st)) keep = 0, why = 2;
    if (!keep) sun_new_map(sv, k, R, Rm);
    memcpy(m, g_sk[k].m, sizeof(m));
    memcpy(P, g_sk[k].P, sizeof(P));
    g_sun.radius[k] = R;
    g_sun.depth[k] = 2.0f * R + SUN_REACH;
    memcpy(g_sun.world[k], g_sk[k].world, sizeof(g_sun.world[k]));
    /* The box: its four sides and its far side (away from the sun). */
    sun_box(&fr, k, Rm);
    g_live_fr = fr;
    g_live_on = 1;
    memcpy(g_view_mv, m, sizeof(g_view_mv));
    memcpy(g_ffp_view, m, sizeof(g_ffp_view));
    g_track_cur_mv = g_view_mv;
    g_mv_serial++;
    kept = gfx_sun_cascade_begin(k, P, keep);
    gfx_basic_modelview(m);
    gfx_basic_arrays_on(GFX_ARR_POS | GFX_ARR_NRM | GFX_ARR_UV);
    gfx_basic_lighting(0);
    gfx_depth_write(1);
    gfx_depth_func(GFX_LESS);
    gfx_blend(0);
    state_reset(&st);
    /* The small cascades take the lots' pieces (384 indices) their box reaches, the large ones whole lots. */
    g_whole_lots = k >= 2;
    if (keep && kept) {
        /* Where the moving casters were drawn the frame before: cleared, the fixed ones drawn again there. */
        int i;
        g_sk[k].kept++;
        if (g_sk[k].nrect) gfx_sun_cascade_clear(&g_sk[k].rect[0][0], g_sk[k].nrect);
        g_whole_lots = 0;
        g_lot_pick = 1;
        for (i = 0; i < g_sk[k].nrect; i++) {
            const int *q = g_sk[k].rect[i];
            Frustum rf = fr;
            double x0 = g_sk[k].cx - Rm + q[0] * (double)texel, x1 = g_sk[k].cx - Rm + q[2] * (double)texel;
            double y0 = g_sk[k].cy - Rm + q[1] * (double)texel, y1 = g_sk[k].cy - Rm + q[3] * (double)texel;
            rf.d[0] = (float)-x0;
            rf.d[1] = (float)x1;
            rf.d[2] = (float)-y0;
            rf.d[3] = (float)y1;
            gfx_sun_cascade_scissor(q);
            draw_classes(ORD_OPAQUE, ORD_TESTED + 1, &rf, sv->eye, &st);
            g_sk[k].rects++;
            g_sk[k].rect_texels += rect_area(q);
        }
        gfx_sun_cascade_scissor(0);
        g_lot_pick = 0;
        g_whole_lots = k >= 2;
    } else {
        /* The whole map: its fixed casters, and their signature. */
        uint64_t sig = 0xCBF29CE484222325ull;
        g_sk[k].drawn++;
        g_sk[k].why[why < 0 ? 4 : why]++;
        g_lot_pick = 1;
        g_sig = &sig;
        draw_classes(ORD_OPAQUE, ORD_TESTED + 1, &fr, sv->eye, &st);
        g_sig = 0;
        g_lot_pick = 0;
        g_sk[k].sig = sig;
        g_sk[k].ok = 1;
    }
    /* The moving casters, at their place of this frame, noted where they are drawn (fp_add). */
    g_fp_k = k;
    g_fp_side = sv->mside;
    g_fp_n = g_fp_over = 0;
    g_fp_on = 1;
    g_lot_pick = 2;
    draw_classes(ORD_OPAQUE, ORD_TESTED + 1, &fr, sv->eye, &st);
    g_lot_pick = 0;
    draw_dyn(ORD_OPAQUE, &fr, &st);
    state_end(&st);
    if (crew_drawn()) sun_crews(sv->eye, &fr, &st);
    if (sv->cars) {
        /* The last cascade: the cars whose shadow lies wholly short of the blend into it (0.8 of the cascade
           before's reach) are read from the cascades before, and are left out of it (the most of its draws at a
           race's start). A car's own penumbra is never read from it (a car is too low), only a tall blocker's that
           would cover the car's shadow (a roof 45 m from the ground along the light): there the car's shadow is a
           little lighter. */
        if (k == GFX_SUN_CASCADES - 1) {
            float e = sv->L[1] > 0.052 ? (float)sv->L[1] : 0.052f;
            for (j = 0; j < 3; j++) g_live_hole[j] = sv->eye[j];
            g_live_hole[3] = 0.8f * sv->range * k_share[k - 1];
            g_live_hole_k = 1.0f + 2.0f * sqrtf(1.0f - e * e) / e;
        }
        sv->cars(sv->ctx);
        g_live_hole[3] = 0.0f;
        shader_unbind();
    }
    g_fp_on = 0;
    fp_keep(k);
    gfx_basic_alpha_test(0, 0.0f);
    gfx_cull(0);
    gfx_sun_cascade_end();
    g_sun.us_k[k] += prof_now() - tk;
}

void track_sun_shadows(const float eye[3], TrackExtra cars, void *ctx) {
    double up[3] = {0, 1, 0}, len, most = 0.0;
    float saved_mv[16], saved_ffp[16], saved_eye[3];
    const float *saved_cur;
    Frustum saved_fr;
    SunView sv = {.eye = eye, .sun_pick = -1, .cars = cars, .ctx = ctx};
    int saved_on = g_live_on, saved_mirror = g_in_mirror, k;
    unsigned saved_mask = g_track_run_mask;
    uint64_t t0 = prof_now();
    g_sun.on = 0;
    if (!track_sun_shadows_on()) return;
    sv.side = (int)port_value(PORT_DYNAMIC_SHADOW_SIZE);
    sv.side = sv.side < 512 ? 512 : sv.side > 8192 ? 8192 : sv.side;
    sv.side &= ~(SUN_MARGIN - 1);
    sv.mside = sv.side + sv.side / SUN_MARGIN;
    if (g_sun.made != sv.side) {
        char line[240];
        if (!gfx_sun_shadow_make(sv.mside, GFX_SUN_CASCADES)) {
            /* This machine has none (the Vita, the null renderer): never asked again. */
            g_sun.made = -1;
            return;
        }
        g_sun.made = sv.side;
        g_sun.mside = sv.mside;
        sun_keep_forget();
        snprintf(line, sizeof(line), "shadows: the sun's %d cascades of %d x %d made (~Dynamic Shadows, range %.0f m; maps of %d x %d: a sixteenth of margin, kept from frame to frame)",
                 GFX_SUN_CASCADES, sv.side, sv.side, (double)port_value(PORT_DYNAMIC_SHADOW_RANGE), sv.mside, sv.mside);
        glview_log(line);
    }
    /* Toward the sun: where the scene's light comes from (the game's directional light, spec_meteo 2.3; the SCN's
       without Latitude), as the hour gives it at every frame. Under 1.2 degrees nothing (the sun's colour is gone by
       then); the shadow's strength rises up to 5 degrees. */
    len = sqrt((double)g_scene.light_dir[0] * g_scene.light_dir[0] + (double)g_scene.light_dir[1] * g_scene.light_dir[1] +
               (double)g_scene.light_dir[2] * g_scene.light_dir[2]);
    if (len < 1e-6) return;
    for (k = 0; k < 3; k++) sv.L[k] = -g_scene.light_dir[k] / len;
    if (sv.L[1] < 0.02) return;
    g_sun.strength = sv.L[1] >= 0.087 ? 1.0f : (float)((sv.L[1] - 0.02) / 0.067);
    for (k = 0; k < 3; k++) sv.f[k] = -sv.L[k];
    if (fabs(sv.f[1]) > 0.99) {
        up[0] = 1.0;
        up[1] = 0.0;
    }
    if ((float)up[0] != g_sun.up) {
        /* the sun's frame built about another axis (the sun near the zenith): the lattices start again */
        memset(g_sun.anchor_texel, 0, sizeof(g_sun.anchor_texel));
        g_sun.up = (float)up[0];
        sun_keep_forget();
    }
    sv.r[0] = sv.f[1] * up[2] - sv.f[2] * up[1];
    sv.r[1] = sv.f[2] * up[0] - sv.f[0] * up[2];
    sv.r[2] = sv.f[0] * up[1] - sv.f[1] * up[0];
    len = sqrt(sv.r[0] * sv.r[0] + sv.r[1] * sv.r[1] + sv.r[2] * sv.r[2]);
    for (k = 0; k < 3; k++) sv.r[k] /= len;
    sv.u[0] = sv.r[1] * sv.f[2] - sv.r[2] * sv.f[1];
    sv.u[1] = sv.r[2] * sv.f[0] - sv.r[0] * sv.f[2];
    sv.u[2] = sv.r[0] * sv.f[1] - sv.r[1] * sv.f[0];
    sv.range = port_value(PORT_DYNAMIC_SHADOW_RANGE);
    sv.range = sv.range < 100.0f ? 100.0f : sv.range > 3000.0f ? 3000.0f : sv.range;
    /* The sun's turn since each kept map was drawn (radians), its bound (SUN_KEEP_TURN texels over the map's span:
       the same for every cascade), and the one map the sun calls back this frame: the one it turned the most, once it
       turned three quarters of the bound (a map past the bound is drawn again in any case): the maps drawn at the same
       frame (the first) part from one another, one a frame, instead of all coming back at the same frame. */
    sv.bound = SUN_KEEP_TURN / (double)sv.mside;
    for (k = 0; k < GFX_SUN_CASCADES; k++) {
        double d = g_sk[k].f[0] * sv.f[0] + g_sk[k].f[1] * sv.f[1] + g_sk[k].f[2] * sv.f[2];
        sv.turn[k] = g_sk[k].ok ? acos(d > 1.0 ? 1.0 : d) : 0.0;
        if (sv.turn[k] >= 0.75 * sv.bound && sv.turn[k] < sv.bound && sv.turn[k] > most) most = sv.turn[k], sv.sun_pick = k;
    }
    /* What the main view's track_draw sets, kept and given back: its view, its frustum, its masks. */
    memcpy(saved_mv, g_view_mv, sizeof(saved_mv));
    memcpy(saved_ffp, g_ffp_view, sizeof(saved_ffp));
    memcpy(saved_eye, g_live_eye, sizeof(saved_eye));
    saved_cur = g_track_cur_mv;
    saved_fr = g_live_fr;
    g_in_mirror = 0;
    g_track_run_mask = g_session_mask & g_day_mask;
    memcpy(g_live_eye, eye, sizeof(g_live_eye));
    shader_caster_pass(1);
    spin_caster_pass(1);
    for (k = 0; k < GFX_SUN_CASCADES; k++) sun_cascade(&sv, k);
    g_whole_lots = 0;
    spin_caster_pass(0);
    shader_caster_pass(0);
    memcpy(g_view_mv, saved_mv, sizeof(g_view_mv));
    memcpy(g_ffp_view, saved_ffp, sizeof(g_ffp_view));
    memcpy(g_live_eye, saved_eye, sizeof(g_live_eye));
    g_track_cur_mv = saved_cur;
    g_mv_serial++;
    g_live_fr = saved_fr;
    g_live_on = saved_on;
    g_in_mirror = saved_mirror;
    g_track_run_mask = saved_mask;
    gfx_basic_modelview(g_ffp_view);
    gfx_basic_lighting(1);
    g_sun.on = 1;
    g_sun.us += prof_now() - t0;
    g_sun.frames++;
}

/* A 4 x 4 matrix inverted (column-major); 0 when it has none. */
static int mat4_invert(const float m[16], float out[16]) {
    float a[16], d;
    int i;
    a[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    a[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    a[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    a[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    a[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    a[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    a[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    a[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    a[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    a[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    a[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    a[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    a[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    a[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    a[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    a[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
    d = m[0] * a[0] + m[1] * a[4] + m[2] * a[8] + m[3] * a[12];
    if (fabsf(d) < 1e-30f) return 0;
    for (i = 0; i < 16; i++) out[i] = a[i] / d;
    return 1;
}
#define WV_EDGE 0.08f

/* ~Directional Light (gfx.h GfxSceneLight, sky.h sky_dir_light): the light every view's programs read, made once a
   frame from the scene's ambient and sun as drawn (the sun toward sun_dir, world). */
void scene_light_params(const float sun_dir[3]) {
    static GfxSceneLight l;
    static unsigned frame;
    static int made;
    if (!made || frame != gfx_frame_number()) {
        memset(&l, 0, sizeof(l));
        sky_dir_light(sun_dir, g_scene.ambient, g_scene.light_color, &l.on, l.sun, l.cube);
        frame = gfx_frame_number();
        made = 1;
    }
    gfx_scene_light_set(&l);
}

/* The wet ground's views of the frame (sun_view_params): ~Wet Reflections' copies of the last frame,
   ~Wet Mirror View's own view, the lamps' glints. */
static void sun_wet_views(GfxSunShadow *s, const float view[16], const float inv[16]) {
    int k, j;
    int sw, sh;
    gfx_screen_size(&sw, &sh);
    /* ~Wet Reflections: the last frame's copies, when taken in the frame just before at this screen's size. */
    if (port_on(PORT_WET_REFLECTIONS) && g_hist.depth && g_hist.frame + 1 == gfx_frame_number() && sw == g_hist.sw && sh == g_hist.sh) {
        float pv[16];
        m4_mul(pv, g_hist.pproj, g_hist.pview);
        m4_mul(s->reproj, pv, inv);
        s->refl[0] = 1.0f;
        s->refl[1] = g_hist.pproj[10];
        s->refl[2] = g_hist.pproj[14];
        s->refl[3] = 1.0f;
        memcpy(s->rview, g_hist.rview, sizeof(s->rview));
        s->hist_color = g_hist.color;
        s->hist_depth = g_hist.depth;
    }
    /* ~Wet Mirror View: the wet ground's own view, drawn this frame before this view (track_wet_view) */
    if (port_on(PORT_WET_REFLECTIONS) && g_wv.on && g_wv.frame == gfx_frame_number() && g_wv.color && g_wv.depth) {
        float pv[16];
        m4_mul(pv, g_wv.proj, g_wv.view);
        m4_mul(s->mirror, pv, inv);
        s->mref[0] = 1.0f;
        s->mref[1] = g_wv.proj[10];
        s->mref[2] = g_wv.proj[14];
        s->mref[3] = WV_EDGE;
        s->mirror_color = g_wv.color;
        s->mirror_depth = g_wv.depth;
    }
    /* ~Puddles: the map's water (~Standing Water; its textures below) */
    sky_puddle_params(s->puddle);
    /* the lamps' glints on the wet ground (the head lamps' are the beams' own with ~Beam Light, lights.c); a pair's
       two lamps each with its share of the colour */
    {
        LightsLamp lp[GFX_LAMPS];
        int n = lights_lamps_some(s->cam, lp, GFX_LAMPS, !lights_beam_light());
        for (k = 0; k < n; k++) {
            for (j = 0; j < 3; j++) {
                s->lamp[k][j] = view[j] * lp[k].pos[0] + view[4 + j] * lp[k].pos[1] + view[8 + j] * lp[k].pos[2] + view[12 + j];
                s->lamp2[k][j] = view[j] * lp[k].pos2[0] + view[4 + j] * lp[k].pos2[1] + view[8 + j] * lp[k].pos2[2] + view[12 + j];
                s->lampd[k][j] = view[j] * lp[k].dir[0] + view[4 + j] * lp[k].dir[1] + view[8 + j] * lp[k].dir[2];
            }
            s->lamp2[k][3] = lp[k].pair ? 1.0f : 0.0f;
            s->lamp[k][3] = lp[k].head ? 60.0f : 25.0f;
            s->lampd[k][3] = lp[k].cosine;
            s->lampc[k][0] = lp[k].head ? 1.0f : 1.0f;
            s->lampc[k][1] = lp[k].head ? 0.93f : 0.07f;
            s->lampc[k][2] = lp[k].head ? 0.8f : 0.04f;
            s->lampc[k][3] = lp[k].head ? 1.0f : 0.0f;
            if (!lp[k].head)
                for (j = 0; j < 3; j++) s->lampc[k][j] *= lights_tail_glint();
            if (lp[k].pair)
                for (j = 0; j < 3; j++) s->lampc[k][j] *= lp[k].share;
        }
        s->lamps = n;
    }
}

/* The eye's place in the world of a view (world -> eye, a rigid turn). */
static void view_eye(const float view[16], float eye[3]) {
    int j;
    for (j = 0; j < 3; j++) {
        double d = (double)view[12] * view[j * 4] + (double)view[13] * view[j * 4 + 1];
        d += (double)view[14] * view[j * 4 + 2];
        eye[j] = (float)-d;
    }
}

/* A view that reads no sun shadow (the mirrors, the reflections' and the wet ground's own views; track_draw, before its
   frame): the spots about its eye (~Spot Lights, spots.h) and nothing else, else no block at all. */
void sun_view_spots(const float view[16]) {
    GfxSunShadow s;
    float eye[3], eye_o[4];
    const GfxSpots *spots;
    view_eye(view, eye);
    spots = spots_about(eye, eye_o);
    if (!spots) {
        gfx_sun_shadow_set(0);
        return;
    }
    memset(&s, 0, sizeof(s));
    memcpy(s.cam, eye, sizeof(eye));
    s.spots = spots;
    memcpy(s.spot_eye, eye_o, sizeof(eye_o));
    gfx_sun_shadow_set(&s);
}

/* The main view's reading of the cascades and of the clouds' map (track_draw, before its frame): the world's maps
   turned to its eye space (view: world -> eye, a rigid turn). Any other view reads none (sun_view_spots). */
void sun_view_params(const float view[16]) {
    GfxSunShadow s;
    float inv[16], cloud[16], eye[3], eye_o[4];
    unsigned cloud_tex = 0;
    int k, j, have_cloud = sky_cloud_shadow(cloud, &cloud_tex), wet = port_on(PORT_WET_TRACK_LOOK);
    const GfxSpots *spots;
    memcpy(g_hist.view, view, sizeof(g_hist.view));
    glview_projection(g_hist.proj);
    g_hist.have = 1;
    view_eye(view, eye);
    spots = spots_about(eye, eye_o);
    if (!g_sun.on && !have_cloud && !wet && !spots) {
        gfx_sun_shadow_set(0);
        return;
    }
    memset(&s, 0, sizeof(s));
    /* eye -> world: the transpose of the turn, and the eye's place. */
    memset(inv, 0, sizeof(inv));
    for (k = 0; k < 3; k++)
        for (j = 0; j < 3; j++) inv[k * 4 + j] = view[j * 4 + k];
    for (j = 0; j < 3; j++) inv[12 + j] = -(view[12] * view[j * 4] + view[13] * view[j * 4 + 1] + view[14] * view[j * 4 + 2]);
    inv[15] = 1.0f;
    if (g_sun.on) {
        /* the eye's inverse in double, the cascades' matrices composed in double (the world's large coordinates cancel
           there: the map's coordinates of a point stay put to a hundredth of a texel as the camera moves) */
        double invd[16], md[16];
        for (j = 0; j < 16; j++) invd[j] = inv[j];
        for (j = 0; j < 3; j++)
            invd[12 + j] = -((double)view[12] * view[j * 4] + (double)view[13] * view[j * 4 + 1] + (double)view[14] * view[j * 4 + 2]);
        for (k = 0; k < GFX_SUN_CASCADES; k++) {
            mat4_mul_d(g_sun.world[k], invd, md);
            for (j = 0; j < 16; j++) s.m[k][j] = (float)md[j];
            s.radius[k] = g_sun.radius[k];
            s.depth[k] = g_sun.depth[k];
        }
        s.k[0] = g_test_sun_read ? 1.0f : 0.0f;
        /* The sun's angular diameter (~Dynamic Shadow Sun Size, the real sun's 0.53 degrees): the penumbra a blocker
           gives at its height over the receiver; the smallest filter (~Dynamic Shadow Filter). */
        {
            float sun = port_value(PORT_DYNAMIC_SHADOW_SUN), filt = port_value(PORT_DYNAMIC_SHADOW_FILTER);
            sun = sun < 0.0f ? 0.0f : sun > 5.0f ? 5.0f : sun;
            s.k[1] = sun * 0.017453293f;
            s.filt[0] = filt < 0.5f ? 0.5f : filt > 3.0f ? 3.0f : filt;
            /* the cascades' side and their maps' (the margin of the kept maps: track_sun_shadows) */
            s.filt[1] = (float)g_sun.made;
            s.filt[2] = (float)g_sun.mside;
        }
        s.k[2] = g_sun.strength;
        s.k[3] = 0.8f;
    }
    if (have_cloud) {
        m4_mul(s.cloud, cloud, inv);
        s.cl[0] = 1.0f;
        s.cloud_tex = cloud_tex;
        /* ~True Cloud Shadows: the sun's disc on the clouds' map (sky.h sky_cloud_shadow_penumbra) */
        s.cl[3] = sky_cloud_shadow_penumbra();
    }
    {
        float fade = port_value(PORT_SHADOW_LIGHTMAPS);
        s.cl[1] = fade < 0.0f ? 0.0f : fade > 1.0f ? 1.0f : fade;
    }
    /* the mods' light of the day in their c1 (vk_hlsl.c day_uses): the scene's, not the sun's share at the pixel */
    s.cl[2] = sky_day_scale();
    if (wet) {
        /* The wet look (~Wet Track Look): the dry line's wetness and the rain; its drops' rings on the scene's time
           (sky.h sky_scene_clock: a replay's own, so that they stand still at its pause as the splashes do). */
        s.wet[0] = weather_wet_on();
        s.wet[1] = weather_rain();
        s.wet[2] = (float)fmod(sky_scene_clock(), 1000.0);
        s.wet[3] = s.wet[0] > 0.01f || s.wet[1] > 0.0f || (port_on(PORT_PUDDLES) && water_any()) || water_surface_any() ? 1.0f : 0.0f;
    }
    for (k = 0; k < 3; k++) {
        s.cam[k] = inv[12 + k];
        s.sunc[k] = g_scene.light_color[k];
    }
    if (!mat4_invert(g_hist.proj, s.iproj)) memset(s.iproj, 0, sizeof(s.iproj));
    if (wet && s.wet[3] > 0.5f) {
        sun_wet_views(&s, view, inv);
    }
    /* ~Standing Water's textures for ~Puddles and ~Rain Shelter (its roofs: the rain and the wet ground read them, wet
       or not) */
    {
        float pd[4];
        sky_puddle_params(pd);
        if (pd[0] > 0.0f || (port_on(PORT_RAIN_SHELTER) && water_roofs() > 0) || (wet && water_surface_present())) water_gpu_params(&s);
        if (!s.water_tex[0] || !s.water_tex[1]) {
            s.puddle[0] = 0.0f;
            s.dry[0] = 0.0f;
        } else {
            /* the codes' base, and the ponds' levels' unit (~Puddles: the water over a surface no higher than its level) */
            s.wroof[1] = water_roof_base();
            s.wroof[3] = WATER_LEVEL_STEP;
            if (port_on(PORT_RAIN_SHELTER) && water_roofs() > 0) {
                s.wroof[0] = 1.0f;
                s.wroof[2] = 0.05f;
            }
        }
    }
    /* ~Rain Car Shelter: the cars' cover maps drawn for this frame (track_car_cover); a ring without a car is not read,
       nor any map when the first is not there */
    for (k = 0; k < GFX_COVER_MAPS && g_cover.on[0]; k++) {
        if (!g_cover.on[k]) continue;
        s.cover[k][0] = g_cover.cx[k];
        s.cover[k][1] = g_cover.cz[k];
        s.cover[k][2] = 0.5f / g_cover.reach[k];
        s.cover_y[k][0] = g_cover.top[k];
        s.cover_y[k][1] = 2.0f * g_cover.reach[k];
        s.cover_y[k][2] = g_cover.texel[k];
        s.cover_y[k][3] = (float)g_cover.made[k];
        s.cover_tex[k] = gfx_car_cover_tex(k);
    }
    s.spots = spots;
    if (spots) memcpy(s.spot_eye, eye_o, sizeof(eye_o));
    gfx_sun_shadow_set(&s);
}
