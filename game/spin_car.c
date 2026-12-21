/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The race car drawn: its wheels, lights and animated objects, the shadow receivers and projections, the car and
   its shadow, the pieces and halves torn off, and the pieces' shapes for the physics. */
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

/* An opponent model of the player's GEN (twin) answers with the player's model, as the AI read it before. */
int physics_body(int body) {
    return body >= 1 && body <= g_body_slots && g_models[body] && g_models[body]->twin ? 0 : body;
}

/* The model spin_use_body(id) would select, without selecting it: the steps read the bodies' geometry while the main
   thread draws with its current model (simthread.h). */
const SpinModel *body_model(int id) {
    if (id < 1 || id > g_body_slots || !g_models[id] || g_models[id]->part_count <= 0) return g_models[0];
    return g_models[id];
}

float spin_front_z(int body) {
    return body_model(physics_body(body))->front_z;
}

/* The wheel's centre the physics reads: a race model's tyre instance's origin (wheel_centre), another model's measure. */
void wheel_centre_of(const SpinModel *m, int c, float out[3]) {
    const float *g = m->variant == VARIANT_RACE ? m->wheel_centre[c] : m->wheel_geom[c];
    out[0] = g[0];
    out[1] = g[1];
    out[2] = g[2];
}

int spin_wheel_geom(int corner, float center[3], float *radius) {
    use_player();
    if (corner < 0 || corner > 3 || !g_wheel_found[corner]) {
        return 0;
    }
    wheel_centre_of(g_m, corner, center);
    *radius = g_wheel_geom[corner][3];
    return 1;
}

int spin_wheel_shape(int corner, float *half_width, float *nut) {
    use_player();
    if (corner < 0 || corner > 3 || !g_wheel_found[corner]) return 0;
    *half_width = g_m->wheel_hw[corner];
    *nut = g_m->wheel_nut[corner];
    return 1;
}

int spin_body_wheel_shape(int body, int corner, float *half_width, float *nut) {
    const SpinModel *m = body_model(physics_body(body));
    if (corner < 0 || corner > 3 || !m->wheel_found[corner]) return 0;
    *half_width = m->wheel_hw[corner];
    *nut = m->wheel_nut[corner];
    return 1;
}

static void wheel_transform(float m[16], const SpinWheels *wheels, int corner) {
    int c = (corner - 1) & 3;
    /* The game places the centred tyre instance, and its spindle, at the wheel: the wheel's centre (wheel_centre) and
       its move; the turn about that centre. */
    const float *g = g_m->wheel_centre[c];
    if (!wheels || !g_wheel_found[c]) {
        return;
    }
    gfx_mat_translate(m, g[0] + wheels->offset[c][0], g[1] + wheels->offset[c][1], g[2] + wheels->offset[c][2]);
    if (wheels->full) {
        /* The full physics' wheel: the wheel body's orientation in the car (its axle, the carrier's up made square to
           it), camber, toe and steering together; the spindle the same without the spin. */
        const float *x = wheels->axle[c], *u = wheels->up[c];
        float ax[3], ay[3], az[3], n = sqrtf(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]), d;
        if (n > 1e-6f) {
            float r[16];
            int k;
            for (k = 0; k < 3; k++) ax[k] = x[k] / n;
            d = u[0] * ax[0] + u[1] * ax[1] + u[2] * ax[2];
            for (k = 0; k < 3; k++) ay[k] = u[k] - d * ax[k];
            n = sqrtf(ay[0] * ay[0] + ay[1] * ay[1] + ay[2] * ay[2]);
            if (n > 1e-6f) {
                for (k = 0; k < 3; k++) ay[k] /= n;
                az[0] = ax[1] * ay[2] - ax[2] * ay[1];
                az[1] = ax[2] * ay[0] - ax[0] * ay[2];
                az[2] = ax[0] * ay[1] - ax[1] * ay[0];
                r[0] = ax[0], r[1] = ax[1], r[2] = ax[2], r[3] = 0;
                r[4] = ay[0], r[5] = ay[1], r[6] = ay[2], r[7] = 0;
                r[8] = az[0], r[9] = az[1], r[10] = az[2], r[11] = 0;
                r[12] = 0, r[13] = 0, r[14] = 0, r[15] = 1;
                gfx_mat_mul(m, m, r);
            } else {
                gfx_mat_rotate(m, wheels->steer[c] * 57.2957795f, 0, 1, 0);
            }
        } else {
            gfx_mat_rotate(m, wheels->steer[c] * 57.2957795f, 0, 1, 0);
        }
    } else {
        gfx_mat_rotate(m, wheels->steer[c] * 57.2957795f, 0, 1, 0);
        /* ~Hub Damage (port choice): a moved hub's camber, on a car drawn without the full physics (its toe is in steer). */
        if (wheels->hub_fold && wheels->hub_cam[c] != 0.0f) gfx_mat_rotate(m, wheels->hub_cam[c] * 57.2957795f, 0, 0, 1);
    }
    if (corner <= 4) {
        gfx_mat_rotate(m, -wheels->roll[c] * 57.2957795f, 1, 0, 0);
    }
    /* (the part's layout to its instance's pose, SpinPart.lay, applied after) */
    gfx_mat_translate(m, -g[0], -g[1], -g[2]);
}

/* The image the game asks of a lamp (spec_phares 5.2): head glows 1 lit, brake glows 2 braking, else 1 with the
   headlights (the tail lights), reverse 1 in reverse, rain light 1 lit (its blinking: weather_fx.c). It sets the lamp's
   counter (an image past the playback order changes nothing) and the file shown is the entry of the order at the
   counter (spec_objets_etat 6). */
static int headlights_shown(void) {
    return (g_draw_ghost ? g_ghost_head : g_state.headlights) ? 1 : 0;
}

static int light_image(const SpinPart *part) {
    int head = headlights_shown();
    switch (part->light) {
    case LIGHT_HEAD:
        return head;
    case LIGHT_BRAKE:
        return (g_draw_ghost ? g_ghost_brake : g_state.brake) > 0.025f ? 2 : head ? 1 : 0;
    case LIGHT_REVERSE:
        return (g_draw_ghost ? g_ghost_reverse : g_state.reverse) ? 1 : 0;
    case LIGHT_RAIN:
        return (g_draw_ghost ? g_ghost_rain : g_state.rain_light) ? 1 : 0;
    default:
        return 0;
    }
}

/* A lamp without a counter (no room for its clock): the file of its image, the one it has without the brake when the
   material lacks it. */
static int light_frame(const SpinPart *part) {
    int n = part->frame_count;
    int f = 0, head = g_draw_ghost ? g_ghost_head : g_state.headlights;
    if (g_draw_ghost) {
        if (part->light == LIGHT_BRAKE) f = g_ghost_brake > 0.025f ? 2 : head ? 1 : 0;
        else if (part->light == LIGHT_HEAD) f = head ? 1 : 0;
        else if (part->light == LIGHT_RAIN) f = g_ghost_rain ? 1 : 0;
        else if (part->light == LIGHT_REVERSE) f = g_ghost_reverse ? 1 : 0;
        else return 0;
        if (f >= n) f = part->light == LIGHT_BRAKE && head && n > 1 ? 1 : 0;
        return f;
    }
    switch (part->light) {
    case LIGHT_HEAD:
        f = head ? 1 : 0;
        break;
    case LIGHT_BRAKE:
        f = g_state.brake > 0.025f ? 2 : head ? 1 : 0;
        if (f >= n) f = head && n > 1 ? 1 : 0;
        break;
    case LIGHT_REVERSE:
        f = g_state.reverse ? 1 : 0;
        break;
    case LIGHT_RAIN:
        /* Image 1 lit, 0 off; the blinking is the caller's (weather_fx.c, spec_meteo 4.5). */
        f = g_state.rain_light ? 1 : 0;
        break;
    default:
        break;
    }
    if (f >= n) f = 0;
    return f < 0 ? 0 : f;
}

static float disc_glow(int corner) {
    float lo = g_glow_range[corner][0], hi = g_glow_range[corner][1];
    float t = g_draw_ghost ? g_ghost_brake_temp[corner] : g_state.brake_temp[corner];
    float a = (t - lo) / (hi > lo ? hi - lo : 1.0f);
    if (g_draw_ghost ? g_ghost_glow_on : g_state.glow_set) a = g_draw_ghost ? g_ghost_glow[corner] : g_state.glow[corner];
    return a < 0 ? 0 : a > 1 ? 1 : a;
}

/* ---- the headlights' beams on the cars (spec_phares 6.4; lights.c) ----
   The parts a view draws are kept, with their model-view, while a beam may light cars (Headlights On Cars and a Dyn
   projector on): the beams' pass draws again, with the projection, those of the other cars inside each beam. A
   receiver is a mesh the engine draws, as in the game; its car is never lit by its own beam. */
typedef struct Receiver {
    SpinModel *model;
    int part;
    unsigned tex;
    int car;
    float c[3], r;   /* world sphere of the mesh */
    PartRuns runs;
    float mv[16];
    int shadow;      /* a ShadowReceiver mesh (not of bucket 4): the shadows' pass draws it too (spin_shadow_receive) */
    unsigned vbo;    /* the buffer it was drawn from: the model's, or its car's (dented, pulled) */
    int own;         /* drawn as seen from its own cockpit (the view's car: its inside around the eye) */
} Receiver;
static Receiver *g_recv;
static int g_recv_n, g_recv_cap, g_recv_on;
/* The world sphere of the part being sent (spin_draw_car), -1 radius: none. */
static float g_part_wc[3], g_part_wr = -1.0f;
/* The car being drawn (spin_draw_car): each wheel's image band (spec_objets_etat 2.1: 0 under 16 rad/s, 1 under 64,
   2 beyond; -1 leaves the images as they are) and each wheel's TREAD image. */
static int g_spin_band[4] = {-1, -1, -1, -1}, g_spin_tread[4];

void spin_set_draw_id(int id) {
    g_draw_id = id;
}

static CarAnim *car_anim(const SpinPart *part) {
    SpinModel *m = g_m;
    int slot = g_draw_id + 2, s, p;
    if (part->anim_at < 0 || part->anim_at >= m->anim_parts) return 0;
    if (slot < 0) slot = 0;
    if (slot >= m->anim_slots) {
        int slots = slot + 1 > 2 * m->anim_slots ? slot + 1 : 2 * m->anim_slots;
        CarAnim *a = realloc(m->anim, (size_t)slots * (size_t)m->anim_parts * sizeof(CarAnim));
        if (!a) return 0;
        for (s = m->anim_slots; s < slots; s++) {
            for (p = 0; p < m->part_count; p++) {
                const SpinPart *q = &m->parts[p];
                CarAnim *c;
                if (q->anim_at < 0 || q->anim_at >= m->anim_parts) continue;
                c = &a[(size_t)s * (size_t)m->anim_parts + (size_t)q->anim_at];
                c->ta = q->ta;
                c->view = 0;
                c->applied = -1;
            }
        }
        m->anim = a;
        m->anim_slots = slots;
    }
    return &m->anim[(size_t)slot * (size_t)m->anim_parts + (size_t)part->anim_at];
}

void spin_receivers_begin(int on) {
    g_recv_n = 0;
    g_recv_on = on;
}

void spin_receivers_end(void) {
    g_recv_n = 0;
    g_recv_on = 0;
}

void receiver_add(SpinPart *part, unsigned tex, const PartRuns *runs) {
    Receiver *it;
    if (!g_recv_on || g_part_wr < 0.0f) return;
    if (g_recv_n >= g_recv_cap) {
        int cap = g_recv_cap ? g_recv_cap * 2 : 256;
        Receiver *grown = realloc(g_recv, sizeof(Receiver) * (size_t)cap);
        if (!grown) return;
        g_recv = grown;
        g_recv_cap = cap;
    }
    it = &g_recv[g_recv_n++];
    it->model = g_m;
    it->part = (int)(part - g_parts);
    it->tex = tex;
    it->car = g_draw_id;
    it->vbo = part->vbo;
    memcpy(it->c, g_part_wc, sizeof(it->c));
    it->r = g_part_wr;
    it->runs = *runs;
    memcpy(it->mv, g_cur_mv, sizeof(it->mv));
    it->shadow = part->recv && part_rmat(part)->bucket != 4;
    it->own = g_view_mode == SPIN_VIEW_COCKPIT;
}

/* The cars' receivers of a shadow (spec_ombres 6.2: the moveable receivers, whole and without the fixed receivers'
   tests): the receiving parts drawn in this view whose sphere reaches the shadow's volume, with its program. */
void spin_shadow_receive(const ShadowProj *p) {
    SpinModel *was = g_m;
    GfxShadowParams sp = p->sp;
    unsigned nd = 0, nt = 0;
    int i, k, bound = 0;
    sp.dir[3] = 0.0f;
    for (i = 0; i < g_recv_n; i++) {
        const Receiver *it = &g_recv[i];
        SpinPart *part;
        if (!it->shadow || it->car == p->owner_car || shadows_sphere_out(p, it->c, it->r)) continue;
        g_m = it->model;
        part = &g_parts[it->part];
        if (!it->vbo) continue;
        if (!bound) {
            if (!shader_shadow_bind(p->blot, p->blur, p->map, p->blot_tex, &sp)) break;
            bound = 1;
        }
        shader_modelview(it->mv);
        gfx_bind_vertices(it->vbo);
        shader_arrays(part_rmat(part), 0);
        gfx_bind_indices(part->ibo);
        if (it->runs.n <= 0) {
            gfx_draw_indexed(0, part->icount);
            nd++;
            nt += (unsigned)part->icount / 3;
        } else {
            for (k = 0; k < it->runs.n; k++) {
                gfx_draw_indexed(it->runs.first[k], it->runs.count[k]);
                nd++;
                nt += (unsigned)it->runs.count[k] / 3;
            }
        }
    }
    g_m = was;
    shadows_count(0, nd, nt);
}

/* A body's shadow (body 0 or less: the player's model), as shadows.c takes it: its line's values with the blot's
   texture, its mesh's sphere in the car's space. */
int spin_body_shadow(int body, ShadowSpec *spec, float centre[3], float *radius) {
    const SpinModel *m = body <= 0 ? g_models[0] : body_model(body);
    if (!m || m->variant != VARIANT_RACE || !m->shadow.valid) return 0;
    *spec = m->shadow.spec;
    memcpy(centre, m->shadow.c, 3 * sizeof(float));
    *radius = m->shadow.r;
    return 1;
}

/* Whether a car's mesh is in a beam's list (spec_phares 6.4). The game makes a projector's list again every 0.1033 s
   at most, from the spheres of the meshes then; here the answer is taken for a mesh when the beam's lists are made
   again (lights.c, LightsBeam.epoch) or, for a mesh first drawn later in that stretch, against the volume the beam had
   then, and kept until the next time. A table by (beam, car, mesh), emptied when it fills. */
typedef struct RecvSeen {
    int beam, car, part;
    unsigned epoch;
    int in;
} RecvSeen;
#define RECV_SEEN 8192
static RecvSeen *g_recv_seen;
static int g_recv_seen_n;

static int receiver_listed(const LightsBeam *lb, const Receiver *it) {
    unsigned h = ((unsigned)(lb->car + 2) * 2654435761u) ^ ((unsigned)(it->car + 2) * 40503u) ^ ((unsigned)it->part * 2246822519u);
    int probes;
    if (!lb->epoch) return !lights_sphere_out_then(lb, it->c, it->r);
    if (!g_recv_seen) {
        g_recv_seen = malloc(sizeof(RecvSeen) * RECV_SEEN);
        if (!g_recv_seen) return !lights_sphere_out_then(lb, it->c, it->r);
        memset(g_recv_seen, 0, sizeof(RecvSeen) * RECV_SEEN);
        g_recv_seen_n = 0;
    }
    if (g_recv_seen_n > RECV_SEEN * 3 / 4) {
        memset(g_recv_seen, 0, sizeof(RecvSeen) * RECV_SEEN);
        g_recv_seen_n = 0;
    }
    for (probes = 0; probes < RECV_SEEN; probes++) {
        RecvSeen *e = &g_recv_seen[(h + (unsigned)probes) & (RECV_SEEN - 1)];
        if (!e->epoch) {
            g_recv_seen_n++;
            e->beam = lb->car;
            e->car = it->car;
            e->part = it->part;
        } else if (e->beam != lb->car || e->car != it->car || e->part != it->part) {
            continue;
        } else if (e->epoch == lb->epoch) {
            return e->in;
        }
        e->epoch = lb->epoch;
        e->in = !lights_sphere_out_then(lb, it->c, it->r);
        return e->in;
    }
    return !lights_sphere_out_then(lb, it->c, it->r);
}

void spin_project(const LightsBeam *lb, unsigned *draws, unsigned *tris) {
    SpinModel *was = g_m;
    unsigned nd = 0, nt = 0;
    int i, k;
    *draws = *tris = 0;
    for (i = 0; i < g_recv_n; i++) {
        const Receiver *it = &g_recv[i];
        SpinPart *part;
        const RMat *r;
        GfxProjParams pp;
        if (it->car == lb->car || !receiver_listed(lb, it)) continue;
        g_m = it->model;
        part = &g_parts[it->part];
        if (!it->vbo) continue;
        r = part_rmat(part);
        pp = lb->pp;
        pp.ref = r->test ? r->ref : 0.0f;
        pp.alpha = r->amb[3];
        /* a car's surface: the wet look's rule for a car under the beam as a light (~Rain Car Shelter) */
        pp.car = 1.0f;
        /* The part's specular map (the beam as a light's gloss, shader_proj_bind). The inside of a car takes no gloss:
           a cockpit's part (an instance shown in the cockpit view only), and every part of the car the view is in (its
           wheel, its dashboard, around the eye). Its body hides it from the lamps of the others, but the beams have no
           shadows: their light reaches it through the body, which the gloss would show as a sheen. */
        {
            const SpinInstance *in = part->instance >= 0 ? &g_inst[part->instance] : 0;
            int gloss = !it->own && (!in || (in->show & SHOW_OUTSIDE));
            if (!shader_proj_bind(r, it->tex, part->mat >= 0 ? g_mats[part->mat].tex[RS_SPEC] : 0, gloss, lb->tex, &pp)) continue;
        }
        gfx_cull(r->cull);
        lights_receiver_blend(lb, r->blend);
        shader_modelview(it->mv);
        gfx_bind_vertices(it->vbo);
        shader_arrays(r, 0);
        gfx_bind_indices(part->ibo);
        if (it->runs.n <= 0) {
            gfx_draw_indexed(0, part->icount);
            nd++;
            nt += (unsigned)part->icount / 3;
        } else {
            for (k = 0; k < it->runs.n; k++) {
                gfx_draw_indexed(it->runs.first[k], it->runs.count[k]);
                nd++;
                nt += (unsigned)it->runs.count[k] / 3;
            }
        }
    }
    g_m = was;
    *draws = nd;
    *tris = nt;
}

/* A body's HEADLIGHT projector (body 0 or less: the player's model), as the beams take it. */
int spin_body_projector(int body, LightsProjector *out) {
    const SpinModel *m = body <= 0 ? g_models[0] : body_model(body);
    const SpinProjector *p;
    memset(out, 0, sizeof(*out));
    if (!m) return 0;
    p = &m->proj;
    if (!p->valid || !p->tex) return 0;
    out->valid = 1;
    memcpy(out->pos, p->pos, sizeof(out->pos));
    memcpy(out->dir, p->dir, sizeof(out->dir));
    out->radius = p->radius;
    out->offset = p->offset;
    out->lod_out = p->lod_out;
    out->dyn = p->dyn;
    out->fixed = p->paired ? -1 : p->active;
    out->src = p->src_blend;
    out->dst = p->dst_blend;
    out->tex = p->tex;
    out->tex_w = p->tex_w;
    out->tex_h = p->tex_h;
    memcpy(out->head, p->head, sizeof(out->head));
    memcpy(out->tail, p->tail, sizeof(out->tail));
    out->head_mesh = p->head_mesh;
    out->tail_mesh = p->tail_mesh;
    out->stencil = p->stencil;
    memcpy(out->colour, p->colour, sizeof(out->colour));
    out->floor = -m->floor_lift;
    return 1;
}

int spin_body_lamps(int body, float head[2][3], float tail[2][3]) {
    const SpinModel *m = body <= 0 ? g_models[0] : body_model(body);
    if (!m) return 0;
    memcpy(head, m->proj.head, sizeof(m->proj.head));
    memcpy(tail, m->proj.tail, sizeof(m->proj.tail));
    return (m->proj.head_mesh > 0 ? 1 : 0) | (m->proj.tail_mesh > 0 ? 2 : 0);
}

/* g7: the wiper (SpinModel.ws: 0 left, 1 "fight", 2 rear; 3 on a wiper file's blade of the port's only) a part turns
   with, -1 for none. */
int part_wiper(const SpinPart *part) {
    int k;
    if (part->instance < 0) return -1;
    dv_roles();
    for (k = 0; k < g_m->ws_n; k++) {
        if (g_m->ws[k].inst == part->instance) return g_m->ws[k].pivot_ok ? k : -1;
    }
    return -1;
}

/* m, then wiper w's placement now (wiper_matrix). */
static void wiper_place(int w, int role, float m[16]) {
    const WiperSlot *s = &g_m->ws[w];
    if (s->arms) {
        float t[16];
        wiper_arms_matrix(s->arms, role, s->turn.cur, t);
        gfx_mat_mul(m, m, t);
    } else {
        gfx_mat_translate(m, s->pivot[0], s->pivot[1], s->pivot[2]);
        gfx_mat_rotate(m, s->turn.cur * 57.2957795f, s->axis[0], s->axis[1], s->axis[2]);
        gfx_mat_translate(m, -s->pivot[0], -s->pivot[1], -s->pivot[2]);
    }
    if (s->pm_on) gfx_mat_mul(m, m, s->pm);
}

void wiper_matrix(int w, int role, float m[16]) {
    gfx_mat_identity(m);
    wiper_place(w, role, m);
}

/* Scale on the LOD distances of the next car drawn (Garage Detail for a car parked at its garage). */
static float g_lod_scale = 1.0f;

void spin_set_lod_scale(float scale) {
    g_lod_scale = scale > 0.01f ? scale : 1.0f;
}

/* The pit crew holds or put down one of the car's wheels (SpinWheels.carry). */
static int wheels_carried(const SpinWheels *w) {
    return w->carry_n[0] > 0 || w->carry_n[1] > 0 || w->carry_n[2] > 0 || w->carry_n[3] > 0;
}

/* What spin_draw_car decided for the whole car, read by each of its parts' draw. */
typedef struct CarDraw {
    const float *pos, *rot;
    const SpinWheels *wheels;
    int ghost;
    int lit;         /* the basic program lights the parts (gfx_basic_lit) */
    int lit_on;      /* ~Lit Instruments: its instruments lit from behind */
    int car_visible;
    int no_wheel;    /* the steering wheel hidden (PLR "Steering Wheel" 2) */
    float steer_deg; /* the steering wheel's angle */
    float car_c[3];  /* the centre of the car's sphere in the world */
    /* LOD (spec_perf 3.2): each mesh is drawn when LODIn m < d <= LODOut m, d from the camera to the centre of the
       mesh's bounding sphere, m the view's multiplier (track_lod_bias) times the car's scale. eye_l is the camera in
       the car's frame; lod_on 0 keeps the near meshes (the driver's own cockpit). */
    float eye_l[3], lod_bias;
    int lod_on;
    const float *car_mv; /* the car's model-view */
    float part_mv[16];   /* a moving part's model-view (a wiper, the steering wheel, a wheel) */
    DrawCache *dc;
} CarDraw;

/* One part of the car in spin_draw_car's pass: where it is drawn and what it shows. */
typedef struct PartDraw {
    SpinPart *part;
    int steering; /* a steering wheel turned by the driver */
    /* The port's animated pit crew (SpinWheels.carry): this tyre's places in the crew's hands or on the ground
       are culled and given their LOD at their own place, not the car's (the car may be far: the men carry the
       new wheels out before it comes); self_ok: the tyre on the car itself passes the car's tests. */
    int carry_part;
    int self_ok, carry_ok[2];
    unsigned tex;
    /* a tyre off its hub (carry_part): the image of a wheel that does not turn, 0 when the same as the car's */
    unsigned still_tex;
    int still_entry;
    float alpha;
    int bright;
} PartDraw;

/* The steering wheel's angle in this draw, and whether it is hidden. */
static void car_steering(CarDraw *cd) {
    /* Steering wheel: s * R / 2 degrees, R the local controller's "Steering Wheel Range" for every car, s the
       driver's steering (the player's input, an AI's steering command). PLR "Steering Wheel": 1 holds it straight
       and 2 hides it, only for the player's own car seen from its cockpit (spec_vue 5.1). */
    int mode = cd->ghost || g_state.ai_driven ? 0 : (int)settings_value("Steering Wheel", 0.0f);
    float range = cd->ghost ? settings_value("Steering Wheel Range", 270.0f) : g_state.wheel_range;
    float s = cd->ghost ? g_ghost_steer : g_state.steer;
    /* The frame's animated parts (wheel, arms, suspension) of a car 400 m or more from the camera on the ground are
       left as they were (spec_cameras 5.1.4): its wheel keeps its last angle. */
    {
        static float kept[136];
        int slot = g_draw_id + 2;
        if (slot >= 0 && slot < (int)(sizeof(kept) / sizeof(kept[0]))) {
            float dx = g_cam_eye[0] - cd->pos[0], dz = g_cam_eye[2] - cd->pos[2];
            if (g_cam_valid && g_piece_only < 0 && dx * dx + dz * dz >= 160000.0f) s = kept[slot];
            else if (g_piece_only < 0) kept[slot] = s;
        }
    }
    /* g7: the player's car in its cockpit mode, in the rear view too (the game's rule runs once a frame). */
    int in_cockpit = g_view_mode == SPIN_VIEW_COCKPIT || (!cd->ghost && g_dv_mode == 1);
    if (!(range > 0)) range = 270.0f;
    cd->steer_deg = in_cockpit && mode == 1 ? 0.0f : s * range * 0.5f;
    cd->no_wheel = in_cockpit && mode == 2;
}

/* Each wheel's band of spin and its tread for the images of its parts. */
static void car_spin_bands(const float pos[3], const SpinWheels *wheels) {
    int i;
    /* spec_objets_etat 2: each wheel's band of spin. An AI car changes it only within 400 m of the camera on the
       ground; a piece knocked off, or a car without spins given, keeps its images. */
    float dx = g_cam_eye[0] - pos[0], dz = g_cam_eye[2] - pos[2];
    int keep = !wheels->spin_set || g_piece_only >= 0 ||
               (wheels->spin_gate && g_cam_valid && dx * dx + dz * dz >= 160000.0f);
    for (i = 0; i < 4; i++) {
        float w = fabsf(wheels->spin[i]);
        g_spin_band[i] = keep ? -1 : w >= 64.0f ? 2 : w >= 16.0f ? 1 : 0;
    }
    memcpy(g_spin_tread, wheels->tread, sizeof(g_spin_tread));
}

/* Whether the car is in the view, the centre of its sphere, and the camera in its frame for the LOD. */
static void car_visibility(CarDraw *cd) {
    int i;
    float c[3];
    v3_rotate(c, cd->rot, (const float[3]){g_cx, g_cy, g_cz});
    for (i = 0; i < 3; i++) c[i] += cd->pos[i];
    /* The beam is the scene's (lights.c), not the car's: the car itself is tested as any other. */
    cd->car_visible = sphere_visible(c, g_radius + 0.5f);
    /* The cars' cover map (~Rain Car Shelter): only the main view reads it, at what it shows; an opponent (or a piece)
       neither in its sight nor over anything in it gives it nothing (track_car_cover_seen). */
    if (g_caster == 2 && cd->car_visible && (cd->ghost || g_piece_only >= 0) && !track_car_cover_seen(c, g_radius + 0.5f)) cd->car_visible = 0;
    /* Its panels come off lie where they fell, maybe far from it (~Soft Pieces, soft_detach). */
    if (!cd->car_visible && soft_loose_visible()) cd->car_visible = 1;
    /* only its wheels in its pit crew's hands (an AI car not among the cars drawn, ~AI Pit Crews) */
    if (cd->wheels && cd->wheels->carry_only) cd->car_visible = 0;
    memcpy(cd->car_c, c, sizeof(cd->car_c));
    /* The driver's own cockpit stays on the near LOD. A chase camera can sit past LODOut of those meshes. */
    if (g_cam_valid && (cd->ghost || g_view_mode != SPIN_VIEW_COCKPIT)) {
        float dx = g_cam_eye[0] - cd->pos[0], dy = g_cam_eye[1] - cd->pos[1], dz = g_cam_eye[2] - cd->pos[2];
        cd->eye_l[0] = cd->rot[0] * dx + cd->rot[1] * dy + cd->rot[2] * dz;
        cd->eye_l[1] = cd->rot[3] * dx + cd->rot[4] * dy + cd->rot[5] * dz;
        cd->eye_l[2] = cd->rot[6] * dx + cd->rot[7] * dy + cd->rot[8] * dz;
        cd->lod_bias = track_lod_bias() / (g_lod_scale * g_lod_scale);
        cd->lod_on = 1;
    }
    g_lod_scale = 1.0f;
}

/* The occlusion's tests of an opponent's box and of its small parts (port, occl.h). */
static void car_occlusion(const float car_mv[16]) {
    /* Occlusion (port, occl.h): an opponent whose box cannot give a pixel. Its parts are then only counted (and
       handed to the emulator's reference picture). Else, what can still leave out one of its small parts (those of
       one piece): the view's test when the car is not wholly inside, the pixel centres' when it is far enough for
       a part 4 cm thick to fit in a pixel. Near and inside, such parts are drawn without a look. */
    OcclXf x;
    int inside = 0;
    occl_xf(&x, car_mv);
    g_car_drop = occl_test_box(&x, g_m->occ_c, g_m->occ_e, 0, &inside);
    g_car_tests = occl_piece_tests(&x, g_m->occ_c, g_m->occ_e, 0.02f, 0, inside);
}

/* ~Compound Tyre Meshes (port.h; spec_modeles_voiture 3.10): a compound tyre (SpinPart.cmp) takes the range written
   for it while its compound is mounted, none while another one is; a compound beyond its instance's tyres, or the
   choice off, leaves the GEN's ranges as the game draws them. */
int part_lod_range(const SpinPart *part, int compound, float *in, float *out) {
    *in = part->lod_in;
    *out = part->lod_out;
    if (!part->cmp || compound < 0 || compound >= part->cmp_n || !port_on(PORT_COMPOUND_TYRE_MESHES)) return 1;
    if (compound != part->cmp - 1) return 0;
    *in = part->cmp_in;
    *out = part->cmp_out;
    return 1;
}

/* Whether a part of the car is in its LOD range (spec_modeles_voiture 3.5; spec_perf 3.2): its distance from the eye
   to its centre c, squared and times the bias, when lod_on; else at no distance (part_near). The range is
   part_lod_range's for the compound its wheel holds. */
static int part_lod_ok(const SpinPart *part, const SpinWheels *wheels, int lod_on, const float eye[3], const float c[3],
                       float bias) {
    float in = part->lod_in, out = part->lod_out;
    if (part->cmp) {
        int w = part->corner - 1;
        if (!part_lod_range(part, wheels && w >= 0 && w < 4 ? wheels->compound[w] : 0, &in, &out)) return 0;
    }
    if (lod_on) {
        float bx = eye[0] - c[0], by = eye[1] - c[1], bz = eye[2] - c[2];
        float d2 = (bx * bx + by * by + bz * bz) * bias;
        return !(d2 <= in * in || d2 > out * out);
    }
    return in <= 0.0f && out > in;
}

/* The car's lists of the scene's omni lights, one per instance, or none when the scene has none lit. */
static void car_omni_lists(const CarDraw *cd) {
    int i, k;
    if (omni_live() > 0 && g_light_pick_cap > g_inst_count && g_car_lights_cap > g_inst_count) {
        /* The scene's omni lights (spec_eclairage 2.2): each instance's list is made, in this view, from the sphere of
           the last of its meshes in view that asks for them (GMT flag 0x4000000), and all its meshes are drawn with it;
           the meshes in view are those the passes below draw (LOD, the view's planes). Parts outside an instance: one
           list for all of them (slot inst_count). */
        int *pick = g_light_pick;
        for (k = 0; k <= g_inst_count; k++) pick[k] = -1;
        for (i = 0; i < g_part_count; i++) {
            SpinPart *part = &g_parts[i];
            int slot = part->instance >= 0 && part->instance < g_inst_count ? part->instance : g_inst_count;
            if (!part->omni || part->scene || part->omni_r <= 0.0f) continue;
            if (g_piece_only >= 0 && (part->instance < 0 || !inst_in_piece(part->instance, g_piece_only))) continue;
            if (!cd->car_visible || part_hidden(part)) continue;
            if (!part_lod_ok(part, cd->wheels, cd->lod_on, cd->eye_l, part->lod_c, cd->lod_bias)) continue;
            {
                float wc[3];
                v3_rotate(wc, cd->rot, part->omni_c);
                for (k = 0; k < 3; k++) wc[k] += cd->pos[k];
                if (!sphere_visible(wc, part->omni_r)) continue;
            }
            pick[slot] = i;
        }
        for (k = 0; k <= g_inst_count; k++) {
            float wc[3];
            int j;
            g_car_lights[k].n = 0;
            if (pick[k] < 0) continue;
            v3_rotate(wc, cd->rot, g_parts[pick[k]].omni_c);
            for (j = 0; j < 3; j++) wc[j] += cd->pos[j];
            omni_list_for(wc, g_parts[pick[k]].omni_r, &g_car_lights[k]);
        }
        g_car_lit = 1;
    } else {
        g_car_lit = 0;
    }
}

/* The log: the player's car's backlight when it comes on, goes off or moves by a tenth. */
static void lit_instruments_log(int lit_on) {
    static float said = -1.0f;
    float now = lit_on ? shader_backlight() : 0.0f;
    if ((now > 0.0f) != (said > 0.0f) || fabsf(now - said) >= 0.1f) {
        char line[96];
        said = now;
        snprintf(line, sizeof(line), "lit instruments: backlight %.2f (headlights %d)", (double)now, g_state.headlights);
        glview_log(line);
    }
}

/* Whether a part is drawn in this pass at all (0: the scene's, the other pass's, hidden, out of the piece drawn
   alone, an opponent's cockpit in a test, the arms of a car not watched), and whether it is a steering wheel turned
   or a tyre seen only in the crew's hands. */
/* A wheel's part hidden only because its tyre came off the car (its PHYS_GONE bit, g_gone_mask): the animated crew's
   new wheel for it is drawn from it where they carry it and on the hub (SpinWheels.carry), never the car's own. */
static int tyre_off_only(const SpinPart *part) {
    unsigned keep = g_gone_mask;
    int hidden, dv = g_dv_mode;
    if (part->corner < 1 || part->corner > 4) return 0;
    g_gone_mask &= ~(1u << ((part->corner - 1) & 3));
    /* (nor by the watched car's display mode: a cockpit's leaves its rear wheels out, not the ones in the crew's hands) */
    g_dv_mode = -1;
    hidden = part_hidden(part);
    g_gone_mask = keep;
    g_dv_mode = dv;
    return !hidden;
}

static int part_kept(const CarDraw *cd, PartDraw *pd, int pass) {
    SpinPart *part = pd->part;
    if (part->scene || part_opaque(part) != pass) {
        return 0;
    }
    /* "nocpt" (vita3k.txt, tests): an opponent's COCKPIT instance is not drawn. */
    if (cd->ghost && part->instance >= 0 && (glview_compat_flags() & GLVIEW_TEST_NOCPT) &&
        strcasecmp(g_inst[part->instance].name, "COCKPIT") == 0) {
        return 0;
    }
    if (g_piece_only >= 0) {
        /* A piece drawn alone: its instance's meshes and its children's, unmoved on it. */
        if (!cd->car_visible || part->instance < 0 || !inst_in_piece(part->instance, g_piece_only) || part_hidden(part)) return 0;
    } else if ((part_hidden(part) && !(pd->carry_part && tyre_off_only(part))) ||
               (!cd->car_visible && !pd->carry_part)) {
        return 0;
    } else if (!cd->car_visible || part_hidden(part)) {
        pd->self_ok = 0;
    } else if (part->instance >= 0 && g_inst[part->instance].steering) {
        if (cd->no_wheel) return 0;
        pd->steering = g_steer_pivot_found && cd->steer_deg != 0.0f;
    } else if (part->instance >= 0 && g_inst[part->instance].arms && !g_watched) {
        /* The game shows the driver's arms on the watched car only (their CATSTEER animation is not read). */
        return 0;
    }
    return 1;
}

/* A part's LOD and view tests on the car, and its sphere for the beams; 0 when it is not drawn. */
static int part_in_view(const CarDraw *cd, PartDraw *pd) {
    SpinPart *part = pd->part;
    int k;
    /* As a receiver of the beams (spin_project): the world sphere of the mesh, else the car's. */
    g_part_wr = g_radius + 0.5f;
    memcpy(g_part_wc, cd->car_c, sizeof(g_part_wc));
    /* GEN LODIn/LODOut, per mesh, from the centre of its mesh or of the mesh it continues (spec_perf 3.2). */
    if (!part_lod_ok(part, cd->wheels, cd->lod_on, cd->eye_l, part->lod_c, cd->lod_bias)) {
        if (!pd->carry_part) return 0;
        pd->self_ok = 0;
    }
    /* Then the planes of the view, mesh by mesh, on its bounding sphere (spec_perf 3.2); a wheel, a
       steering wheel or a dented panel may have moved a little from where the sphere was taken. */
    if (part->mesh_r > 0.0f) {
        float wc[3], reach = part->mesh_r;
        v3_rotate(wc, cd->rot, part->mesh_c);
        for (k = 0; k < 3; k++) wc[k] += cd->pos[k];
        if (part->corner || pd->steering) reach += 0.5f;
        reach += part_dent_grow(part);
        if (pd->self_ok && !sphere_visible(wc, reach)) {
            /* A Reflect part out of the view is still tested by its reflected sphere. */
            const float *pl = g_reflect_on && part->reflect ? race_reflect_plane() : 0;
            float rc[3], d = 0.0f;
            if (pl) {
                d = 2.0f * (pl[0] * wc[0] + pl[1] * wc[1] + pl[2] * wc[2] + pl[3]);
                for (k = 0; k < 3; k++) rc[k] = wc[k] - d * pl[k];
            }
            if (!pl || !sphere_visible(rc, reach)) {
                glview_count(GLC_CULLED, 1);
                if (!pd->carry_part) return 0;
                pd->self_ok = 0;
            }
        }
        memcpy(g_part_wc, wc, sizeof(g_part_wc));
        g_part_wr = reach;
    }
    if (part->omni_r > 0.0f) {
        /* For the beams, the mesh's own sphere, the file's (spec_phares 6.4, as the scene's). */
        v3_rotate(g_part_wc, cd->rot, part->omni_c);
        for (k = 0; k < 3; k++) g_part_wc[k] += cd->pos[k];
        /* A wheel or a steering wheel turns about its place: the sphere taken at rest, half a metre more. */
        g_part_wr = part->omni_r + (part->corner || pd->steering ? 0.5f : 0.0f);
    }
    return 1;
}

/* A tyre in the crew's hands: the LOD and the view's planes at each of its places; 0 when it is seen nowhere. */
static int carry_in_view(const CarDraw *cd, PartDraw *pd) {
    SpinPart *part = pd->part;
    int k;
    /* each place of the tyre: the GEN's LODIn / LODOut and the view's planes there */
    int cc = (part->corner - 1) & 3, k2, any = 0;
    for (k2 = 0; k2 < cd->wheels->carry_n[cc] && k2 < 2; k2++) {
        const float *o = cd->wheels->carry[cc][k2];
        float lc[3], mc[3];
        for (k = 0; k < 3; k++) {
            lc[k] = o[k] * part->lod_c[0] + o[4 + k] * part->lod_c[1] + o[8 + k] * part->lod_c[2] + o[12 + k];
            mc[k] = o[k] * part->mesh_c[0] + o[4 + k] * part->mesh_c[1] + o[8 + k] * part->mesh_c[2] + o[12 + k];
        }
        if (!part_lod_ok(part, cd->wheels, cd->lod_on, g_cam_eye, lc, cd->lod_bias)) continue;
        if (part->mesh_r > 0.0f && !sphere_visible(mc, part->mesh_r + 0.5f)) continue;
        pd->carry_ok[k2] = 1;
        any = 1;
    }
    if (!pd->self_ok && !any) return 0;
    return 1;
}

/* The image a part shows now: its animation, its light, the backfire, its gauge; 0 when its animation hides it. */
static int part_image(PartDraw *pd) {
    SpinPart *part = pd->part;
    if (part->ta.clock >= 0 && part->frame_count > 0) {
        /* spec_circuits 11: WARNINGLIGHT (on, image 1 then played; off, image 0 then stopped; the car's warning
           byte, the safety car's "leading") and the animated maps; a step at each view, each car with its own
           counter (car_anim; the model's own state when no copy could be made). */
        CarAnim *ca = car_anim(part);
        TexAnim *ta = ca ? &ca->ta : &part->ta;
        unsigned *seen = ca ? &ca->view : &part->ta_view;
        int8_t *applied = ca ? &ca->applied : &part->ta_applied;
        int f;
        if (part->light == LIGHT_WARN) {
            int warn = g_draw_ghost ? g_ghost_warn : g_state.warning;
            if (warn != *applied) {
                *applied = (int8_t)warn;
                texanim_image(ta, warn ? 1 : 0);
                if (warn) texanim_play(ta);
                else texanim_stop(ta);
            }
        }
        if ((part->light && part->light != LIGHT_WARN) || part->head_image) {
            /* ~Lit Cockpit Pictures: a picture of the cockpit made as the glows, their rule (head_image_part). */
            int k = part->head_image ? headlights_shown() : light_image(part);
            if (k != *applied) {
                *applied = (int8_t)k;
                texanim_image(ta, k);
            }
        }
        if (part->spin_img && part->corner >= 1 && part->corner <= 4 && g_spin_band[part->corner - 1] >= 0) {
            /* spec_objets_etat 2.1: when its wheel's band (or the compound) changes, the image of the band, then
               on a TREAD material that of the compound; an image past the playback order changes nothing. */
            int band = g_spin_band[part->corner - 1], tread = g_spin_tread[part->corner - 1];
            int want = part->spin_img == 2 ? band + 3 * (1 + (tread & 3)) : band;
            if (want != *applied) {
                *applied = (int8_t)want;
                texanim_image(ta, band);
                if (part->spin_img == 2) texanim_image(ta, tread);
            }
        }
        if (*seen != track_view_serial()) {
            *seen = track_view_serial();
            texanim_drawn(ta);
        }
        if (ta->off) return 0;
        f = texanim_file(ta);
        g_part_entry = texanim_entry(ta);
        if (f >= 0 && f < part->frame_count && *part_frame(part, f)) pd->tex = *part_frame(part, f);
        if (pd->carry_part && part->spin_img) {
            /* A tyre the crew holds or put down does not turn: band 0's image (and its compound's), whatever
               band the car's own wheel shows or keeps (-1). Read from a copy: the car's counter stays. The
               playback order's entry 0 is the part's own texture (spin_frames does not load its file). */
            TexAnim still = *ta;
            texanim_image(&still, 0);
            if (part->spin_img == 2) texanim_image(&still, g_spin_tread[part->corner - 1]);
            f = texanim_file(&still);
            pd->still_tex = f >= 0 && f < part->frame_count && *part_frame(part, f) ? *part_frame(part, f) : part->tex;
            pd->still_entry = texanim_entry(&still);
        }
    } else if ((part->light || part->head_image) && part->frame_count > 0) {
        /* Only the image changes (spec_phares 5.1): the lamp keeps its material's own light (emissive 1 on the
           installed glows), as the game draws it. */
        int f = part->head_image ? headlights_shown() : light_frame(part);
        if (*part_frame(part, f)) pd->tex = *part_frame(part, f);
    } else if (part->bf_n > 0) {
        /* BACKFIRE: the image of the car's animation (an image the material has, spec_effets 7.2). */
        int f = g_draw_ghost ? g_ghost_backfire : g_state.backfire;
        if (f >= 0 && f < part->bf_n && g_m->bf_tex[part->bf_at + f]) pd->tex = g_m->bf_tex[part->bf_at + f];
    } else if (part->dash) {
        int f = cockpit_frame(part->dash);
        if (f >= 0) {
            if (f >= 0 && f < part->frame_count && *part_frame(part, f)) pd->tex = *part_frame(part, f);
            pd->bright = f > 0;
        } else {
            unsigned own = cockpit_texture(part->dash, pd->tex);
            pd->bright = own != pd->tex && cockpit_is_mirror(part->dash);
            pd->tex = own;
        }
    }
    return 1;
}

/* A part drawn at its place: a wiper at its angle, the steering wheel turned, a wheel on its hub and in the crew's
   hands, else on the car. */
static void part_place(CarDraw *cd, PartDraw *pd, int pass) {
    SpinPart *part = pd->part;
    int wiper;
    if (g_piece_only >= 0) {
        part_out_r(part, pd->tex, pd->alpha, cd->dc, pd->bright, pass);
    } else if ((wiper = part_wiper(part)) >= 0) {
        /* g7: a wiper at its angle, about its own y axis through its origin (spec_retros_cockpit 5); a wiper
           file's piece moved or turned first, a jointed blade's pieces each by its role (wiper_matrix's). */
        memcpy(cd->part_mv, cd->car_mv, sizeof(cd->part_mv));
        wiper_place(wiper, part->wt_role, cd->part_mv);
        g_cur_mv = cd->part_mv;
        part_out_r(part, pd->tex, pd->alpha, cd->dc, pd->bright, pass);
        g_cur_mv = cd->car_mv;
    } else if (pd->steering) {
        memcpy(cd->part_mv, cd->car_mv, sizeof(cd->part_mv));
        gfx_mat_translate(cd->part_mv, g_steer_pivot[0], g_steer_pivot[1], g_steer_pivot[2]);
        gfx_mat_rotate(cd->part_mv, cd->steer_deg, g_steer_axis[0], g_steer_axis[1], g_steer_axis[2]);
        gfx_mat_translate(cd->part_mv, -g_steer_pivot[0], -g_steer_pivot[1], -g_steer_pivot[2]);
        g_cur_mv = cd->part_mv;
        part_out_r(part, pd->tex, pd->alpha, cd->dc, pd->bright, pass);
        g_cur_mv = cd->car_mv;
    } else if (part->corner) {
        /* The port's animated pit crew (SpinWheels.carry: the player's car, an AI car with ~AI Pit Crews): a tyre
           off its hub is not drawn there; it is drawn where the crew holds it or put it down, each place a
           placement of the wheel's car-space vertices in the world (fixed in the world, not on the car that may
           have left). */
        int cc = (part->corner - 1) & 3, k2;
        int carry = cd->wheels && part->corner <= 4;
        if (pd->self_ok && (!carry || !cd->wheels->carry_hide[cc])) {
            memcpy(cd->part_mv, cd->car_mv, sizeof(cd->part_mv));
            wheel_transform(cd->part_mv, cd->wheels, part->corner);
            g_cur_mv = cd->part_mv;
            part_out_r(part, pd->tex, pd->alpha, cd->dc, pd->bright, pass);
            g_cur_mv = cd->car_mv;
        }
        if (pd->still_tex) {
            /* the places in the hands or on the ground: the tyre that does not turn */
            pd->tex = pd->still_tex;
            g_part_entry = pd->still_entry;
        }
        for (k2 = 0; carry && k2 < cd->wheels->carry_n[cc] && k2 < 2; k2++) {
            if (!pd->carry_ok[k2]) continue;
            gfx_mat_mul(cd->part_mv, track_view_mv(), cd->wheels->carry[cc][k2]);
            g_cur_mv = cd->part_mv;
            part_out_r(part, pd->tex, pd->alpha, cd->dc, pd->bright, pass);
            g_cur_mv = cd->car_mv;
        }
    } else {
        part_out_r(part, pd->tex, pd->alpha, cd->dc, pd->bright, pass);
    }
}

/* Part i of the car in this pass (1 the opaque parts, 0 the blended ones). */
static void part_draw(CarDraw *cd, int pass, int i) {
    SpinPart *part = &g_parts[i];
    PartDraw pd;
    int pulled = 0;
    unsigned keep_vbo;
    uint64_t cp_ts;
    pd.part = part;
    pd.steering = 0;
    pd.carry_part = g_piece_only < 0 && cd->wheels && part->corner >= 1 && part->corner <= 4 &&
                    cd->wheels->carry_n[(part->corner - 1) & 3] > 0;
    pd.self_ok = 1;
    pd.carry_ok[0] = 0;
    pd.carry_ok[1] = 0;
    pd.tex = part->tex;
    pd.still_tex = 0;
    pd.still_entry = -1;
    pd.alpha = 1.0f;
    g_part_entry = -1;
    pd.bright = 0;
    if (!part_kept(cd, &pd, pass)) return;
    if (!part_in_view(cd, &pd)) return;
    if (pd.carry_part && !carry_in_view(cd, &pd)) return;
    cp_ts = prof_now();
    if (!part_image(&pd)) return;
    if (cd->ghost && g_ghost_on && g_ghost_set && part->generic >= 0 && !part->light && !part->dash &&
        livery_on_base(g_ghost_set, part->generic)) {
        int slot = part->generic;
        if (!g_ghost_set->got[slot]) {
            g_ghost_set->tex[slot] = livery_tex(g_ghost_set, slot);
            g_ghost_set->got[slot] = 1;
        }
        if (g_ghost_set->tex[slot]) pd.tex = g_ghost_set->tex[slot];
        if (g_watched) {
            unsigned hd = hd_livery_tex(slot);
            if (hd) pd.tex = hd;
        }
    }
    if (part->disc > 0) {
        pd.alpha = disc_glow(part->disc - 1);
        if (pd.alpha <= 0.004f) {
            return;
        }
        pd.bright = 1;
    }
    if (cd->lit_on && part->lit && !pd.bright) pd.bright = part->lit;
    g_parts_cost.state += prof_now() - cp_ts;
    if (!pass && !pd.tex) {
        return;
    }
    if (!pass) {
        cache_blend(cd->dc, part->src_blend, part->dst_blend);
    }
    if (cd->lit) {
        cache_lighting(cd->dc, pd.bright != SHADE_UNLIT);
    }
    /* Its instance's omni lights when its mesh asks for them (spec_eclairage 3.1). */
    g_part_lights = g_car_lit && part->omni ? &g_car_lights[part->instance >= 0 && part->instance < g_inst_count ? part->instance : g_inst_count] : 0;
    /* spec_circuits 11.4: a pulled suspension part is drawn from this car's block, made from its shape of now (its
       dents too); a part this car's dents moved (spec_deformation), from the car's own buffer. Its buffer is put
       back after the draw. */
    /* A half of a piece the air tore off (~Part Torn Off By The Air) shows its own panels, nothing else. */
    if (g_soft_which == SOFT_HALF && !(part->soft && soft_vbo(i))) return;
    keep_vbo = part->vbo;
    if (part->susp && g_susp_live) {
        uint64_t t = prof_now();
        unsigned own = susp_vbo(part);
        if (own) {
            part->vbo = own;
            pulled = 1;
        }
        g_parts_cost.susp += prof_now() - t;
    }
    if (!pulled && part->soft) {
        /* The port's soft piece (~Soft Pieces): from the car's own buffer of its lattice's shape. */
        unsigned own = soft_vbo(i);
        if (own) {
            part->vbo = own;
            pulled = 1;
        }
    }
    if (!pulled && part->dent) {
        unsigned own = dent_vbo(i);
        if (own) {
            part->vbo = own;
            pulled = 1;
        }
    }
    part_place(cd, &pd, pass);
    if (pulled) part->vbo = keep_vbo;
}

void spin_draw_car(const float pos[3], const float rot[9], const SpinWheels *wheels, int ghost) {
    static const SpinWheels parked;
    float m[16], car_mv[16];
    DrawCache dc;
    CarDraw cd;
    int saved_view;
    int i, pass;
    uint64_t cp_t0 = prof_now();
    if (!ghost) use_player();
    if (!wheels) {
        wheels = &parked;
    }
    if (g_car_count <= 0) {
        return;
    }
    if (ghost && (glview_compat_flags() & GLVIEW_TEST_NOCARS)) {
        g_cam_valid = 0;
        return;
    }
    cd = (CarDraw){.pos = pos, .rot = rot, .wheels = wheels, .ghost = ghost, .lod_bias = 1.0f, .car_mv = car_mv,
                   .dc = &dc};
    saved_view = g_view_mode;
    g_draw_ghost = ghost;
    g_ref_kind = (!ghost || g_focus_cockpit) && g_piece_only < 0 ? OCCL_OWN : OCCL_CAR;
    if (g_piece_only >= 0) {
        /* A piece knocked off, seen as any object on the track. */
        g_view_mode = SPIN_VIEW_OUTSIDE;
    } else if (ghost && !g_focus_cockpit) {
        g_view_mode = SPIN_VIEW_OUTSIDE;
    } else if (ghost) {
        g_view_mode = SPIN_VIEW_COCKPIT;
    } else {
        g_tick_car = ++g_tick;
        if (g_variant != VARIANT_RACE && g_tick - g_tick_show > SPIN_SWAP_TICKS) {
            switch_variant(VARIANT_RACE);
        }
    }
    car_steering(&cd);
    car_spin_bands(pos, wheels);
    /* g7: the watched car's display mode and view (spec_retros_cockpit 3). */
    if (g_dv_mode >= 0) dv_compute(g_dv_mode, g_dv_rear);
    cd.lit = gfx_basic_lit();
    car_visibility(&cd);
    /* spec_circuits 11.4: whether its suspension is pulled in this draw. */
    susp_begin(pos, wheels);
    /* An opponent outside the camera frustum still walked every part. The mirror uses its own frustum. Its wheels in its
       pit crew's hands (SpinWheels.carry) are tested at their own places below. */
    if ((ghost || g_piece_only >= 0) && !cd.car_visible && !(g_piece_only < 0 && wheels && wheels_carried(wheels))) {
        g_view_mode = saved_view;
        g_draw_ghost = 0;
        g_cam_valid = 0;
        g_dv_mode = -1;
        return;
    }
    m[0] = rot[0]; m[1] = rot[1]; m[2] = rot[2]; m[3] = 0;
    m[4] = rot[3]; m[5] = rot[4]; m[6] = rot[5]; m[7] = 0;
    m[8] = rot[6]; m[9] = rot[7]; m[10] = rot[8]; m[11] = 0;
    m[12] = pos[0]; m[13] = pos[1]; m[14] = pos[2]; m[15] = 1;
    /* The car's model-view: the scene's view (track.c) times its placement. */
    gfx_mat_mul(car_mv, track_view_mv(), m);
    g_cur_mv = car_mv;
    {
        /* The scene's plane (spec_scene_reflets 5.2): a car's GEN puts it in the track's scene. */
        const float *pl = race_reflect_plane();
        g_reflect_on = pl != 0;
        if (pl) reflect_setup(track_view_mv(), pl);
    }
    g_ffp_loaded = 0;
    g_car_drop = 0;
    g_car_tests = ~0u;
    if (ghost && occl_view_on() && car_box()) car_occlusion(car_mv);
    gfx_basic_arrays_on(GFX_ARR_POS | GFX_ARR_NRM | GFX_ARR_UV);
    cache_reset(&dc);
    car_omni_lists(&cd);
    g_parts_cost.calls++;
    g_parts_cost.prep += prof_now() - cp_t0;
    /* ~Lit Instruments (lit_class): this car's instruments lit from behind while its headlights are on (the game's
       switch, or the steward's), as dark as the view's light is (shader_backlight). */
    cd.lit_on = shader_backlight() > 0.0f && (g_draw_ghost ? g_ghost_head : g_state.headlights) && g_piece_only < 0;
    if (!ghost && g_piece_only < 0) lit_instruments_log(cd.lit_on);
    /* Its materials are a car's (~Rain Car Shelter: the rain on what its body covers, shader_car_draw); its own rain
       (~Rain Car Wetness). */
    shader_car_draw(1);
    rain_car_bind(pos, rot);
    for (pass = 1; pass >= 0; pass--) {
        /* Opaque parts with the game's "<" depth test: of two surfaces laid on the same vertices (the grey TEMP patch
           on the NSC hood over its body), the one drawn first stays (spec_shaders 6.3). The blended parts too
           (spec_materiaux_textures 7); they write the depth in bucket 4 only (part_out, spin_draw_blended). */
        if (pass) {
            gfx_blend(0);
            gfx_depth_write(1);
            gfx_depth_func(GFX_LESS);
        } else {
            gfx_blend(1);
            gfx_depth_write(0);
            gfx_depth_func(GFX_LESS);
        }
        for (i = 0; i < g_part_count; i++) part_draw(&cd, pass, i);
        /* ~Rain Wipers: the port's wipers with the opaque parts */
        if (pass && g_rain_bound && g_m->rg && dv_screen_seen()) rain_wipers_draw(car_mv, pos, &dc);
        /* the wiper tool's marks over the player's car (spin_wipers_marks) */
        if (pass && g_wt_marks_on) wt_marks_draw(car_mv, &dc);
    }
    g_part_lights = 0;
    g_part_entry = -1;
    if (g_rain_bound) rain_slot_bind(-1);
    shader_car_draw(0);
    /* With colour material on, a faded disc glow's colour would otherwise tint and fade the track's blended pass. */
    cache_end(&dc);
    g_part_wr = -1.0f;
    if (cd.lit) {
        gfx_basic_lighting(1);
    }
    gfx_depth_write(1);
    gfx_blend(0);
    gfx_blend_func(GFX_SRC_ALPHA, GFX_INV_SRC_ALPHA);
    gfx_basic_color(1, 1, 1, 1);
    g_view_mode = saved_view;
    g_dv_mode = -1;
    g_draw_ghost = 0;
    g_ref_kind = -1;
    g_car_drop = 0;
    g_car_tests = ~0u;
    g_cam_valid = 0;
    ffp_restore(track_view_mv());
    g_cur_mv = 0;
    g_reflect_on = 0;
    gfx_mark(0, -1);
}

/* A car's casters drawn into the shadow map opened by shadows.c (spec_ombres 1.4, 3.3), with the basic program, black:
   the shadow's own meshes, and the casting parts of the instance that holds the shadow and of its children that the
   main view draws now (same view mode, same LOD from the camera set as for spin_draw_car), each with its own
   placement (a wheel's). Both faces, no depth: the map's states are the caller's. */
void spin_shadow_draw_car(const float pos[3], const float rot[9], const SpinWheels *wheels, int ghost) {
    static const SpinWheels parked;
    const SpinModelShadow *sh;
    float m[16], car_mv[16], part_mv[16];
    float eye_l[3] = {0, 0, 0}, lod_bias = 1.0f;
    int lod_on = 0, saved_view, i;
    if (!ghost) use_player();
    if (!wheels) wheels = &parked;
    sh = &g_m->shadow;
    if (g_car_count <= 0 || !sh->valid) {
        g_cam_valid = 0;
        g_lod_scale = 1.0f;
        return;
    }
    saved_view = g_view_mode;
    g_draw_ghost = ghost;
    if (ghost && !g_focus_cockpit) g_view_mode = SPIN_VIEW_OUTSIDE;
    else if (ghost) g_view_mode = SPIN_VIEW_COCKPIT;
    if (g_cam_valid && (ghost || g_view_mode != SPIN_VIEW_COCKPIT)) {
        float dx = g_cam_eye[0] - pos[0], dy = g_cam_eye[1] - pos[1], dz = g_cam_eye[2] - pos[2];
        eye_l[0] = rot[0] * dx + rot[1] * dy + rot[2] * dz;
        eye_l[1] = rot[3] * dx + rot[4] * dy + rot[5] * dz;
        eye_l[2] = rot[6] * dx + rot[7] * dy + rot[8] * dz;
        lod_bias = track_lod_bias() / (g_lod_scale * g_lod_scale);
        lod_on = 1;
    }
    g_lod_scale = 1.0f;
    m[0] = rot[0]; m[1] = rot[1]; m[2] = rot[2]; m[3] = 0;
    m[4] = rot[3]; m[5] = rot[4]; m[6] = rot[5]; m[7] = 0;
    m[8] = rot[6]; m[9] = rot[7]; m[10] = rot[8]; m[11] = 0;
    m[12] = pos[0]; m[13] = pos[1]; m[14] = pos[2]; m[15] = 1;
    gfx_mat_mul(car_mv, shadows_light_view(), m);
    gfx_basic_arrays_off(GFX_ARR_NRM | GFX_ARR_UV | GFX_ARR_COL);
    gfx_basic_arrays_on(GFX_ARR_POS);
    gfx_basic_texture(0);
    gfx_basic_modelview(car_mv);
    for (i = 0; i < g_m->shobj_count; i++) {
        const SpinShadowMesh *s = &g_m->shobj[i];
        const SpinInstance *in = s->instance >= 0 ? &g_inst[s->instance] : 0;
        if (s->instance != sh->inst && !(in && in->parent == sh->inst)) continue;
        /* A child's shadow mesh goes with its instance (knocked off, not in this view); the top one's with the car. */
        if (in && s->instance != sh->inst && inst_off(s->instance)) continue;
        if (lod_on) {
            float bx = eye_l[0] - s->lod_c[0], by = eye_l[1] - s->lod_c[1], bz = eye_l[2] - s->lod_c[2];
            float d2 = (bx * bx + by * by + bz * bz) * lod_bias;
            if (d2 <= s->lod_in * s->lod_in || d2 > s->lod_out * s->lod_out) continue;
        } else if (!part_near(s)) {
            continue;
        }
        gfx_bind_vertices(s->vbo);
        gfx_basic_pointers(12, 0, 3, -1, -1);
        gfx_bind_indices(s->ibo);
        gfx_draw_indexed(0, s->icount);
    }
    for (i = 0; i < g_part_count; i++) {
        SpinPart *part = &g_parts[i];
        const SpinInstance *in;
        if (!part->cast || part->scene || !part->vbo || part->instance < 0) continue;
        in = &g_inst[part->instance];
        if (part->instance != sh->inst && in->parent != sh->inst) continue;
        if (part_hidden(part) || (in->arms && !g_watched)) continue;
        if (!part_lod_ok(part, wheels, lod_on, eye_l, part->lod_c, lod_bias)) continue;
        /* a wheel in the pit crew's hands (SpinWheels.carry) casts no shadow from its hub */
        if (wheels && part->corner >= 1 && part->corner <= 4 && wheels->carry_hide[part->corner - 1]) continue;
        if (part->corner) {
            memcpy(part_mv, car_mv, sizeof(part_mv));
            wheel_transform(part_mv, wheels, part->corner);
            lay_mv(part_mv, part_mv, part);
            gfx_basic_modelview(part_mv);
        } else if (part->lay) {
            lay_mv(part_mv, car_mv, part);
            gfx_basic_modelview(part_mv);
        }
        /* A part this car's dents moved casts as it is (spec_deformation). */
        gfx_bind_vertices(part->soft && soft_vbo(i) ? soft_vbo(i) : part->dent && dent_vbo(i) ? dent_vbo(i) : part->vbo);
        gfx_basic_pointers(rvert_stride(part_rmat(part)), 0, 3, -1, -1);
        gfx_bind_indices(part->ibo);
        gfx_draw_indexed(0, part->icount);
        if (part->corner || part->lay) gfx_basic_modelview(car_mv);
    }
    g_view_mode = saved_view;
    g_draw_ghost = 0;
    g_cam_valid = 0;
}

/* The frame a piece's object puts its instance's car-space vertices in: x -> pos + rot B (x - pivot) (its GMTs' own
   vertices turned by the object's axes, spec_circuits 4.9), as a car's pose (P, R). */
static int piece_frame(const SpinModel *m, int bit, const float pos[3], const float rot[9], float P[3], float R[9]) {
    const SpinInstance *in;
    int r, k, j;
    if (bit < 0 || bit >= PHYS_GONE_N || m->piece[bit].inst < 0) return 0;
    in = &m->inst[m->piece[bit].inst];
    for (k = 0; k < 3; k++) {
        for (r = 0; r < 3; r++) {
            float a = 0.0f;
            for (j = 0; j < 3; j++) a += rot[3 * j + r] * in->basis[3 * j + k];
            R[3 * k + r] = a;
        }
    }
    for (r = 0; r < 3; r++) P[r] = pos[r] - (R[r] * in->pivot[0] + R[3 + r] * in->pivot[1] + R[6 + r] * in->pivot[2]);
    return 1;
}

void spin_set_parts_gone(unsigned gone) {
    g_gone_mask = gone;
}

void spin_draw_piece(int bit, const float pos[3], const float rot[9], int ghost) {
    float P[3], R[9];
    if (!ghost) use_player();
    if (g_variant != VARIANT_RACE || g_car_count <= 0 || !piece_frame(g_m, bit, pos, rot, P, R)) {
        g_cam_valid = 0;
        return;
    }
    g_piece_only = bit;
    /* The port's soft piece (~Soft Pieces): its panels in its object's frame, once a frame. */
    soft_object_frame(bit, P, R, SOFT_OBJECT, 0);
    g_soft_which = SOFT_OBJECT;
    spin_draw_car(P, R, 0, ghost);
    g_soft_which = SOFT_CAR;
    g_piece_only = -1;
    if (g_m->sup_ok && !(g_m->sup_said >> bit & 1u)) {
        /* Port tool (log, once a model and piece): what rested only on the piece goes with its object. */
        char line[300];
        size_t n;
        int i, any = 0;
        n = (size_t)snprintf(line, sizeof(line), "supports: %s's object carries", g_inst[g_m->piece[bit].inst].name);
        for (i = 0; i < g_inst_count && n < sizeof(line); i++) {
            int half;
            if (inst_carrier_half(i, &half) != bit || half) continue;
            n += (size_t)snprintf(line + n, sizeof(line) - n, " %s", g_inst[i].name);
            any = 1;
        }
        if (any) {
            glview_log(line);
            g_m->sup_said |= 1u << bit;
        }
    }
}

/* ~Part Torn Off By The Air (port.h): a piece's half the air tore off (half 1 its low half along its length, 2 its high
   half, as physics_damage.c cuts it) drawn where its own object is: the piece's frame about the half's middle (its
   object's origin, physics_damage.c chunk_go), its own panels only. */
void spin_draw_chunk(int bit, int half, const float pos[3], const float rot[9], int ghost) {
    const SpinPiece *pc;
    SpinInstance *in;
    float P[3], R[9], keep[3];
    int k, ax;
    if (!ghost) use_player();
    if (g_variant != VARIANT_RACE || g_car_count <= 0 || bit < 4 || bit >= PHYS_GONE_N || (half != 1 && half != 2) || g_m->piece[bit].inst < 0) {
        g_cam_valid = 0;
        return;
    }
    pc = &g_m->piece[bit];
    in = &g_inst[pc->inst];
    /* The half's middle in the car's space at rest (the box of physics_damage.c's halves: its pivot plus its box). */
    memcpy(keep, in->pivot, sizeof(keep));
    ax = pc->hi[0] - pc->lo[0] >= pc->hi[2] - pc->lo[2] ? 0 : 2;
    for (k = 0; k < 3; k++) {
        float lo = pc->lo[k], hi = pc->hi[k], mid = 0.5f * (lo + hi);
        if (k == ax) {
            if (half == 1) hi = mid;
            else lo = mid;
        }
        in->pivot[k] = keep[k] + 0.5f * (lo + hi);
    }
    k = piece_frame(g_m, bit, pos, rot, P, R);
    memcpy(in->pivot, keep, sizeof(keep));
    if (!k) {
        g_cam_valid = 0;
        return;
    }
    g_piece_only = bit;
    g_soft_which = SOFT_HALF;
    g_chunk_half = half;
    soft_object_frame(bit, P, R, SOFT_HALF, half);
    spin_draw_car(P, R, 0, ghost);
    g_chunk_half = 0;
    g_soft_which = SOFT_CAR;
    g_piece_only = -1;
}

int spin_piece_shadow(int body, int bit, ShadowSpec *spec, float centre[3], float *radius) {
    const SpinModel *m = body_model(body);
    const SpinPiece *pc;
    const SpinInstance *in;
    int k;
    if (bit < 0 || bit >= PHYS_GONE_N || m->variant != VARIANT_RACE || m->piece[bit].inst < 0) return 0;
    pc = &m->piece[bit];
    in = &m->inst[pc->inst];
    if (!in->has_cast) return 0;
    *spec = in->cast_spec;
    for (k = 0; k < 3; k++) centre[k] = 0.5f * (pc->lo[k] + pc->hi[k]);
    *radius = 0.5f * sqrtf((pc->hi[0] - pc->lo[0]) * (pc->hi[0] - pc->lo[0]) + (pc->hi[1] - pc->lo[1]) * (pc->hi[1] - pc->lo[1]) +
                           (pc->hi[2] - pc->lo[2]) * (pc->hi[2] - pc->lo[2]));
    return 1;
}

/* Its casters (the instance's casting parts and shadow meshes of LODIn 0) drawn into the map shadows.c has opened, at
   the piece's place. */
void spin_shadow_draw_piece(int body, int bit, const float pos[3], const float rot[9]) {
    SpinModel *was = g_m;
    float m[16], mv[16], P[3], R[9];
    int i, inst;
    g_m = (SpinModel *)body_model(body);
    if (g_m->variant != VARIANT_RACE || !piece_frame(g_m, bit, pos, rot, P, R)) {
        g_m = was;
        return;
    }
    inst = g_m->piece[bit].inst;
    m[0] = R[0]; m[1] = R[1]; m[2] = R[2]; m[3] = 0;
    m[4] = R[3]; m[5] = R[4]; m[6] = R[5]; m[7] = 0;
    m[8] = R[6]; m[9] = R[7]; m[10] = R[8]; m[11] = 0;
    m[12] = P[0]; m[13] = P[1]; m[14] = P[2]; m[15] = 1;
    gfx_mat_mul(mv, shadows_light_view(), m);
    gfx_basic_arrays_off(GFX_ARR_NRM | GFX_ARR_UV | GFX_ARR_COL);
    gfx_basic_arrays_on(GFX_ARR_POS);
    gfx_basic_texture(0);
    gfx_basic_modelview(mv);
    for (i = 0; i < g_m->shobj_count; i++) {
        const SpinShadowMesh *s = &g_m->shobj[i];
        if (s->instance != inst || !part_near(s)) continue;
        gfx_bind_vertices(s->vbo);
        gfx_basic_pointers(12, 0, 3, -1, -1);
        gfx_bind_indices(s->ibo);
        gfx_draw_indexed(0, s->icount);
    }
    for (i = 0; i < g_part_count; i++) {
        const SpinPart *part = &g_parts[i];
        if (!part->cast || part->scene || !part->vbo || part->instance != inst || !part_near(part)) continue;
        gfx_bind_vertices(part->vbo);
        gfx_basic_pointers(rvert_stride(part_rmat(part)), 0, 3, -1, -1);
        gfx_bind_indices(part->ibo);
        gfx_draw_indexed(0, part->icount);
    }
    g_m = was;
}

/* The pieces of a race model (physics_load.c, at a vehicle's load): those whose instance it has, each one's pivot, the
   DEBRIS each wheel's SuspIns names. The car's own model (an opponent twin of the player's included). */
int spin_part_model(int body, PhysPartModel *out) {
    const SpinModel *m = body_model(body);
    int i, b, n;
    memset(out, 0, sizeof(*out));
    for (b = 0; b < PHYS_GONE_N; b++) out->box[b][0][0] = 1.0f;
    if (m->variant != VARIANT_RACE || m->part_count <= 0) return 0;
    for (i = 0; i < m->inst_count; i++) {
        const SpinInstance *in = &m->inst[i];
        b = in->piece;
        if (b < 0 || b >= PHYS_GONE_N) continue;
        out->present |= 1u << b;
        /* The point the damage measures it from: its instance's origin, centred (spec_contact 18). */
        if (in->posed) memcpy(out->pivot[b], in->pivot, sizeof(out->pivot[b]));
        /* Its meshes' box, car space (the port's half torn off pieces). */
        if (b >= 4 && m->piece[b].inst == i && m->piece[b].hi[0] >= m->piece[b].lo[0]) {
            for (n = 0; n < 3; n++) {
                out->box[b][0][n] = in->pivot[n] + m->piece[b].lo[n];
                out->box[b][1][n] = in->pivot[n] + m->piece[b].hi[n];
            }
        }
    }
    for (i = 0; i < 4; i++) {
        for (n = 0; n < 12; n++) {
            char d[16];
            snprintf(d, sizeof(d), "DEBRIS%d", n);
            if ((out->present & (1u << (6 + n))) && strcasecmp(m->susp_ins[i], d) == 0) out->wheel_debris[i] |= 1u << n;
        }
    }
    if (m->sup_ok) memcpy(out->support, m->sup, sizeof(out->support));
    return 1;
}

int spin_piece_shape(int body, int bit, SpinPieceShape *out) {
    const SpinModel *m = body_model(body);
    const SpinPiece *pc;
    const SpinInstance *in;
    memset(out, 0, sizeof(*out));
    if (bit < 0 || bit >= PHYS_GONE_N || m->variant != VARIANT_RACE || m->piece[bit].inst < 0) return 0;
    pc = &m->piece[bit];
    in = &m->inst[pc->inst];
    out->name = in->name;
    out->first = pc->first;
    out->nfirst = pc->nfirst;
    out->pts = &pc->pts[0][0];
    out->npts = pc->npts;
    memcpy(out->lo, pc->lo, sizeof(out->lo));
    memcpy(out->hi, pc->hi, sizeof(out->hi));
    out->grid_r = pc->grid_r;
    memcpy(out->pivot, in->pivot, sizeof(out->pivot));
    out->has_cast = in->has_cast;
    return 1;
}

/* ~Part Torn Off By The Air: a half's object (half 1 low, 2 high), as spin_piece_shape gives the piece's. */
int spin_chunk_shape(int body, int bit, int half, SpinPieceShape *out) {
    const SpinModel *m = body_model(body);
    const SpinPiece *pc;
    const SpinInstance *in;
    int h = half - 1, k;
    memset(out, 0, sizeof(*out));
    if (bit < 4 || bit >= PHYS_GONE_N || (half != 1 && half != 2) || m->variant != VARIANT_RACE || m->piece[bit].inst < 0) return 0;
    pc = &m->piece[bit];
    if (!pc->hfirst[h] || pc->hn[h] <= 0) return 0;
    in = &m->inst[pc->inst];
    out->name = in->name;
    out->first = pc->hfirst[h];
    out->nfirst = pc->hn[h];
    out->pts = pc->hfirst[h];
    out->npts = pc->hn[h];
    memcpy(out->lo, pc->hlo[h], sizeof(out->lo));
    memcpy(out->hi, pc->hhi[h], sizeof(out->hi));
    out->grid_r = pc->hr[h];
    /* Its pivot on the car: the half's middle (the piece's pivot and box, as physics_damage.c's halves). */
    for (k = 0; k < 3; k++) out->pivot[k] = in->pivot[k] + 0.5f * (pc->lo[k] + pc->hi[k]);
    k = pc->hi[0] - pc->lo[0] >= pc->hi[2] - pc->lo[2] ? 0 : 2;
    out->pivot[k] += (half == 1 ? -0.25f : 0.25f) * (pc->hi[k] - pc->lo[k]);
    out->has_cast = 0;
    return 1;
}

/* The distance of a point to the sides of a box (its four upright faces, x and z: where a wall or a car hits): to the
   nearest one inside, to the box outside. */
static float box_edge(const float p[3], const float lo[3], const float hi[3]) {
    float in = FLT_MAX, out = 0.0f, e;
    int k, inside = 1;
    for (k = 0; k < 3; k += 2) {
        if (p[k] < lo[k] || p[k] > hi[k]) inside = 0;
        e = p[k] < lo[k] ? lo[k] - p[k] : p[k] > hi[k] ? p[k] - hi[k] : 0.0f;
        out += e * e;
        if (p[k] - lo[k] < in) in = p[k] - lo[k];
        if (hi[k] - p[k] < in) in = hi[k] - p[k];
    }
    return inside ? in : sqrtf(out);
}

int spin_piece_info(int body, int bit, SpinPieceInfo *out) {
    const SpinModel *m = body_model(body);
    const SpinPiece *pc;
    const SpinInstance *in;
    memset(out, 0, sizeof(*out));
    if (bit < 0 || bit >= PHYS_GONE_N || m->variant != VARIANT_RACE || m->piece[bit].inst < 0) return 0;
    pc = &m->piece[bit];
    in = &m->inst[pc->inst];
    out->name = in->name;
    memcpy(out->pivot0, pc->pivot0, sizeof(out->pivot0));
    memcpy(out->origin, in->pivot, sizeof(out->origin));
    out->turned = pc->turned;
    out->reach0 = pc->grid_r0;
    out->reach = pc->grid_r;
    if (m->feel.ok) {
        memcpy(out->body_lo, m->feel.lo, sizeof(out->body_lo));
        memcpy(out->body_hi, m->feel.hi, sizeof(out->body_hi));
        out->edge0 = box_edge(pc->pivot0, m->feel.lo, m->feel.hi);
        out->edge = box_edge(out->origin, m->feel.lo, m->feel.hi);
    }
    return 1;
}
