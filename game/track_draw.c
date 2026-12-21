/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The scene's drawing (spec_shaders 6): the materials' states, the batches and the lots drawn, the frustum, the
   draw groups (Dyn), the pit crew, the headlights' beams, the static shadows, the views, track_draw itself and the
   studio's floor. */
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
#include "spin.h"
#include "pylon.h"
#include "texanim.h"
#include "vec3.h"
#include "water.h"

#include <ctype.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <strings.h>

#include "track_internal.h"

/* The omni lights of the batch being bound (batch_prepare, material_states): the scene has one on, and the list. */
static int g_bind_omni;
static const OmniList *g_bind_list;
/* A seen region's run being bound (view_run_flush): its group's set's list (0 none) and key, in place of the batch's. */
static int g_view_lit;
static const OmniList *g_view_list;
static unsigned g_view_key;

/* Model-view of the batches being drawn: the view, or the view times a Dyn's matrix (programs). g_ffp_view: the view
   for the basic program (the cars drawn inside the scene start from it). */
float g_view_mv[16], g_dyn_mv[16], g_ffp_view[16];

const float *track_view_mv(void) {
    return g_ffp_view;
}
const float *g_track_cur_mv = g_view_mv;
unsigned g_mv_serial = 1;

void state_reset(DrawState *st) {
    st->mat = st->prog = -1;
    st->textured = st->test = st->cull = st->src = st->dst = -1;
    st->tex = 0;
    st->mv = 0;
    st->vbo = 0;
    st->arr_mat = -1;
    st->ibo = ~0u;
    st->last_prog = -2;
    st->okey = ~0u;
}

static void set_cull(DrawState *st, int on) {
    if (on == st->cull) return;
    gfx_cull(on);
    st->cull = on;
}

/* The material's states (spec_shaders 6.1): culling unless double-sided (0x800), blending with its source and
   destination, the alpha test of a chroma stage (">=" its reference), its program or the fixed pipeline. */
static void material_states(const Batch *b, DrawState *st) {
    const TMat *t = &g_mats[b->mat];
    unsigned tex[RS_COUNT];
    int k, bound;
    memcpy(tex, t->tex, sizeof(tex));
    if (b->tex) tex[RS_T0] = b->tex;
    for (k = 0; k < 2; k++) {
        if (g_mat_frame[k] && g_mat_frame[k][b->mat]) tex[RS_T0 + k] = g_mat_frame[k][b->mat];
    }
    /* A video: the picture it shows now (taking it moves it, as in the game). */
    if (t->video) tex[RS_T0] = movie_texture(t->video);
    if (t->mirror) tex[RS_T0] = cockpit_mirror_shown(tex[RS_T0]);
    set_cull(st, t->r.cull);
    if (t->r.blend && (t->r.src != st->src || t->r.dst != st->dst)) {
        gfx_blend_func(gfx_blend_from_file(t->r.src), gfx_blend_from_file(t->r.dst));
        st->src = t->r.src;
        st->dst = t->r.dst;
    }
    glview_count(GLC_MAT, 1);
    if (t->r.prog != st->last_prog) {
        glview_count(GLC_PROG, 1);
        st->last_prog = t->r.prog;
    }
    if (tex[RS_T0] != st->tex) glview_count(GLC_TEX, 1);
    /* The vertex arrays follow the material's layout and program. */
    st->arr_mat = -1;
    /* ~Wet Track Look: a road of the track's TDF (GfxMatParams.road), for this bind only */
    shader_road_draw(g_mat_wet && g_mat_wet[b->mat].road);
    /* ~Depth Push: a DepthPush=(k) line's material, its depth taken (1 + k) times farther, for this bind only */
    shader_depth_push(t->depth_push);
    bound = !(g_gpu_test & 32) && shader_bind_lit(&t->r, tex, 0, 0, g_bind_omni, g_bind_list);
    shader_road_draw(0);
    shader_depth_push(0.0f);
    if (bound) {
        if (shader_omni_used(&t->r, g_bind_omni, g_bind_list ? g_bind_list->n : 0)) {
            g_omni_draws++;
            g_omni_lights += g_bind_list ? (unsigned)g_bind_list->n : 0u;
        }
        st->prog = 1;
        st->mv = 0;
        st->tex = tex[RS_T0];
        if (st->test != 0) {
            gfx_basic_alpha_test(0, 0.0f);
            st->test = 0;
        }
    } else {
        int textured = tex[RS_T0] != 0;
        st->prog = 0;
        gfx_basic_color(1, 1, 1, 1);
        if (textured != st->textured) {
            gfx_basic_texture(textured);
            st->textured = textured;
        }
        if (textured) {
            /* With its stage's level bias (spec_materiaux_textures 5). */
            gfx_basic_bind(tex[RS_T0]);
            gfx_basic_bias(shader_map_bias(&t->r, RS_T0));
            st->tex = tex[RS_T0];
        }
        if (t->r.test) {
            gfx_basic_alpha_test(GFX_GEQUAL, t->r.ref);
            st->test = 1;
        } else if (st->test != 0) {
            gfx_basic_alpha_test(0, 0.0f);
            st->test = 0;
        }
    }
    /* A batch with its own base map (a signal lamp) sets its states again for the next one. */
    st->mat = b->tex ? -1 : b->mat;
}

/* States, model-view and vertex arrays of a batch's material, its vertex buffer bound (a chunk's or its own). */
/* The omni lights a batch is drawn with now (spec_eclairage 3): with a light on in the scene and a program with them
   for its material, its set's list (or its Dyn's); the key tells two lists apart within a view (0: none). */
static unsigned lit_key(const Batch *b, const OmniList **list) {
    *list = 0;
    g_bind_omni = omni_live() > 0;
    if (!g_bind_omni || g_mats[b->mat].r.prog_omni < 0) return 0;
    if (b->dyn && g_dyn_list && g_dyn[b->dyn - 1].omni) {
        *list = &g_dyn_list[b->dyn - 1];
        return 0x40000000u + (unsigned)b->dyn;
    }
    if (g_view_lit) {
        *list = g_view_list;
        return g_view_key;
    }
    if (b->oset) {
        *list = oset_lights(b->oset - 1);
        return (unsigned)b->oset;
    }
    return 0x7FFFFFFFu;
}

static void batch_prepare(const Batch *b, DrawState *st) {
    const TMat *t = &g_mats[b->mat];
    unsigned vbo = b->chunk >= 0 ? g_chunk_vbo[b->chunk] : b->vbo;
    const OmniList *ol;
    unsigned okey = lit_key(b, &ol);
    g_bind_list = ol;
    /* the renderer's diagnostic label (gfx.h gfx_mark; its maps' files name the lot) */
    gfx_mark(b->cloud || b->sky_dome ? "the track's sky" : "the track's scene", -1);
    if (st->mat != b->mat || b->tex || st->okey != okey) {
        material_states(b, st);
        st->okey = okey;
    }
    if (st->prog == 1 && st->mv != g_mv_serial) {
        shader_modelview(g_track_cur_mv);
        st->mv = g_mv_serial;
        glview_count(GLC_MV, 1);
    }
    if (st->vbo == vbo && st->arr_mat == b->mat) return;
    gfx_bind_vertices(vbo);
    if (st->prog == 1) {
        shader_arrays(&t->r, 0);
    } else {
        int stride = rvert_stride(&t->r);
        gfx_basic_pointers(stride, 0, 3, 12, 28 + 8 * t->base_uv);
        glview_fetch_streams(3);
    }
    st->vbo = vbo;
    st->arr_mat = b->mat;
}

/* Port tool: the vertices a draw's indices may reach (from its lowest lot to the end of its highest), and the vertex
   bytes from vertex 0 to that end (glview_count_fetch). */
static void count_span(const Batch *first, const Batch *last) {
    int end = last->vlo + last->vcount, span = end - first->vlo;
    g_span_sum += (uint64_t)span;
    if ((unsigned)span > g_span_max) g_span_max = (unsigned)span;
    glview_count_fetch((size_t)end * (size_t)rvert_stride(&g_mats[first->mat].r));
    {
        int d;
        for (d = glview_compat_value("dup", 1) - 1; d > 0; d--) glview_count_fetch_again();
    }
}

/* Test word "drawmax=N" (vita3k.txt): no draw of more than N indices (split). */
static int g_drawmax = -1;
static int g_dup = -1;

static void gl_draw(int count, int first) {
    if (g_drawmax < 0) g_drawmax = glview_compat_value("drawmax", 0) / 3 * 3;
    while (g_drawmax > 0 && count > g_drawmax) {
        gfx_draw_indexed(first, g_drawmax);
        first += g_drawmax;
        count -= g_drawmax;
    }
    gfx_draw_indexed(first, count);
    /* Test word "dup=N" (vita3k.txt): every draw of the track N times over (same picture, N times the vertex bytes
       Vita3K copies). */
    if (g_dup < 0) g_dup = glview_compat_value("dup", 1);
    {
        int d;
        for (d = g_dup - 1; d > 0; d--) gfx_draw_indexed(first, count);
    }
}

static void draw_elements(DrawState *st, unsigned ibo, int count, int first) {
    if (st->ibo != ibo) {
        gfx_bind_indices(ibo);
        st->ibo = ibo;
    }
    gl_draw(count, first);
    if ((unsigned)count > g_draw_imax) g_draw_imax = (unsigned)count;
    glview_count_draw(count / 3, st->prog != 1);
    glview_count(GLC_LOT_DRAWS, 1);
}

/* Emulator tests (occl.h's reference picture): the lots drawn are also handed to it, with what was decided for each
   piece. g_ref_live: inside a scene being recorded, past the sky; g_ref_chunk: where vitaGL keeps each chunk's
   vertices. */
static int g_ref_live;
static const void **g_ref_chunk;
static uint8_t g_ref_drop[1024];
/* Occlusion (port, occl.h): track_draw opens the view the cars' parts are tested in (spin.c). The track's own batches
   keep the game's tests and the pieces' test of the view (lot_ranges), nothing more. Tried and taken out, measured at
   Nuerburg from the grid: a batch or a piece left out for want of a pixel centre saves few triangles (21 000 of
   540 000) and cuts the stretches of batches that were one draw into several; this frame's list of merged draws is
   full there, so each stretch past it is a draw of its own (90 more), and in Vita3K each of those copies its chunk's
   vertices again into the emulator's ring (76 MiB a frame became 130, past its 128). */

static void ref_chunks(void) {
    int c;
    if (g_ref_chunk || !g_chunk_count) return;
    g_ref_chunk = xmalloc((size_t)g_chunk_count * sizeof(void *));
    for (c = 0; c < g_chunk_count; c++) g_ref_chunk[c] = g_chunk_vbo[c] ? gfx_buf_peek(GFX_VERTICES, g_chunk_vbo[c]) : 0;
    gfx_bind_vertices(0);
}

static void ref_lot(const Batch *b, const void *verts, const uint16_t *idx, int count, const uint8_t *drop,
                    int drop_all) {
    OcclDraw d;
    int cls = order_class(b);
    if (cls == ORD_SKY || cls == ORD_SKY_BLEND) return;
    memset(&d, 0, sizeof(d));
    d.verts = verts;
    d.stride = rvert_stride(&g_mats[b->mat].r);
    d.idx = idx;
    d.count = count;
    d.mv = g_track_cur_mv;
    d.kind = OCCL_TRACK;
    d.mode = cls == ORD_OPAQUE ? OCCL_OPAQUE : cls == ORD_TESTED ? OCCL_TESTED : OCCL_BLENDED;
    d.cull = g_mats[b->mat].r.cull;
    d.drop = drop;
    d.drop_all = drop_all;
    occl_ref_draw(&d);
}

/* A stretch of a chunk's lot (a merged lot's member, ~Merge LOD Lots). */
static void ref_stretch(const Batch *b, int first, int count) {
    ref_lot(b, g_ref_chunk ? g_ref_chunk[b->chunk] : 0, g_lot_idx + b->cpu + first, count, 0, 0);
}

static void ref_chunk_lot(const Batch *b, const uint8_t *drop, int drop_all) {
    ref_lot(b, g_ref_chunk ? g_ref_chunk[b->chunk] : 0, g_lot_idx + b->cpu, b->icount, drop, drop_all);
}

/* The sun's cascades kept from one frame to the next (track_sun_shadows): what a draw_range takes (g_lot_pick: 0 every
   lot, 1 the fixed ones, 2 the moving ones: a lot whose animated map plays; not 0, a cascade's draw, which never steps
   an animated map: banim_drawn), and while g_sig points to a signature, what it draws is added to it (the lots, their
   stretches, a lamp's own map, a fixed animated map's image), not drawn when g_sig_dry. g_fp_on: the moving casters
   drawn are noted as they are (fp_add). */
int g_lot_pick, g_sig_dry, g_fp_on;
uint64_t *g_sig;

static int lot_moving(const Batch *b) {
    /* an animated map that steps (a lamp held or stopped shows the same image: fixed while it stays so) */
    const TexAnim *a;
    if (!b->anim) return 0;
    a = &g_banim[b->anim - 1].a;
    return a->clock >= 0 && !a->stop && !a->hold && !a->off && texanim_moves(a->type);
}

static int lot_picked(const Batch *b) {
    return !g_lot_pick || (g_lot_pick == 1) == !lot_moving(b);
}

static void sig_add(uint64_t v) {
    *g_sig = (*g_sig ^ v) * 0x100000001B3ull;
}

/* A lot's animated map in the signature: its image and state. */
static void sig_anim(const Batch *b) {
    const TexAnim *a = b->anim ? &g_banim[b->anim - 1].a : 0;
    if (a) sig_add((uint64_t)texanim_file(a) | (uint64_t)a->off << 8 | (uint64_t)a->stop << 9 | (uint64_t)a->hold << 10);
}

void draw_batch(const Batch *b, DrawState *st) {
    /* A hidden cloud, dome or CLOUDY (spec_ciel 3.2 to 4.4). */
    if (b->cloud && sky_hidden(b)) return;
    /* Buffers refused for want of GPU memory (gfx_buf_data): nothing to draw. */
    if (b->chunk >= 0 ? !g_chunk_vbo[b->chunk] : !b->vbo) return;
    if (g_sig) {
        /* the lot, its map in place of the material's, a fixed animated map's image and state */
        sig_add(((uint64_t)(b - g_batches) << 32) ^ (uint64_t)b->tex);
        sig_anim(b);
        if (g_sig_dry) return;
    }
    /* An animated map steps at each draw of its mesh in a view (spec_circuits 11). */
    if (b->anim && !banim_drawn(&g_batches[b - g_batches])) return;
    if (g_ref_live) {
        if (b->chunk >= 0) {
            ref_chunk_lot(b, 0, 0);
        } else {
            const void *v = gfx_buf_peek(GFX_VERTICES, b->vbo);
            ref_lot(b, v, gfx_buf_peek(GFX_INDICES, b->ibo), b->icount, 0, 0);
            st->vbo = 0;
            st->ibo = ~0u;
        }
    }
    batch_prepare(b, st);
    if (b->chunk >= 0) draw_elements(st, g_chunk_ibo[b->chunk], b->icount, b->first);
    else draw_elements(st, b->ibo, b->icount, 0);
    count_span(b, b);
    prof_count(PROFC_TRACK_DRAWS, 1);
    glview_count(GLC_LOTS, 1);
    glview_count(GLC_TRACK_TRIS, b->icount / 3);
}

/* ~Lot Run List 0 (the PC): the list a frame starts with made as large as the most a frame asked for (a quarter more,
   whole 64 Ki indices), so that every frame's merged draws fit after the first ones; the list it replaces is freed
   once the card is done with it (gfx_block_free), the frame using it being three frames back. */
static void run_room_fit(int slot) {
    int want = g_run_asked_peak + g_run_asked_peak / 4;
    void *grown;
    if (port_value(PORT_LOT_RUN_LIST) > 0.0f || want <= g_run_room[slot]) return;
    want = (want + 65535) & ~65535;
    grown = gfx_block_new((size_t)want * sizeof(uint16_t));
    if (!grown) return;
    if (g_run_mem[slot]) {
        glview_mem_block(g_run_mem[slot], 0);
        gfx_block_free(g_run_mem[slot]);
    }
    g_run_mem[slot] = grown;
    glview_mem_block(grown, (size_t)want * sizeof(uint16_t));
    g_run_room[slot] = want;
}

/* Room for n indices in this frame's list of merged draws (three lists in turn: the GPU reads the two others); -1
   when it is full. */
static int run_reserve(int n) {
    unsigned frame = glview_frame_number();
    if (frame != g_run_frame) {
        g_run_frame = frame;
        g_run_slot = (int)(frame % RUN_RING);
        g_run_used = 0;
        g_run_asked = 0;
        run_room_fit(g_run_slot);
    }
    g_run_asked += n;
    if (g_run_asked > g_run_asked_peak) g_run_asked_peak = g_run_asked;
    if (!g_run_mem[g_run_slot] || g_run_used + n > g_run_room[g_run_slot]) {
        g_run_full++;
        return -1;
    }
    g_run_used += n;
    if ((unsigned)g_run_used > g_run_peak) g_run_peak = (unsigned)g_run_used;
    return g_run_used - n;
}

/* The visible stretches list[0..n) of one material and one chunk (lots batches), in draw order, those side by side
   already joined (range_add): the indices of each, one after the other, are one draw; more than one stretch is copied
   into this frame's list. */
static void draw_lots(const Range *list, int n, int lots, DrawState *st) {
    const Batch *b0 = &g_batches[list[0].lot];
    int k, total = 0, at;
    if (g_sig) {
        sig_add((uint64_t)b0->chunk << 40 ^ (uint64_t)list[0].lot);
        for (k = 0; k < n; k++) sig_add((uint64_t)list[k].first << 32 | (uint32_t)list[k].count);
        if (g_sig_dry) return;
    }
    for (k = 0; k < n; k++) total += list[k].count;
    batch_prepare(b0, st);
    prof_count(PROFC_TRACK_DRAWS, lots);
    glview_count(GLC_LOTS, lots);
    glview_count(GLC_TRACK_TRIS, total / 3);
    if (n == 1) {
        draw_elements(st, g_chunk_ibo[b0->chunk], total, list[0].first);
        count_span(b0, &g_batches[list[0].lot_last]);
        return;
    }
    /* Test word "norun" (vita3k.txt): the lists of this frame are not used, every stretch is drawn from the chunk. */
    at = (glview_compat_flags() & GLVIEW_TEST_NORUN) ? -1 : run_reserve(total);
    if (at < 0) {
        /* No room left this frame: one draw for each stretch. */
        for (k = 0; k < n; k++) {
            draw_elements(st, g_chunk_ibo[b0->chunk], list[k].count, list[k].first);
            count_span(&g_batches[list[k].lot], &g_batches[list[k].lot_last]);
        }
        return;
    }
    count_span(b0, &g_batches[list[n - 1].lot_last]);
    {
        uint16_t *dst = g_run_mem[g_run_slot] + at;
        for (k = 0; k < n; k++) {
            memcpy(dst, g_lot_idx + list[k].cpu, (size_t)list[k].count * sizeof(uint16_t));
            dst += list[k].count;
        }
    }
    if (st->ibo != g_run_ibo) {
        gfx_bind_indices(g_run_ibo);
        st->ibo = g_run_ibo;
    }
    gfx_buf_block(GFX_INDICES, 0, g_run_mem[g_run_slot]);
    gl_draw(total, at);
    if ((unsigned)total > g_draw_imax) g_draw_imax = (unsigned)total;
    glview_count_draw(total / 3, st->prog != 1);
    glview_count(GLC_LOT_DRAWS, 1);
}
static int visible_sides(const Batch *b, const struct Frustum *fr, const float eye[3], unsigned *across);
static int piece_out(const Piece *p, const struct Frustum *fr, unsigned across);

/* A point in a LOD range seen from eye: drawn when LODIn m < d <= LODOut m (spec_perf 3.2), the distance scaled by the
   view's LOD bias. */
static int lod_point_in(const float c[3], float in2, float out2, const float eye[3]) {
    float dx = c[0] - eye[0], dy = c[1] - eye[1], dz = c[2] - eye[2];
    float d2 = (dx * dx + dy * dy + dz * dz) * track_lod_bias();
    return !(d2 <= in2 || d2 > out2);
}

/* The LOD test of points in the box lod_c +- lod_e (a merged lot's members' centres, ~Merge LOD Lots): 0 when none can
   be in the range; else 1, *split set when some may be outside it (then each is tested alone, lod_point_in). The
   box's nearest and farthest distances are widened by a thousandth, so that a point at the range's edge is tested
   alone. */
static int lod_box_reach(const float lod_c[3], const float lod_e[3], float in2, float out2, const float eye[3],
                         int *split) {
    float near2 = 0.0f, far2 = 0.0f, bias = track_lod_bias();
    int k;
    for (k = 0; k < 3; k++) {
        float d = fabsf(lod_c[k] - eye[k]), n = d - lod_e[k], f = d + lod_e[k];
        if (n > 0.0f) near2 += n * n;
        far2 += f * f;
    }
    near2 *= bias * 0.999f;
    far2 *= bias * 1.001f;
    if (far2 <= in2 || near2 > out2) return 0;
    *split = near2 <= in2 || far2 > out2;
    return 1;
}

/* A box (centre c, half extents e) against the view's five sides (the game's test, spec_perf 3.2): 0 when wholly
   outside one; else 1, the sides it reaches across added to *across. */
static int box_sides(const float c[3], const float e[3], const struct Frustum *fr, unsigned *across) {
    int i;
    for (i = 0; i < 5; i++) {
        const float *n = fr->n[i];
        float s = n[0] * c[0] + n[1] * c[1] + n[2] * c[2] + fr->d[i];
        float reach = fabsf(n[0]) * e[0] + fabsf(n[1]) * e[1] + fabsf(n[2]) * e[2];
        if (s + reach < 0.0f) {
            return 0;
        }
        if (s - reach < 0.0f) *across |= 1u << i;
    }
    return 1;
}

/* A merged lot's member in its LOD range seen from eye: the test its mesh had as a lot of its own (visible_sides). */
static int member_in(const Batch *b, const LotMember *m, const float eye[3]) {
    return lod_point_in(m->c, b->lod_in2, b->lod_out2, eye);
}

/* A straddling merged lot's members in their LOD range seen from eye, drawn from its chunk's bound buffers, those that
   follow each other as one draw; the draws and triangles added to *nd and *nt. */
static void member_draws(const Batch *b, const float eye[3], unsigned *nd, unsigned *nt) {
    int p, run_first = -1, run_count = 0;
    for (p = 0; p <= b->mem_n; p++) {
        const LotMember *m = p < b->mem_n ? &g_member[b->mem + p] : 0;
        int in = m && member_in(b, m, eye);
        if (in && run_first >= 0 && run_first + run_count == m->first) {
            run_count += m->count;
            continue;
        }
        if (run_first >= 0) {
            gfx_draw_indexed(b->first + run_first, run_count);
            (*nd)++;
            *nt += (unsigned)run_count / 3;
            run_first = -1;
        }
        if (in) {
            run_first = m->first;
            run_count = m->count;
        }
    }
}

/* One more stretch of batch `lot` after list[0..n): joined to the last one when it follows it in the chunk. */
static int range_add(Range *list, int n, int lot, int first, int cpu, int count) {
    if (n && list[n - 1].first + list[n - 1].count == first) {
        list[n - 1].count += count;
        list[n - 1].lot_last = lot;
        return n;
    }
    list[n].first = first;
    list[n].cpu = cpu;
    list[n].count = count;
    list[n].lot = list[n].lot_last = lot;
    return n + 1;
}

/* A visible batch's stretches: all of it, or its pieces that are not wholly outside a side of the view it reaches
   across (across: those sides, 0 when it lies inside them all), or for a merged lot that straddles its LOD range
   (LOT_SPLIT) its members in the range and not wholly outside those sides. */
static int lot_ranges(Range *list, int n, int lot, const struct Frustum *fr, const float eye[3], unsigned across) {
    static int off = -1;
    const Batch *b = &g_batches[lot];
    int p;
    if (off < 0) off = glview_compat_word("nopieces");
    if (across & LOT_SPLIT) {
        for (p = 0; p < b->mem_n; p++) {
            const LotMember *m = &g_member[b->mem + p];
            if (!member_in(b, m, eye)) continue;
            if (!off && piece_out(&m->box, fr, across)) {
                glview_count(GLC_PIECE_TRIS, m->count / 3);
                continue;
            }
            n = range_add(list, n, lot, b->first + m->first, b->cpu + m->first, m->count);
            if (g_ref_live) ref_stretch(b, m->first, m->count);
        }
        return n;
    }
    if (!across || !b->piece_n || off || b->piece_n > (int)sizeof(g_ref_drop)) {
        if (g_ref_live) ref_chunk_lot(b, 0, 0);
        return range_add(list, n, lot, b->first, b->cpu, b->icount);
    }
    for (p = 0; p < b->piece_n; p++) {
        int i0 = p * PIECE_IDX, count = i0 + PIECE_IDX < b->icount ? PIECE_IDX : b->icount - i0;
        g_ref_drop[p] = 0;
        if (piece_out(&g_piece[b->piece + p], fr, across)) {
            glview_count(GLC_PIECE_TRIS, count / 3);
            g_ref_drop[p] = OCCL_BY_VIEW;
            continue;
        }
        n = range_add(list, n, lot, b->first + i0, b->cpu + i0, count);
    }
    if (g_ref_live) ref_chunk_lot(b, g_ref_drop, 0);
    return n;
}

/* Batches g_order[s..e): those that pass the view's tests (test 0: all, the sky), the visible batches of a material
   that share a chunk drawn together. A signal lamp's own map or a cloud's alpha stays one draw. */
/* Port measuring tool, never a game setting: "~GPU Test" (rfvita_options.ini; "gputest=N" in autotest.txt) takes one
   thing out of the picture so that the "prof pace:" line tells what it costs the GPU (PORTING "The newlib heap,
   decoding and raising the textures", performances). The values add up: 1 the 3D views at half their width and height
   (a quarter of the pixels, in a corner of the screen), 2 no rear view, 4 no blended lots of the track, 8 no sky, 16 no
   HUD, 32 the track's lots with the fixed pipeline (one texture, vertex lighting) instead of their programs, 64 no
   alpha-tested lots. 0 (the default): the game's picture. */

int track_gpu_test(void) {
    return g_gpu_test;
}

/* The sun's cascades (track_sun_shadows): a lot in a cascade's box is drawn whole (its pieces untested: fewer stretches,
   the draws' list of the frame kept for the views). */
int g_whole_lots;

/* What lot_ranges is given of a lot's test: the sides it reaches across when its pieces are tested (a cascade takes
   lots whole), and always whether its members straddle their LOD range. */
static unsigned lot_sides(unsigned across, int test) {
    return test && !g_whole_lots ? across : across & LOT_SPLIT;
}

/* The next position of the draw order a view walks from p: p itself, or with the cells (cells: draw_cells_view gave
   the view's candidates) the next lot of a cell it sees, the others failing their own test. */
static int walk_next(int p, int cells) {
    return cells ? draw_cells_next(p) : p;
}

void draw_range(int s, int e, const struct Frustum *fr, const float eye[3], DrawState *st, int test) {
    int cells = test && draw_cells_view(fr, eye), i = walk_next(s, cells);
    while (i < e) {
        const Batch *b = &g_batches[g_order[i]];
        int j, n = 0, lots = 1;
        unsigned across = 0;
        if (!lot_picked(b) || (test && !visible_sides(b, fr, eye, &across)) || (b->chunk >= 0 && !g_chunk_vbo[b->chunk]) ||
            (b->glow && !omni_on(b->glow - 1))) {
            i = walk_next(i + 1, cells);
            continue;
        }
        if (g_fp_on && g_lot_pick == 2) fp_add(b->c, sqrtf(b->e[0] * b->e[0] + b->e[1] * b->e[1] + b->e[2] * b->e[2]));
        if (b->chunk < 0 || b->tex || b->cloud) {
            int t, times = scg_times(b);
            for (t = 0; t < times; t++) draw_batch(b, st);
            i = walk_next(i + 1, cells);
            continue;
        }
        n = lot_ranges(g_vis, 0, g_order[i], fr, eye, lot_sides(across, test));
        for (j = walk_next(i + 1, cells); j < e; j = walk_next(j + 1, cells)) {
            const Batch *c = &g_batches[g_order[j]];
            if (c->chunk != b->chunk || c->mat != b->mat || c->tex || c->cloud) break;
            /* Lots of other omni lights are another draw while the scene has a light on (spec_eclairage 3). */
            if (c->oset != b->oset && omni_live() > 0 && g_mats[b->mat].r.prog_omni >= 0) break;
            across = 0;
            if (!lot_picked(c) || (c->glow && !omni_on(c->glow - 1))) continue;
            if (test && !visible_sides(c, fr, eye, &across)) continue;
            if (g_fp_on && g_lot_pick == 2) fp_add(c->c, sqrtf(c->e[0] * c->e[0] + c->e[1] * c->e[1] + c->e[2] * c->e[2]));
            n = lot_ranges(g_vis, n, g_order[j], fr, eye, lot_sides(across, test));
            lots++;
        }
        if (n) draw_lots(g_vis, n, lots, st);
        if (g_scg_twice) {
            /* A group this view draws more than once (the current group linked to itself, spec_scene_reflets 6): its lots
               of the run again, as many times. */
            int t, saved = g_ref_live;
            g_ref_live = 0;
            for (t = 2; t <= g_scg_twice; t++) {
                int k, n2 = 0, lots2 = 0;
                for (k = i; k < j; k++) {
                    const Batch *c = &g_batches[g_order[k]];
                    unsigned ac = 0;
                    if (scg_times(c) < t || !lot_picked(c) || (c->glow && !omni_on(c->glow - 1)) || (test && !visible_sides(c, fr, eye, &ac))) continue;
                    n2 = lot_ranges(g_vis, n2, g_order[k], fr, eye, test ? ac : 0u);
                    lots2++;
                }
                if (n2) draw_lots(g_vis, n2, lots2, st);
            }
            g_ref_live = saved;
        }
        i = j;
    }
}

/* ---- The regions seen while driving (track_view.c) ---- */

/* Stretches of a seen region's lot that follow each other in its buffers, drawn as one; its material bound at its
   first draw, and again for another set of omni lights while the scene has a light on (its groups' set: set); its
   animated map stepped at its first draw in the view (stepped; off: mode 4 ran out, not drawn). */
typedef struct ViewRun {
    Batch *b;
    const ViewDrawn *d;
    int first, count, bound, set;
    int stepped, off;
} ViewRun;

/* A seen set's list for the lights on now, made again when one went on or off (the scene's oset_list). */
static const OmniList *view_set_list(const ViewDrawn *d, int s) {
    ViewSet *vs = &d->set[s];
    if (vs->epoch != omni_epoch()) {
        omni_list_from(d->set_cand + vs->cand, vs->n, vs->c, &vs->list);
        vs->epoch = omni_epoch();
        g_omni_made++;
    }
    return &vs->list;
}

static void view_run_flush(ViewRun *run, DrawState *st) {
    if (!run->count) return;
    /* the sun's kept cascades: what is drawn added to the signature (draw_lots) */
    if (g_sig) sig_add((uint64_t)run->first << 32 | (uint32_t)run->count);
    if (!g_sig_dry) {
        /* An animated map steps at each draw of its mesh in a view (spec_circuits 11.0), as the scene's (draw_batch):
           once a view, at the lot's first stretch drawn. */
        if (run->b->anim && !run->stepped) {
            run->stepped = 1;
            run->off = !banim_drawn(run->b);
        }
        if (run->off) {
            run->count = 0;
            return;
        }
        if (!run->bound) {
            g_view_lit = 1;
            g_view_list = run->set >= 0 && omni_live() > 0 ? view_set_list(run->d, run->set) : 0;
            g_view_key = run->set >= 0 ? run->d->set[run->set].key : 0x7FFFFFFFu;
            batch_prepare(run->b, st);
            g_view_lit = 0;
            run->bound = 1;
        }
        draw_elements(st, run->b->ibo, run->count, run->first);
        prof_count(PROFC_TRACK_DRAWS, 1);
        glview_count(GLC_LOTS, 1);
        glview_count(GLC_TRACK_TRIS, run->count / 3);
    }
    run->count = 0;
}

static void view_run_add(ViewRun *run, int first, int count, DrawState *st) {
    if (run->count && run->first + run->count == first) {
        run->count += count;
        return;
    }
    view_run_flush(run, st);
    run->first = first;
    run->count = count;
}

/* A set's list now (none: -1), and two lists the same lights in the same order (none: no light). */
static const OmniList *view_run_list(const ViewDrawn *d, int set) {
    return set >= 0 ? view_set_list(d, set) : 0;
}

static int same_lights(const OmniList *a, const OmniList *b) {
    int n = a ? a->n : 0;
    return n == (b ? b->n : 0) && (!n || memcmp(a->id, b->id, (size_t)n * sizeof(a->id[0])) == 0);
}

/* The run takes a member's set of omni lights: while the scene has a light on and the lot's material a program with
   them, another draw, bound again, when the lights the set gives now are not those of the run's (draw_range's rule
   for the scene's sets; sets with the same lights drawn as one). */
static void view_run_set(ViewRun *run, int set, DrawState *st) {
    if (run->set == set) return;
    if (omni_live() > 0 && g_mats[run->b->mat].r.prog_omni >= 0 &&
        !same_lights(view_run_list(run->d, run->set), view_run_list(run->d, set))) {
        view_run_flush(run, st);
        run->bound = 0;
    }
    run->set = set;
}

/* A seen lot's group (its members of one LOD range and glow): not drawn while its glow's lamp is off; else whole when
   it lies in its range and inside the view's sides (member by member for their sets of omni lights when it has
   several and the scene a light on), else its members in their range and not wholly outside the sides it reaches
   across (lot_ranges' rule). */
static void view_group_draw(const ViewDrawn *d, const ViewGroup *g, const Frustum *fr, const float eye[3],
                            ViewRun *run, DrawState *st) {
    unsigned across = 0;
    int split = 0, p, lit;
    if ((g->glow && !omni_on(g->glow - 1)) || !lod_box_reach(g->lod_c, g->lod_e, g->in2, g->out2, eye, &split) ||
        !box_sides(g->box.c, g->box.e, fr, &across)) {
        return;
    }
    lit = g->set == -2 && omni_live() > 0 && g_mats[run->b->mat].r.prog_omni >= 0;
    if (g_whole_lots) across = 0;
    if (!split && !across && !lit) {
        if (g->set != -2) view_run_set(run, g->set, st);
        view_run_add(run, g->first, g->count, st);
        return;
    }
    for (p = 0; p < g->mem_n; p++) {
        const ViewMember *m = &d->memb[g->mem + p];
        if (split && !lod_point_in(m->c, g->in2, g->out2, eye)) continue;
        if (across && piece_out(&m->box, fr, across)) {
            glview_count(GLC_PIECE_TRIS, m->count / 3);
            continue;
        }
        view_run_set(run, m->set, st);
        view_run_add(run, m->first, m->count, st);
    }
}

void draw_view_classes(int c0, int c1, const struct Frustum *fr, const float eye[3], DrawState *st) {
    const ViewDrawn *list;
    int n, i, k, gi;
    /* Never in a mapper's view nor the wet ground's (track_view.c). */
    if (g_refl_draw || g_wet_view) return;
    n = view_regions_drawn(&list);
    for (i = 0; i < n; i++) {
        const ViewDrawn *d = &list[i];
        unsigned across = 0;
        int split = 0;
        if (!box_sides(d->box.c, d->box.e, fr, &across) ||
            !lod_box_reach(d->box.c, d->box.e, 0.0f, d->out2, eye, &split)) {
            continue;
        }
        for (k = 0; k < d->lot_n; k++) {
            ViewLot *l = &d->lot[k];
            ViewRun run = {&l->b, d, 0, 0, 0, -1, 0, 0};
            unsigned lot_across = 0;
            /* The sun's kept cascades: a lot whose animated map plays is a moving caster, the others fixed ones
               (lot_picked). */
            if (l->cls < c0 || l->cls >= c1 || !l->b.vbo || !l->b.ibo || !lot_picked(&l->b)) continue;
            if (!box_sides(l->b.c, l->b.e, fr, &lot_across)) continue;
            if (g_fp_on && g_lot_pick == 2) fp_add(l->b.c, v3_len(l->b.e));
            if (g_sig) {
                sig_add((uint64_t)d->serial << 32 ^ (uint64_t)k);
                sig_anim(&l->b);
            }
            for (gi = 0; gi < l->group_n; gi++) view_group_draw(d, &d->group[l->group + gi], fr, eye, &run, st);
            view_run_flush(&run, st);
        }
    }
}

void draw_classes(int c0, int c1, const struct Frustum *fr, const float eye[3], DrawState *st) {
    draw_range(g_order_start[c0], g_order_start[c1], fr, eye, st, 1);
    draw_view_classes(c0, c1, fr, eye, st);
}

void state_end(DrawState *st) {
    if (st->test > 0) gfx_basic_alpha_test(0, 0.0f);
    if (st->cull > 0) gfx_cull(0);
    gfx_bind_vertices(0);
    gfx_bind_indices(0);
    shader_unbind();
    state_reset(st);
}

int track_lot_seen(int p, const Frustum *fr, const float eye[3]) {
    unsigned across = 0;
    return visible_sides(&g_batches[g_order[p]], fr, eye, &across);
}

Frustum g_live_fr;
const struct Frustum *live_frustum(void) {
    return &g_live_fr;
}

void frustum_build(Frustum *fr, const float eye[3], const float f[3], const float r[3], const float u[3], float fov_y, float aspect,
                   float far_plane) {
    /* Slightly wider than the projection so nothing at the screen edge is lost. */
    float ty = tanf(fov_y * 0.5f * 3.14159265f / 180.0f) * 1.05f;
    float tx = ty * aspect;
    int i, k;
    for (k = 0; k < 3; k++) {
        fr->n[0][k] = f[k] * tx - r[k];
        fr->n[1][k] = f[k] * tx + r[k];
        fr->n[2][k] = f[k] * ty - u[k];
        fr->n[3][k] = f[k] * ty + u[k];
        fr->n[4][k] = -f[k];
    }
    for (i = 0; i < 5; i++) {
        fr->d[i] = -(fr->n[i][0] * eye[0] + fr->n[i][1] * eye[1] + fr->n[i][2] * eye[2]);
    }
    fr->d[4] += far_plane;
}

/* A piece's box wholly outside one of those sides of the view (bit i: side i), with visible's own test. */
static int piece_out(const Piece *p, const Frustum *fr, unsigned across) {
    int i;
    for (i = 0; i < 5; i++) {
        const float *n;
        if (!(across & (1u << i))) continue;
        n = fr->n[i];
        if (n[0] * p->c[0] + n[1] * p->c[1] + n[2] * p->c[2] + fr->d[i] + fabsf(n[0]) * p->e[0] + fabsf(n[1]) * p->e[1] +
                fabsf(n[2]) * p->e[2] < 0.0f)
            return 1;
    }
    return 0;
}

/* A merged lot's LOD test (~Merge LOD Lots): its members' centres lie in the box lod_c +- lod_e. 0 when none can be
   in its range; else 1, *split set when some may be outside it (then each is tested as its mesh was, member_in). The
   box's nearest and farthest distances are widened by a thousandth, so that a member at the range's edge is tested
   alone. */
static int members_reach(const Batch *b, const float eye[3], int *split) {
    return lod_box_reach(b->lod_c, b->lod_e, b->lod_in2, b->lod_out2, eye, split);
}

/* The view's tests on a batch (the game's, spec_perf 3.2); across: the sides of the view its box reaches across, and
   LOT_SPLIT for a merged lot that straddles its LOD range. */
static int visible_sides(const Batch *b, const Frustum *fr, const float eye[3], unsigned *across) {
    int split = 0;
    *across = 0;
    if (b->pit && !g_pit_on[b->pit]) {
        return 0;
    }
    if (lot_off(b)) {
        return 0;
    }
    /* A mapper's view takes the reflector meshes whose sphere meets its own, whatever their LOD (the game puts them in
       the buckets itself). */
    if (g_refl_draw && !rmap_lot_in(b, 0)) {
        return 0;
    }
    if (b->lod && !g_refl_draw && b->mem_n) {
        if (!members_reach(b, eye, &split)) return 0;
    } else if (b->lod && !g_refl_draw) {
        /* Drawn when LODIn m < d <= LODOut m (spec_perf 3.2). */
        if (!lod_point_in(b->lod_c, b->lod_in2, b->lod_out2, eye)) return 0;
    }
    if (split) *across |= LOT_SPLIT;
    return box_sides(b->c, b->e, fr, across);
}

int sphere_in(const Frustum *fr, const float c[3], float radius) {
    int i;
    for (i = 0; i < 5; i++) {
        const float *n = fr->n[i];
        float len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (len > 1e-8f && n[0] * c[0] + n[1] * c[1] + n[2] * c[2] + fr->d[i] < -radius * len) return 0;
    }
    return 1;
}

/* The view being drawn as the game's camera keeps it (spec_scene_reflets 3): pitch, yaw, roll of its turn. */
static float g_view_ypr[3];

/* A Dyn's model matrix (GL column-major), 0 when it is not drawn: a free object at its pose (gone once taken away),
   turned on by its ROTATE law while its pose stays; a ROTATE instance at its Euler angles; a Billboard or Stamp turned
   to the view (spec_scene_reflets 3, 4). The vertices were laid with the instance's turn (base): it is undone first. */
static int dyn_matrix(const Dyn *d, float m[16], float c[3]) {
    float n[9];
    int i, j, k;
    memset(m, 0, 16 * sizeof(float));
    m[15] = 1.0f;
    if (d->actor) {
        /* An actor at the pose the race gave it (its vertices are its GMT's, the instance's pose on top). */
        if (!d->shown) return 0;
        for (k = 0; k < 3; k++) {
            m[k] = d->arot[k];
            m[4 + k] = d->arot[3 + k];
            m[8 + k] = d->arot[6 + k];
            m[12 + k] = d->apos[k];
            c[k] = d->apos[k];
        }
        return 1;
    }
    if (d->obj >= 0) {
        float pos[3], rot[9];
        if (!objects_pose_drawn(d->obj, pos, rot)) return 0;
        if (d->rot) {
            float a[3];
            rows_ypr(rot, a);
            a[d->axis] += d->acc;
            ypr_rows(a, n);
        } else {
            memcpy(n, rot, sizeof(n));
        }
        for (k = 0; k < 3; k++) {
            m[k] = n[k];
            m[4 + k] = n[3 + k];
            m[8 + k] = n[6 + k];
            m[12 + k] = pos[k];
            c[k] = pos[k];
        }
        return 1;
    }
    if (d->kind == DYN_BILLBOARD) {
        float a[3] = {0.0f, 3.1415927f - g_view_ypr[1], 0.0f};
        ypr_rows(a, n);
    } else if (d->kind == DYN_STAMP) {
        float a[3] = {g_view_ypr[0], 3.1415927f - g_view_ypr[1], -g_view_ypr[2]};
        ypr_rows(a, n);
    } else {
        ypr_rows(d->ang, n);
    }
    /* Row vectors: v' = (v - p) base^T n + p; column-major m holds A = base^T n by rows. */
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            m[i * 4 + j] = d->base[i] * n[j] + d->base[3 + i] * n[3 + j] + d->base[6 + i] * n[6 + j];
        }
    }
    for (k = 0; k < 3; k++) {
        m[12 + k] = d->pivot[k] - (m[k] * d->pivot[0] + m[4 + k] * d->pivot[1] + m[8 + k] * d->pivot[2]);
        c[k] = d->pivot[k];
    }
    return 1;
}

/* A Dyn outside its meshes' LODIn / LODOut from the view's eye (its box centre carried by its matrix). */
static int dyn_lod_out(const Dyn *d, const float m[16], const float eye[3]) {
    float c[3], d2 = 0.0f;
    int k;
    if (!d->lod) return 0;
    for (k = 0; k < 3; k++) {
        c[k] = m[k] * d->lod_c[0] + m[4 + k] * d->lod_c[1] + m[8 + k] * d->lod_c[2] + m[12 + k] - eye[k];
        d2 += c[k] * c[k];
    }
    d2 *= track_lod_bias();
    return d2 <= d->lod_in2 || d2 > d->lod_out2;
}

/* The ROTATE laws of one picture (spec_scene_reflets 4): while the sweep's real-time clock is under the sweep's time,
   the axis's Euler angle takes speed x the picture's game time; then nothing until the pause is over, when the clock
   starts again (the next sweep goes on the same way). A free object's angle starts again from its pose whenever its
   physics moves it. */
void dyn_laws(double dt) {
    uint64_t now = prof_now();
    int i;
    if (!(dt > 0.0)) dt = 0.0;
    for (i = 0; i < g_dyn_count; i++) {
        Dyn *d = &g_dyn[i];
        double t;
        if (!d->rot || !d->count) continue;
        if (d->obj >= 0) {
            float pos[3], rot[9], cur[12];
            if (objects_pose_drawn(d->obj, pos, rot)) {
                memcpy(cur, rot, sizeof(rot));
                memcpy(cur + 9, pos, sizeof(pos));
                if (memcmp(cur, d->obj_last, sizeof(cur)) != 0) {
                    memcpy(d->obj_last, cur, sizeof(cur));
                    d->acc = 0.0f;
                }
            }
        }
        t = (double)(now - d->t0) * 1.0e-6;
        if ((double)d->dur > t) {
            float step = (float)((double)d->speed * dt);
            if (d->obj >= 0) d->acc = fmodf(d->acc + step, 6.283185482f);
            else d->ang[d->axis] = fmodf(d->ang[d->axis] + step, 6.283185482f);
        } else if ((double)d->dur + (double)d->pause <= t) {
            d->t0 = now;
        }
    }
}

/* The Dyn batches of one pass (opaque and tested, or blended), each with its matrix. VisGroups as any instance. */
/* A Dyn's matrix for its pose rep: a grid model's poses (spec_mods_seuls 8), else dyn_matrix. */
static int dyn_matrix_at(const Dyn *d, int rep, float m[16], float c[3]) {
    int k;
    if (!d->poses) return dyn_matrix(d, m, c);
    memset(m, 0, 16 * sizeof(float));
    m[15] = 1.0f;
    for (k = 0; k < 3; k++) {
        m[k] = d->poses[rep][k];
        m[4 + k] = d->poses[rep][3 + k];
        m[8 + k] = d->poses[rep][6 + k];
        m[12 + k] = d->poses[rep][9 + k];
        c[k] = d->poses[rep][9 + k];
    }
    return 1;
}

/* The port's animated pit crew (crew.h): a man in the view being drawn, and within the game's crew's LOD distance
   (STARTBOX.GMT's LODOut, as its instance would be; spec_stands 8.2). */
const Frustum *g_crew_fr;
int crew_visible(const float c[3], float r) {
    int v = !g_crew_fr || sphere_in(g_crew_fr, c, r);
    if (v && g_fp_on) fp_add(c, r);
    return v;
}

int track_crew_near(const float c[3], const float eye[3], float margin) {
    const Dyn *d;
    float d2 = 0.0f, r;
    int k;
    if (!g_actor[0]) return 1;
    d = &g_dyn[g_actor[0] - 1];
    if (!d->lod) return 1;
    for (k = 0; k < 3; k++) d2 += (c[k] - eye[k]) * (c[k] - eye[k]);
    r = sqrtf(d->lod_out2) + margin;
    return d2 * track_lod_bias() <= r * r;
}

int crew_lod_ok(const float c[3]) {
    const Dyn *d;
    float d2 = 0.0f;
    int k;
    if (!g_actor[0]) return 1;
    d = &g_dyn[g_actor[0] - 1];
    if (!d->lod) return 1;
    for (k = 0; k < 3; k++) d2 += (c[k] - g_live_eye[k]) * (c[k] - g_live_eye[k]);
    return d2 * track_lod_bias() <= d->lod_out2;
}

void draw_dyn(int cls, const Frustum *fr, DrawState *st) {
    int i, k, rep;
    for (i = 0; i < g_dyn_count; i++)
    for (rep = 0; rep < (g_dyn[i].poses ? g_dyn[i].pose_n : 1); rep++) {
        const Dyn *d = &g_dyn[i];
        float m[16], c[3];
        int pushed = 0;
        uint64_t t_actor = d->actor ? prof_now() : 0;
        if (!d->count || (d->vis & ~g_track_run_mask) || !dyn_matrix_at(d, rep, m, c)) continue;
        /* A mapper's view tests each reflector mesh's sphere against its own, whatever the LOD. */
        if (!g_refl_draw && (!sphere_in(fr, c, d->radius) || dyn_lod_out(d, m, g_live_eye))) continue;
        if (d->omni && g_dyn_list && omni_live() > 0) {
            /* Its list in this view, from its sphere where it is now (spec_eclairage 2.4). */
            omni_list_for(c, d->radius, &g_dyn_list[i]);
            g_omni_made++;
        }
        for (k = 0; k < d->count; k++) {
            const Batch *b = &g_batches[g_dyn_batch[d->first + k]];
            int bc = order_class(b);
            if ((cls == ORD_OPAQUE ? bc != ORD_OPAQUE && bc != ORD_TESTED : bc != cls) || lot_off(b)) continue;
            if (g_refl_draw && !rmap_lot_in(b, m)) continue;
            if (b->glow && !omni_on(b->glow - 1)) continue;
            if (g_fp_on) {
                /* drawn into a kept sun cascade: its batch's box where the matrix puts it (a ROTATE's sphere is about its
                   pivot: a balloon's circle) */
                float bc[3];
                int q;
                for (q = 0; q < 3; q++) bc[q] = m[q] * b->c[0] + m[4 + q] * b->c[1] + m[8 + q] * b->c[2] + m[12 + q];
                fp_add(bc, sqrtf(b->e[0] * b->e[0] + b->e[1] * b->e[1] + b->e[2] * b->e[2]));
            }
            if (!pushed) {
                /* The basic program's model-view (as the GL stack had it), and the programs' (track.c's product). */
                float ffp[16];
                gfx_mat_mul(ffp, g_ffp_view, m);
                gfx_basic_modelview(ffp);
                m4_mul(g_dyn_mv, g_view_mv, m);
                g_track_cur_mv = g_dyn_mv;
                g_mv_serial++;
                pushed = 1;
            }
            draw_batch(b, st);
            if (d->actor) {
                g_actor_draws++;
                g_actor_tris += (unsigned)(b->icount / 3);
            }
        }
        if (d->actor && pushed) {
            g_actor_shown++;
            g_actor_us += prof_now() - t_actor;
        }
        if (pushed) {
            gfx_basic_modelview(g_ffp_view);
            g_track_cur_mv = g_view_mv;
            g_mv_serial++;
        }
    }
}

int track_in_scene(void) {
    return g_live_on;
}

unsigned track_run_mask(void) {
    return g_live_on ? g_track_run_mask : ~0u;
}


int track_points_out_of_view(const float (*pts)[3], int n) {
    int i, k;
    if (!g_live_on) return 0;
    for (i = 0; i < 5; i++) {
        const float *pn = g_live_fr.n[i];
        for (k = 0; k < n; k++) {
            if (pn[0] * pts[k][0] + pn[1] * pts[k][1] + pn[2] * pts[k][2] + g_live_fr.d[i] >= 0.0f) break;
        }
        if (k == n) return 1;
    }
    return 0;
}

/* The base map a lot shows now (material_states): a signal lamp's own, the animated frame, else the material's. */
static unsigned lot_base_map(const Batch *b) {
    unsigned t = g_mats[b->mat].tex[RS_T0];
    if (b->tex) return b->tex;
    if (g_mat_frame[0] && g_mat_frame[0][b->mat]) t = g_mat_frame[0][b->mat];
    if (g_mats[b->mat].video) t = movie_texture(g_mats[b->mat].video);
    if (g_mats[b->mat].mirror) t = cockpit_mirror_shown(t);
    return t;
}

/* A receiving lot with the projection's program (spec_phares 6.4, 6.5): its material's culling and, blended, the
   projection mixed by alpha; base map, buffers and model-view. 0 when its layout has no program. */
static int project_lot_bind(const Batch *b, const LightsBeam *lb, unsigned *bound_vbo, int *bound_mat) {
    const TMat *t = &g_mats[b->mat];
    unsigned vbo = b->chunk >= 0 ? g_chunk_vbo[b->chunk] : b->vbo;
    GfxProjParams pp = lb->pp;
    pp.ref = t->r.test ? t->r.ref : 0.0f;
    pp.alpha = t->r.amb[3];
    if (!shader_proj_bind(&t->r, lot_base_map(b), t->tex[RS_SPEC], 1, lb->tex, &pp)) return 0;
    gfx_cull(t->r.cull);
    lights_receiver_blend(lb, t->r.blend);
    shader_modelview(g_track_cur_mv);
    if (*bound_vbo != vbo || *bound_mat != b->mat) {
        gfx_bind_vertices(vbo);
        shader_arrays(&t->r, 0);
        *bound_vbo = vbo;
        *bound_mat = b->mat;
    }
    return 1;
}

/* A beam's lists of receivers (spec_phares 6.4), kept from one of its refreshes to the next: the fixed scene's meshes and
   the moveable objects whose sphere reached its volume then. One per car (the beam's id + 2: -2 the safety car). */
typedef struct BeamLists {
    uint8_t *mesh, *dyn;
    int mesh_n, dyn_n;
    unsigned epoch;
} BeamLists;
static BeamLists g_beam_lists[GAME_SLOTS + 3];

void beam_lists_free(void) {
    int i;
    for (i = 0; i < (int)(sizeof(g_beam_lists) / sizeof(g_beam_lists[0])); i++) {
        free(g_beam_lists[i].mesh);
        free(g_beam_lists[i].dyn);
    }
    memset(g_beam_lists, 0, sizeof(g_beam_lists));
}

/* The lists made again: every mesh, every moveable object against the beam's volume as it is now. */
static void beam_lists_make(BeamLists *bl, const LightsBeam *lb) {
    int i;
    if (bl->mesh_n != g_recv_mesh_n || !bl->mesh) {
        free(bl->mesh);
        bl->mesh = xmalloc((size_t)(g_recv_mesh_n + 8) / 8);
        bl->mesh_n = g_recv_mesh_n;
    }
    if (bl->dyn_n != g_dyn_count || !bl->dyn) {
        free(bl->dyn);
        bl->dyn = xmalloc((size_t)(g_dyn_count + 8) / 8);
        bl->dyn_n = g_dyn_count;
    }
    memset(bl->mesh, 0, (size_t)(g_recv_mesh_n + 8) / 8);
    memset(bl->dyn, 0, (size_t)(g_dyn_count + 8) / 8);
    for (i = 0; i < g_recv_mesh_n; i++) {
        if (!lights_sphere_out(lb, g_recv_mesh[i].c, g_recv_mesh[i].r)) bl->mesh[i >> 3] |= (uint8_t)(1u << (i & 7));
    }
    for (i = 0; i < g_dyn_count && lb->dyn; i++) {
        const Dyn *d = &g_dyn[i];
        float m[16], c[3];
        if (d->count && dyn_matrix(d, m, c) && !lights_sphere_out(lb, c, d->radius)) bl->dyn[i >> 3] |= (uint8_t)(1u << (i & 7));
    }
    bl->epoch = lb->epoch;
}

/* The port's choice PORT_BEAM_PIECES (the console): the receivers of a beam are the pieces of the fixed scene's lots that
   its volume and the view reach in this picture, and the moveable objects inside it now; no list is kept from one
   picture to the next (the game's lists of meshes, made again every 0.1033 s: track_project). The triangles drawn are
   those of the game's lists inside the volume; the console's GPU pays for each triangle sent. */
static void project_pieces(const LightsBeam *lb, unsigned *draws, unsigned *tris) {
    unsigned nd = 0, nt = 0, vbo = 0;
    int cls, i, mat = -1, cells = draw_cells_view(&g_live_fr, g_live_eye);
    g_track_cur_mv = g_view_mv;
    g_mv_serial++;
    for (cls = ORD_OPAQUE; cls < ORD_COUNT; cls++) {
        for (i = walk_next(g_order_start[cls], cells); i < g_order_start[cls + 1]; i = walk_next(i + 1, cells)) {
            const Batch *b = &g_batches[g_order[i]];
            unsigned across = 0, ibo;
            int p, run_first = -1, run_count = 0;
            if (b->cloud || (b->chunk >= 0 ? !g_chunk_vbo[b->chunk] : !b->vbo)) continue;
            if (!visible_sides(b, &g_live_fr, g_live_eye, &across) || lights_box_out(lb, b->c, b->e)) continue;
            if (!project_lot_bind(b, lb, &vbo, &mat)) continue;
            ibo = b->chunk >= 0 ? g_chunk_ibo[b->chunk] : b->ibo;
            gfx_bind_indices(ibo);
            if (across & LOT_SPLIT) {
                member_draws(b, g_live_eye, &nd, &nt);
                continue;
            }
            if (!b->piece_n) {
                gfx_draw_indexed(b->chunk >= 0 ? b->first : 0, b->icount);
                nd++;
                nt += (unsigned)b->icount / 3;
                continue;
            }
            for (p = 0; p <= b->piece_n; p++) {
                int i0 = p * PIECE_IDX, count = i0 + PIECE_IDX < b->icount ? PIECE_IDX : b->icount - i0;
                int in = p < b->piece_n && !lights_box_out(lb, g_piece[b->piece + p].c, g_piece[b->piece + p].e) &&
                         !piece_out(&g_piece[b->piece + p], &g_live_fr, across);
                if (in && run_first >= 0 && run_first + run_count == i0) {
                    run_count += count;
                    continue;
                }
                if (run_first >= 0) {
                    gfx_draw_indexed((b->chunk >= 0 ? b->first : 0) + run_first, run_count);
                    nd++;
                    nt += (unsigned)run_count / 3;
                    run_first = -1;
                }
                if (in) {
                    run_first = i0;
                    run_count = count;
                }
            }
        }
    }
    if (lb->dyn) {
        for (i = 0; i < g_dyn_count; i++) {
            const Dyn *d = &g_dyn[i];
            float m[16], c[3];
            int k, pushed = 0;
            if (!d->count || (d->vis & ~g_track_run_mask) || !dyn_matrix(d, m, c) || !sphere_in(&g_live_fr, c, d->radius) ||
                lights_sphere_out(lb, c, d->radius))
                continue;
            for (k = 0; k < d->count; k++) {
                const Batch *b = &g_batches[g_dyn_batch[d->first + k]];
                if (order_class(b) <= ORD_SKY_BLEND || lot_off(b) || !b->vbo) continue;
                if (!pushed) {
                    m4_mul(g_dyn_mv, g_view_mv, m);
                    g_track_cur_mv = g_dyn_mv;
                    g_mv_serial++;
                    pushed = 1;
                }
                if (!project_lot_bind(b, lb, &vbo, &mat)) continue;
                gfx_bind_indices(b->ibo);
                gfx_draw_indexed(0, b->icount);
                nd++;
                nt += (unsigned)b->icount / 3;
            }
            if (pushed) {
                g_track_cur_mv = g_view_mv;
                g_mv_serial++;
            }
        }
    }
    gfx_bind_vertices(0);
    gfx_bind_indices(0);
    *draws = nd;
    *tris = nt;
}

/* ---- shadows (spec_ombres; shadows.c) ---- */

int track_shadow_env(TrackShadowEnv *e) {
    if (!g_scene_loaded) return 0;
    memset(e, 0, sizeof(*e));
    memcpy(e->light_dir, g_scene.light_dir, sizeof(e->light_dir));
    memcpy(e->ambient, g_scene.ambient, sizeof(e->ambient));
    memcpy(e->light_color, g_scene.light_color, sizeof(e->light_color));
    tod_load();
    e->tod_ok = g_tod.ok;
    e->day = (g_day_mask & 1024u) == 0;
    e->min_sine = g_tod.shadow_min;
    return 1;
}

void track_shadow_fog(float fog[4], float color[3]) {
    fog[0] = g_fog_in * g_fog_scale;
    fog[1] = g_fog_out * g_fog_scale;
    fog[2] = g_fog_density / g_fog_scale;
    fog[3] = g_fog ? (float)g_fog : 0.0f;
    memcpy(color, g_fog_color, 3 * sizeof(float));
}

int track_shadow_caster_pose(int tc, float centre[3]) {
    const TrackCaster *k;
    float m[16], c[3];
    int i;
    if (tc < 0 || tc >= g_tcast_n) return 0;
    k = &g_tcast[tc];
    if (k->vis & ~(g_session_mask & g_day_mask)) return 0;
    if (k->dyn < 0) {
        memcpy(centre, k->c, 3 * sizeof(float));
        return 1;
    }
    if (!dyn_matrix(&g_dyn[k->dyn], m, c)) return 0;
    for (i = 0; i < 3; i++) centre[i] = m[i] * k->c[0] + m[4 + i] * k->c[1] + m[8 + i] * k->c[2] + m[12 + i];
    return 1;
}

void track_shadow_caster_draw(int tc, const float light_view[16]) {
    const TrackCaster *k;
    float mv[16];
    int i;
    if (tc < 0 || tc >= g_tcast_n) return;
    k = &g_tcast[tc];
    memcpy(mv, light_view, sizeof(mv));
    if (k->dyn >= 0) {
        float m[16], c[3];
        if (!dyn_matrix(&g_dyn[k->dyn], m, c)) return;
        m4_mul(mv, light_view, m);
    }
    gfx_basic_modelview(mv);
    gfx_basic_arrays_off(GFX_ARR_NRM | GFX_ARR_COL);
    gfx_basic_arrays_on(GFX_ARR_POS);
    if (k->texture) {
        /* TEXTURE: the alpha of the base map, added (ONE, ONE). */
        gfx_basic_arrays_on(GFX_ARR_UV);
        gfx_basic_texture(1);
        gfx_blend(1);
        gfx_blend_func(GFX_ONE, GFX_ONE);
    } else {
        gfx_basic_arrays_off(GFX_ARR_UV);
        gfx_basic_texture(0);
        gfx_blend(0);
    }
    for (i = 0; i < k->count; i++) {
        const CastDraw *d = &g_cdraw[k->first + i];
        if (k->texture) {
            unsigned t = d->mat >= 0 ? g_mats[d->mat].tex[RS_T0] : 0;
            if (d->mat >= 0 && g_mat_frame[0] && g_mat_frame[0][d->mat]) t = g_mat_frame[0][d->mat];
            if (!t || (t & 0xFF000000u) == TEX_HOLD) continue;
            gfx_basic_bind(t);
        }
        gfx_bind_vertices(d->vbo);
        gfx_basic_pointers(20, 0, 3, -1, k->texture ? 12 : -1);
        gfx_bind_indices(d->ibo);
        gfx_draw_indexed(0, d->icount);
    }
    if (k->texture) {
        gfx_basic_texture(0);
        gfx_blend(0);
    }
}

/* A receiving lot's draws: all of it, or its pieces inside the view and the shadow's volume. */
static void shadow_lot(const Batch *b, const ShadowProj *p, unsigned across, unsigned *nd, unsigned *nt) {
    int q, run_first = -1, run_count = 0;
    if (!b->piece_n) {
        gfx_draw_indexed(b->chunk >= 0 ? b->first : 0, b->icount);
        (*nd)++;
        *nt += (unsigned)b->icount / 3;
        return;
    }
    for (q = 0; q <= b->piece_n; q++) {
        int i0 = q * PIECE_IDX, count = i0 + PIECE_IDX < b->icount ? PIECE_IDX : b->icount - i0;
        int in = q < b->piece_n && !shadows_box_out(p, g_piece[b->piece + q].c, g_piece[b->piece + q].e) &&
                 !piece_out(&g_piece[b->piece + q], &g_live_fr, across);
        if (in && run_first >= 0 && run_first + run_count == i0) {
            run_count += count;
            continue;
        }
        if (run_first >= 0) {
            gfx_draw_indexed((b->chunk >= 0 ? b->first : 0) + run_first, run_count);
            (*nd)++;
            *nt += (unsigned)run_count / 3;
            run_first = -1;
        }
        if (in) {
            run_first = i0;
            run_count = count;
        }
    }
}

/* The receivers of a shadow (spec_ombres 6.2): the fixed scene's lots made of ShadowReceiver meshes that the view draws
   and the shadow's volume reaches (never the sky's, nor those of bucket 4: the game leaves the materials flagged
   0x40000 out), of each the pieces inside both, with the shadow's program and the fixed receivers' tests; then, for a
   shadow that falls on the moveable receivers, the receiving lots of the moveable instances (where they stand, at a
   free object's pose, turning), whole and without those tests. */
void track_shadow_receive(const ShadowProj *p) {
    GfxShadowParams sp = p->sp;
    unsigned nd = 0, nt = 0, vbo = 0;
    int cls, i, k, mat = -1, pass, cells;
    if (!g_scene_loaded || !g_live_on) return;
    cells = draw_cells_view(&g_live_fr, g_live_eye);
    g_track_cur_mv = g_view_mv;
    g_mv_serial++;
    for (pass = 1; pass <= (p->mobile ? 2 : 1); pass++) {
        int bound = 0;
        sp.dir[3] = pass == 1 && !(shadows_debug() & 1) ? 1.0f : 0.0f;
        for (cls = ORD_OPAQUE; cls < ORD_COUNT; cls++) {
            if (cls == ORD_B4) continue;
            for (i = walk_next(g_order_start[cls], cells); i < g_order_start[cls + 1]; i = walk_next(i + 1, cells)) {
                const Batch *b = &g_batches[g_order[i]];
                unsigned across = 0, v;
                if (b->recv != pass || b->cloud || (b->chunk >= 0 ? !g_chunk_vbo[b->chunk] : !b->vbo)) continue;
                if (!visible_sides(b, &g_live_fr, g_live_eye, &across) || shadows_box_out(p, b->c, b->e)) continue;
                if (!bound) {
                    if (!shader_shadow_bind(p->blot, p->blur, p->map, p->blot_tex, &sp)) return;
                    shader_modelview(g_track_cur_mv);
                    bound = 1;
                }
                v = b->chunk >= 0 ? g_chunk_vbo[b->chunk] : b->vbo;
                if (vbo != v || mat != b->mat) {
                    gfx_bind_vertices(v);
                    shader_arrays(&g_mats[b->mat].r, 0);
                    vbo = v;
                    mat = b->mat;
                }
                gfx_bind_indices(b->chunk >= 0 ? g_chunk_ibo[b->chunk] : b->ibo);
                shadow_lot(b, p, across, &nd, &nt);
            }
        }
    }
    if (p->mobile) {
        int bound = 0;
        sp.dir[3] = 0.0f;
        for (i = 0; i < g_dyn_count; i++) {
            const Dyn *d = &g_dyn[i];
            float m[16], c[3];
            int pushed = 0;
            if (!d->count || (d->vis & ~g_track_run_mask) || !dyn_matrix(d, m, c) || !sphere_in(&g_live_fr, c, d->radius) ||
                shadows_sphere_out(p, c, d->radius))
                continue;
            for (k = 0; k < d->count; k++) {
                const Batch *b = &g_batches[g_dyn_batch[d->first + k]];
                int bc = order_class(b);
                if (!b->recv || bc <= ORD_SKY_BLEND || bc == ORD_B4 || lot_off(b) || !b->vbo) continue;
                if (!bound) {
                    if (!shader_shadow_bind(p->blot, p->blur, p->map, p->blot_tex, &sp)) return;
                    bound = 1;
                }
                if (!pushed) {
                    m4_mul(g_dyn_mv, g_view_mv, m);
                    g_track_cur_mv = g_dyn_mv;
                    g_mv_serial++;
                    shader_modelview(g_track_cur_mv);
                    pushed = 1;
                }
                gfx_bind_vertices(b->vbo);
                shader_arrays(&g_mats[b->mat].r, 0);
                vbo = b->vbo;
                mat = b->mat;
                gfx_bind_indices(b->ibo);
                gfx_draw_indexed(0, b->icount);
                nd++;
                nt += (unsigned)b->icount / 3;
            }
            if (pushed) {
                g_track_cur_mv = g_view_mv;
                g_mv_serial++;
            }
        }
    }
    shadows_count(1, nd, nt);
}

void track_project(const LightsBeam *lb, unsigned *draws, unsigned *tris) {
    unsigned nd = 0, nt = 0, vbo = 0;
    int cls, i, mat = -1, cells;
    BeamLists *bl;
    *draws = *tris = 0;
    if (!g_scene_loaded || !g_live_on || lb->car + 2 < 0 || lb->car + 2 >= (int)(sizeof(g_beam_lists) / sizeof(g_beam_lists[0]))) return;
    if (port_on(PORT_BEAM_PIECES)) {
        project_pieces(lb, draws, tris);
        return;
    }
    bl = &g_beam_lists[lb->car + 2];
    cells = draw_cells_view(&g_live_fr, g_live_eye);
    /* The game makes a projector's list again when 0.1033 s have passed since it last did (lights.c holds the clock:
       lb->refresh); between two, the list stays while the texture follows the car. */
    if (lb->refresh || !bl->mesh || bl->mesh_n != g_recv_mesh_n || bl->dyn_n != g_dyn_count || bl->epoch != lb->epoch) beam_lists_make(bl, lb);
    g_track_cur_mv = g_view_mv;
    g_mv_serial++;
    /* The fixed scene's lots, every bucket but the sky's, that the view draws: of each, the stretches of the meshes in
       the beam's list, whole (the GPU clips what the view does not show, as in the game, which draws the whole list). */
    for (cls = ORD_OPAQUE; cls < ORD_COUNT; cls++) {
        for (i = walk_next(g_order_start[cls], cells); i < g_order_start[cls + 1]; i = walk_next(i + 1, cells)) {
            const Batch *b = &g_batches[g_order[i]];
            unsigned across = 0, ibo = 0;
            int k, base, run_first = -1, run_count = 0, bound = 0; /* bound: 1 the lot's program and buffers, -1 none */
            /* Only the lots this view draws (a group's or a reflection mapper's own copies are not the view's). */
            if (b->cloud || !b->brecv_n || lot_off(b) || (b->chunk >= 0 ? !g_chunk_vbo[b->chunk] : !b->vbo)) continue;
            if (!visible_sides(b, &g_live_fr, g_live_eye, &across)) continue;
            base = b->chunk >= 0 ? b->first : 0;
            for (k = 0; k <= b->brecv_n; k++) {
                const RecvRange *rr = k < b->brecv_n ? &g_recv_range[b->brecv + k] : 0;
                int lo = 0, n = 0;
                if (rr && !(bl->mesh[rr->mesh >> 3] & (1u << (rr->mesh & 7)))) continue;
                {
                    if (rr) {
                        lo = rr->first;
                        n = rr->count;
                        if (run_first >= 0 && run_first + run_count == lo) {
                            run_count += n;
                            continue;
                        }
                    }
                    if (run_first >= 0) {
                        if (!bound) {
                            bound = project_lot_bind(b, lb, &vbo, &mat) ? 1 : -1;
                            if (bound > 0) {
                                ibo = b->chunk >= 0 ? g_chunk_ibo[b->chunk] : b->ibo;
                                gfx_bind_indices(ibo);
                            }
                        }
                        if (bound > 0) {
                            gfx_draw_indexed(base + run_first, run_count);
                            nd++;
                            nt += (unsigned)run_count / 3;
                        }
                        run_first = -1;
                    }
                    if (rr) {
                        run_first = lo;
                        run_count = n;
                    }
                }
            }
        }
    }
    /* The moveable objects (free props, turning instances) are the scene's moveable instances: lit with Headlights On
       Cars and Dyn=True only; those of the beam's list. */
    if (lb->dyn) {
        for (i = 0; i < g_dyn_count; i++) {
            const Dyn *d = &g_dyn[i];
            float m[16], c[3];
            int k, pushed = 0;
            if (!(bl->dyn[i >> 3] & (1u << (i & 7)))) continue;
            if (!d->count || (d->vis & ~g_track_run_mask) || !dyn_matrix(d, m, c) || !sphere_in(&g_live_fr, c, d->radius) ||
                dyn_lod_out(d, m, g_live_eye))
                continue;
            for (k = 0; k < d->count; k++) {
                const Batch *b = &g_batches[g_dyn_batch[d->first + k]];
                if (order_class(b) <= ORD_SKY_BLEND || lot_off(b) || !b->vbo) continue;
                if (!pushed) {
                    m4_mul(g_dyn_mv, g_view_mv, m);
                    g_track_cur_mv = g_dyn_mv;
                    g_mv_serial++;
                    pushed = 1;
                }
                if (!project_lot_bind(b, lb, &vbo, &mat)) continue;
                gfx_bind_indices(b->ibo);
                gfx_draw_indexed(0, b->icount);
                nd++;
                nt += (unsigned)b->icount / 3;
            }
            if (pushed) {
                g_track_cur_mv = g_view_mv;
                g_mv_serial++;
            }
        }
    }
    gfx_bind_vertices(0);
    gfx_bind_indices(0);
    *draws = nd;
    *tris = nt;
}

/* The last sun cascade's cars (track_sun_shadows): a car whose shadow falls wholly where the cascade before reads it
   (its sphere, stretched by its shadow's length at the sun's height, inside g_live_hole's sphere) is not drawn there. */
float g_live_hole[4], g_live_hole_k;

int track_sphere_visible(const float center[3], float radius) {
    int i;
    if (!g_live_on || !center) {
        return 1;
    }
    if (g_live_hole[3] > 0.0f) {
        float dx = center[0] - g_live_hole[0], dy = center[1] - g_live_hole[1], dz = center[2] - g_live_hole[2];
        if (sqrtf(dx * dx + dy * dy + dz * dz) + radius * g_live_hole_k < g_live_hole[3]) return 0;
    }
    for (i = 0; i < 5; i++) {
        const float *n = g_live_fr.n[i];
        float len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        float s = n[0] * center[0] + n[1] * center[1] + n[2] * center[2] + g_live_fr.d[i];
        if (len < 1e-8f) {
            continue;
        }
        if (s < -radius * len) {
            return 0;
        }
    }
    /* a car (or a piece of one) drawn into a kept sun cascade: where it is drawn (track_sun_shadows) */
    if (g_fp_on) fp_add(center, radius);
    return 1;
}

/* Test word "carsolo" (track_test_car_solo): the cars alone in the main view, and the pictures drawn so far. */
static int g_car_solo;
static unsigned g_car_solo_pics;

void track_test_car_solo(int on) {
    g_car_solo = on;
}

/* A view's axes from its eye, its target and its up (0: level with the horizon): f toward the target, r and u the
   picture's right and up (track_draw's, and the cars' cover map's view volumes, track_car_cover_view). */
void view_frame(const float eye[3], const float target[3], const float *up, float f[3], float r[3], float u[3]) {
    float len;
    int have_up = up != 0;
    f[0] = target[0] - eye[0];
    f[1] = target[1] - eye[1];
    f[2] = target[2] - eye[2];
    len = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (len < 1e-6f) {
        f[0] = 0;
        f[1] = 0;
        f[2] = 1;
    } else {
        f[0] /= len;
        f[1] /= len;
        f[2] /= len;
    }
    /* Swingman leaves this unset, so the chase stays level with the horizon.
       A cockpit, nose, onboard, mirror or monitor view passes the car's up. */
    if (have_up) {
        r[0] = up[1] * f[2] - up[2] * f[1];
        r[1] = up[2] * f[0] - up[0] * f[2];
        r[2] = up[0] * f[1] - up[1] * f[0];
        len = sqrtf(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
        if (len < 1e-4f) have_up = 0;
        else {
            r[0] /= len;
            r[1] /= len;
            r[2] /= len;
        }
    }
    if (!have_up) {
        r[0] = f[2];
        r[1] = 0;
        r[2] = -f[0];
        len = sqrtf(r[0] * r[0] + r[2] * r[2]);
        if (len < 1e-6f) {
            r[0] = 1;
            r[1] = 0;
            r[2] = 0;
        } else {
            r[0] /= len;
            r[2] /= len;
        }
    }
    u[0] = f[1] * r[2] - f[2] * r[1];
    u[1] = f[2] * r[0] - f[0] * r[2];
    u[2] = f[0] * r[1] - f[1] * r[0];
}

/* ~GPU Test of this view (and its cycle), said in the log whenever it changes. */
static void gpu_test_mode(void) {
    g_gpu_test = (int)settings_value("~GPU Test", 0.0f);
    {
        /* "~GPU Test Cycle" = N (rfvita_options.ini; port measuring tool, 0 by default): ~GPU Test takes in turn 0, 1, 2,
           4, 64, 32, 8 and 16, N seconds each, again and again, so that one session on the console measures them all.
           The cycle starts again after a pause of more than 2 s between two 3D pictures (a load, the menu). */
        static const int seq[8] = {0, 1, 2, 4, 64, 32, 8, 16};
        static uint64_t t0, last;
        float cyc = settings_value("~GPU Test Cycle", 0.0f);
        if (cyc > 0.0f) {
            uint64_t now = thread_now_us();
            if (!t0 || now - last > 2000000u) t0 = now;
            last = now;
            g_gpu_test = seq[(unsigned)((now - t0) / (uint64_t)(cyc * 1000000.0f)) % 8u];
        }
    }
    {
        /* Said in the log whenever it changes: a picture taken with it is not the game's. */
        static int said;
        if (g_gpu_test != said) {
            char line[260];
            said = g_gpu_test;
            snprintf(line, sizeof(line),
                     "gpu test: ~GPU Test = %d%s%s%s%s%s%s%s%s", said, said ? " ACTIVE (not the game's picture):" : " (off: the game's picture)",
                     (said & 1) ? " 3D views at half size;" : "", (said & 2) ? " no rear view;" : "", (said & 4) ? " no blended track lots;" : "",
                     (said & 8) ? " no sky;" : "", (said & 16) ? " no HUD;" : "", (said & 32) ? " track lots with the fixed pipeline;" : "",
                     (said & 64) ? " no alpha-tested track lots;" : "");
            glview_log(line);
        }
    }
}

/* The view begins: its scene (lens, mirror, far plane, run mask), its frustum, its groups and its turn; w and h
   halved by ~GPU Test. */
static void view_begin(float x, float y, float *view_w, float *view_h, const float eye[3], const float f[3], const float r[3],
                       const float u[3], Frustum *fr) {
    float w = *view_w, h = *view_h;
    GlviewScene s = g_scene;
    if (g_lens_fov > 1.0f) s.fov_y = g_lens_fov;
    if (g_lens_near > 0.0f) s.near_plane = g_lens_near;
    if (g_lens_far > 0.0f) s.far_plane = g_lens_far;
    g_in_mirror = g_mirror_next;
    g_mirror_next = 0;
    /* A mesh of the texture MIRROR drawn inside the rear view (PORT_MIRROR_IN_MIRROR). */
    cockpit_mirror_drawing(g_in_mirror);
    /* The main view's far plane x f; the rear view keeps its own (spec_perf 2.5, 3.3). Rear view with Rearview
       Cull: the VisGroups bit 32 leaves the run mask (spec_perf 1.7). */
    if (!g_in_mirror && !g_refl_draw) s.far_plane *= g_detail_f;
    g_track_run_mask = (g_in_mirror && settings_value("Rearview Cull", 1.0f) > 0 ? ~32u : ~0u) & g_session_mask & g_day_mask;
    /* A mapper's view puts its reflector meshes in the buckets itself, VisGroups untested. */
    if (g_refl_draw) g_track_run_mask = ~0u;
    s.fov_x = g_lens_fov_x;
    g_lens_fov = g_lens_near = g_lens_far = g_lens_fov_x = 0;
    gpu_test_mode();
    if (g_gpu_test & 1) {
        w *= 0.5f;
        h *= 0.5f;
    }
    glview_begin_scene(x, y, w, h, &s);
    frustum_build(fr, eye, f, r, u, s.fov_y, fmaxf(w, 8.0f) / fmaxf(h, 8.0f), s.far_plane);
    g_live_fr = *fr;
    g_live_on = 1;
    memcpy(g_live_eye, eye, sizeof(g_live_eye));
    /* The scene's groups this view draws (spec_scene_reflets 6): the current group follows this view's camera. */
    if (!g_refl_draw) scg_view(g_wet_view ? g_wv.eye : eye);
    /* The view's turn as the game keeps a camera's (spec_scene_reflets 3): its axis of sight (-sin y cos x, sin x,
       cos y cos x), its right and up for the roll. Billboards and Stamps face it. */
    g_view_ypr[0] = asinf(f[1] < -1.0f ? -1.0f : f[1] > 1.0f ? 1.0f : f[1]);
    g_view_ypr[1] = atan2f(-f[0], f[2]);
    g_view_ypr[2] = atan2f(-r[1], u[1]);
    /* The cars drawn in this view are kept as the beams' receivers when a beam may light them (spin.c). */
    spin_receivers_begin(lights_cars_lit() || (!g_in_mirror && shadows_cars_receive()));
    if (!g_in_mirror && !g_refl_draw && !g_wet_view) {
        float d[14] = {eye[0], eye[1], eye[2], f[0], f[1], f[2], u[0], u[1], u[2], s.fov_y, s.near_plane, s.far_plane, w, h};
        memcpy(g_dbg_view, d, sizeof(d));
    }
    *view_w = w;
    *view_h = h;
}

/* The view's colour cleared: black and white in turn for "carsolo", the SCN's Color, a mapper's own, else the fog's. */
static void view_clear(int solo) {
    if (solo) {
        float c = (g_car_solo_pics++ & 1u) ? 1.0f : 0.0f, bg[4] = {c, c, c, 1};
        gfx_clear(GFX_CLEAR_COLOR, bg);
    } else {
        int v = g_in_mirror ? 1 : 0;
        float fog[4] = {g_fog_color[0], g_fog_color[1], g_fog_color[2], 1};
        if (g_scn.clear[v]) {
            fog[0] = g_scn.color[v][0];
            fog[1] = g_scn.color[v][1];
            fog[2] = g_scn.color[v][2];
        }
        if (g_refl_draw) {
            /* A mapper's view: its own colour (grey 0x808080, black for a PLANAR one). */
            float c = g_rmap[g_refl_draw - 1].type == RMAP_PLANAR ? 0.0f : 128.0f / 255.0f;
            fog[0] = fog[1] = fog[2] = c;
            gfx_clear(GFX_CLEAR_COLOR, fog);
        } else if (g_scn.clear[v] || port_on(PORT_VIEW_NO_CLEAR)) gfx_clear(GFX_CLEAR_COLOR, fog);
    }
}

/* The programs' frame of this view, and the scene's omni lights seen from it. */
/* The programs' frame of a view: camera, its projection, sun (towards it), ambient and sun colours, fog. */
static void view_frame_block(const float m[16], int solo, RFrame *rf) {
    float l = sqrtf(g_scene.light_dir[0] * g_scene.light_dir[0] + g_scene.light_dir[1] * g_scene.light_dir[1] +
                    g_scene.light_dir[2] * g_scene.light_dir[2]);
    int k;
    memcpy(rf->view, m, sizeof(rf->view));
    glview_projection(rf->proj);
    for (k = 0; k < 3; k++) {
        rf->sun_dir[k] = l > 1e-6f ? -g_scene.light_dir[k] / l : 0.0f;
        rf->ambient[k] = g_scene.ambient[k];
        rf->sun_color[k] = g_scene.light_color[k];
        rf->fog_color[k] = g_fog_color[k];
    }
    rf->fog[0] = g_fog_in * g_fog_scale;
    rf->fog[1] = g_fog_out * g_fog_scale;
    rf->fog[2] = g_fog_density / g_fog_scale;
    rf->fog[3] = g_fog && !solo ? (float)g_fog : 0.0f;
}

static void programs_frame(const float m[16], int solo) {
    RFrame rf;
    memcpy(g_view_mv, m, sizeof(g_view_mv));
    g_track_cur_mv = g_view_mv;
    g_mv_serial++;
    view_frame_block(m, solo, &rf);
    /* The port's sun shadows and clouds' shadows (~Dynamic Shadows, ~Cloud Shadows): the main view's programs read
       them, no other view's; the spots (~Spot Lights) every view's. */
    scene_light_params(rf.sun_dir);
    if (!g_in_mirror && !g_refl_draw && !g_wet_view) sun_view_params(m);
    else sun_view_spots(m);
    if (g_wet_view) {
        memcpy(g_wv.view, rf.view, sizeof(g_wv.view));
        memcpy(g_wv.proj, rf.proj, sizeof(g_wv.proj));
    }
    shader_frame(&rf);
    /* The scene's omni lights in this view's eye space; the groups' lists are taken again (spec_eclairage 2.2). */
    omni_view(m);
    g_omni_view++;
}

/* ~Sky Cloud Definition (sky_picture.c): the main view's dome marched into a picture of a reduced definition before
   the view opens on the screen: the view's lens (its own width of field: the picture's rectangle rounds its aspect),
   camera and fog, the sky's planes (draw_sky), the dome alone. */
static void sky_picture_view(float x, float y, float w, float h, const float eye[3], const float m[16]) {
    GlviewScene s = g_scene;
    DrawState st;
    RFrame rf;
    float proj[16], aspect;
    int r[4];
    if (g_mirror_next || g_refl_draw || g_wet_view || g_car_solo || !track_sky_marched()) return;
    if (!sky_picture_begin(x, y, w, h, r)) return;
    if (g_lens_fov > 1.0f) s.fov_y = g_lens_fov;
    if (g_lens_near > 0.0f) s.near_plane = g_lens_near;
    aspect = (float)((int)w < 8 ? 8 : (int)w) / (float)((int)h < 8 ? 8 : (int)h);
    s.fov_x = g_lens_fov_x > 0.0f ? g_lens_fov_x
                                  : 2.0f * atanf(tanf(s.fov_y * 0.5f * 3.14159265f / 180.0f) * aspect) * 180.0f / 3.14159265f;
    glview_begin_scene((float)r[0], (float)r[1], (float)r[2], (float)r[3], &s);
    memcpy(g_sky_cam, eye, sizeof(g_sky_cam));
    memcpy(g_view_mv, m, sizeof(g_view_mv));
    sky_frame_vertices();
    glview_scene_far(10000.0f);
    glview_projection_planes(1.0f, 10000.0f, proj);
    view_frame_block(m, 0, &rf);
    memcpy(rf.proj, proj, sizeof(rf.proj));
    shader_frame(&rf);
    shader_projection(proj);
    gfx_depth_test(0);
    gfx_depth_write(0);
    gfx_cull(0);
    gfx_blend(0);
    state_reset(&st);
    sky_dome_pass(&st, eye);
    state_end(&st);
    shader_unbind();
    sky_picture_end();
}

/* The sky's buckets drawn with their own near and far planes, then the view's projection again. */
static void draw_sky(DrawState *st, const float eye[3], Frustum *fr, int solo) {
    float far0 = glview_scene_far_plane(), proj[16];
    glview_scene_far(10000.0f);
    glview_projection_planes(1.0f, 10000.0f, proj);
    shader_projection(proj);
    if (!(g_gpu_test & 8) && !g_refl_draw && !g_wet_view && !solo) {
        sky_dome_pass(st, eye);
        draw_range(g_order_start[ORD_SKY], g_order_start[ORD_SKY + 1], fr, eye, st, 0);
        sky_draw_class(ORD_SKY, st);
        gfx_blend(1);
        draw_range(g_order_start[ORD_SKY_BLEND], g_order_start[ORD_SKY_BLEND + 1], fr, eye, st, 0);
        sky_draw_class(ORD_SKY_BLEND, st);
    }
    glview_scene_far(far0);
    glview_projection(proj);
    shader_projection(proj);
    /* The model-view goes again with the next lot (programs take the projection with it). */
    st->mat = -1;
}

/* ~Sky After The Scene (docs/PORTING_PC.md "The sky after the scene"): the sky's buckets drawn after the opaque scene
   and the cars instead of before them, in the state the view gave them first (no light, no depth written, no
   culling, no blending, the test "<="), each of their pixels at the far plane (gfx_depth_far): they land on the
   samples nothing covered, where they were seen before, and the clouds' march runs only where the sky shows. The
   opaque draws never blend with what is under them: the picture is the same. */
static void sky_after_scene(DrawState *st, const float eye[3], Frustum *fr, int solo) {
    uint64_t t0 = glview_now();
    shader_unbind();
    gfx_basic_lighting(0);
    gfx_basic_alpha_test(0, 0.0f);
    gfx_depth_write(0);
    gfx_depth_func(GFX_LEQUAL);
    gfx_cull(0);
    gfx_blend(0);
    gfx_depth_far(1);
    state_reset(st);
    draw_sky(st, eye, fr, solo);
    gfx_depth_far(0);
    state_end(st);
    gfx_depth_write(1);
    gfx_basic_lighting(1);
    glview_time(GLT_TRACK, glview_now() - t0);
}

/* The view's occlusion begins (port, occl.h). */
static void occlusion_begin(float w, float h) {
    /* Occlusion (port, occl.h): ~Occlusion Culling="0" turns it off, ~Occlusion Parts keeps some of its tests. On
       by default on the console; off by default in the emulator, where Vita3K itself stopped (abort in the host
       process, no error of the game) in 7 runs of 14 at Brianza_JR around the start of the race with it, in none of
       3 without (PORTING.md): "occl=7" in autotest.txt, or the key at 1, turns it on there. Both are the port's
       choices PORT_OCCLUSION_CULLING and PORT_OCCLUSION_PARTS (port.h; 0 on the PC). */
    float proj[16];
    unsigned parts = port_on(PORT_OCCLUSION_CULLING) ? (unsigned)port_value(PORT_OCCLUSION_PARTS) : 0u;
    glview_projection(proj);
    occl_view_begin(g_in_mirror, (int)fmaxf(w, 8.0f), (int)fmaxf(h, 8.0f), proj, glview_scene_near_plane(), glview_scene_far_plane(), parts);
}

/* The port's animated pit crews drawn with the opaque objects. */
static void draw_crews(DrawState *st, const float eye[3], Frustum *fr) {
    /* The port's animated pit crew (crew.h), with the opaque objects, where the game's crew would be drawn: in the
       view's frustum and the game's crew's LOD distance. */
    CrewDrawCtx cc;
    memset(&cc, 0, sizeof(cc));
    cc.view_mv = g_view_mv;
    cc.ffp_view = g_ffp_view;
    cc.eye = eye;
    cc.visible = crew_visible;
    cc.lod_ok = crew_lod_ok;
    cc.mirror = g_in_mirror;
    g_crew_fr = fr;
    crew_draw(&cc);
    g_crew_fr = 0;
    state_reset(st);
}

/* The "perf" lines' parts of the main view (gfx.h GFX_ZONE_V_*): its zone moved to the part while the main view draws
   it, never in the rear view, the reflection maps or the wet ground's own view (they keep their own zones); returns
   the zone to give back to gfx_gpu_zone (-1: nothing to give back). */
static int view_part(int zone) {
    return g_in_mirror || g_refl_draw || g_wet_view ? -1 : gfx_gpu_zone(zone);
}

/* The headlights' beams on the view's surfaces (lights.c), in their part of the main view. */
static void view_beams(const float eye[3]) {
    int part = view_part(GFX_ZONE_V_BEAMS);
    lights_view_pass(eye, g_view_mv, g_in_mirror);
    gfx_gpu_zone(part);
}

/* The blended buckets 4, 5 and 7 in order: the track's lots, the free objects', the sky's, the cars'. */
static void draw_blended(DrawState *st, const float eye[3], Frustum *fr, int solo) {
    uint64_t t_track;
    static const int k_cls[3] = {ORD_B4, ORD_B5, ORD_B7}, k_bucket[3] = {4, 5, 7};
    int c;
    for (c = 0; c < 3; c++) {
        if (k_bucket[c] == 7 && !g_in_mirror && !g_refl_draw && !g_wet_view && !solo) {
            /* The shadows, at the start of the last bucket (spec_ombres 6.6), never in the rear view. */
            state_end(st);
            shadows_view_pass(eye, g_view_mv, track_lod_bias());
            gfx_basic_arrays_on(GFX_ARR_POS | GFX_ARR_NRM | GFX_ARR_UV);
            gfx_blend(1);
            gfx_blend_func(GFX_SRC_ALPHA, GFX_INV_SRC_ALPHA);
            gfx_depth_write(0);
            gfx_depth_func(GFX_LEQUAL);
        }
        if (k_bucket[c] == 4 && !g_refl_draw && !g_wet_view && !solo) {
            /* The effects' systems without AlphaChannel at the start of bucket 4 (spec_effets_restants 6). */
            state_end(st);
            particles_draw(g_in_mirror, 0);
            gfx_basic_arrays_on(GFX_ARR_POS | GFX_ARR_NRM | GFX_ARR_UV);
            gfx_blend(1);
            gfx_depth_func(GFX_LESS);
        }
        gfx_depth_write(k_bucket[c] == 4);
        t_track = glview_now();
        if (!solo) {
            if (!(g_gpu_test & 4)) draw_classes(k_cls[c], k_cls[c] + 1, fr, eye, st);
            draw_dyn(k_cls[c], fr, st);
            if (!g_refl_draw && !g_wet_view) sky_draw_class(k_cls[c], st);
        }
        state_end(st);
        glview_time(GLT_TRACK, glview_now() - t_track);
        if (!g_refl_draw) spin_draw_blended(k_bucket[c]);
        if (k_bucket[c] == 7 && !g_refl_draw && !g_wet_view && !solo) {
            /* The blended effects' systems (AlphaChannel) at the end of bucket 7, after every object of the view, in
               the order they were made (spec_effets_restants 6); in the rear view with Rearview Particles. */
            state_end(st);
            particles_draw(g_in_mirror, 1);
            /* The port's rain in the air (~Rain Streaks), after every blended object of the view. */
            if (sky_rain_streaks_on()) {
                float fog4[4] = {g_fog_in * g_fog_scale, g_fog_out * g_fog_scale, g_fog_density / g_fog_scale, g_fog ? (float)g_fog : 0.0f};
                int part = view_part(GFX_ZONE_V_RAIN);
                sky_rain_draw(eye, g_view_mv, g_scene.ambient, g_scene.light_color, fog4, g_fog_color, !g_in_mirror);
                gfx_gpu_zone(part);
            }
            /* The drops leaving the cars (~Rain Car Drips, rainfx.h), in the main view. */
            if (!g_in_mirror && port_on(PORT_RAIN_CAR_DRIPS)) {
                float fog4[4] = {g_fog_in * g_fog_scale, g_fog_out * g_fog_scale, g_fog_density / g_fog_scale, g_fog ? (float)g_fog : 0.0f};
                RainDripsView dv;
                int part = view_part(GFX_ZONE_V_DRIPS);
                dv.eye = eye;
                dv.view = g_view_mv;
                dv.fog = fog4;
                dv.fog_color = g_fog_color;
                rainfx_drips_draw(&dv);
                gfx_gpu_zone(part);
            }
        }
        gfx_basic_arrays_on(GFX_ARR_POS | GFX_ARR_NRM | GFX_ARR_UV);
        gfx_blend(1);
        gfx_depth_func(GFX_LESS);
    }
}

void track_draw(float x, float y, float w, float h, const float eye[3], const float target[3], TrackExtra extra, void *ctx) {
    float f[3], r[3], u[3], m[16], up_use[3];
    Frustum fr, saved_fr;
    DrawState st;
    uint64_t t_track;
    int saved_on, have_up, solo, part, sky_after;
    have_up = g_cam_up_on;
    if (have_up) {
        up_use[0] = g_cam_up[0];
        up_use[1] = g_cam_up[1];
        up_use[2] = g_cam_up[2];
    }
    g_cam_up_on = 0;
    if (!g_scene_loaded) {
        return;
    }
    saved_fr = g_live_fr;
    saved_on = g_live_on;
    apply_signals();
    /* A view begins: the cars' animated maps step once in it (spin.c). The wet ground's own view (~Wet Mirror View),
       drawn just before the main view, takes the main view's serial: the maps step once for the two, as without it. */
    if (g_serial_lent) g_serial_lent = 0;
    else g_view_serial++;
    if (g_wet_view) g_serial_lent = 1;
    view_frame(eye, target, have_up ? up_use : 0, f, r, u);
    memset(m, 0, sizeof(m));
    m[0] = r[0]; m[4] = r[1]; m[8] = r[2];
    m[1] = u[0]; m[5] = u[1]; m[9] = u[2];
    m[2] = -f[0]; m[6] = -f[1]; m[10] = -f[2];
    m[12] = -(r[0] * eye[0] + r[1] * eye[1] + r[2] * eye[2]);
    m[13] = -(u[0] * eye[0] + u[1] * eye[1] + u[2] * eye[2]);
    m[14] = f[0] * eye[0] + f[1] * eye[1] + f[2] * eye[2];
    m[15] = 1;

    sky_picture_view(x, y, w, h, eye, m);
    view_begin(x, y, &w, &h, eye, f, r, u, &fr);
    track_view_eye(eye);   /* after view_begin, which says whether this view is the rear view (track_internal.h) */
    /* "carsolo" (a test): the main view's cars alone, over black and white in turn (a pair of pictures gives the cars'
       own colour and coverage: tools/matte_pair.py). */
    solo = g_car_solo && !g_in_mirror && !g_refl_draw && !g_wet_view;
    /* glview_begin_scene has cleared depth already. The colour: a view with Clear=True clears to its Color
       (spec_scene_reflets 8); with Clear=False the game leaves what was there (undefined from one picture to the next),
       the port fills it with the fog's colour (PORT_VIEW_NO_CLEAR). */
    view_clear(solo);
    /* The camera the sky is put over this frame: the main view's (the rear view, drawn before it, takes the one race.c
       gave for the frame; spec_ciel 2.2). */
    if (g_refl_draw || g_wet_view) {
    } else if (!g_in_mirror || !g_sky_eye_set) memcpy(g_sky_cam, eye, sizeof(g_sky_cam));
    else memcpy(g_sky_cam, g_sky_eye, sizeof(g_sky_cam));
    if (g_in_mirror && (glview_compat_flags() & GLVIEW_TEST_NOMIRROR)) {
        /* "nomirror" (vita3k.txt, tests): the rear view stays the fog's colour. */
        glview_end_scene();
        g_live_fr = saved_fr;
        g_live_on = saved_on;
        return;
    }
    memcpy(g_ffp_view, m, sizeof(g_ffp_view));
    gfx_basic_light(g_scene.light_dir, m);
    programs_frame(m, solo);
    gfx_basic_arrays_on(GFX_ARR_POS | GFX_ARR_NRM | GFX_ARR_UV);
    gfx_basic_color(1, 1, 1, 1);
    if (occl_ref_on() && !g_wet_view) {
        float proj[16];
        ref_chunks();
        glview_projection(proj);
        occl_ref_begin(g_in_mirror, (int)w, (int)h, proj, glview_front_ccw(), glview_scene_near_plane(), glview_scene_far_plane());
    }
    state_reset(&st);

    /* The sky's buckets (spec_ciel 2.3, 2.4): drawn first, writing no depth, with a near plane of 1 m and a far plane of
       10 000 m whatever the view's (Auto Detail Framerate, the SCN's or the rear view's), and in the scene's fog like
       everything else; SKYBOXI and its children where the main camera puts them this frame (2.2), the vertices the sky
       writes again first (3.1, 4). The view's projection comes back after them. */
    sky_frame_vertices();
    gfx_basic_lighting(0);
    gfx_depth_write(0);
    if (g_fog) gfx_basic_fog(g_fog == 2 || g_fog == 3 ? g_fog : 1, g_fog_in * g_fog_scale, g_fog_out * g_fog_scale, g_fog_density / g_fog_scale, g_fog_color);
    gfx_blend(0);
    sky_after = port_on(PORT_SKY_AFTER_SCENE);
    if (!sky_after) {
        t_track = glview_now();
        draw_sky(&st, eye, &fr, solo);
        glview_time(GLT_TRACK, glview_now() - t_track);
    }
    /* The game's depth states (spec_materiaux_textures 7): the test "<" for every material of the scene (set once at
       its start and never changed by a material), the depth written by the buckets 2 to 4 and not by 5 to 7; the sky
       neither tests nor writes it. */
    gfx_depth_write(1);
    gfx_depth_func(GFX_LESS);
    gfx_basic_lighting(1);
    gfx_blend(0);
    /* Bucket 3: plain opaque first, alpha-tested after (discards cost the tile hardware its hidden-surface removal). */
    g_ref_live = occl_ref_on() && !g_wet_view;
    occlusion_begin(w, h);
    t_track = glview_now();
    part = view_part(GFX_ZONE_V_SCENE);
    if (!solo) {
        draw_classes(ORD_OPAQUE, (g_gpu_test & 64) ? ORD_TESTED : ORD_TESTED + 1, &fr, eye, &st);
        /* Free objects at their pose, ROTATE instances turning. */
        draw_dyn(ORD_OPAQUE, &fr, &st);
        if (!g_refl_draw && !g_wet_view) sky_draw_class(ORD_OPAQUE, &st);
    }
    state_end(&st);
    if (!g_refl_draw && !g_wet_view && !solo && crew_drawn()) draw_crews(&st, eye, &fr);
    gfx_gpu_zone(part);
    glview_time(GLT_TRACK, glview_now() - t_track);
    if (extra) {
        part = view_part(GFX_ZONE_V_CARS);
        extra(ctx);
        gfx_gpu_zone(part);
        shader_unbind();
        gfx_basic_arrays_on(GFX_ARR_POS | GFX_ARR_NRM | GFX_ARR_UV);
        gfx_basic_lighting(1);
        gfx_basic_color(1, 1, 1, 1);
    }
    if (sky_after) sky_after_scene(&st, eye, &fr, solo);
    /* The blended buckets in order (spec 6.4): the track's, then the free objects', then the cars' of the same bucket.
       The depth is still written in bucket 4 (0x40000: blurred spokes, pit windows) and no longer from bucket 5 on
       (spec_materiaux_textures 7), always tested "<". */
    gfx_blend(1);
    gfx_depth_func(GFX_LESS);
    part = view_part(GFX_ZONE_V_BLENDED);
    draw_blended(&st, eye, &fr, solo);
    gfx_depth_write(0);
    if (!g_refl_draw) spin_draw_blended(-1);
    state_end(&st);
    gfx_gpu_zone(part);
    /* The headlights' beams, after every transparent bucket (spec_phares 6.3; lights.c). */
    if (!g_refl_draw && !g_wet_view && !solo) view_beams(eye);
    spin_receivers_end();
    gfx_basic_alpha_test(0, 0.0f);
    gfx_cull(0);
    gfx_basic_texture(1);
    g_lod_mul = 1.0f;
    gfx_depth_write(1);
    gfx_depth_func(GFX_LEQUAL);
    gfx_blend_func(GFX_SRC_ALPHA, GFX_INV_SRC_ALPHA);
    gfx_basic_fog(0, 0, 0, 0, 0);
    occl_view_end();
    if (g_ref_live) {
        g_ref_live = 0;
        occl_ref_end(g_in_mirror ? "mirror" : "main", glview_log);
    }
    glview_end_scene();
    g_live_fr = saved_fr;
    g_live_on = saved_on;
    /* The sun's shadows were this view's only, the sky's picture too (~Sky Cloud Definition). */
    gfx_sun_shadow_set(0);
    sky_picture_done();
}

/* The wiper tool's studio (track.h track_studio_draw). */
static void studio_tris(const float *xyz, int n, float r, float g, float b, float a) {
    static float uv[2 * 600];
    static uint16_t idx[600];
    int i;
    for (i = 0; i < n && i < 600; i++) idx[i] = (uint16_t)i;
    gfx_basic_color(r, g, b, a);
    gfx_basic_client(xyz, uv);
    gfx_draw_indexed_client(idx, n < 600 ? n : 600);
}

static void studio_floor(const TrackStudio *s) {
    float xyz[3 * 600], y = s->floor_y, e = s->grid > 1.0f ? s->grid : 1.0f;
    int n = 0, i, ring;
    shader_unbind();
    gfx_basic_modelview(g_ffp_view);
    gfx_basic_texture(0);
    gfx_basic_lighting(0);
    gfx_basic_alpha_test(0, 0.0f);
    gfx_cull(0);
    gfx_basic_arrays_on(GFX_ARR_POS | GFX_ARR_UV);
    gfx_basic_arrays_off(GFX_ARR_NRM | GFX_ARR_COL);
    /* the floor (a square under the grid, writing depth) */
    {
        float q[18] = {-e, y, -e, e, y, -e, e, y, e, -e, y, -e, e, y, e, -e, y, e};
        gfx_blend(0);
        gfx_depth_write(1);
        gfx_depth_test(1);
        gfx_depth_func(GFX_LEQUAL);
        studio_tris(q, 6, 0.30f, 0.31f, 0.33f, 1.0f);
    }
    /* the grid's lines, 0.5 m apart (every metre darker), 1 cm over it */
    gfx_blend(1);
    gfx_blend_func(GFX_SRC_ALPHA, GFX_INV_SRC_ALPHA);
    gfx_depth_write(0);
    for (ring = 0; ring < 2; ring++) {
        float hw = ring ? 0.012f : 0.006f;
        for (i = -(int)(e * 2.0f); i <= (int)(e * 2.0f); i++) {
            float c = (float)i * 0.5f, q[36];
            int k;
            if (((i & 1) == 0) != (ring == 1)) continue;
            /* along z at x = c, then along x at z = c */
            float a[2][4] = {{c - hw, -e, c + hw, e}, {-e, c - hw, e, c + hw}};
            for (k = 0; k < 2; k++) {
                float x0 = a[k][0], z0 = a[k][1], x1 = a[k][2], z1 = a[k][3], yy = y + 0.002f;
                float t[18] = {x0, yy, z0, x1, yy, z0, x1, yy, z1, x0, yy, z0, x1, yy, z1, x0, yy, z1};
                memcpy(q + k * 18, t, sizeof(t));
            }
            memcpy(xyz + (size_t)n * 3, q, sizeof(q));
            n += 12;
            if (n + 12 > 600) {
                studio_tris(xyz, n, 0.16f, 0.17f, 0.19f, ring ? 0.9f : 0.55f);
                n = 0;
            }
        }
        if (n) studio_tris(xyz, n, 0.16f, 0.17f, 0.19f, ring ? 0.9f : 0.55f);
        n = 0;
    }
    /* the car's shadow: rings of an ellipse, darker inside (a soft edge) */
    for (ring = 0; ring < 6; ring++) {
        float k = 1.18f - 0.06f * (float)ring;
        int seg;
        n = 0;
        for (seg = 0; seg < 48; seg++) {
            float a0 = 6.2831853f * (float)seg / 48.0f, a1 = 6.2831853f * (float)(seg + 1) / 48.0f, yy = y + 0.004f;
            float t[9] = {s->shadow[0], yy, s->shadow[1], s->shadow[0] + cosf(a0) * s->shadow[2] * k, yy, s->shadow[1] + sinf(a0) * s->shadow[3] * k,
                          s->shadow[0] + cosf(a1) * s->shadow[2] * k, yy, s->shadow[1] + sinf(a1) * s->shadow[3] * k};
            memcpy(xyz + (size_t)n * 3, t, sizeof(t));
            n += 3;
        }
        studio_tris(xyz, n, 0.0f, 0.0f, 0.0f, 0.12f);
    }
    gfx_basic_arrays_off(GFX_ARR_POS | GFX_ARR_UV);
    gfx_basic_color(1, 1, 1, 1);
    gfx_basic_texture(1);
    gfx_blend(0);
    gfx_depth_write(1);
}

void track_studio_draw(float x, float y, float w, float h, const TrackStudio *s, TrackExtra car, void *ctx) {
    float f[3], r[3], u[3], m[16];
    Frustum saved_fr = g_live_fr;
    int saved_on = g_live_on;
    GlviewScene sc;
    RFrame rf;
    int k;
    g_view_serial++;
    view_frame(s->eye, s->target, s->have_up ? s->up : 0, f, r, u);
    memset(m, 0, sizeof(m));
    m[0] = r[0]; m[4] = r[1]; m[8] = r[2];
    m[1] = u[0]; m[5] = u[1]; m[9] = u[2];
    m[2] = -f[0]; m[6] = -f[1]; m[10] = -f[2];
    m[12] = -(r[0] * s->eye[0] + r[1] * s->eye[1] + r[2] * s->eye[2]);
    m[13] = -(u[0] * s->eye[0] + u[1] * s->eye[1] + u[2] * s->eye[2]);
    m[14] = f[0] * s->eye[0] + f[1] * s->eye[1] + f[2] * s->eye[2];
    m[15] = 1;
    /* a soft light: the sun from above, ahead and to the left, a strong ambient (the glass and the shapes seen) */
    memset(&sc, 0, sizeof(sc));
    sc.fov_y = s->fov_y > 1.0f ? s->fov_y : 40.0f;
    sc.near_plane = 0.03f;
    sc.far_plane = 300.0f;
    for (k = 0; k < 3; k++) {
        sc.ambient[k] = 0.62f;
        sc.light_color[k] = 0.75f;
    }
    sc.light_dir[0] = 0.45f;
    sc.light_dir[1] = -0.8f;
    sc.light_dir[2] = 0.4f;
    g_in_mirror = 0;
    g_track_run_mask = ~0u;
    glview_begin_scene(x, y, w, h, &sc);
    g_live_on = 0;
    memcpy(g_live_eye, s->eye, sizeof(g_live_eye));
    spin_receivers_begin(0);
    memcpy(g_ffp_view, m, sizeof(g_ffp_view));
    memcpy(g_view_mv, m, sizeof(g_view_mv));
    g_track_cur_mv = g_view_mv;
    g_mv_serial++;
    gfx_basic_light(sc.light_dir, m);
    memset(&rf, 0, sizeof(rf));
    memcpy(rf.view, m, sizeof(rf.view));
    glview_projection(rf.proj);
    {
        float l = sqrtf(sc.light_dir[0] * sc.light_dir[0] + sc.light_dir[1] * sc.light_dir[1] + sc.light_dir[2] * sc.light_dir[2]);
        for (k = 0; k < 3; k++) {
            rf.sun_dir[k] = -sc.light_dir[k] / l;
            rf.ambient[k] = sc.ambient[k];
            rf.sun_color[k] = sc.light_color[k];
        }
    }
    gfx_sun_shadow_set(0);
    shader_frame(&rf);
    studio_floor(s);
    gfx_basic_arrays_on(GFX_ARR_POS | GFX_ARR_NRM | GFX_ARR_UV);
    gfx_basic_color(1, 1, 1, 1);
    gfx_basic_lighting(1);
    gfx_depth_write(1);
    gfx_depth_test(1);
    gfx_depth_func(GFX_LESS);
    gfx_blend(0);
    if (car) car(ctx);
    shader_unbind();
    gfx_basic_arrays_on(GFX_ARR_POS | GFX_ARR_NRM | GFX_ARR_UV);
    gfx_basic_lighting(1);
    gfx_basic_color(1, 1, 1, 1);
    /* the cars' blended parts, bucket by bucket (track_draw's order without the track) */
    gfx_blend(1);
    gfx_depth_func(GFX_LESS);
    {
        static const int k_bucket[3] = {4, 5, 7};
        int c;
        for (c = 0; c < 3; c++) {
            gfx_depth_write(k_bucket[c] == 4);
            spin_draw_blended(k_bucket[c]);
            gfx_basic_arrays_on(GFX_ARR_POS | GFX_ARR_NRM | GFX_ARR_UV);
            gfx_blend(1);
            gfx_depth_func(GFX_LESS);
        }
    }
    gfx_depth_write(0);
    spin_draw_blended(-1);
    spin_receivers_end();
    gfx_basic_alpha_test(0, 0.0f);
    gfx_cull(0);
    gfx_basic_texture(1);
    gfx_depth_write(1);
    gfx_depth_func(GFX_LEQUAL);
    gfx_blend_func(GFX_SRC_ALPHA, GFX_INV_SRC_ALPHA);
    glview_end_scene();
    g_live_fr = saved_fr;
    g_live_on = saved_on;
}

/* The shadow maps of the frame (shadows_update), before the main view is drawn: the frustum of the track_draw to come
   (same eye, target, lens, range and camera's up, set as for it: none of them is used up here), against which a
   shadow's volume is tested. */
int track_shadow_maps(float w, float h, const float eye[3], const float target[3], ShadowsCarDraw draw_car, void *ctx) {
    float f[3] = {target[0] - eye[0], target[1] - eye[1], target[2] - eye[2]}, r[3], u[3];
    float len = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]), fov_y, far_plane, bias;
    Frustum saved_fr = g_live_fr;
    int saved_on = g_live_on, saved_mirror = g_in_mirror, have_up = g_cam_up_on, made;
    unsigned saved_mask = g_track_run_mask;
    float saved_eye[3];
    if (!g_scene_loaded || shadows_level() <= 0) return 0;
    memcpy(saved_eye, g_live_eye, sizeof(saved_eye));
    if (len < 1e-6f) {
        f[0] = 0;
        f[1] = 0;
        f[2] = 1;
    } else {
        f[0] /= len;
        f[1] /= len;
        f[2] /= len;
    }
    if (have_up) {
        r[0] = g_cam_up[1] * f[2] - g_cam_up[2] * f[1];
        r[1] = g_cam_up[2] * f[0] - g_cam_up[0] * f[2];
        r[2] = g_cam_up[0] * f[1] - g_cam_up[1] * f[0];
        len = sqrtf(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
        if (len < 1e-4f) have_up = 0;
        else {
            r[0] /= len;
            r[1] /= len;
            r[2] /= len;
        }
    }
    if (!have_up) {
        r[0] = f[2];
        r[1] = 0;
        r[2] = -f[0];
        len = sqrtf(r[0] * r[0] + r[2] * r[2]);
        if (len < 1e-6f) {
            r[0] = 1;
            r[1] = 0;
            r[2] = 0;
        } else {
            r[0] /= len;
            r[2] /= len;
        }
    }
    u[0] = f[1] * r[2] - f[2] * r[1];
    u[1] = f[2] * r[0] - f[0] * r[2];
    u[2] = f[0] * r[1] - f[1] * r[0];
    fov_y = g_lens_fov > 1.0f ? g_lens_fov : g_scene.fov_y;
    far_plane = (g_lens_far > 0.0f ? g_lens_far : g_scene.far_plane) * g_detail_f;
    if (g_gpu_test & 1) {
        w *= 0.5f;
        h *= 0.5f;
    }
    g_in_mirror = 0;
    g_track_run_mask = g_session_mask & g_day_mask;
    frustum_build(&g_live_fr, eye, f, r, u, fov_y, fmaxf(w, 8.0f) / fmaxf(h, 8.0f), far_plane);
    g_live_on = 1;
    memcpy(g_live_eye, eye, sizeof(g_live_eye));
    bias = track_lod_bias();
    made = shadows_update(eye, bias, draw_car, ctx);
    g_live_fr = saved_fr;
    g_live_on = saved_on;
    g_in_mirror = saved_mirror;
    g_track_run_mask = saved_mask;
    memcpy(g_live_eye, saved_eye, sizeof(g_live_eye));
    return made;
}
