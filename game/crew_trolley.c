/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The fuel trolley in the crew (crewtrolley.h, which builds the rig itself): its keys and its hoses read for the fuel
   man's role, its place at the stall, its gun in the man's hand, its gaps and its frame. */
#include "crew.h"

#include "common.h"
#include "crewpack.h"
#include "crewtrolley.h"
#include "fsutil.h"
#include "glview.h"
#include "gmt.h"
#include "image.h"
#include "plat.h"
#include "png.h"
#include "port.h"
#include "prof.h"
#include "scalar.h"
#include "settings.h"
#include "shaders.h"
#include "third_party/cgltf.h"
#include "third_party/monocypher/monocypher.h"
#include "vec3.h"

#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "crew_internal.h"

/* ---- the fuel trolley (crewtrolley.h): a fuel rig of its own in place of the fuel man's props ---- */

/* Hose k's bones at rest (its points from its fixed end to the gun, its length, its bone's axis across it at its fixed
   end), and at the gun in the gun's frame (Gi: the gun's frame at rest, inverted): where it enters the gun, the way it
   leaves it, its bone's axis across it there. */
static void trolley_hose_read(const cgltf_data *d, CrewRig *rig, int k, const float Gi[16]) {
    float M[16], back[3];
    int i, n = rig->npoint;
    for (i = 0; i < n; i++) {
        cgltf_node_transform_world(&d->nodes[rig->hose[k][i]], M);
        v3_copy(rig->rest[k][i], M + 12);
        if (i) rig->hose_len[k] += v3_dist(rig->rest[k][i - 1], rig->rest[k][i]);
        if (!i) v3_copy(rig->side_fix[k], M);
    }
    v3_norm(rig->side_fix[k]);
    v3_point(rig->gun_in[k], Gi, rig->rest[k][n - 1]);
    v3_sub(back, rig->rest[k][n - 2], rig->rest[k][n - 1]);
    v3_norm(back);
    v3_turn(rig->gun_dir[k], Gi, back);
    v3_turn(rig->side_gun[k], Gi, M);
    v3_norm(rig->side_gun[k]);
}

/* A marker node's box (the trolley's model): its place the box's centre, its axes scaled by the box's half sizes. */
static void marker_box(const cgltf_data *d, int node, HoseBox *hb) {
    float M[16];
    int a;
    cgltf_node_transform_world(&d->nodes[node], M);
    v3_copy(hb->c, M + 12);
    for (a = 0; a < 3; a++) {
        v3_copy(hb->ax[a], M + 4 * a);
        hb->h[a] = v3_norm(hb->ax[a]);
    }
}

/* The trolley's nodes and measures from its model (its nodes' names are the port's own, trolley_kit's): 0 when one is
   missing. Places in the trolley's frame (its model's, at rest). */
static int trolley_rig_read(const cgltf_data *d, CrewRig *rig) {
    static const char *const k_box[3] = {"collide_cart", "collide_tank", "collide_mast"};
    float Gi[16];
    char name[16];
    int k, i, n[TROLLEY_HOSES];
    memset(rig, 0, sizeof(*rig));
    rig->nodes = (int)d->nodes_count;
    rig->root = node_named(d, "trolley_root");
    rig->gun = node_named(d, "trolley_gun");
    for (k = 0; k < TROLLEY_HOSES; k++) {
        for (i = 0; i < HOSE_NODES_MAX; i++) {
            snprintf(name, sizeof(name), "hose%d_%02d", k, i);
            if ((rig->hose[k][i] = node_named(d, name)) < 0) break;
        }
        n[k] = i;
    }
    rig->npoint = n[0];
    if (rig->nodes > RIG_NODES_MAX || rig->root < 0 || rig->gun < 0 || n[0] < 5 || n[1] != n[0]) return 0;
    cgltf_node_transform_world(&d->nodes[rig->gun], rig->gun_rest);
    m_inv(Gi, rig->gun_rest);
    for (k = 0; k < TROLLEY_HOSES; k++) trolley_hose_read(d, rig, k, Gi);
    /* the boxes the hoses stay out of, and the boom's (its room above the car and the men: journal) */
    for (k = 0; k < 3; k++) {
        int b = node_named(d, k_box[k]);
        if (b >= 0) marker_box(d, b, &rig->box[rig->nbox++]);
    }
    if ((k = node_named(d, "collide_boom")) >= 0) {
        marker_box(d, k, &rig->boom);
        rig->has_boom = 1;
    }
    rig->radius = extras_number(&d->nodes[rig->root].extras, "hose_radius", 0.02f);
    return 1;
}

/* A sphere holding the trolley's chunks from first (their spheres, in the model's frame at rest). */
static void trolley_sphere(CrewRig *rig, int first) {
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    int k, a;
    for (k = first; k < g_set.nchunks; k++) {
        const float *s = g_set.chunks[k].sphere;
        for (a = 0; a < 3; a++) {
            lo[a] = fminf(lo[a], s[a] - s[3]);
            hi[a] = fmaxf(hi[a], s[a] + s[3]);
        }
    }
    v3_lerp(rig->local_centre, lo, hi, 0.5f);
    rig->bound = 0;
    for (k = first; k < g_set.nchunks; k++) {
        const float *s = g_set.chunks[k].sphere;
        rig->bound = fmaxf(rig->bound, v3_dist(rig->local_centre, s) + s[3]);
    }
}

/* The trolley's model (opened in memory, its pack's bytes of this build's key) into the set: its material (one, after
   the set's: its faces seen from both sides when its model says so, its map made in memory) and its chunks into the
   role's, as props drawn in his PropsSteps, posed by the trolley (Chunk.rig). 0 when it is not a trolley the port reads. */
static int trolley_build(const cgltf_data *d, Role *ro, int r, Build *b) {
    CrewRig rig;
    Mat *m;
    cgltf_size i, p;
    int k, first = g_set.nchunks, mat = g_set.nmats;
    if (d->materials_count != 1 || !trolley_rig_read(d, &rig)) return 0;
    g_set.mats = xrealloc(g_set.mats, (size_t)(g_set.nmats + 1) * sizeof(Mat));
    m = &g_set.mats[mat];
    memset(m, 0, sizeof(*m));
    material_make(m, "TROLLEY", "pitcrew.dds");
    str_copy(m->name, sizeof(m->name), "TROLLEY");
    if (d->materials[0].double_sided) m->r.cull = 0;
    if (!g_set.cpu && !shader_skin_ready(&m->r)) return 0;
    m->tex = image_make(d, d->materials[0].has_pbr_metallic_roughness ? d->materials[0].pbr_metallic_roughness.base_color_texture.texture : 0);
    g_set.nmats++;
    for (i = 0; i < d->nodes_count; i++) {
        const cgltf_node *nd = &d->nodes[i];
        if (!nd->mesh || !nd->skin) continue;
        for (p = 0; p < nd->mesh->primitives_count; p++) role_primitive(d, nd, &nd->mesh->primitives[p], r, b, mat);
    }
    chunk_finish(b, r);
    for (k = first; k < g_set.nchunks; k++) g_set.chunks[k].prop = g_set.chunks[k].rig = 1;
    trolley_sphere(&rig, first);
    crew_rig_place(&rig, &ro->trolley);
    ro->rig = xmalloc(sizeof(rig));
    *ro->rig = rig;
    return 1;
}

/* The fuel man's trolley in place of his props: its pack (Trolley=, TrolleyLow= with ~Pit Crew Low Model) in the
   set's folder or the crew folder above it, opened in memory (crewpack.h: the author's own build has the key; nothing
   of it written anywhere, its bytes wiped once made). 0: the set's own props. */
int trolley_load(Role *ro, int r, Build *b) {
    const CrewTrolleyDef *def = &ro->trolley;
    const char *file = port_on(PORT_PIT_CREW_LOW_MODEL) && def->pack_low[0] ? def->pack_low : def->pack;
    char path[PATH_CAP + 128], up[PATH_CAP];
    uint8_t *pack = 0, *glb;
    size_t pack_size = 0, size = 0;
    cgltf_options opt;
    cgltf_data *d = 0;
    int ok = 0, k;
    parent_of(g_set.dir, up, sizeof(up));
    if ((!find_ci(g_set.dir, file, path, sizeof(path)) && !find_ci(up, file, path, sizeof(path))) || !read_file(path, &pack, &pack_size)) {
        crew_say("pitcrew: set %s: role %s: no fuel trolley (%s not there): the set's own props", g_set.name, ro->name, file);
        free(pack);
        return 0;
    }
    glb = crew_pack_open(pack, pack_size, &size);
    free(pack);
    if (!glb) {
        crew_say("pitcrew: set %s: role %s: the fuel trolley's pack %s does not open in this build: the set's own props", g_set.name, ro->name, file);
        return 0;
    }
    memset(&opt, 0, sizeof(opt));
    opt.type = cgltf_file_type_glb;
    if (cgltf_parse(&opt, glb, size, &d) == cgltf_result_success && cgltf_load_buffers(&opt, d, "") == cgltf_result_success &&
        cgltf_validate(d) == cgltf_result_success)
        ok = trolley_build(d, ro, r, b);
    if (d) cgltf_free(d);
    crypto_wipe(glb, size);
    free(glb);
    if (!ok) {
        crew_say("pitcrew: set %s: role %s: the fuel trolley's pack %s is not a trolley the port reads: the set's own props", g_set.name, ro->name, file);
        return 0;
    }
    crew_say("pitcrew: set %s: role %s: the fuel trolley in place of its props (%s), rigid: its mast's foot at %.2f,%.2f,%.2f turned %.0f degrees; "
        "its two hoses of %d bones, %.2f m and %.2f m, their constraints %d times a step", g_set.name, ro->name, file, def->at[0], def->at[1],
        def->at[2], def->yaw, ro->rig->npoint, ro->rig->hose_len[0], ro->rig->hose_len[1], ro->rig->iterations);
    for (k = 0; k < TROLLEY_HOSES; k++) {
        float fix[3];
        v3_point(fix, ro->rig->place, ro->rig->rest[k][0]);
        crew_say("pitcrew: set %s: role %s: the fuel trolley's hose %d fixed on its tank at %.3f,%.3f,%.3f (the trolley's frame), %.2f,%.2f,%.2f "
            "(the set's)", g_set.name, ro->name, k, ro->rig->rest[k][0][0], ro->rig->rest[k][0][1], ro->rig->rest[k][0][2], fix[0], fix[1], fix[2]);
    }
    if (ro->rig->has_boom) {
        /* the boom's foot and tip along its middle line, its lowest point (the set's frame) */
        const HoseBox *bm = &ro->rig->boom;
        float foot[3], tip[3];
        v3_mad(foot, bm->c, bm->ax[2], -bm->h[2]);
        v3_mad(tip, bm->c, bm->ax[2], bm->h[2]);
        v3_point(foot, ro->rig->place, foot);
        v3_point(tip, ro->rig->place, tip);
        crew_say("pitcrew: set %s: role %s: the fuel trolley's boom from %.2f,%.2f to %.2f,%.2f (the set's x, z), %.2f m long, its lowest %.2f m above "
            "the ground", g_set.name, ro->name, foot[0], foot[2], tip[0], tip[2], 2.0f * bm->h[2], bm->c[1] - bm->h[1]);
    }
    return 1;
}

/* Where his clips rest the trolley's nozzle (Hose='s tip): where his Out's first clip starts with it. */
void trolley_nozzle_rest(Role *ro) {
    int out = ro->nclip[S_OUT] ? ro->clip[S_OUT][0] : -1;
    float N[16];
    ro->nozzle_rest_ok = ro->nhose >= 2 && out >= 0;
    if (!ro->nozzle_rest_ok) return;
    node_world(out, 0, ro->hose[0], N);
    v3_copy(ro->nozzle_rest, N + 12);
    crew_say("pitcrew: set %s: role %s: the fuel trolley's gun on its lid while his clips' nozzle rests at %.2f,%.2f,%.2f", g_set.name, ro->name,
        N[12], N[13], N[14]);
}

/* The set's frame at the stall in the world: the crew's frame before the service, no man's anchor (base_frame). The
   fuel trolley stands there through the whole stop. */
void stall_model(const Inst *in, float out[16]) {
    float rows[9], place[3], mx = in->mirror ? -1.0f : 1.0f;
    int i;
    base_frame(in, -INF, rows, place);
    for (i = 0; i < 3; i++) {
        out[i] = mx * rows[i];
        out[4 + i] = rows[3 + i];
        out[8 + i] = -rows[6 + i];
        out[12 + i] = place[i];
    }
    out[3] = out[7] = out[11] = 0;
    out[15] = 1;
}

#define LIFT_NEAR 0.05f /* m: the clips' nozzle this near its rest, the trolley's gun stays on its lid */
#define LIFT_SPAN 0.35f /* m: the gun at the nozzle once the nozzle is this much farther from its rest */

/* The trolley's gun in the man's data frame: the clips' nozzle (Hose='s tip), its axes from the nozzle's (its axis the
   nozzle's x, its x the nozzle's -y). Returns how far it is from the lid to the nozzle: 0 while the clips' nozzle rests
   (the gun lies on the lid), 1 once his clips have taken it LIFT_NEAR + LIFT_SPAN away from its rest, softly between. */
static float trolley_gun(const Role *ro, float out[16]) {
    static const float k_axes[16] = {0, -1, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const float *nozzle = g_world + ro->hose[0] * 16;
    m_mul(out, nozzle, k_axes);
    if (!ro->nozzle_rest_ok) return 1.0f;
    return smooth01((v3_dist(nozzle + 12, ro->nozzle_rest) - LIFT_NEAR) / LIFT_SPAN);
}

/* What the hose stays out of besides the trolley, in the set's frame at the stall (E: the man's data frame to it): the
   car as drawn (its model's box, narrowed across to its body's half width at the filler when known: a simple shape of
   the car), and the man's body (his hips to his shoulders, his hips to the ground). */
void hose_world_of(const Inst *in, const Role *ro, const float set_of_world[16], const float E[16], HoseWorld *w) {
    int hips = g_set.hips >= 0 ? g_set.hips : ro->hips, k;
    w->nbox = w->ncap = 0;
    w->car_box = -1;
    if (in->v.box_ok) {
        HoseBox *b = &w->box[w->nbox];
        float C[16], mid[3];
        m_mul(C, set_of_world, in->v.car_m);
        for (k = 0; k < 3; k++) {
            mid[k] = 0.5f * (in->v.box_lo[k] + in->v.box_hi[k]);
            b->h[k] = 0.5f * (in->v.box_hi[k] - in->v.box_lo[k]);
            v3_copy(b->ax[k], C + 4 * k);
            v3_norm(b->ax[k]);
        }
        if (in->v.filler_rel[0] > 0.2f && in->v.filler_rel[0] < b->h[0]) b->h[0] = in->v.filler_rel[0];
        v3_point(b->c, C, mid);
        w->car_box = w->nbox++;
    }
    if (hips >= 0 && g_set.arm[0][0] >= 0 && g_set.arm[1][0] >= 0) {
        float l[3], r[3];
        v3_point(w->cap[0].a, E, g_world + hips * 16 + 12);
        v3_point(l, E, g_world + g_set.arm[0][0] * 16 + 12);
        v3_point(r, E, g_world + g_set.arm[1][0] * 16 + 12);
        v3_lerp(w->cap[0].b, l, r, 0.5f);
        w->cap[0].r = 0.16f;
        v3_copy(w->cap[1].a, w->cap[0].a);
        v3_set(w->cap[1].b, w->cap[0].a[0], 0.1f, w->cap[0].a[2]);
        w->cap[1].r = 0.12f;
        w->ncap = 2;
    }
}

#define MAN_R 0.3f /* m: a man's body round his hips (the trolley's room to another man) */
#define TOP_R 0.25f /* m: round a man's highest joint (his head above its joint, a hand, a tool: the boom's room to him) */

/* A man's highest joint this frame (his chunks' bones as posed, g_world: a head, a raised hand or tool), in the world:
   the fuel trolley's boom's room to him (journal). */
void man_top(const Role *ro, Man *m) {
    float best[3] = {0, -1e30f, 0};
    int c, b;
    for (c = 0; c < ro->nchunk; c++) {
        const Chunk *ch = &g_set.chunks[ro->chunk0 + c];
        for (b = 0; b < ch->nb && !ch->rig; b++) {
            const float *p = g_world + ch->node[b] * 16 + 12;
            if (p[1] > best[1]) v3_copy(best, p);
        }
    }
    m->top_ok = best[1] > -1e29f;
    if (m->top_ok) m_point(m->model, best, m->top);
}

/* Port tool (journal): the trolley's least room this frame to the garage's front (its boxes' corners against the walls
   the stall's rays met: CrewView.front), the car as drawn (its model's box) and the other men (their hips, MAN_R round
   them; the men posed before him this frame, the others as they were the frame before); its boom's room above the car
   and how far it reaches past the car's far side during the service (the car at its mark, up to its release), its room
   to every man's highest joint (TOP_R round it). */
static void trolley_gaps(Inst *in, const Role *ro, const float set_of_world[16], CrewTrolley *t) {
    const CrewView *v = &in->v;
    float c[8][3], p[3], d, above, past;
    int k, i;
    for (k = 0; k < ro->rig->nbox && v->front_ok; k++) {
        crew_trolley_corners(ro->rig, k, c);
        for (i = 0; i < 8; i++) {
            float wall = front_near(v, c[i][2]), across = g_set.garage_right ? -c[i][0] : c[i][0];
            if (wall >= 0.0f && wall - across < t->gap_garage) t->gap_garage = wall - across;
        }
    }
    if (v->box_ok) {
        HoseBox b;
        float C[16], mid[3];
        m_mul(C, set_of_world, v->car_m);
        for (k = 0; k < 3; k++) {
            mid[k] = 0.5f * (v->box_lo[k] + v->box_hi[k]);
            b.h[k] = 0.5f * (v->box_hi[k] - v->box_lo[k]);
            v3_copy(b.ax[k], C + 4 * k);
            v3_norm(b.ax[k]);
        }
        v3_point(b.c, C, mid);
        d = crew_trolley_gap_box(ro->rig, &b);
        if (d < t->gap_car) t->gap_car = d;
        if (crew_trolley_boom_over(ro->rig, &b, &above, &past)) {
            if (above < t->boom_car) t->boom_car = above;
            if (v->started && v->now >= v->t0 && v->now < v->release && past < t->boom_past) t->boom_past = past;
        }
    }
    for (k = 0; k < g_set.nroles; k++) {
        if (!in->man[k].on || !in->man[k].top_ok) continue;
        v3_point(p, set_of_world, in->man[k].top);
        d = crew_trolley_boom_point(ro->rig, p) - TOP_R;
        if (d < t->boom_men) {
            t->boom_men = d;
            t->boom_who = k;
        }
    }
    for (k = 0; k < g_set.nroles; k++) {
        if (&g_set.role[k] == ro || !in->man[k].on) continue;
        v3_point(p, set_of_world, in->man[k].centre);
        d = crew_trolley_gap_point(ro->rig, p) - MAN_R;
        if (d < t->gap_men) t->gap_men = d;
    }
}

/* Port tool (journal): the trolley's hose measured over the stop, once, when the fuel man is gone with it. */
void trolley_report(Inst *in, const Role *ro, int slot) {
    char text[3000], *p, *q;
    if (!in->trolley || !ro->rig || !JOURNAL(slot)) return;
    if (!crew_trolley_report(in->trolley, ro->rig, in->trolley->boom_who >= 0 ? g_set.role[in->trolley->boom_who].name : "none", k_step,
                             S_STEPS, text, sizeof(text)))
        return;
    for (p = text; p && *p; p = q) {
        q = strchr(p, '\n');
        if (q) *q++ = 0;
        crew_say("pitcrew: crew %d %s: %s", slot, ro->name, str_trim(p));
    }
}

/* The fuel man's trolley this frame, when his props are shown: where it stands (the stall's frame), its gun, the hose
   stepped (crewtrolley.h), its chunks' palettes in his data frame, the views' sphere grown to hold it. */
void trolley_frame(Inst *in, const Role *ro, Man *m, const Seg *sg, float now, int slot) {
    CrewTrolley *t;
    CrewTrolleyIn ti;
    float S[16], Si[16], E[16], D[16], gun[16], c[3];
    int k, b, base = 0;
    if (!ro->rig) return;
    if (!m->props_on) {
        if (in->trolley && in->trolley->shown) {
            crew_trolley_hide(in->trolley);
            trolley_report(in, ro, slot);
        }
        return;
    }
    if (!in->trolley) {
        in->trolley = xmalloc(sizeof(CrewTrolley));
        memset(in->trolley, 0, sizeof(CrewTrolley));
        crew_trolley_measures_reset(in->trolley);
    }
    t = in->trolley;
    stall_model(in, S);
    m_inv(Si, S);
    m_mul(E, Si, m->model);
    m_inv(D, E);
    memset(&ti, 0, sizeof(ti));
    ti.lift = trolley_gun(ro, gun);
    ti.now = now;
    ti.step = sg->step;
    m_mul(ti.gun, E, gun);
    hose_world_of(in, ro, Si, E, &ti.world);
    if (JOURNAL(slot)) trolley_gaps(in, ro, Si, t);
    {
        float was = t->clock;
        int shown = t->shown;
        if (crew_trolley_pose(t, ro->rig, &ti) && JOURNAL(slot)) {
            if (shown) crew_say("pitcrew: crew %d %s: the clock jumped from %.2f to %.2f: the fuel trolley's hoses start again from rest", slot, ro->name, was, now);
            else crew_say("pitcrew: crew %d %s: the fuel trolley out at t=%.2f (%s), its gun %.0f %% of the way from its lid to the clips' nozzle", slot,
                     ro->name, now, k_step[sg->step], 100.0f * ti.lift);
        }
    }
    for (k = 0; k < ro->nchunk; k++) {
        const Chunk *ch = &g_set.chunks[ro->chunk0 + k];
        for (b = 0; b < ch->nb && ch->rig; b++) {
            float M[16];
            m_mul(M, D, t->bone[ch->node[b]]);
            m_mul(M, M, ch->ibm[b]);
            pal_rows(m->pal + base + b * 12, M);
        }
        base += ch->nb * 12;
    }
    /* the views' sphere: round the man and the trolley both */
    v3_point(c, S, ro->rig->centre);
    v3_lerp(m->vis, m->centre, c, 0.5f);
    m->vis_r = 0.5f * v3_dist(m->centre, c) + (ro->rig->bound > 1.8f ? ro->rig->bound : 1.8f);
}
