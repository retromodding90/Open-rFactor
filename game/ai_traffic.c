/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The AI's traffic (spec_trafic): the rivals and the grid, the contacts, the track's context, the free points,
   the crash recovery and removal, the gaps, the order, the cars near, the pit file, the lane's care, the draft and the
   traffic's step. */
#include "ai.h"

#include "apps.h"
#include "common.h"
#include "fsutil.h"
#include "gamerand.h"
#include "garage.h"
#include "loadbar.h"
#include "objects.h"
#include "particles.h"
#include "physics.h"
#include "plat.h"
#include "port.h"
#include "prof.h"
#include "results.h"
#include "rfm.h"
#include "scalar.h"
#include "settings.h"
#include "simthread.h"
#include "spin.h"
#include "track.h"
#include "vehrefs.h"
#include "vfx.h"
#include "water.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "simmath.h" /* last: the C library's transcendental functions are poisoned after it */

/* The simulation's evaluation at 53 bits on the PC, its exact and transcendental functions on the value as evaluated
   (simeval.h, PORT_AI_FLOAT_EVAL). */
#include "simeval.h"
#include "simvec.h"

#include "ai_internal.h"

/* One rival of a pass from a car's state as the general pass has it (spec_contact 16): its pose, velocities, mass,
   hull and wheels; the state it gets its share in at once. */
static int grid_key_of(int id) {
    return id == -1 || id == PL_ID ? AI_GRID_PLAYER : id == -2 || id == SC_I ? AI_GRID_SC : AI_GRID_FIELD + id;
}

static void rival_of(PhysRival *r, void *state, int id, int fixed) {
    memset(r, 0, sizeof(*r));
    phys_state_rival(state, r);
    r->id = id;
    r->grid = grid_key_of(id);
    r->fixed = fixed;
    r->field = !fixed;
    r->state = state;
}

/* A car where it stands for the objects' advance (objects_car_place): its CG and its grid radius, R_max + 0.1 m. */
void grid_place(int key, const void *state) {
    PhysRival r;
    float cg[3];
    int k;
    memset(&r, 0, sizeof(r));
    phys_state_rival(state, &r);
    for (k = 0; k < 3; k++) cg[k] = r.pos[k] + r.rot[k] * r.cg[0] + r.rot[3 + k] * r.cg[1] + r.rot[6 + k] * r.cg[2];
    objects_car_place(key, cg, r.rmax + 0.1f);
}

/* The cars the pass of car self meets (spec_contact 1.2, 1.3, 16.3): every car in the session but itself; between two
   AI cars (the safety car and the player's car under the AI are AI cars) only on the ticks of AI to AI Collision Rate;
   the safety car only with Safety Car Collidable. */
void set_traffic(int self) {
    PhysRival r[g_count + 3];
    int n = 0, j, self_ai = self != PL_HUMAN, aiai = !self_ai || g_aiai_due;
    if (g_coll_player && self != PL_HUMAN && g_hold) rival_of(&r[n++], g_hold, -1, 0);
    if (g_pl_ai && self != PL_ID && aiai && g_bot[PL_ID].state != ST_GARAGE && g_bot[PL_ID].car) {
        /* The player's car driven by the AI: met as an AI car, at the AI to AI collision rate (spec_controle_ia 4.1). */
        Bot *o = &g_bot[PL_ID];
        rival_of(&r[n++], o->cur ? o->cur : o->car, PL_ID, 0);
    }
    if (!aiai) {
        /* A pair is filtered by the rate only when both cars are the AI's (controller type 1, spec_contact 1.2, 16.3): a
           remote car (type 2, the multiplayer's) is met at every pass, as the player's car. None off line. */
        for (j = 0; j < g_count && n < g_count + 3; j++) {
            Bot *o = &g_bot[j];
            if (j == self || !o->remote || !o->car || o->state == ST_GARAGE || o->rm_hidden || !o->rm_collide) continue;
            rival_of(&r[n++], o->car, j, 0);
            r[n - 1].state = 0;
            r[n - 1].fade_cut = ai_rival_fade_cut(j);
        }
        phys_set_rivals(r, n);
        return;
    }
    if (self != SC_I && g_lead.shown && sc_bot()->car && settings_value("Safety Car Collidable", 1.0f) >= 1.0f) {
        Bot *o = sc_bot();
        rival_of(&r[n++], o->cur ? o->cur : o->car, -2, 1);
    }
    for (j = 0; j < g_count; j++) {
        Bot *o;
        if (j == self || n >= g_count + 3) continue;
        o = &g_bot[j];
        if (o->state == ST_GARAGE || !o->car) continue;
        if (o->remote && (o->rm_hidden || !o->rm_collide)) continue;
        rival_of(&r[n++], o->cur ? o->cur : o->car, j, 0);
        if (o->remote) {
            /* A remote car (multiplayer, spec_contact 6.2, 8): the impulse fades with its state's age, its share goes to
               the network's prediction of it (owed, then ai_push_impulse), never to its state here. */
            r[n - 1].state = 0;
            r[n - 1].fade_cut = ai_rival_fade_cut(j);
        }
    }
    phys_set_rivals(r, n);
}

/* An AI car touched by a car (spec_contact 16.9): damaged (mechanical state not 0), its pit decision comes 5 s from
   now, without waiting for the line; then the game's two draws of its chat message (the message itself goes to the chat
   only, a multiplayer thing): rand() % (c + 5), and when 0 rand() % N; c, the dialog's count, stays 0 off line. */
void ai_contact(int id, float z_local, int mech) {
    Bot *b = id == SC_I || id == -2 ? sc_bot() : id >= 0 && (id < g_count || id == PL_ID) ? &g_bot[id] : 0;
    (void)z_local;
    if (!b) return;
    if (mech != 0) b->line_check = g_ai_clock + 5.0f;
    if (game_rand() % 5 == 0) (void)(game_rand() % (g_count + 1));
}

/* The car's waypoint for its collision pass's track filter (spec_annexes_physique 9.2): wp_pos (the line point less the
   perpendicular times the dry line), the unit perpendicular, and the smallest wp_dwidth collision widths of it and its
   two neighbours. No AIW widths: the track is always tested. */
void ai_track_ctx(const Bot *b, PhysAiTrack *t) {
    TrackPoint p, q;
    float len;
    int s;
    memset(t, 0, sizeof(*t));
    if (!g_aw_ok || b->wp < 0 || b->wp >= g_aw_n || !wp_line(b->wp, &p)) return;
    len = sqrtf(p.px * p.px + p.py * p.py + p.pz * p.pz);
    if (!(len > 1.0e-6f)) return;
    t->wp[0] = p.x - p.px * p.dry;
    t->wp[1] = p.y - p.py * p.dry;
    t->wp[2] = p.z - p.pz * p.dry;
    t->perp[0] = p.px / len;
    t->perp[1] = p.py / len;
    t->perp[2] = p.pz / len;
    t->coll_l = g_aw_dl[b->wp];
    t->coll_r = g_aw_dr[b->wp];
    for (s = 0; s < 2; s++) {
        int w = s ? p.next : p.prev;
        float *at = s ? t->next : t->prev;
        if (w < 0 || w >= g_aw_n || !wp_line(w, &q)) continue;
        at[0] = q.x - q.px * q.dry;
        at[1] = q.y - q.py * q.dry;
        at[2] = q.z - q.pz * q.dry;
        if (s) t->has_next = 1;
        else t->has_prev = 1;
        t->coll_l = sim_fminf(t->coll_l, g_aw_dl[w]);
        t->coll_r = sim_fminf(t->coll_r, g_aw_dr[w]);
    }
    t->on = 1;
}

void build_free(void) {
    int n = track_line_count(), i;
    lines_change();
    free(g_ai_free);
    g_ai_free = 0;
    g_free_n = 0;
    if (n > 0) {
        g_ai_free = xmalloc(sizeof(float) * (size_t)n * 16);
        g_free_n = n;
        for (i = 0; i < n; i++) free_point(i);
    }
    lines_change();
}

/* Entry k (1..7 m) of waypoint i: the distance, from this waypoint's segment on, to the first following waypoint whose
   half-width on that side (from the line, less 1.5 m) is at most k. At most 500. */
void free_point(int i) {
    int side, k;
    if (!g_ai_free || i < 0 || i >= g_free_n) return;
    {
        for (side = 0; side < 2; side++) {
            for (k = 0; k < 8; k++) {
                float run = 0;
                int cur, steps = 0;
                TrackPoint p, q;
                if (k == 0 || !wp_line(i, &p) || p.next < 0) {
                    g_ai_free[(i * 2 + side) * 8 + k] = 500.0f;
                    continue;
                }
                if (wp_line(p.next, &q)) run = sqrtf((q.x - p.x) * (q.x - p.x) + (q.z - p.z) * (q.z - p.z));
                cur = p.next;
                while (run < 500.0f && steps < 400 && wp_line(cur, &p)) {
                    float wl = p.width_l > 0.5f ? p.width_l : 50.0f, wr = p.width_r > 0.5f ? p.width_r : 50.0f;
                    float half = side ? wr - 1.5f - p.dry : wl - 1.5f + p.dry;
                    if (half <= (float)k) break;
                    if (p.next < 0 || p.next == cur || !wp_line(p.next, &q)) break;
                    run += sqrtf((q.x - p.x) * (q.x - p.x) + (q.z - p.z) * (q.z - p.z));
                    cur = p.next;
                    steps++;
                }
                g_ai_free[(i * 2 + side) * 8 + k] = run < 500.0f ? run : 500.0f;
            }
        }
    }
}

/* Free road for a target line latitude, read on my waypoint: k = the latitude truncated toward 0; 500 at 0,
   else the high table for k > 0 and the low one for k < 0. */
static float free_ahead(int wp, float lat_line) {
    int k = (int)lat_line, side = k > 0;
    if (k == 0) return 500.0f;
    if (k < 0) k = -k;
    if (k > 7) k = 7;
    if (wp < 0 || wp >= g_free_n || !g_ai_free) return 500.0f;
    return g_ai_free[(wp * 2 + side) * 8 + k];
}

static float g_cap_floor = 5.0f;

/* CrashRecovery (PLR QUICK / MULTI CrashRecovery, default 3; spec_replacements 2), every 0.125 s for each car on the
   move, the loaded one. Bit 2: a car upside down (up axis under 0.5) and under 5 m/s for more than 4 s is stopped and
   set back on its wheels where it is (heading kept, turned about its placement point). Bit 1: the pose (origin and the
   game's angles) is recorded each metre while every wheel has a ground triangle under it (at least three on the car,
   under 45 degrees of lean, over 1 m/s, no failed check); two or more wheels without a triangle for more than 24 checks
   (3 s), or all of them two checks running (a car beyond the map's edge or under it), send the car back to that pose,
   stopped, exactly there. A wheel off the ground keeps its triangle. A wheel more than 0.25 m clear of its surface must
   not count: a car lifted in a crash or lying on another would go back to its pose, often again at every check
   (Jacksonville500, 40 cars: 19 681 moves in 11 minutes). The placement no longer prepares the car again (tyres,
   brakes, failure timers): phys_recover. */
void crash_recovery(Bot *b) {
    float uy = b->rot[4], v = b->speed;
    int r, s;
    if (g_ai_crash & 2) {
        if (uy >= 0.5f || v >= 5.0f) {
            b->flip_t = 0;
        } else {
            b->flip_t += 0.125f;
            if (b->flip_t > 4.0f) {
                float from[3];
                char why[64];
                memcpy(from, b->pos, sizeof(from));
                snprintf(why, sizeof(why), "up %.2f v %.1f", uy, v);
                b->flip_t = 0;
                phys_recover_upright(b->front_z);
                pull_car(b);
                ai_reloc_note(bot_who(b), "crash-flip", from, b->pos, why);
            }
        }
    }
    if (g_ai_crash & 1) {
        phys_wheel_surface(&r, &s);
        if (!b->safe_ok || (s == 0 && r >= 3 && uy > 0.7071f && v > 1.0f && b->fail_n == 0)) {
            float dx = b->pos[0] - b->safe_pos[0], dy = b->pos[1] - b->safe_pos[1], dz = b->pos[2] - b->safe_pos[2];
            if (!b->safe_ok || dx * dx + dy * dy + dz * dz > 1.0f) {
                memcpy(b->safe_pos, b->pos, sizeof(b->safe_pos));
                phys_pose_angles(b->safe_ang);
                b->safe_ok = 1;
            }
        } else if ((s == r && b->fail_n > 0) || b->fail_n > 24) {
            float from[3];
            char why[96];
            memcpy(from, b->pos, sizeof(from));
            snprintf(why, sizeof(why), "wheels %d without ground %d checks %d up %.2f v %.1f", r, s, b->fail_n, uy, v);
            phys_recover(b->safe_pos, b->safe_ang);
            pull_car(b);
            ai_reloc_note(bot_who(b), "crash-track", from, b->pos, why);
        }
        b->fail_n = s <= 1 ? 0 : (b->fail_n < 255 ? b->fail_n + 1 : 255);
    }
}

/* Vehicle Removal's place (spec_replacements 3): a car stationary near the track, measured at the waypoint nearest its
   CG (all branches, by wp_pos): within 7 m beyond the road's edge on its side, or on a side whose collision width
   (wp_dwidth) is not wider than the road (a wall at the edge). */
int ai_removal_near_track(const float cg[3]) {
    int i, n = track_line_count(), best = -1;
    float bd = 1.0e30f, lat, wx, wy, wz, out;
    TrackPoint p;
    for (i = 0; i < n; i++) {
        float dx, dy, dz, d;
        if (!wp_line(i, &p)) continue;
        dx = cg[0] - (p.x - p.px * p.dry);
        dy = cg[1] - (p.y - p.py * p.dry);
        dz = cg[2] - (p.z - p.pz * p.dry);
        d = dx * dx + dy * dy + dz * dz;
        if (d < bd) {
            bd = d;
            best = i;
        }
    }
    if (best < 0 || !wp_line(best, &p)) return 1;
    wx = p.x - p.px * p.dry;
    wy = p.y - p.py * p.dry;
    wz = p.z - p.pz * p.dry;
    lat = (cg[0] - wx) * p.px + (cg[1] - wy) * p.py + (cg[2] - wz) * p.pz;
    if (lat >= 0) {
        out = lat - p.width_r;
        if (g_aw_ok && best < g_aw_n && !(g_aw_dr[best] > p.width_r)) return 1;
    } else {
        out = -lat - p.width_l;
        if (g_aw_ok && best < g_aw_n && !(g_aw_dl[best] > p.width_l)) return 1;
    }
    return out < 7.0f;
}

/* Vehicle Removal (PLR "Vehicle Removal", 30 s; spec_replacements 3) for an AI car on the
   move (not the safety car parked at its place, nor a car at its stall or in its garage: parked cars are not run), at
   each CrashRecovery check, whatever its bits, under 2 m/s.
   - A car in the race (finish status 0), retiring or not: from a point it left by more than 1 + 0.08 VR m on its wheels
     (up axis 0.5 or more), the time it stays there after the green, out of its pit service, not within 2 m of its
     garage. Past VR seconds its engine smoke goes out and, in a race, its retirement is recorded: this is where an AI
     car's finish status becomes 2 (the retirement event with the car's reason) - a
     car that left the road with a broken engine stands there, still in the race for the monitor, until then. Near the
     track (ai_removal_near_track) it is out (mechanical state 2) and, in a race, put in its garage, stopped, with no
     setting on the ground; farther off, the game's AI parks it at its next tick (retired and under 1 m/s): the port
     parks it at once too.
   - A car that finished (status 1; the port has no disqualified AI): standing within 2.2 m of a point for 15 s, its
     engine smoke goes out and, in a race, its driver leaves the car (driver_out: the port draws no driver apart, the
     flag is kept for the drawing). */
void bot_removal(Bot *b, int release) {
    float vr = g_removal, t = b->rm_t, cg[3], d[3], r2, home[3];
    int k, near;
    b->rm_t = 0;
    if (b->speed * b->speed > 4.0f || b->retired == 2 || b->state == ST_GARAGE || b->state == ST_STOP) return;
    phys_cg_world(cg);
    for (k = 0; k < 3; k++) d[k] = cg[k] - b->rm_ref[k];
    if (b->finished) {
        if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] > 2.2f * 2.2f) {
            memcpy(b->rm_ref, cg, sizeof(cg));
            return;
        }
        b->rm_t = t + 0.125f;
        if (b->rm_t > 15.0f) {
            b->rm_t = 0;
            phys_ai_effects_off();
            if (g_race.race) b->driver_out = 1;
        }
        return;
    }
    r2 = (1.0f + 0.08f * vr) * (1.0f + 0.08f * vr);
    if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] > r2 && b->rot[4] >= 0.5f) {
        memcpy(b->rm_ref, cg, sizeof(cg));
        return;
    }
    if (!release) return;
    phys_ref_point(b->front_z, home);
    for (k = 0; k < 3; k++) d[k] = home[k] - b->home[k];
    if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] < 4.0f) return;
    b->rm_t = t + 0.125f;
    if (!(b->rm_t > vr)) return;
    near = ai_removal_near_track(cg);
    if (near) phys_vehicle_removed();
    else phys_ai_effects_off();
    b->mech = phys_ai_mech(&b->dmg_x);
    if (!g_race.race) return;
    {
        float ang[3] = {0, b->home_yaw, 0}, o[3], from[3];
        memcpy(from, b->pos, sizeof(from));
        phys_origin_for(b->front_z, b->home, ang, o);
        phys_recover(o, ang);
        pull_car(b);
        b->state = ST_GARAGE;
        b->speed = 0;
        b->to_box = b->want_pit = b->leaving = 0;
        b->retired = 2;
        b->done = 1;
        /* The reason the monitor shows: the car's own first failure, else a wheel torn off, else the dry tank (retire_check
           noted it for a car that was retiring); none: "DNF". */
        if (!b->dnf_why) b->dnf_why = phys_dnf_reason() ? phys_dnf_reason() : b->wheels_off > 0 ? 6 : b->fuel <= 0.001f ? 9 : 0;
        b->rec = REC_NONE;
        b->rm_t = 0;
        ai_reloc_note(bot_who(b), "removal", from, b->pos, near ? "Vehicle Removal: in its garage" : "Vehicle Removal: retired far from the track, in its garage");
    }
}

static void lower_cap(float *cap, float x) {
    if (x < g_cap_floor) x = g_cap_floor;
    if (x < *cap) *cap = x;
}

int lower_hi(Bot *b, float x) {
    if (!(x < b->hi_b)) return 0;
    b->hi_b = x > b->lo_b ? x : b->lo_b;
    return 1;
}

int raise_lo(Bot *b, float x) {
    if (!(x > b->lo_b)) return 0;
    b->lo_b = x < b->hi_b ? x : b->hi_b;
    return 1;
}

/* Curvature of the waypoint centres around index (1/m). */
static float wp_curv(int index) {
    TrackPoint a, m, c;
    float d1x, d1z, d2x, d2z, l1, l2;
    if (!wp_line(index, &m) || m.prev < 0 || m.next < 0 || !wp_line(m.prev, &a) || !wp_line(m.next, &c)) return 0;
    d1x = m.x - a.x; d1z = m.z - a.z;
    d2x = c.x - m.x; d2z = c.z - m.z;
    l1 = sqrtf(d1x * d1x + d1z * d1z);
    l2 = sqrtf(d2x * d2x + d2z * d2z);
    if (l1 < 0.01f || l2 < 0.01f) return 0;
    return sqrtf((d2x / l2 - d1x / l1) * (d2x / l2 - d1x / l1) + (d2z / l2 - d1z / l1) * (d2z / l2 - d1z / l1)) / (0.5f * (l1 + l2));
}

typedef struct Near {
    int who;         /* AI index, or -1 for the player */
    int slot;        /* its slot, 0 .. 4 (by distance) */
    float pos[3], vel[3];
    float dist2, d, y;
    float d_prev;    /* the d its slot held from its last measure (the 7 m rule) */
    int wp;
    TrackPoint p;
    float lat, lat_dot, v_o, dvh, acc;
    float pace;
} Near;

/* Waypoint of another car: the nearest centre, by the 3D distance, among my current waypoint and the next 19 of my way,
   none from 109.5 m on; that one only if the car is inside its road + 2.5 m on its side, else none. A car just behind
   me so gets my current waypoint. */
static int other_wp(const Bot *b, const float pos[3], float d, TrackPoint *out) {
    TrackPoint p, q;
    int cur = b->wp, best = -1, i;
    float best_d2 = 12000.0f, lat, wl, wr;
    (void)d;
    for (i = 0; i < 20 && cur >= 0 && wp_line(cur, &p); i++) {
        float dx = pos[0] - p.x, dy = pos[1] - p.y, dz = pos[2] - p.z, d2 = dx * dx + dy * dy + dz * dz;
        int nx;
        if (d2 < best_d2) {
            best_d2 = d2;
            best = cur;
            q = p;
        }
        nx = follow_next(b, &p, cur);
        if (nx < 0) break;
        cur = nx;
    }
    if (best < 0) return -1;
    lat = point_lat(&q, pos);
    wl = q.width_l > 0.5f ? q.width_l : 50.0f;
    wr = q.width_r > 0.5f ? q.width_r : 50.0f;
    if ((lat > 0 && wr + 2.5f < lat) || (lat < 0 && -lat > wl + 2.5f)) return -1;
    *out = q;
    return best;
}

/* Gap keeping behind car o (one-line follow, or a partner): margin m, lateral weight wl, onto the ceiling cap. dv is
   the closing speed in use. The safety distance divides by the deceleration of the braking walk's first segment (the
   friction ellipse, so short on a straight and long in a corner). Not too close yet: when the gap would close at the
   other's present acceleration, the time it takes is walked on my expected speeds; where it ends (before my braking
   walk runs out) the ceiling is v_o - 1 + (v - R). The other's own length (its 0x3ECC). Held up long enough with room
   in the planner, an opportunity to pass opens for 1 s, unless another car is ahead nearer than this one + 10 m: each
   other slot's last d (after the opportunity: the five slots' 0x3F3C, whatever each holds now; spec_peloton2 6.3). */
static const AiVeh *near_veh(const Near *o);
static void keep_gap(Bot *b, Opp *r, const Near *o, int queue_o, float dv, float m, float wl, float *cap, float clock, float dt) {
    AiVeh *const av = veh_sel(b);
    float a = b->aggr, v = b->speed, n, f, beta, mu, vstar = 0, ab = b->b_dec, Lo = near_veh(o)->len;
    int have = 0;
    n = (float)(queue_o + 1);
    if (-0.75f * o->acc > n) n = -0.75f * o->acc;
    f = (v > 1.0f && v > o->d) ? n * (1.0f - o->d / v) : 1.0f;
    beta = 25.0f * (1.35f - a) * (-dv) / ab;
    mu = dv < 0 ? f * beta : beta - f;
    if (dv <= 0) {
        float e = o->d - (Lo + mu + m);
        if (e < 0) {
            vstar = v + e;
            have = 1;
            r->tight = (r->tight > clock ? r->tight : clock) + 5.0f * dt;
        } else if (o->acc != 0) {
            float B = v - o->v_o, disc = B * B - 4.0f * o->acc * e;
            if (disc >= 0) {
                float tau = (sqrtf(disc) - B) / (-2.0f * o->acc), tr, uprev = v, R;
                TrackPoint p;
                int cur = b->wp, steps = 0;
                R = (av->walk_v && cur >= 0 && cur < g_geo_n) ? av->walk_v[cur] : v;
                tr = tau - ((cur >= 0 && cur < g_geo_n && g_len3) ? g_len3[cur] : 5.0f) / (v > 0.1f ? v : 0.1f);
                while (tr > 0 && steps++ < 200 && cur >= 0 && wp_line(cur, &p)) {
                    int nx = follow_next(b, &p, cur);
                    float u, len;
                    if (nx < 0 || nx >= g_geo_n) break;
                    cur = nx;
                    R = av->walk_v ? av->walk_v[cur] : v;
                    if (R <= 0.9f * av->vmin) break;
                    /* The expected speed drops to R + H where that is under my speed; elsewhere it keeps the last one
                       (the running margin H - v + R, the speed taken only while it is negative), not my speed again. */
                    u = R + b->margin_h < v ? R + b->margin_h : uprev;
                    if (u < 0.1f) u = 0.1f;
                    len = g_len3 ? g_len3[cur] : 5.0f;
                    tr -= len / (0.5f * (uprev + u));
                    uprev = u;
                }
                /* Where the walk stopped, the point's speed above 0.9 Vmin, the current waypoint's too when the gap
                   closes before it. */
                if (R > 0.9f * av->vmin) {
                    vstar = o->v_o - 1.0f + (v - R);
                    have = 1;
                }
            }
        }
        if (have) {
            if (vstar < v) {
                r->tight = (r->tight > clock ? r->tight : clock) + 5.0f * dt;
                if (b->queue < queue_o + 1) b->queue = queue_o + 1;
            }
            /* The lateral term max(0, |y| - 1.25) x 0.33333334 (the game's float third), none under a pending caution
               with the order frozen for a car above 10 m/s, whoever calls; one expression, as the game keeps it in its
               registers up to the call. */
            if (g_ai_yel.state == 1 && g_ai_yel.freeze && o->v_o > 10.0f) lower_cap(cap, vstar);
            else lower_cap(cap, vstar + 5.0f * ((fabsf(o->y) - 1.25f > 0 ? fabsf(o->y) - 1.25f : 0) * 0.33333334f * wl));
            if (v + a > vstar) {
                if (clock <= r->adv_cont) {
                    r->adv += 0.01f * ab;
                    if (r->adv > b->margin_h) r->adv = b->margin_h;
                } else {
                    r->adv_t0 = clock;
                    r->adv = 0.2f * ab;
                }
                r->adv_cont = clock + 0.5f;
                if (b->margin_h > 15.0f && r->adv > 3.0f && clock - r->adv_t0 > 2.0f) {
                    int k;
                    r->chance = clock + 1.0f;
                    for (k = 0; k < 5; k++)
                        if (k != o->slot && 0 < b->sl_d[k] && o->d + 10.0f > b->sl_d[k]) r->chance = -1.0f;
                }
                if (r->adv > r->adv_max) r->adv_max = r->adv;
            }
        }
    } else {
        float ov = Lo + m - o->d;
        if (ov > 0) lower_cap(cap, v + dv - ov + 6.667f * wl * (fabsf(o->y) - 1.0f > 0 ? fabsf(o->y) - 1.0f : 0));
    }
}

/* Every 5 s: the remembered advantage over each opponent fades. */
void fade_advantage(Bot *b) {
    int j;
    for (j = 0; j <= PL_ID; j++) {
        Opp *r = &b->opp[j];
        if (r->adv_max >= 8.0f) r->adv_max *= 0.9f;
        else if (r->adv_max >= 4.0f) r->adv_max -= 0.2f;
        else r->adv_max -= 0.1f;
    }
}

/* The opponent records as every placement leaves them (the placement's loop): no decision and its time 0, no
   opportunity, no advantage stored (the advantage and its maximum 0), the held-up stretch ended (-1), t_tight 0, not
   alongside; the advantage's fade due at the car's first driving tick (0x56F4 = -1). */
void opp_place_reset(Bot *b) {
    int j;
    b->adv_next = -1.0f;
    b->partner = 0;
    if (!b->opp) return;
    for (j = 0; j <= PL_ID; j++) {
        Opp *r = &b->opp[j];
        r->act = 0;
        r->act_until = 0;
        r->beside = 0;
        r->tight = 0;
        r->adv = 0;
        r->adv_max = 0;
        r->adv_cont = -1.0f;
        r->chance = 0;
    }
}

/* The human player in the lane's register (a car whose waypoint steps from the main loop onto the pit branch 1 is
   registered, and leaves it back on branch 0; the human's waypoint step runs as every car's): his place while he drives
   with the waypoint the running order gives him (order_step, his nearest) on branch 1; 0 else. */
const float *pl_register(const float *drive_pos) {
    TrackPoint p;
    if (!drive_pos || g_pl_ai || g_ai_no_player || g_bot[PL_ID].ro_wp < 0 || !wp_line(g_bot[PL_ID].ro_wp, &p) || p.branch != 1) return 0;
    return drive_pos;
}

/* The human player at his garage's spot or his stall: his point R within sqrt 3 m of either (the same test on his car
   as for every car of the pack; a car without a pit takes the pit 0's), so that the pack keeps his slot without
   measuring him. */
static int pl_parked_now(void) {
    float at[3], yaw;
    int pit = g_pl_pit >= 0 ? g_pl_pit : 0, k, near = 0;
    for (k = 0; k < 2 && !near; k++) {
        float d2 = 0;
        int j;
        if (!(k == 0 ? track_garage(pit, g_pl_pit >= 0 && g_pl_spot >= 0 ? g_pl_spot : 0, at, &yaw) : track_pit(pit, at, &yaw))) continue;
        for (j = 0; j < 3; j++) d2 += (g_pl_ref[j] - at[j]) * (g_pl_ref[j] - at[j]);
        near = d2 < 3.0f;
    }
    return near;
}

/* The game's running order of the cars (the ring the game walks; manual, "AI: the neighbour slots, the overtaking
   candidate and the opportunity's cancellation"): a ring of the session's cars, made in the vehicles' order (the
   player's car, slot 0, then the field by slot) when the cars change, each car with its place on the lap (0x5974, the
   waypoint step's: its current waypoint's lap distance, the one of the main loop's point it links to while it is on the
   pit branch). With 6 cars or more, once a step after every car's waypoint step, each car from the one after the head
   on goes back past every car before it whose place is lower (the head, the farthest on the lap, included: it then
   becomes the head); with fewer the ring keeps the vehicles' order. ro_next goes toward the cars behind on the lap,
   ro_prev toward those ahead. The order holds the human player's car too: a car without a waypoint of its own (in its
   garage, or the human player's, whose waypoint step the port does not run) is placed at the waypoint nearest to its
   place. */
static int ro_member(int id) {
    if (id == PL_ID) return !g_ai_no_player;
    return id >= 0 && id < g_count && !g_bot[id].booted;
}

/* The human player's place when he does not drive: his garage's spot (the AIW's). */
static int pl_parked_place(float out[3]) {
    float yaw;
    if (g_pl_pit >= 0 && track_garage(g_pl_pit, g_pl_spot >= 0 ? g_pl_spot : 0, out, &yaw)) return 1;
    return track_garage(0, 0, out, &yaw);
}

/* A car's place as the others read it (the 40 Hz object's position): an AI car's CG, the human player's place while he
   drives (g_pl_tx), else his garage's spot. 0 when none is known. */
static int ro_place(int id, const float *player, float out[3]) {
    if (id == PL_ID && !g_pl_ai) {
        if (player) memcpy(out, player, 3 * sizeof(float));
        else if (g_pl_timed) memcpy(out, g_pl_tx, 3 * sizeof(float));
        else return pl_parked_place(out);
        return 1;
    }
    if (id < 0 || id > PL_ID) return 0;
    memcpy(out, g_bot[id].car ? g_bot[id].cgw : g_bot[id].pos, 3 * sizeof(float));
    return 1;
}

/* The place on the lap of a waypoint (0x5974): its lap distance, the main loop's point it links to on the pit branch. */
float ro_wp_s(int w) {
    TrackPoint p, q;
    if (w < 0 || !wp_line(w, &p)) return 0;
    if (p.branch == 1 && p.link >= 0 && wp_line(p.link, &q) && q.branch == 0) return q.along;
    return p.along;
}

/* Every car's place on the lap, then the ring made again if the cars changed and its step of sorting, after every car's
   waypoint step (step_marks) and before the controllers. The safety car is not in the ring; its place is kept for its
   own walk from the car nearest to it on the lap. */
void order_step(const float *player) {
    int ids[g_count + 1], n = 0, i, j;
    if (!g_ai_no_player) ids[n++] = PL_ID;
    for (i = 0; i < g_count; i++) {
        if (g_bot[i].booted) continue;
        /* By vehicle slot (the field is kept in slot order; this keeps it so if it were not). */
        for (j = n; j > (g_ai_no_player ? 0 : 1) && g_bot[ids[j - 1]].slot > g_bot[i].slot; j--) ids[j] = ids[j - 1];
        ids[j] = i;
        n++;
    }
    for (i = -1; i < n; i++) {
        Bot *q = i < 0 ? sc_bot() : &g_bot[ids[i]];
        float at[3];
        if (i < 0 && (!g_lead.shown || !q->car)) continue;
        if (i >= 0 && ids[i] == PL_ID && !g_pl_ai) {
            if (!ro_place(PL_ID, player, at)) continue;
            q->ro_wp = track_nearest_wp(at, q->ro_wp, 0);
            q->ro_s = ro_wp_s(q->ro_wp);
        } else if (q->wp >= 0) {
            q->ro_s = ro_wp_s(q->wp);
        } else {
            q->ro_wp = track_nearest_wp(q->car ? q->cgw : q->pos, q->ro_wp, 0);
            q->ro_s = ro_wp_s(q->ro_wp);
        }
    }
    if (n != g_ro_n) g_ro_head = -1;
    if (n == 0) return;
    if (g_ro_head < 0) {
        for (i = 0; i < n; i++) {
            g_bot[ids[i]].ro_next = ids[(i + 1) % n];
            g_bot[ids[i]].ro_prev = ids[(i + n - 1) % n];
        }
        g_ro_head = ids[0];
        g_ro_n = n;
    }
    if (n >= 6) {
        int v1 = g_ro_head, v2 = -1, nx = g_bot[g_ro_head].ro_next, stop;
        do {
            if (v2 >= 0) {
                while (g_bot[g_bot[v1].ro_prev].ro_s < g_bot[v1].ro_s) {
                    int pp = g_bot[v2].ro_prev, nn = g_bot[v1].ro_next;
                    g_bot[pp].ro_next = v1;
                    g_bot[nn].ro_prev = v2;
                    g_bot[v2].ro_next = nn;
                    g_bot[v1].ro_prev = pp;
                    g_bot[v1].ro_next = v2;
                    g_bot[v2].ro_prev = v1;
                    if (v2 == g_ro_head) {
                        g_ro_head = v1;
                        break;
                    }
                    v2 = g_bot[v1].ro_prev;
                }
            }
            v1 = nx;
            stop = g_ro_head == nx;
            nx = g_bot[nx].ro_next;
            v2 = g_bot[v1].ro_prev;
        } while (!stop);
    }
}

/* A car at its garage's spot or its stall: its point R within sqrt 3 m of either. Its slot is kept but not measured. */
static int ro_parked(const Bot *o) {
    float dh[3], ds[3];
    int k;
    for (k = 0; k < 3; k++) {
        dh[k] = o->ref[k] - o->home[k];
        ds[k] = o->stall[k] - o->ref[k];
    }
    return dh[0] * dh[0] + dh[1] * dh[1] + dh[2] * dh[2] < 3.0f || ds[0] * ds[0] + ds[1] * ds[1] + ds[2] * ds[2] < 3.0f;
}

/* Into the five slots by the horizontal distance between the places (the first slot it is nearer than, the later ones
   moved down by one when that one held a car; nothing past the fifth). 1 when it went in. */
static int ro_insert(const Bot *b, int id, const float *player, int sid[5], float sd2[5]) {
    float at[3], dx, dz, d2;
    int k, j;
    if (!ro_place(id, player, at)) return 0;
    dx = at[0] - b->cgw[0];
    dz = at[2] - b->cgw[2];
    d2 = dx * dx + dz * dz;
    if (!(d2 < sd2[4])) return 0;
    for (k = 0; k < 5 && !(d2 < sd2[k]); k++) {
    }
    if (k >= 5) return 0;
    if (sd2[k] < 999999.0f)
        for (j = 4; j > k; j--) {
            sid[j] = sid[j - 1];
            sd2[j] = sd2[j - 1];
        }
    sid[k] = id;
    sd2[k] = d2;
    return 1;
}

/* The neighbours (then the neighbours' filters): from the car's place in the ring, one car behind, one car ahead, in
   turn, every car of the session inserted into the five slots by distance (from behind, two at most), until the five
   are full or the two ways meet; the safety car starts from the car nearest to it on the lap. Then each slot, in order,
   gives a neighbour if its car is not at its garage or its stall and is less than 109.5 m away (12,000 m^2): the
   neighbour's slot, its distance along my heading. A slot that gives none keeps what it measured last (Bot.sl_d,
   Bot.sl_y; near_geom). */
static int gather_near(Bot *b, int self, const float *player, float player_speed, Near *out) {
    int sid[5], k, behind = 0, bw, fw, lb = -1, lf = -1, n = 0;
    float sd2[5], fx, fz;
    (void)player_speed;
    for (k = 0; k < 5; k++) {
        sid[k] = -1;
        sd2[k] = 999999.0f;
    }
    if (g_ro_head < 0 || g_ro_n <= 0) return 0;
    if (ro_member(self)) {
        bw = fw = self;
    } else {
        int c = g_ro_head, best = g_ro_head;
        float bd = fabsf(b->ro_s - g_bot[c].ro_s);
        for (c = g_bot[g_ro_head].ro_next; c != g_ro_head; c = g_bot[c].ro_next) {
            float dd = fabsf(b->ro_s - g_bot[c].ro_s);
            if (dd < bd) {
                bd = dd;
                best = c;
            }
        }
        fw = best;
        bw = g_bot[best].ro_prev;
    }
    while (sid[4] < 0) {
        int id;
        if (behind < 2) {
            id = g_bot[bw].ro_next;
            bw = id;
            lb = id;
            if (id == lf) break;
            if (id == self) {
                /* Round the whole ring from behind: the way ahead steps on once, its car not looked at. */
                fw = g_bot[fw].ro_prev;
                lf = fw;
                continue;
            }
            if (ro_insert(b, id, player, sid, sd2)) behind++;
        }
        id = g_bot[fw].ro_prev;
        fw = id;
        lf = id;
        if (id == lb) break;
        ro_insert(b, id, player, sid, sd2);
    }
    heading_fwd(b->yaw, &fx, &fz);
    for (k = 0; k < 5; k++) {
        Near *c = &out[n];
        int id = sid[k];
        if (id < 0 || !(sd2[k] < 12000.0f)) continue;
        memset(c, 0, sizeof(*c));
        if (id == PL_ID && !g_pl_ai) {
            /* The human player while he drives, the pit lane included, but at his garage's spot or his stall (the game
               reads every car's slot alike). */
            if (!player || pl_parked_now()) continue;
            c->who = -1;
            memcpy(c->pos, player, sizeof(c->pos));
            memcpy(c->vel, g_player_rival.vel, sizeof(c->vel));
            c->acc = g_player_acc;
            c->pace = 1.0f;
        } else {
            const Bot *o = &g_bot[id];
            if (ro_parked(o)) continue;
            c->who = id;
            memcpy(c->pos, o->cgw, sizeof(c->pos));
            memcpy(c->vel, o->vel, sizeof(c->vel));
            c->acc = o->acc_trend;
            c->pace = o->pace_now > 0 ? o->pace_now : 1.0f;
        }
        c->slot = k;
        c->dist2 = sd2[k];
        c->d = (c->pos[0] - b->cgw[0]) * fx + (c->pos[2] - b->cgw[2]) * fz;
        n++;
    }
    return n;
}

/* What each slot measures of its car: with the other's waypoint found, its place along my heading (0x5854: from my CG)
   and across it, y > 0 on the high latitudes' side, kept in the slot; the d the slot held before, for the 7 m rule; its
   speed along my heading less mine. No waypoint: the slot keeps what it had. */
static void near_geom(Bot *b, Near *nb, int n) {
    float hx, hz;
    int k;
    heading_fwd(b->yaw, &hx, &hz);
    for (k = 0; k < n; k++) {
        Near *o = &nb[k];
        o->wp = other_wp(b, o->pos, o->d, &o->p);
        if (o->wp < 0) continue;
        /* One expression, the differences never stored on their own (as the game keeps them). */
        o->y = (o->pos[0] - b->cgw[0]) * hz - (o->pos[2] - b->cgw[2]) * hx;
        o->dvh = o->vel[0] * hx + o->vel[2] * hz - b->speed;
        o->d_prev = b->sl_d[o->slot];
        b->sl_d[o->slot] = o->d;
        b->sl_y[o->slot] = o->y;
    }
}

/* The player's car (the local player's vehicle, whoever drives it, the AI included). */
static int near_is_pl(const Near *o) {
    return o->who < 0 || o->who == PL_ID;
}

/* The other's own box (its 0x3ECC length and 0x3ED0 width): its vehicle's, the player's car's for the human. */
static const AiVeh *near_veh(const Near *o) {
    return veh_of(o->who >= 0 && o->who <= PL_ID ? &g_bot[o->who] : 0);
}

/* A line latitude x on the other's waypoint's road (the game's road test on its waypoint: from its line point, within
   the road's edge on the side of x). */
static int near_onroad(const Near *o, float x) {
    float owl = o->p.width_l > 0.5f ? o->p.width_l : 50.0f, owr = o->p.width_r > 0.5f ? o->p.width_r : 50.0f;
    if (x >= 0) return !(x > owr - o->p.dry);
    return !(x < -(owl + o->p.dry));
}

/* The pit lane (state 9: in the lane, under its limit, on branch 1), spec_peloton 4.10 and 4.7: a pass there scores a
   quarter less 400 or 1000 and a pass at an equal pace is followed, so nobody passes: a car ahead is followed. Seen as
   on the track (five nearest, my 20-waypoint window, the interest window, headings within 0.8 rad, the other on its
   road + 1.5 m; a car standing at its stall is not seen). Ahead and within 1.5 m sideways: single file 7 m back,
   ceiling A at v_o + d' - 7 (floor 5 m/s), d' the larger of the straight gap and the gap along the lane to its
   waypoint. With the approach of my stall (+0x57A0: from the pit branch's first waypoint, going in, to the stop; not
   leaving the stall or the garage), gap keeping with a 2 m margin on B (before the decision, on the other's speed along
   my heading) and on A (alongside with my nose ahead, and in the file), with the lateral weight 2 when the other has an
   imposed latitude (+0x5740: it turns into its stall), else 0. Alongside with my nose behind: not more than 10 m/s past
   it. Before this the lane had no traffic law at all: a car braking for its stall was hit by the one behind at the lane
   limit. */
static float imposed_weight(const Bot *ob) {
    return ob && ob->force_on && ob->force_lat != 0 ? 2.0f : 0;
}

static void pit_file(Bot *b, int self, const float *player, float player_speed, const TrackPoint *me, float clock, float dt) {
    AiVeh *const av = veh_sel(b);
    Near nb[5];
    float a = b->aggr, v = b->speed, lamL = car_lat(b, me) - me->dry, mh = track_heading(me);
    int n, k, stall = !b->outbound;
    n = gather_near(b, self, player, player_speed, nb);
    near_geom(b, nb, n);
    for (k = 0; k < n; k++) {
        Near *o = &nb[k];
        Opp *r = &b->opp[o->who >= 0 ? o->who : PL_ID];
        const Bot *ob = o->who >= 0 ? &g_bot[o->who] : 0;
        TrackPoint q, w;
        float sx = 0, sz = -1.0f, sl, g = 0, D, kk, dlam, side, Lo = near_veh(o)->len, W = 0.5f * (av->wid + near_veh(o)->wid);
        int cur, steps, q_o = ob ? ob->queue : 0;
        if (o->wp < 0) continue;
        o->lat = point_lat(&o->p, o->pos);
        if (o->p.next >= 0 && o->p.next != o->wp && wp_line(o->p.next, &q)) {
            sx = q.x - o->p.x;
            sz = q.z - o->p.z;
            sl = sqrtf(sx * sx + sz * sz);
            if (sl > 1.0e-3f) {
                sx /= sl;
                sz /= sl;
            }
        }
        o->v_o = o->vel[0] * sx + o->vel[2] * sz;
        /* The 7 m rule on the slot's own last d. */
        if (o->d_prev < -7.0f && o->dvh < 0) continue;
        r->last_d = o->d;
        r->last_v = o->v_o;
        /* Along the lane from my waypoint to its waypoint (a car behind me has mine: 0). */
        for (cur = b->wp, steps = 0; cur >= 0 && cur != o->wp && steps < 20 && wp_line(cur, &w); steps++) {
            int nx = (w.next >= 0 && w.next != cur) ? w.next : -1;
            if (nx < 0 || !wp_line(nx, &q)) break;
            g += sqrtf((q.x - w.x) * (q.x - w.x) + (q.y - w.y) * (q.y - w.y) + (q.z - w.z) * (q.z - w.z));
            cur = nx;
        }
        kk = (125.0f - g) * v * 0.00056f;
        if (kk < 1.0f) kk = 1.0f;
        D = kk * (1.0f - 1.3f * (o->v_o - v)) * (2.0f - a) + 2.0f * (float)(ob ? ob->bound_n : 0) + 0.15f * v + 5.0f * (2.0f - a);
        if (D < 20.0f - 10.0f * a) D = 20.0f - 10.0f * a;
        if (g > 1.75f * D) continue;
        if (fabsf(wrap_pi(sim_atan2f(-sx, -sz) - mh)) > 0.8f) continue;
        /* On its road (the road test on its waypoint, as on the track). */
        if (!near_onroad(o, o->lat - o->p.dry)) continue;
        dlam = (o->lat - o->p.dry) - lamL;
        if (o->d <= -av->len || (near_is_pl(o) && o->d <= 0 && o->d >= -0.8f * a * av->len)) {
            r->act = 5;
            r->act_until = -1.0f;
            continue;
        }
        if (o->d <= 0) {
            /* Alongside, my nose behind: no drifting past it (the gap across held to y, on its road; as on the track). */
            side = dlam >= 0 ? (dlam >= o->y ? o->y : dlam) : (dlam <= o->y ? o->y : dlam);
            if (near_onroad(o, lamL + side)) lower_cap(&b->cap_a, 1.25f * fabsf(side) + o->dvh + v + 10.0f);
            continue;
        }
        if (o->d <= Lo && fabsf(o->y) >= 0.6f * W) {
            /* Alongside, my nose ahead: only the gap keeping of the approach. */
            if (stall) keep_gap(b, r, o, q_o, o->dvh, 2.0f, imposed_weight(ob), &b->cap_a, clock, dt);
            continue;
        }
        /* Ahead: followed (the gap keeping before the decision reads the slot's speed difference along my heading; the
           one of the file, after it, the other's speed along its waypoint). */
        if (stall) keep_gap(b, r, o, q_o, o->dvh, 2.0f, imposed_weight(ob), &b->cap_b, clock, dt);
        r->act = 16;
        r->act_until = clock + 1.0f;
        if (stall) keep_gap(b, r, o, q_o, o->v_o - v, 2.0f, imposed_weight(ob), &b->cap_a, clock, dt);
        /* Within 1.5 m across: the slot's d becomes the larger of the two gaps, no opportunity, and the file. */
        if (fabsf(o->y) < 1.5f) {
            float dd = sim_fmaxf(o->d, g);
            b->sl_d[o->slot] = dd;
            r->chance = -1.0f;
            r->tight = -1.0f;
            lower_cap(&b->cap_a, o->v_o + dd - 7.0f);
            /* ~Shared Stall Waits A Lap: a car held short of its stall (hold_for_stall), or queued behind one, stands on
               the lane's line, where the game's lane never has a car standing: the file's law (its 5 m/s floor would
               take the car into it) goes down to a standstill behind it, the brake at 0.5 m/s as the hold's, and the
               queue holds in its turn. */
            if (ob && ob->stall_hold && port_on(PORT_SHARED_STALL_WAITS)) {
                float hv = o->v_o + dd - 7.0f;
                if (hv < 0) hv = 0;
                if (!b->stall_hold || hv < b->hold_v) b->hold_v = hv;
                b->stall_hold = 1;
            }
        }
    }
}

/* ~AI Careful In Pit Lane (port.h; the user's request: "the cars in the pit lane should pay much more attention to the
   car ahead of them; I am often hit when I slow down to turn into my stall, they do not brake soon and hard enough").
   The game's lane keeps a car 7 m behind the one ahead with a floor of 5 m/s (pit_file, spec_peloton2 9.2): behind a
   car that brakes hard, stops on the lane or turns into its stall, the follower keeps 5 m/s and touches it. With the
   choice a car in the lane keeps, behind every car in its path ahead, the speed from which it could still stop CARE_GAP
   behind it: the safe speed of a leader braking at its limit (Gipps' law), the leader taken to brake with all of the
   follower's walk deceleration b (cars of a series are alike) and the follower with half of it (CARE_SHARE: its own
   full braking, which the pedals' pass A gives as soon as the ceiling is under the car's speed, leaves the other half
   to a leader braking harder, its reaction and the pedals' smoothing), CARE_TAU after the leader began. A car heading
   for its stall (its stop asked and in the lane, the human player's as race.c gives it) is taken to stop at its stall's
   lane point if that comes before its own braking distance: the follower slows before the car ahead slows for its
   stall. In its path: ahead of my place along my heading, within CARE_RANGE, and less than the half widths of the two
   cars plus CARE_SIDE apart across the lane (the latitudes at our waypoints: a car turning into its stall leaves my
   path once its side has cleared mine by that much). A car at its garage's spot or its stall (within sqrt 3 m, which
   the game's pack leaves out) counts only while its side is in my path, without the clearance: a car standing in its
   box beside the lane never holds the lane, one left across the lane's line is not driven into. The ceiling has no
   floor and goes to 0 at CARE_GAP; then the brake 1 holds the car (as hold_for_stall's). On the pit branch going in
   before the XPITIN line (the game's state 8, whose pack has a floor of 0.9 Vp) as in the lane. Read only, the serial
   controller's step (traffic_step), from the places of this tick. The car ahead must also be ahead along the lane (my
   waypoint's heading): a car behind me in the lane is none I hold for. */
#define CARE_GAP 7.0f    /* m, place to place: the game's own file distance (v_o + d' - 7) */
#define CARE_SHARE 0.5f  /* of the walk's deceleration b the follower plans its stop on */
#define CARE_TAU 0.1f    /* s: a tick to read the car ahead (0.025 s) and three for the pedals' (3, 2, 1)/6 smoothing */
#define CARE_RANGE 80.0f /* m along my heading: beyond, the lane's limit stops a car within it (27.8 m/s on b/2 >= 6) */
#define CARE_SIDE 0.5f   /* m of side clearance across the lane */
#define CARE_B_MIN 6.0f  /* m/s2: b below it (a corner of the lane) taken as this, a third of a car's full braking */
#define CARE_ACROSS 0.8f /* rad from its waypoint's heading: a car more across the lane follows no one */

/* The human player's stall's lane point, kept for the session's AIW and pit (lf_stall_point's search). */
static int g_care_pl_pit = -2, g_care_pl_lp = -1;
static unsigned g_care_lines = ~0u;

static int care_pl_stall_lp(void) {
    float at[3], yaw;
    int pit = g_pl_pit >= 0 ? g_pl_pit : 0;
    if (g_care_pl_pit != g_pl_pit || g_care_lines != track_lines_serial()) {
        TrackPoint p;
        g_care_pl_pit = g_pl_pit;
        g_care_lines = track_lines_serial();
        g_care_pl_lp = -1;
        if (track_pit(pit, at, &yaw)) {
            g_care_pl_lp = nearest_branch(at[0], at[2], 1);
            if (g_care_pl_lp >= 0 && (!wp_line(g_care_pl_lp, &p) || p.branch != 1)) g_care_pl_lp = -1;
        }
    }
    return g_care_pl_lp;
}

static void lane_care(Bot *b, int self, const float *player, const TrackPoint *me) {
    AiVeh *const av = veh_sel(b);
    float fx, fz, lx, lz, v = b->speed, bl = sim_fmaxf(b->b_dec, CARE_B_MIN), bf = CARE_SHARE * bl, lat_me = point_lat(me, b->cgw),
          cap = 1.0e9f;
    int j;
    /* The rule follows a car along the lane. A car across it (out of its garage, towards the lane) has "ahead along its
       heading" and "across the lane" in the same direction: a car parked along the lane beside its way (the safety car
       at its place, a car at its stall) would hold it in its garage's exit for good. It follows no one until it turns
       along the lane (the lane's file angle, pit_file). */
    if (fabsf(wrap_pi(b->yaw - track_heading(me))) > CARE_ACROSS) return;
    heading_fwd(b->yaw, &fx, &fz);
    heading_fwd(track_heading(me), &lx, &lz);
    for (j = -2; j < g_count + 1; j++) {
        const Bot *o = 0;
        const float *pos, *vel;
        float d, dx, dz, lat, vo, travel, s, rad, vc, Lo_w, D = -1.0f;
        int parked;
        TrackPoint q;
        if (j == -2) {
            /* The safety car in the lane. */
            o = sc_bot();
            if (!g_lead.shown || !o->car || o == b) continue;
        } else if (j == -1) {
            /* The player's car: the human's place, or the AI's car while the AI drives it. */
            if (g_ai_no_player || self == PL_ID) continue;
            if (g_pl_ai) {
                o = &g_bot[PL_ID];
                if (!o->car || o->state == ST_GARAGE) continue;
            } else if (!player) {
                continue;
            }
        } else if (j < g_count) {
            o = &g_bot[j];
            if (j == self || !o->car || o->booted || o->state == ST_GARAGE) continue;
        } else {
            continue;
        }
        parked = o ? ro_parked(o) : pl_parked_now();
        pos = o ? o->cgw : player;
        vel = o ? o->vel : g_player_rival.vel;
        dx = pos[0] - b->cgw[0];
        dz = pos[2] - b->cgw[2];
        d = dx * fx + dz * fz;
        if (!(d > 0) || d > CARE_RANGE || fabsf(dx * fz - dz * fx) > 12.0f || !(dx * lx + dz * lz > 0)) continue;
        if (other_wp(b, pos, d, &q) < 0) continue;
        lat = point_lat(&q, pos);
        Lo_w = 0.5f * (av->wid + (o ? veh_of(o)->wid : g_veh0.wid));
        if (fabsf(lat - lat_me) >= Lo_w + (parked ? 0 : CARE_SIDE)) continue;
        vo = vel[0] * fx + vel[2] * fz;
        if (vo < 0) vo = 0;
        travel = vo * vo / (2.0f * bl);
        /* Heading for its stall: its stall's lane point along the lane. */
        if (o && bot_stop_state(o) == 2 && !o->outbound && o->stop_wp >= 0 && o->wp >= 0) {
            D = lane_d(o->stop_wp) - lane_d(o->wp);
        } else if (!o && g_race.player_stop == 2) {
            int lp = care_pl_stall_lp(), pw = g_bot[PL_ID].ro_wp;
            TrackPoint pp;
            if (lp >= 0 && pw >= 0 && wp_line(pw, &pp) && pp.branch == 1) D = lane_d(lp) - lane_d(pw);
        }
        if (D >= 0 && D < travel) travel = D;
        s = d - CARE_GAP;
        /* Gipps: v <= sqrt((bf tau)^2 + bf (2 (s + T) - v tau)) - bf tau, T the leader's way to its stop. */
        rad = bf * bf * CARE_TAU * CARE_TAU + bf * (2.0f * (s + travel) - v * CARE_TAU);
        vc = rad > 0 ? sqrtf(rad) - bf * CARE_TAU : 0;
        if (vc < 0) vc = 0;
        if (vc < cap) cap = vc;
    }
    if (cap < 1.0e8f) {
        b->care_on = 1;
        b->care_v = cap;
    }
}

/* The draft (spec_peloton 4.10): onto the line of the car ahead. An AI car on my line: done. Else the side its line
   lies on must have 0.1 m free ahead (this tick) and 3 m behind (last tick); the line wanted is its own (the outside
   when it is on outside + 3.5 and I am not on the outside, or on the inside while I am on outside + 3.5), asked
   (0.0075, forced, held 5 s) when a countdown armed at a random 0.5 .. 1.5 s runs out. The player has no line: the mean
   of their last four latitudes sets my bound on their side (pass side +1 or -1); 0 when it cannot. */
static int draft_try(Bot *b, const Near *o, float dc, float clock, float dt) {
    TrackPoint p;
    if (o->who >= 0) {
        const Bot *ob = &g_bot[o->who];
        int their = ob->line, mine = b->line, want, sd;
        float lt, lm;
        if (their == mine) return 1;
        if (!b->aim_ok || !wp_line(b->aim_wp, &p)) return 0;
        lt = line_lat(&p, their);
        lm = line_lat(&p, mine);
        sd = lt > lm ? 1 : 0;
        if (b->gap_av[sd] < 0.1f || b->gap_ar_prev[sd] < 3.0f) return 0;
        want = their;
        if (their == 10 && mine != 9) want = 9;
        if (their == 7 && mine == 10) want = 9;
        if (b->draft_timer <= 0) b->draft_timer = unit_rand() + 0.5f;
        b->draft_timer -= dt;
        if (b->draft_timer <= 0) line_ask(b, want, 0.0075f, 1, 5.0f);
        return 1;
    } else {
        float m = 0.25f * (b->pl_lat[0] + b->pl_lat[1] + b->pl_lat[2] + b->pl_lat[3]);
        float newest = b->pl_lat[(b->pl_lat_i + 3) & 3], oldest = b->pl_lat[b->pl_lat_i & 3];
        (void)clock;
        if (m > 0 && newest >= oldest) {
            b->sigma = 1;
            if (raise_lo(b, m + dc)) return 1;
        } else if (m < 0 && newest <= oldest) {
            b->sigma = -1;
            if (lower_hi(b, m + dc)) return 1;
        }
        b->sigma = 0;
        return 0;
    }
}

/* Following a car ahead with several lines (spec_peloton 4.10): margin -0.15 m for a bumper-to-bumper draft target
   (mode 2), else +0x5880 phi (relax_of); the gap to close e = d - (margin + ((1.05 - a) x its queue + 1) x length); the
   speed v + dv + 0.5 e when too close, v + dv + its acceleration + 0.25 e otherwise, eased toward v + 10 as the other car
   is offset (|y| past 1.5 m); never a braking harder than twice the coasting deceleration off branch 1 (+0x5988); onto A;
   in its state 8 the car counts the queue it is in. The
   held-up counter (shared with the gap keeping's continuity, as in the game) runs while the ceiling holds the car.
   Then the draft: the target changes when another car scores AIDraftStickiness more (1.5 v - the gap beyond a length);
   racing, past the line lock, a car within 20 m becomes the target if the draft works; the target within 25 m keeps it
   (refreshed 0.5 s) unless it is clearly slower (pace x 0.94 above its own, under 15 m) or pits: then, if it pits or a
   car is right behind me, a line change away from the nearest line (0.0075, held 20 s, no other change for 10 s). */
static void multi_follow(Bot *b, Opp *r, Near *o, const Bot *ob, Near *nb, int n, int q_o, float dvp, float phi, float Lo, float dc,
                         float lam, const TrackPoint *me, float clock, float dt) {
    float a = b->aggr, v = b->speed, m = r->mode == 2 ? -0.15f : relax_of(b) * phi, e, vs, w;
    int who = o->who >= 0 ? o->who : PL_ID, racing;
    e = o->d - (m + ((1.05f - a) * (float)q_o + 1.0f) * Lo);
    vs = e <= 0 ? v + dvp + 0.5f * e : v + dvp + o->acc + 0.25f * e;
    w = 0.6667f * sim_fmaxf(0, fabsf(o->y) - 1.5f);
    if (w > 1.0f) w = 1.0f;
    vs = w * (v + 10.0f) + (1.0f - w) * vs;
    if (me->branch != 1) {
        float coast = PT->ok && PT->m > 1.0f ? PT->kt * v * v / PT->m : 0.05f;
        if (vs < v - 2.0f * sim_fmaxf(0.05f, coast) * dt) vs = v - 2.0f * sim_fmaxf(0.05f, coast) * dt;
    }
    if (bot_state8(b) && vs < v && b->queue < q_o + 1) b->queue = q_o + 1;
    lower_cap(&b->cap_a, vs);
    if (vs - v < 0.5f * sim_fmaxf(b->a_m, 0.1f)) r->adv_cont += dt;
    else r->adv_cont -= dt;
    if (o->who < 0) {
        b->pl_lat[b->pl_lat_i & 3] = o->lat - o->p.dry;
        b->pl_lat_i++;
    }
    /* Target change: another car that scores AIDraftStickiness more. */
    if (b->draft >= 0 && b->draft != who && clock > b->draft_lock && o->d < 20.0f) {
        const Opp *c = &b->opp[b->draft];
        float den = sim_fmaxf(1.0f, Lo - 1.0f);
        float sr = 1.5f * o->v_o - sim_fmaxf(0, o->d - Lo) / den, sc = 1.5f * c->last_v - sim_fmaxf(0, c->last_d - Lo) / den;
        if (sr > sc + g_draft_stick) {
            b->draft = -1;
            b->draft_lock = clock + 2.5f;
        }
    }
    racing = b->state == ST_TRACK && !b->yel && !b->form && !b->keep_file && !b->want_pit;
    if (!racing || clock <= b->line_lock) return;
    if (b->draft < 0 && o->d < 20.0f) {
        if (draft_try(b, o, dc, clock, dt)) {
            b->draft = who;
            r->adv_cont = 0;
            r->mode = game_rand() % 100 == 0 ? 2 : 1;
            if (o->who < 0) {
                int k;
                for (k = 0; k < 4; k++) b->pl_lat[k] = o->lat - o->p.dry;
            }
            b->draft_until = clock + 0.5f;
        }
    } else if (b->draft == who && o->d < 25.0f) {
        int slow = ob && b->pace_now * 0.94f > ob->pace_now && o->d < 15.0f, pits = ob && bot_state8(ob);
        b->draft_until = clock + 0.5f;
        if (!slow && !pits) {
            if (!draft_try(b, o, dc, clock, dt)) b->draft = -1;
        } else {
            int behind = 0, k;
            /* Each of the five slots' last measure, whatever it holds now. */
            for (k = 0; k < 5; k++) {
                if (b->sl_d[k] < -5.0f && fabsf(b->sl_y[k]) < 2.0f) behind = 1;
            }
            (void)nb;
            (void)n;
            if (pits || behind) {
                int nm = nearest_mode(me, lam), tgt = 0;
                if (nm == 7 || nm == 10) tgt = 9;
                else if (nm == 9) tgt = 7;
                else if (nm == 8) tgt = clock > b->side_lo ? 7 : (clock > b->side_hi ? 9 : 0);
                if (tgt && line_ask(b, tgt, 0.0075f, 0, 20.0f)) b->line_lock = clock + 10.0f;
            }
        }
    }
}

/* One car's traffic step: the car, what the tick gives it, and what the step measures of it before its neighbours. */
typedef struct TrafficSelf {
    Bot *b;
    AiVeh *av;               /* its vehicle */
    int self;
    const float *player;
    float player_speed, clock, dt;
    float a, v;              /* its aggression and its speed */
    float lam, lamL;         /* its latitude, and that latitude off its waypoint's dry line */
    float dc;                /* the aimed waypoint's dry latitude: the bounds go back to that frame */
    float relax;             /* how far a neighbour stays alongside (relax_of) */
    int no_pass;             /* a caution pending with the order frozen */
    int lane8, st8;          /* its state 8 on the pit branch, its state 8 */
    int approach, inlane;    /* the approach of its stall, its waypoint on the pit branch */
    TrackPoint me;           /* its waypoint */
    Near nb[5];              /* its neighbours, n of them */
    int n;
} TrafficSelf;

/* One neighbour as the traffic step sees it. */
typedef struct TrafficOther {
    Near *o;
    Opp *r;                  /* what the car remembers of it */
    const Bot *ob;           /* the AI car, or 0 for the player's */
    float W, Lo;             /* the mean of the two widths, its length */
    float C, Cs;             /* the lateral room to pass it, and its shorter form */
    float olatL, dlam;       /* its latitude off its line, and from mine */
    int rel;                 /* its place: 0 alongside with d above 0, 1 alongside with d 0 or less, 2 ahead, 3 behind */
    int partner;             /* my partner under a pending caution */
    int q_o;                 /* its place in the caution's queue */
    /* Ahead: the gap to close, the speed difference, the speed to pass it at and its least, its predicted latitude and
       from mine, a candidate to pass it. */
    float de, dvp, vc, K, olatLp, dlamP;
    int cand;
} TrafficOther;

/* The step's start: the ceilings and the bounds reset, the pit lane's own traffic for a car not on the track (1, the
   step is over), the bounds held from the last tick, the car's latitude and its neighbours. */
static int traffic_begin(TrafficSelf *ts) {
    Bot *b = ts->b;
    TrackPoint pc;
    int k;
    ts->a = b->aggr;
    ts->v = b->speed;
    ts->no_pass = g_ai_yel.state == 1 && g_ai_yel.freeze;
    ts->lane8 = lane_state8(b);
    ts->st8 = bot_state8(b);
    /* Past the XPITOUT line, still on the pit branch: the game's state 6, the track's pack. */
    int lane6 = b->state == ST_PIT && b->lane_out;
    b->cap_a = 500.0f;
    b->cap_b = 999999.0f;
    b->queue = 0;
    b->care_on = 0;
    /* The ceilings' floor 0.9 Vp all through the state 8: on the track and on the pit branch until the XPITIN line; 5
       m/s otherwise (the lane's state 9 included). */
    g_cap_floor = ((b->state == ST_TRACK && b->want_pit) || ts->lane8) && 0.9f * g_pit_ms > 5.0f ? 0.9f * g_pit_ms : 5.0f;
    /* The state 8 on the track (or without a stall) writes 4 into +0x5880 at each tick. */
    if ((b->state == ST_TRACK && ts->st8) || (ts->lane8 && ts->st8 && b->stop_wp < 0)) b->relax4 = 1;
    ts->relax = relax_of(b);
    b->bound_n = 0;
    b->sigma_tick = 0;
    b->o1_lo = -1.0e6f;
    b->o1_hi = 1.0e6f;
    if (ts->clock > b->sigma_until) b->sigma = 0;
    /* Several lines: the free lateral gaps start at 99999 m each tick, the last tick's kept (spec_peloton 4.4). */
    for (k = 0; k < 2; k++) {
        b->gap_av_prev[k] = b->gap_av[k];
        b->gap_ar_prev[k] = b->gap_ar[k];
        b->gap_av[k] = b->gap_ar[k] = 99999.0f;
    }
    /* A car from the track on the pit branch before the XPITIN line is the game's state 8: the track's peloton (below),
       not the lane's file (pit_file, state 9). Past the XPITOUT line the car is in the game's state 6 (or the caution's
       21) until its branch meets the main loop: the track's peloton too (the traffic block runs for every car in those
       states, whatever its branch), its overtaking speed V_c x 0.75 on branch 1. */
    /* No caution pending: no partner (every tick, after the pack; nothing reads it before the next pack). */
    if (g_ai_yel.state != 1) b->partner = 0;
    if ((b->state != ST_TRACK && !ts->lane8 && !lane6) || b->rec != REC_NONE || b->retired || b->wp < 0 || !wp_line(b->wp, &ts->me)) {
        b->lo_b = -1.0e6f;
        b->hi_b = 1.0e6f;
        b->rmin = b->bmin = -1.0e6f;
        b->rmax = b->bmax = 1.0e6f;
        b->band_lo_e = -1.0e6f;
        b->band_hi_e = 1.0e6f;
        b->lo_prev = b->lo_b;
        b->hi_prev = b->hi_b;
        if (b->state == ST_PIT && pit_limited(b) && b->rec == REC_NONE && !b->retired && b->wp >= 0 && wp_line(b->wp, &ts->me) &&
            ts->me.branch == 1) {
            pit_file(b, ts->self, ts->player, ts->player_speed, &ts->me, ts->clock, ts->dt);
            if (port_on(PORT_AI_CAREFUL_IN_LANE)) lane_care(b, ts->self, ts->player, &ts->me);
        }
        return 1;
    }
    /* The lane's two flags of the peloton: the approach of my stall (+0x57A0, from the pit branch's first waypoint on,
       going in) and my current waypoint on branch 1 (+0x5988). */
    ts->approach = ts->lane8;
    ts->inlane = ts->me.branch == 1;
    /* Latitudes here are line latitudes (from each waypoint's line point); bounds go back to the aimed
       waypoint's frame with its dry latitude. */
    ts->dc = (b->aim_ok && wp_line(b->aim_wp, &pc)) ? pc.dry : ts->me.dry;
    aim_bounds(b);
    /* Bounds held from the last tick (0.1 m looser) while a car is alongside on that side; held bounds that
       crossed meet at their middle. */
    if (ts->clock < b->side_lo && ts->clock < b->side_hi && b->hi_prev < b->lo_prev) b->lo_prev = b->hi_prev = 0.5f * (b->hi_prev + b->lo_prev);
    if (ts->clock < b->side_lo) raise_lo(b, b->lo_prev + ts->dc);
    if (ts->clock < b->side_hi) lower_hi(b, b->hi_prev + ts->dc);
    ts->lam = car_lat(b, &ts->me);
    ts->lamL = ts->lam - ts->me.dry;
    ts->n = gather_near(b, ts->self, ts->player, ts->player_speed, ts->nb);
    near_geom(b, ts->nb, ts->n);
    return 0;
}

/* The modes of the formations and of the caution: their own rules for the cars ahead, and no other traffic rule. */
static void traffic_queue(TrafficSelf *ts) {
    Bot *b = ts->b;
    AiVeh *const av = ts->av;
    int k;
    /* The modes of the formations and of the caution (spec_peloton 4.2, 4.13): a car ahead
       heading for the pits still makes the outside line preferred for 90 s; then nothing more before a standing
       start (24, 25), and for the rolling formation (17), the pits asked under a caution (14) and the queue (21, 22)
       the anti-contact rule alone, for a car ahead that overlaps (|y| under 1.1 x the mean of the two widths):
       - the gap behind it toward B (margin 2 m, lateral weight 1);
       - in the queue, the first file's mode (22) when it is in the second file and after me in the queue's order,
         or, without ultracarefulyellow, when its A is under 0.6 x mine (the mode's) while I run faster than B;
       - when it closes faster than 1.5 m/s with the contact in less than 2 s, 3 m kept from it on its side. */
    int ac = b->form == 17 || b->yel == 14 || b->yel == 21 || b->yel == 22, q_me = queue_index(ts->self);
    for (k = 0; k < ts->n; k++) {
        Near *o = &ts->nb[k];
        Opp *r = &b->opp[o->who >= 0 ? o->who : PL_ID];
        const Bot *ob = o->who >= 0 ? &g_bot[o->who] : 0;
        int e = o->who >= 0 ? o->who : FORM_PLAYER;
        if (o->wp < 0) continue;
        {
            TrackPoint q;
            float sx = 0, sz = -1, sl;
            if (o->p.next >= 0 && wp_line(o->p.next, &q)) {
                sx = q.x - o->p.x;
                sz = q.z - o->p.z;
                sl = sqrtf(sx * sx + sz * sz);
                if (sl > 1.0e-3f) {
                    sx /= sl;
                    sz /= sl;
                }
            }
            o->v_o = o->vel[0] * sx + o->vel[2] * sz;
        }
        /* A slot whose car was more than 7 m behind at its last measure and that is slower now is left out (the
           slot's own d, whichever car it held then). */
        if (o->d_prev < -7.0f && o->dvh < 0) continue;
        if (ob && bot_state8(ob)) {
            b->pref = 9;
            b->pref_next = ts->clock + 90.0f;
        }
        if (!ac) continue;
        if (!(o->d > 0 && fabsf(o->y) < 0.55f * (av->wid + veh_of(ob)->wid))) continue;
        keep_gap(b, r, o, ob ? ob->queue : 0, o->v_o - ts->v, 2.0f, 1.0f, &b->cap_b, ts->clock, ts->dt);
        {
            /* The other's A: its last tick's; the player's car, 500 unless the AI drove it (reset with the
               session). Mode 22 replaces the mode the car had: a car of the rolling formation leaves it (22, then 7
               at its next tick: no caution), a car going to the pits under the caution loses that mode (its way to
               the lane stays: want_pit). */
            float ao = ob ? ob->cap_a : (g_bot[PL_ID].car ? g_bot[PL_ID].cap_a : 500.0f);
            if ((queue_index(e) > q_me && file_index(e, 1) >= 0) || (!g_ucy && 0.6f * b->a_mode > ao && ts->v > b->cap_b)) {
                if (b->form == 17) {
                    b->form = 0;
                    b->left_form = 1;
                }
                b->yel = 22;
            }
        }
        if (o->dvh < -1.5f && o->d / -o->dvh < 2.0f) {
            if (o->y >= 0) lower_hi(b, ts->lamL + o->y - 3.0f + ts->dc);
            else raise_lo(b, ts->lamL + o->y + 3.0f + ts->dc);
        }
    }
    ts->n = 0;
}

/* A neighbour alongside, its nose ahead of mine (rel 0) or behind it (rel 1). */
static void other_alongside(TrafficSelf *ts, TrafficOther *ot) {
    Bot *b = ts->b;
    Near *o = ot->o;
    Opp *r = ot->r;
    const Bot *ob = ot->ob;
    /* Alongside. Nose behind: the gap across counted no farther than its place y (the gap to its line held to
       y: the smaller on its side); no more than 10 m/s past it and 1.25 x that gap, where my latitude plus the
       gap is on its road. The side is the one of y; inside the band 0.5 W .. 2.75 W of the gap (nose behind) or
       of y (nose ahead), the timer of that side, and with one line the bound at the other's latitude less
       (more) the share rho of my free half road on the other side x C, the offset never aimed past it. Nose
       ahead, on the high side wherever it is and on the low side inside the band: no room left for that bound
       in the far band, drop back behind it. */
    float side = o->y;
    if (ot->rel == 1) side = ot->dlam >= 0 ? (ot->dlam >= o->y ? o->y : ot->dlam) : (ot->dlam <= o->y ? o->y : ot->dlam);
    r->beside = 1;
    /* Alongside with my nose ahead, with the approach of my stall or my partner: gap keeping on A, margin 2 m;
       with my nose behind, my partner without the approach. */
    if (ot->rel == 0 && (ts->approach || ot->partner)) keep_gap(b, r, o, ot->q_o, o->dvh, 2.0f, imposed_weight(ob), &b->cap_a, ts->clock, ts->dt);
    if (ot->rel == 1 && ot->partner && !ts->approach) keep_gap(b, r, o, ot->q_o, o->dvh, 2.0f, imposed_weight(ob), &b->cap_a, ts->clock, ts->dt);
    if (ot->rel == 1 && near_onroad(o, ts->lamL + side)) lower_cap(&b->cap_a, 1.25f * fabsf(side) + o->dvh + ts->v + 10.0f);
    if (o->y >= 0) {
        float x = ot->olatL - b->rho_lo * ot->C;
        if (ot->rel == 0 && x + ts->dc < b->rmin) lower_cap(&b->cap_a, o->v_o - 0.2f);
        if (side > 0.5f * ot->W && 2.75f * ot->W > side) {
            float cap_o1 = o->y + ts->lamL - (b->lam_line - ts->dc);
            b->side_hi = sim_fmaxf(ts->clock + 1.0f, (ob ? ob->side_hi : 0) + 1.0f);
            /* One line: the bound; two: the inside line, forced, held 5 s; more: one line in from the nearest. */
            if (g_lines <= 1) {
                lower_hi(b, x + ts->dc);
            } else if (g_lines == 2) {
                line_ask(b, 7, 0.005f, 1, 5.0f);
            } else {
                int nm = nearest_mode(&ts->me, ts->lam);
                if (nm == 9 && b->line > 7) line_ask(b, 7, 0.0075f, 0, 20.0f);
                else if (nm == 10 && b->line > 9) line_ask(b, 9, 0.0075f, 0, 20.0f);
            }
            if (cap_o1 < b->o1_hi) b->o1_hi = cap_o1;
        }
    } else if (side < -0.5f * ot->W && -2.75f * ot->W < side) {
        float x = ot->olatL + b->rho_hi * ot->C, cap_o1 = o->y + ts->lamL - (b->lam_line - ts->dc);
        b->side_lo = sim_fmaxf(ts->clock + 1.0f, (ob ? ob->side_lo : 0) + 1.0f);
        if (ot->rel == 0 && x + ts->dc > b->rmax) lower_cap(&b->cap_a, o->v_o - 0.2f);
        if (g_lines <= 1) {
            raise_lo(b, x + ts->dc);
        } else if (g_lines == 2) {
            line_ask(b, 9, 0.005f, 1, 5.0f);
        } else {
            int nm = nearest_mode(&ts->me, ts->lam);
            if (nm == 7 && b->line < 9) line_ask(b, 9, 0.0075f, 0, 20.0f);
            else if (nm == 9 && b->line < 10) line_ask(b, 10, 0.0075f, 0, 20.0f);
        }
        if (cap_o1 > b->o1_lo) b->o1_lo = cap_o1;
    }
}

/* A neighbour ahead: the gap kept on B with the approach of my stall or my partner, then whether I am a candidate to
   pass it and the speed I would pass it at; 1 when the decision is to be taken again. */
static int ahead_measure(TrafficSelf *ts, TrafficOther *ot) {
    Bot *b = ts->b;
    AiVeh *const av = ts->av;
    Near *o = ot->o;
    Opp *r = ot->r;
    const Bot *ob = ot->ob;
    float prof;
    ot->de = o->d - 0.6f * ts->a * ot->Lo;
    ot->dvp = o->v_o - ts->v;
    ot->K = 1.0f;
    ot->olatLp = ot->olatL;
    /* With the approach of my stall (on the pit branch, state 8 before the XPITIN line): gap keeping on B,
       margin 2 m, before the decision, on the slot's speed difference along my heading; lateral weight 2 when
       the other has an imposed latitude (it turns into its stall), else 0; the same with my partner under a
       pending caution. */
    if (ts->approach || ot->partner) keep_gap(b, r, o, ot->q_o, o->dvh, 2.0f, imposed_weight(ob), &b->cap_b, ts->clock, ts->dt);
    /* Candidate (manual, "AI: the neighbour slots, the overtaking candidate and the opportunity's
       cancellation"): my maximum power over mass (the field +14332 of the last build of my tables; F) above
       1/0.96 of the other's, with K = 2 F / F_o - 1; or above 1/0.99 of it with my pace above 1/0.92 of its
       own; an open opportunity (K = 5); the player's car (whoever drives it) slower along its track than its
       expected speed; never with the planner's margin under 5 m/s, never when closing at under -0.1 m/s. */
    {
        float F = ai_power_weight(ts->self == PL_ID ? -1 : ts->self), Fo = ai_power_weight(near_is_pl(o) ? -1 : o->who);
        ot->cand = 0.96f * F > Fo;
        ot->K = 2.0f * (F / Fo) - 1.0f;
        if (0.99f * F > Fo && 0.92f * b->pace_now > o->pace) ot->cand = 1;
    }
    if (ts->clock < r->chance) {
        ot->cand = 1;
        ot->K = 5.0f;
    }
    if (near_is_pl(o) && o->v_o < g_pl_ep) ot->cand = 1;
    if (b->margin_h < 5.0f) ot->cand = 0;
    prof = (av->walk_v && o->wp < g_geo_n) ? av->walk_v[o->wp] : ((o->wp < av->lim_n && av->lim) ? av->lim[o->wp] : av->top);
    ot->vc = 0.5f * (sim_fminf(prof + b->margin_h, ts->v) + ts->v) - o->v_o;
    if (ts->st8) ot->vc = ot->vc - 3.0f > 0 ? ot->vc - 3.0f : 0;
    /* With several driving lines, a quarter of the drag the wake takes away (drafting). */
    if (g_lines > 1 && ot->vc > 0.0001f) ot->vc -= 0.25f * drafting(b, PT);
    if (ot->vc < -0.1f) ot->cand = 0;
    if (ot->vc > 0.001f && ot->de / ot->vc < 1.0f) ot->olatLp += ot->de / ot->vc * o->lat_dot;
    ot->dlamP = ot->olatLp - ts->lamL;
    int decide = r->act_until < 0 || (r->act == 16 && (ot->cand || ot->dvp < 0)) || r->act == 0 || r->act == 5;
    return decide;
}

/* The decision on a neighbour ahead: pass it on the high side, on the low side, or follow it, from the room each
   side leaves and the time the move takes. */
static void ahead_decide(TrafficSelf *ts, TrafficOther *ot) {
    Bot *b = ts->b;
    AiVeh *const av = ts->av;
    Near *o = ot->o;
    Opp *r = ot->r;
    const Bot *ob = ot->ob;
    float V;
    float s_lo, s_hi, lat_lo, lat_hi, tau_lo, tau_hi, rat_lo, rat_hi, use, uw[4];
    int j, ok_lo, ok_hi;
    /* The tyres' use s: the larger of the front and the rear pair's mean demand u at the car's last pass,
       as the tick writes them before the walk (+0x3E7C, +0x3E80; the traffic block reads them, spec_peloton
       4.7 point 10). */
    phys_wheel_use(uw);
    use = sim_fmaxf(0.5f * (uw[0] + uw[1]), 0.5f * (uw[2] + uw[3]));
    /* The restraint on the stored advantage, with a braking in sight of the planner: its last step of the
       limit under -15 m/s or its braking point (+0x3EE0, +0x56DC). */
    if (ot->vc > 0 && r->adv_max > 0.1f && (b->walk_dl < -15.0 || b->brk_on)) ot->vc = 0.5f * (ot->vc + sim_fminf(r->adv_max, b->margin_h));
    /* In the state 6 on branch 1 (+0x5988, the current waypoint's branch): x 0.75 (spec_peloton 4.7 point
       3). */
    if (ts->inlane && !ts->st8 && !b->form && b->yel == 0) ot->vc *= 0.75f;
    lat_lo = sim_fminf(ot->olatLp - ot->C, ts->lamL);
    lat_hi = sim_fmaxf(ot->olatLp + ot->C, ts->lamL);
    /* 550 m with the other off its road at its predicted latitude. */
    s_lo = near_onroad(o, ot->olatLp) ? free_ahead(b->wp, lat_lo) : 550.0f;
    s_hi = near_onroad(o, ot->olatLp) ? free_ahead(b->wp, lat_hi) : 550.0f;
    /* A car beside me (|d| under my length) on that side, nearer than the move, closes the side: each other
       slot's last measure, whatever the slot holds now. */
    for (j = 0; j < 5; j++) {
        if (j == o->slot || fabsf(b->sl_d[j]) >= av->len) continue;
        if (b->sl_y[j] < 0 && lat_lo - ts->lamL < b->sl_y[j]) s_lo = 0;
        if (b->sl_y[j] > 0 && lat_hi - ts->lamL > b->sl_y[j]) s_hi = 0;
    }
    if (ob) {
        s_lo -= 75.0f * sim_fmaxf(0, ob->side_lo - ts->clock);
        s_hi -= 75.0f * sim_fmaxf(0, ob->side_hi - ts->clock);
    }
    if (ot->dlamP < 0) s_lo *= 1.0f - 0.2222f * sim_fminf(-ot->dlamP, 4.5f);
    if (ot->dlamP > 0) s_hi *= 1.0f - 0.2222f * sim_fminf(ot->dlamP, 4.5f);
    use = use > 1.0f ? 1.0f : use;
    s_lo *= sim_fmaxf(0, 1.0f - use);
    s_hi *= sim_fmaxf(0, 1.0f - use);
    /* One line: the corner indicator of the last braking walk (+0x3ED8, double). */
    if (g_lines <= 1) {
        if (b->bend_all < -(double)0.05f) s_hi *= 0.4f;
        if (b->bend_all > (double)0.05f) s_lo *= 0.4f;
    }
    if (ts->clock < b->side_lo && ot->dlam > -2.0f) s_lo = 0;
    if (ts->clock < b->side_hi && ot->dlam < 2.0f) s_hi = 0;
    V = ot->cand ? (ot->vc > ot->K ? ot->vc : ot->K) : ot->vc;
    if (ob && (ts->clock < ob->side_lo || ts->clock < ob->side_hi)) {
        s_lo *= 0.5f;
        s_hi *= 0.5f;
    }
    if (ts->approach && ts->inlane) {
        /* In the lane with the approach of my stall (state 8 on branch 1; the state 9 has its file,
           pit_file): a quarter of each score, then 1000 off the stall's side (the high one when its
           latitude off the lane is 0 or more), or 400 off both without a stall. */
        TrackPoint sw;
        s_lo *= 0.25f;
        s_hi *= 0.25f;
        if (b->stop_wp >= 0 && wp_line(b->stop_wp, &sw)) {
            if (point_lat(&sw, b->stall) >= 0) s_hi -= 1000.0f;
            else s_lo -= 1000.0f;
        } else {
            s_lo -= 400.0f;
            s_hi -= 400.0f;
        }
    }
    ok_lo = ok_hi = 0;
    if (V > 0.001f) {
        tau_hi = (sim_fmaxf(0, ot->dlam + ot->Cs) + ot->de) / V;
        rat_hi = s_hi / sim_fmaxf(0.001f, ts->v - ot->dlam);
        tau_lo = (sim_fmaxf(0, ot->Cs - ot->dlam) + ot->de) / V;
        rat_lo = s_lo / sim_fmaxf(0.001f, ts->v + ot->dlam);
        ok_hi = tau_hi > 0 && tau_hi < 3.5f && s_hi > 10.0f && rat_hi > tau_hi;
        ok_lo = tau_lo > 0 && tau_lo < 3.5f && s_lo > 0 && rat_lo > tau_lo;
    }
    (void)ot->dlamP;
    if (ok_hi && (!ok_lo || s_hi >= s_lo)) {
        r->act = 1;
        r->act_until = ts->clock + 5.0f * ts->a;
    } else if (ok_lo) {
        r->act = 2;
        r->act_until = ts->clock + 5.0f * ts->a;
    } else {
        r->act = 16;
        r->act_until = ts->clock + 1.0f;
    }
}

/* Passing a neighbour ahead: my side, the ceiling and the bound that make room, given up when that side has too
   little road left. */
static void ahead_pass(TrafficSelf *ts, TrafficOther *ot) {
    Bot *b = ts->b;
    Near *o = ot->o;
    Opp *r = ot->r;
    const Bot *ob = ot->ob;
    int s = r->act == 1 ? 1 : -1;
    float kl;
    int conflict = ob && ob->sigma_tick == s;
    /* Several lines: an other car that speeds up is looked at again next tick. */
    if (g_lines > 1 && ot->dvp > 1.0f) r->act_until = -1.0f;
    b->sigma = s;
    b->sigma_until = ts->clock + ts->a + 1.0f;
    if (!conflict) b->sigma_tick = s;
    /* Ceiling (when my latitude plus the gap, the other's, is on its road) and bound, also on a conflict,
       then the follow; given up (decided again) when the share of my free half road on that side is under
       0.6. */
    kl = s < 0 ? sim_fmaxf(0, ot->dlam / ot->C) : sim_fmaxf(0, -ot->dlam / ot->C);
    if (near_onroad(o, ot->olatL)) {
        if (o->d <= ot->Lo * (1.0f - 0.5f * ot->dvp)) lower_cap(&b->cap_b, o->v_o + 1.0f + kl * ((s < 0 ? 0.5f * o->d : o->d) + 10.0f));
        else lower_cap(&b->cap_b, o->v_o + sim_fmaxf(10.0f, 0.5f * o->d));
    }
    if (conflict) {
        r->act = 16;
        r->act_until = ts->clock + 1.0f;
    }
    {
        int moved = s < 0 ? lower_hi(b, ot->olatL - ot->C + ts->dc) : raise_lo(b, ot->olatL + ot->C + ts->dc);
        if (s < 0 ? b->rho_lo < 0.6f : b->rho_hi < 0.6f) r->act_until = -1.0f;
        if (moved) b->bound_n++;
    }
}

/* Following a neighbour ahead: its gap kept, at a distance that grows with my speed. */
static void ahead_follow(TrafficSelf *ts, TrafficOther *ot) {
    Bot *b = ts->b;
    AiVeh *const av = ts->av;
    Near *o = ot->o;
    Opp *r = ot->r;
    const Bot *ob = ot->ob;
    float vt = av->vmin > 1.0f ? av->vmin : 1.0f, phi = (ts->v - 0.5f * vt) / (1.5f * vt);
    if (phi < 0) phi = 0;
    if (phi > 1.0f) phi = 1.0f;
    r->chance = -1.0f;
    if (g_lines <= 1) keep_gap(b, r, o, ot->q_o, ot->dvp, ts->relax * phi, (ts->no_pass && o->v_o > 10.0f) ? 0 : 1.0f, &b->cap_b, ts->clock, ts->dt);
    else multi_follow(b, r, o, ob, ts->nb, ts->n, ot->q_o, ot->dvp, phi, ot->Lo, ts->dc, ts->lam, &ts->me, ts->clock, ts->dt);
}

/* A neighbour ahead: the decision (taken again when due), the follow under a caution or in a draft, then the pass or
   the follow. */
static void other_ahead(TrafficSelf *ts, TrafficOther *ot) {
    Bot *b = ts->b;
    Near *o = ot->o;
    Opp *r = ot->r;
    const Bot *ob = ot->ob;
    if (ahead_measure(ts, ot)) ahead_decide(ts, ot);
    /* Under a pending caution with the order frozen, a car ahead above 10 m/s is followed, never passed (the
       queue's own modes never come here: the anti-contact rule above). */
    if (ts->no_pass && o->v_o > 10.0f) {
        r->act = 16;
        r->act_until = ts->clock + 1.0f;
    }
    /* Several lines: an AI car not much slower and straight ahead is followed (the draft passes it). */
    if (g_lines > 1 && ob && !ot->cand && b->pace_now > ob->pace_now && fabsf(o->y) < 2.0f) {
        r->act = 16;
        r->act_until = ts->clock + 1.0f;
    }
    if (r->act == 1 || r->act == 2) ahead_pass(ts, ot);
    if (r->act == 16) ahead_follow(ts, ot);
}
/* One neighbour of the car: where it is and how fast it closes, its place relative to mine (behind, alongside or
   ahead), then the rule of that place. */
static void traffic_other(TrafficSelf *ts, Near *o) {
    Bot *b = ts->b;
    AiVeh *const av = ts->av;
    TrafficOther other, *ot = &other;
    Opp *r = &b->opp[o->who >= 0 ? o->who : PL_ID];
    const Bot *ob = o->who >= 0 ? &g_bot[o->who] : 0;
    float g, D, kk, sl, oh, mh;
    int beside0, nb_o;
    ot->o = o;
    ot->r = r;
    ot->ob = ob;
    /* The other's own length and the mean of the two widths (its 0x3ECC, 0x3ED0). */
    ot->W = 0.5f * (av->wid + near_veh(o)->wid);
    ot->Lo = near_veh(o)->len;
    nb_o = ob ? ob->bound_n : 0;
    ot->q_o = ob ? ob->queue : 0;
    if (o->wp < 0) return;
    o->lat = point_lat(&o->p, o->pos);
    ot->olatL = o->lat - o->p.dry;
    {
        TrackPoint q;
        float sx = 0, sz = -1;
        if (o->p.next >= 0 && wp_line(o->p.next, &q)) {
            sx = q.x - o->p.x;
            sz = q.z - o->p.z;
            sl = sqrtf(sx * sx + sz * sz);
            if (sl > 1.0e-3f) { sx /= sl; sz /= sl; }
        }
        o->v_o = o->vel[0] * sx + o->vel[2] * sz;
        if (ts->st8) {
            /* In my state 8 the other's speed along its waypoint is taken one second ahead: its velocity plus its
               physics' acceleration (predicted over 1 s). */
            const float *ac = ob ? ob->acc : g_pl_gacc;
            o->v_o += ac[0] * sx + ac[2] * sz;
        }
        oh = sim_atan2f(-sx, -sz);
    }
    o->lat_dot = o->vel[0] * o->p.px + o->vel[2] * o->p.pz;
    /* A slot whose car was more than 7 m behind at its last measure and that is slower now is left out (the slot's
       own d, whichever car it held then). */
    if (o->d_prev < -7.0f && o->dvh < 0) return;
    /* What it remembers of the other: its speed and its distance (R.v_o, R.d; taken before the window). */
    r->last_d = o->d;
    r->last_v = o->v_o;
    /* Interest window along the lap. */
    g = o->p.along - ts->me.along;
    {
        float lap = track_lap_length();
        if (lap > 1.0f) {
            if (g > 0.5f * lap) g -= lap;
            if (g < -0.5f * lap) g += lap;
        }
    }
    if (g >= 0) {
        /* Less the distance the step counts from the waypoint last passed (0x586C, g of the slot: from the car's
           point R). */
        float qx = b->ref[0] - b->pass_q[0], qy = b->ref[1] - b->pass_q[1], qz = b->ref[2] - b->pass_q[2];
        g -= sqrtf(qx * qx + qy * qy + qz * qz);
        if (g < 0) g = 0;
    }
    kk = (125.0f - g) * ts->v * 0.00056f;
    if (kk < 1.0f) kk = 1.0f;
    D = kk * (1.0f - 1.3f * (o->v_o - ts->v)) * (2.0f - ts->a) + 2.0f * (float)nb_o + 0.15f * ts->v + 5.0f * (2.0f - ts->a);
    if (D < 20.0f - 10.0f * ts->a) D = 20.0f - 10.0f * ts->a;
    if (g > 1.75f * D) return;
    mh = track_heading(&ts->me);
    if (fabsf(wrap_pi(oh - mh)) > 0.8f) return;
    if (!near_onroad(o, ot->olatL)) return;
    ot->C = 1.5f * ot->W + 1.0f - ts->a + 10.0f * wp_curv(o->wp);
    ot->Cs = 1.5f * ot->W - ts->a;
    ot->dlam = ot->olatL - ts->lamL;
    /* Place relative to me; the player's car (whoever drives it) is behind while its nose is less than 0.8 a of my
       length behind mine. */
    if (o->d <= -av->len) ot->rel = 3;
    else if (o->d <= 0) ot->rel = (near_is_pl(o) && o->d >= -0.8f * ts->a * av->len) ? 3 : 1;
    else if (o->d <= ot->Lo && fabsf(o->y) >= 0.6f * ot->W) ot->rel = 0;
    else ot->rel = 2;
    /* Seen alongside at an earlier tick (the flag is set below, alongside): no more past 0x5880 + its length; the
       side timers from that flag as it was, this tick's clearing too. */
    beside0 = r->beside;
    if (r->beside && fabsf(o->d) > ts->relax + ot->Lo) r->beside = 0;
    if (g_lines > 1) {
        /* Free lateral gaps ahead and behind on each side, from the cars 0.75 W .. 7 m to the side. */
        if (fabsf(o->y) > 0.75f * ot->W && fabsf(o->y) < 7.0f && fabsf(o->y) > 0.5f) {
            int sd = o->y > 0 ? 1 : 0;
            if (o->d > 0) b->gap_av[sd] = sim_fminf(b->gap_av[sd], o->d <= ot->Lo ? 0 : o->d - ot->Lo);
            else b->gap_ar[sd] = sim_fminf(b->gap_ar[sd], o->d >= -av->len ? 0 : -av->len - o->d);
        }
        /* A car heading for the pits (its state 8, on the track or on the pit branch): the outside line is preferred
           for 90 s (spec_peloton 4.2). */
        if (ob && bot_state8(ob) && !ts->st8) {
            b->pref = 9;
            b->pref_next = ts->clock + 90.0f;
        }
    }
    if (beside0) {
        float olo = ob ? ob->side_lo : 0, ohi = ob ? ob->side_hi : 0;
        if (o->y > 0.25f * ot->W && o->y < 2.75f * ot->W) b->side_hi = sim_fmaxf(ts->clock + 1.0f, ohi + 1.0f);
        if (o->y < -0.25f * ot->W && o->y > -2.75f * ot->W) b->side_lo = sim_fmaxf(ts->clock + 1.0f, olo + 1.0f);
    }
    /* The partner under a pending caution (0x5ACC): while a caution with the order frozen is pending, the first car
       met ahead or alongside with my nose ahead becomes my partner, kept until no caution is pending; its gap is
       kept with a 2 m margin whatever our places: on B while it is ahead (as the approach of my stall), on A while
       it is alongside or behind (behind: also off the pit branch only, 0x5988), so a car that got past its partner
       drops back behind it. */
    ot->partner = b->partner == (o->who >= 0 ? o->who : PL_ID) + 1;
    if ((ot->rel == 0 || ot->rel == 2) && g_ai_yel.state == 1 && g_ai_yel.freeze && !b->partner) {
        b->partner = (o->who >= 0 ? o->who : PL_ID) + 1;
        ot->partner = 1;
    }
    if (ot->rel == 3) {
        if (ot->partner && !ts->inlane) keep_gap(b, r, o, ot->q_o, o->dvh, 2.0f, imposed_weight(ob), &b->cap_a, ts->clock, ts->dt);
        r->act = 5;
        r->act_until = -1.0f;
        return;
    }
    if (ot->rel == 0 || ot->rel == 1) {
        other_alongside(ts, ot);
        return;
    }
    other_ahead(ts, ot);
}


/* One step of traffic for a car on the track. Resets the ceilings and bounds, then reacts to each
   neighbour by its place: behind, alongside (nose ahead or behind), or ahead. */
void traffic_step(Bot *b, int self, const float *player, float player_speed, float clock, float dt) {
    TrafficSelf ts;
    int k;
    ts.b = b;
    ts.av = veh_sel(b);
    ts.self = self;
    ts.player = player;
    ts.player_speed = player_speed;
    ts.clock = clock;
    ts.dt = dt;
    if (traffic_begin(&ts)) return;
    if (b->form == 17 || b->form == 24 || b->form == 25 || b->yel == 14 || b->yel == 21 || b->yel == 22) traffic_queue(&ts);
    for (k = 0; k < ts.n; k++) traffic_other(&ts, &ts.nb[k]);
    b->lo_prev = b->lo_b - 0.1f - ts.dc;
    b->hi_prev = b->hi_b + 0.1f - ts.dc;
    /* A draft target not refreshed this tick is forgotten. */
    if (b->draft >= 0 && clock > b->draft_until) b->draft = -1;
    /* ~AI Careful In Pit Lane: on the pit branch going in before the XPITIN line too (the game's state 8 there), where
       the pack's floor is 0.9 Vp. */
    if (ts.lane8 && ts.inlane && port_on(PORT_AI_CAREFUL_IN_LANE)) lane_care(b, self, player, &ts.me);
}
