/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* What the drawing takes of the simulation: the cars visible, the pit crews' views, the cars, pieces and beams
   captured, the pylons and the director, and the cars' and shadows' draws. */
#include "race.h"

#include "ai.h"
#include "apps.h"
#include "cockpit.h"
#include "common.h"
#include "controls.h"
#include "crew.h"
#include "display.h"
#include "fsutil.h"
#include "gamerand.h"
#include "garage.h"
#include "glview.h"
#include "hud.h"
#include "lang.h"
#include "lights.h"
#include "loadbar.h"
#include "net.h"
#include "netreplay.h"
#include "objects.h"
#include "occl.h"
#include "particles.h"
#include "physics.h"
#include "prof.h"
#include "profile.h"
#include "rainfx.h"
#include "replay.h"
#include "scalar.h"
#include "sky.h"
#include "results.h"
#include "season.h"
#include "ffb.h"
#include "rearview.h"
#include "rfm.h"
#include "settings.h"
#include "shadows.h"
#include "simthread.h"
#include "plat.h"
#include "port.h"
#include "sound.h"
#include "spotter.h"
#include "spin.h"
#include "splash.h"
#include "steering.h"
#include "stepin.h"
#include "studio.h"
#include "track.h"
#include "vec3.h"
#include "vfx.h"
#include "water.h"
#include "weather.h"
#include "weather_fx.h"
#include "camera.h"
#include "cinema.h"
#include "pylon.h"
#include "drone.h"

#include <math.h>
#include <stdlib.h>
#include <strings.h>

#include "simmath.h" /* last: the C library's transcendental functions are poisoned after it */

#include "race_internal.h"

void draw_posed(const float pos[3], const float rot[9], const SpinWheels *wheels, int ghost) {
    if (g_x_eye) {
        spin_set_camera(g_x_eye, g_x_target);
    }
    {
        uint64_t t0 = prof_now();
        spin_draw_car(pos, rot, wheels, ghost);
        prof_add(PROF_DRAW_CARS, prof_now() - t0);
        prof_count(PROFC_CARS, 1);
    }
}

/* Cars drawn this frame (spec_perf 3.1), the same for every view: the N nearest to the watched car, N = Max Visible
   Vehicles (+ Extra Visible Vehicles on a trackside camera, 105 at most) x Auto Detail Framerate's f, at least 6.
   Past N: distance to the watched car, the world z of the gap / 4 for a car behind the camera's axis (as read
   in the exe), x 3 for a car parked at its garage, - 5 m for a car drawn last frame; visible below the (N+1)th
   smallest. All are drawn while the field is within N. */
static unsigned char g_ai_vis[GAME_OPPONENTS_MAX], g_ai_was[GAME_OPPONENTS_MAX];
static int g_player_vis = 1, g_player_was = 1;

static float vis_dist(const float p[3], const float cam_dir[3], int was, int parked) {
    float d[3] = {p[0] - g_fpos[0], p[1] - g_fpos[1], p[2] - g_fpos[2]}, r;
    if (d[0] * cam_dir[0] + d[1] * cam_dir[1] + d[2] * cam_dir[2] < 0) d[2] *= 0.25f;
    r = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (parked) r *= 3.0f;
    if (was) r -= 5.0f;
    return r;
}

void select_visible(void) {
    float mx = settings_value("Max Visible Vehicles", 20.0f), ex = settings_value("Extra Visible Vehicles", 105.0f);
    int n = ai_count(), N0, N, total, i, j;
    float d[n + 1], sorted[n + 1], cam_dir[3], thr;
    if (mx < 6.0f) mx = 6.0f;
    if (mx > 105.0f) mx = 105.0f;
    if (ex < 0) ex = 0;
    if (ex > 105.0f) ex = 105.0f;
    N0 = (int)mx;
    if (g_camera == CAM_TRACKSIDE) N0 = (int)sim_fminf(105.0f, mx + ex);
    N = (int)((float)N0 * track_detail_factor());
    if (N < 6) N = 6;
    total = n + 1;
    if (total <= N) {
        for (i = 0; i < n; i++) g_ai_vis[i] = g_ai_was[i] = 1;
        g_player_vis = g_player_was = 1;
        return;
    }
    for (i = 0; i < 3; i++) cam_dir[i] = g_view_valid ? g_view_target[i] - g_view_eye[i] : 0;
    for (i = 0; i < n; i++) {
        float p[3], r[9];
        car_ai_pose(i, p, r);
        d[i] = g_follow_ai == i ? 0 : vis_dist(p, cam_dir, g_ai_was[i], car_ai_parked(i));
    }
    {
        float sp[3], sr[9];
        player_shown(sp, sr);
        d[n] = g_follow_ai < 0 ? 0 : vis_dist(sp, cam_dir, g_player_was, 0);
    }
    memcpy(sorted, d, sizeof(float) * (size_t)(n + 1));
    for (i = 1; i <= n; i++) {
        for (j = i; j > 0 && sorted[j - 1] > sorted[j]; j--) {
            float t = sorted[j];
            sorted[j] = sorted[j - 1];
            sorted[j - 1] = t;
        }
    }
    thr = sorted[N];
    for (i = 0; i < n; i++) g_ai_vis[i] = g_ai_was[i] = (unsigned char)(g_follow_ai == i || d[i] < thr);
    g_player_vis = g_player_was = g_follow_ai < 0 || d[n] < thr;
}

/* An AI car's headlights shown (spec_phares 3, 7): the recorded ones in a replay; else the AI's rule, whose last step
   puts them off while its engine stands still at its place or without its driver (engine speed 0 and within 2 m of its
   garage, or the driver gone, spec_replacements 8.3). */
static int car_ai_head(int i) {
    ReplayView v;
    AiDash d;
    if (rp_view(i, &v)) return v.headlights;
    if (ai_dash(i, &d) && !(d.rpm > 0.0f) && (ai_in_garage(i) || ai_driver_out(i))) wfx_ai_force_off(i);
    return wfx_ai_headlights(i);
}

static int car_ai_reverse(int i) {
    ReplayView v;
    AiDash d;
    if (rp_view(i, &v)) return v.gear < 0;
    return ai_dash(i, &d) && d.gear < 0;
}


DrawnPieces g_dp;

#define CREW_BEHIND_EYE 0.35f /* m behind the driver's eye: where an open-wheeler's fuel man plugs (port's choice) */
#define CREW_SHOULDER 0.25f   /* m under the driver's eye: the chassis' side there is the filler's (port's choice) */
#define CREW_SHOULDER_HALF 0.30f /* m: the driver's shoulder from his eye's line; the filler no farther out (port's choice) */
/* The GT set's damage crew replaces the pieces across the car's middle (their middle this far from it at most, m: a
   nose, a splitter, a rear wing, a bumper; not a door, a mirror or a wheel's) at one end (a quarter of the wheelbase
   behind the front axle or ahead of the rear one); the port's choice. */
#define JOB_ACROSS_M 0.45f
#define JOB_END_SHARE 0.25f

/* A car's pieces hanging as its crew sees them (crew.h CrewView.semi: PHYS_GONE_* bits) from the hubs' record's
   (physics.h PhysHub.semi: 2 bits a piece, the wings then the DEBRIS; PhysHub.cut too, in the same order: a piece the
   air tore a half off has its other half to take off). The drawn crew's alone: ~Pit Crew Sets The Minimum Stop reads
   the record as it always did (race_pits.c pit_min_stop), the stop's length never longer for the drawn men. */
static unsigned hub_semi_parts(unsigned semi) {
    unsigned out = 0;
    int i;
    for (i = 0; i < PHYS_PARTS; i++)
        if ((semi >> (2 * i)) & 3u) out |= 1u << (4 + i);
    return out;
}

/* The GT set's own men's measures of a car (crew.h CrewView: the damage crew's pieces, the car's back, its windscreen,
   its dents), on its model (body) drawn at Pp, Rr; its dents those of the car of draw id `car` (CREW_NO_DENTS: none
   read and the pieces across the car's middle at its ends alone, the simulation's thread: the minimum stop's). */
#define CREW_NO_DENTS (-100)
static void crew_view_jobs(CrewView *v, int body, const float Pp[3], const float Rr[9], int car) {
    float w[4][3], r, lo[3], hi[3], fz, rz, wb, dents[2][4];
    int c, bit, k, side;
    v->body = body;
    v->dent_car = car;
    v->npiece = 0;
    v->back_ok = v->scr_ok = 0;
    v->dent_ends = 0;
    for (k = 0; k < 3; k++) {
        v->model_m[k] = Rr[k];
        v->model_m[4 + k] = Rr[3 + k];
        v->model_m[8 + k] = Rr[6 + k];
        v->model_m[12 + k] = Pp[k];
    }
    v->model_m[3] = v->model_m[7] = v->model_m[11] = 0;
    v->model_m[15] = 1;
    for (c = 0; c < 4; c++) {
        if (!spin_body_wheel_geom(body, c, w[c], &r)) return;
    }
    for (k = 0; k < 3; k++) v->front_mid[k] = 0.5f * (w[0][k] + w[1][k]);
    fz = v->front_mid[2];
    rz = 0.5f * (w[2][2] + w[3][2]);
    wb = rz - fz;
    for (bit = 4; bit < PHYS_GONE_N && v->npiece < (int)(sizeof(v->piece) / sizeof(v->piece[0])); bit++) {
        SpinPieceShape sh;
        float mid[3];
        int end;
        if (!spin_piece_shape(body, bit, &sh)) continue;
        for (k = 0; k < 3; k++) mid[k] = sh.pivot[k] + 0.5f * (sh.lo[k] + sh.hi[k]);
        end = mid[2] < fz + JOB_END_SHARE * wb ? 0 : mid[2] > rz - JOB_END_SHARE * wb ? 1 : -1;
        side = fabsf(mid[0]) > JOB_ACROSS_M || end < 0;
        /* (the others, by their half of the car: hanging, their half's end crew takes them; the drawn view's alone,
           the minimum stop's reckoning unchanged) */
        if (side && car == CREW_NO_DENTS) continue;
        if (side) end = mid[2] < 0.5f * (fz + rz) ? 0 : 1;
        v->piece[v->npiece].bit = bit;
        v->piece[v->npiece].end = end;
        v->piece[v->npiece].side = side;
        memcpy(v->piece[v->npiece].pivot, sh.pivot, sizeof(sh.pivot));
        for (k = 0; k < 3; k++) v->piece[v->npiece].mid[k] = mid[k] - v->front_mid[k];
        v->piece[v->npiece].lo_z = sh.pivot[2] + sh.lo[2] - v->front_mid[2];
        v->piece[v->npiece].hi_z = sh.pivot[2] + sh.hi[2] - v->front_mid[2];
        v->npiece++;
    }
    /* the body's dents at each end (its wheelbase's middle between them) */
    v->mid_z = 0.5f * (fz + rz);
    spin_body_dents(body, car, v->mid_z, dents);
    for (c = 0; c < 2; c++) {
        if (!(dents[c][3] >= CREW_DENT_MEND_M)) continue;
        v->dent_ends |= 1 << c;
        for (k = 0; k < 3; k++) v->dent_mid[c][k] = dents[c][k] / dents[c][3] - v->front_mid[k];
    }
    if (spin_body_car_box(body, lo, hi)) {
        /* (model axes: z back) */
        v->back_rel = hi[2] - fz;
        v->back_ok = 1;
    }
    if (spin_body_windscreen(body, v->scr, v->scr_span, v->scr_h, CREW_SCR_N)) {
        /* the body's half width by the glass's low edge (its widest there: wings, fenders), the windscreen man's
           side */
        float zl = v->scr[2] + v->scr[5] * 0.5f * (v->scr_span[0] + v->scr_span[1]) + v->scr[8] * v->scr_span[2];
        v->scr_side = spin_body_side_of(body, zl);
        for (k = 0; k < 3; k++) v->scr[k] -= v->front_mid[k];
        v->scr_ok = 1;
    }
}

int crew_car_ends(int body, unsigned parts, unsigned semi) {
    /* (the simulation's step, one thread: a view of its own, large) */
    static CrewView v;
    static const float p0[3] = {0, 0, 0}, r0[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    if (!(parts >> 4) || !crew_active()) return 0;
    crew_view_jobs(&v, body, p0, r0, CREW_NO_DENTS);
    return crew_job_ends(&v, parts) | crew_job_ends(&v, parts & semi) << 2 | crew_job_rounds(&v, parts, 0, NULL) << 4 |
           crew_job_rounds(&v, parts, 1, NULL) << 8;
}

/* The car's own measures for its crew (crew.h CrewView; the player's car: body 0, an AI car: its body, ~AI Pit Crews):
   where it is drawn (Pp, Rr) and its model's wheels, box, kind and filler point; eye_in its driver's eye (the cockpit
   file's Eyepoint); ai: the AI car's index, -1 the player's car (~Pit Crew Stock Cars reads its vehicle). */
static void crew_view_car(CrewView *v, int body, const float Pp[3], const float Rr[9], const float *eye_in, int ai) {
    int w;
    /* ~Pit Crew Car Kind: the car's kind from its model, its driver's eye from its front wheels (both in the model's
       frame, as spin measures the wheels), the chassis' half width 0.35 m behind the eye (CREW_BEHIND_EYE) */
    v->kind = -1;
    v->body_hw = -1.0f;
    {
        /* each wheel's centre on the car in the world: the car's placement (as spin_draw_car makes it) at the model's
           wheel centre */
        float c[3], rad;
        v->hubw_ok = 1;
        for (w = 0; w < 4; w++) {
            float *M = v->hubw[w];
            if (!spin_body_wheel_geom(body, w, c, &rad)) {
                v->hubw_ok = 0;
                break;
            }
            M[0] = Rr[0], M[1] = Rr[1], M[2] = Rr[2], M[3] = 0;
            M[4] = Rr[3], M[5] = Rr[4], M[6] = Rr[5], M[7] = 0;
            M[8] = Rr[6], M[9] = Rr[7], M[10] = Rr[8], M[11] = 0;
            M[12] = Pp[0] + Rr[0] * c[0] + Rr[3] * c[1] + Rr[6] * c[2];
            M[13] = Pp[1] + Rr[1] * c[0] + Rr[4] * c[1] + Rr[7] * c[2];
            M[14] = Pp[2] + Rr[2] * c[0] + Rr[5] * c[1] + Rr[8] * c[2];
            M[15] = 1;
        }
        /* the car as drawn and its box: the men keep out of it */
        if (spin_body_car_box(body, v->box_lo, v->box_hi)) {
            float *M = v->car_m;
            M[0] = Rr[0], M[1] = Rr[1], M[2] = Rr[2], M[3] = 0;
            M[4] = Rr[3], M[5] = Rr[4], M[6] = Rr[5], M[7] = 0;
            M[8] = Rr[6], M[9] = Rr[7], M[10] = Rr[8], M[11] = 0;
            M[12] = Pp[0], M[13] = Pp[1], M[14] = Pp[2], M[15] = 1;
            v->box_ok = 1;
        }
        /* each wheel's size and nut (its model), for the wheel men's hands and gun */
        v->tyre_ok = v->hubw_ok;
        for (w = 0; w < 4 && v->tyre_ok; w++) {
            v->tyre_ok = spin_body_wheel_geom(body, w, c, &v->tyre_r[w]) && spin_body_wheel_shape(body, w, &v->tyre_hw[w], &v->tyre_nut[w]);
        }
    }
    if (port_on(PORT_PIT_CREW_CAR_KIND)) {
        float lf[3], rf[3], r0, r1, eye[3];
        v->kind = spin_body_car_kind(body);
        if (v->kind >= 0 && spin_body_wheel_geom(body, 0, lf, &r0) && spin_body_wheel_geom(body, 1, rf, &r1)) {
            memcpy(eye, eye_in, sizeof(eye));
            for (w = 0; w < 3; w++) v->eye[w] = eye[w] - 0.5f * (lf[w] + rf[w]);
            /* the chassis by the driver's shoulders: from 0.25 m under the eye up (CREW_SHOULDER) */
            v->body_hw = spin_body_half_width_of(body, eye[2] + CREW_BEHIND_EYE, eye[1] - CREW_SHOULDER, v->body_profile, sizeof(v->body_profile));
            /* the measure takes the widest body there (sidepods, mirrors): the filler is by the driver's shoulder at most */
            if (v->body_hw < 0 || v->body_hw > fabsf(eye[0]) + CREW_SHOULDER_HALF) v->body_hw = fabsf(eye[0]) + CREW_SHOULDER_HALF;
            {
                /* The filler point on the body (model frame, the car's right, x < 0): an open-wheeler's behind the
                   driver at the chassis' side (above); a closed car's over the front of its rear wheel (the rear
                   tyre's front edge), at the body's side there; its height the body's top within 0.10 m inside that
                   side. Then in the world, on both sides (the model is taken as symmetric). */
                float rr[3] = {0, 0, 0}, rr_r = 0, fx = -1.0f, fy, fz = 0, hw, nut;
                if (v->kind == 1) {
                    fz = eye[2] + CREW_BEHIND_EYE;
                    fx = v->body_hw;
                } else if (spin_body_wheel_geom(body, 3, rr, &rr_r) && spin_body_wheel_shape(body, 3, &hw, &nut)) {
                    fz = rr[2] - rr_r;
                    fx = spin_body_side_of(body, fz);
                    if (fx < 0) fx = fabsf(rr[0]) + hw;
                }
                if (fx > 0) {
                    int sd;
                    fy = spin_body_top_of(body, fz, fx - 0.10f, fx);
                    if (fy < -1e29f) fy = v->kind == 1 ? eye[1] - CREW_SHOULDER : rr[1] + rr_r;
                    for (sd = 0; sd < 2; sd++) {
                        float x = sd ? -fx : fx;
                        int k;
                        for (k = 0; k < 3; k++) v->filler_w[sd][k] = Pp[k] + Rr[k] * x + Rr[3 + k] * fy + Rr[6 + k] * fz;
                    }
                    /* the same point on the car itself, from the middle of its front wheels (model axes, z back): the crew
                       places its fuel man by it before the service too, never by the car's place in the world */
                    v->filler_rel[0] = fx;
                    v->filler_rel[1] = fy - 0.5f * (lf[1] + rf[1]);
                    v->filler_rel[2] = fz - 0.5f * (lf[2] + rf[2]);
                    v->filler_ok = 1;
                }
            }
        } else {
            v->kind = -1;
        }
        /* a stock car (~Pit Crew Stock Cars): its fuel man's filler as a closed car's (above), its own set and pace */
        v->kind = crew_stock_of(v->kind, ai);
    }
    crew_view_jobs(v, body, Pp, Rr, ai < 0 ? 0 : 1 + ai);
}

/* The animated crew (a port feature, crew.h CrewView.front): the garage's front along a stall, from the stall's own
   geometry: its mark and its axis (track_pit), the side of its garage (its garage spot, garage_left_of), and the track's
   walls (track_collide: the faces the cars collide with, the garages' fronts and pillars among them). For each ray, at
   CREW_FRONT_FROM - k x CREW_FRONT_STEP m ahead of the mark, CREW_FRONT_HIGH m above it, the distance from the stall's
   centre line across to the first face met towards the garage within CREW_FRONT_REACH m (-1 none: an open garage door,
   no building). Nothing is read by name; nothing of the simulation is read or written (the track's geometry only).
   Made once a call (a crew is called at most once a stop): 65 rays, the time in us. */
static unsigned crew_front_fill(float out[CREW_FRONT_N], const float spos[3], float syaw, int garage_left) {
    uint64_t t0 = prof_now();
    float across[3] = {sim_cosf(syaw), 0.0f, -sim_sinf(syaw)}, back[3] = {sim_sinf(syaw), 0.0f, sim_cosf(syaw)};
    float side = garage_left ? 1.0f : -1.0f;
    int k, c;
    for (k = 0; k < CREW_FRONT_N; k++) {
        float ahead = CREW_FRONT_FROM - (float)k * CREW_FRONT_STEP, a[3], b[3], t = 0.0f, n[3];
        for (c = 0; c < 3; c++) {
            a[c] = spos[c] - back[c] * ahead + (c == 1 ? CREW_FRONT_HIGH : 0.0f);
            b[c] = a[c] + across[c] * side * CREW_FRONT_REACH;
        }
        out[k] = track_collide(a, b, &t, n, 0) ? t * CREW_FRONT_REACH : -1.0f;
    }
    return (unsigned)(prof_now() - t0);
}

/* The animated crew (a port feature, crew.h CrewView.lane_edge): the pit lane's fast lane beside a stall, from the
   track's AIW alone: the lane's line (its pit branch's point nearest the stall's mark, branches 1 to pitlanes) and its
   road beyond that line from the stall, mirrored onto the stall's side; the lane's edge as a distance across from the
   stall's centre line. A road beyond the line that reaches as far as the stall's car (a paved area there: no edge to
   read) gives way to a passing car's half width and clearance from the line (CREW_LANE_PASS_M). < 0: no pit lane near.
   lat: the mark's distance across from the line. */
#define CREW_LANE_PASS_M 1.5f /* m: a car passing on the lane's line, its half width and room (the port's measure) */
/* m: a car's half width: a road beyond the line reaching this near the stall's mark is no lane's edge */
#define CREW_LANE_CAR_M 1.0f
#define CREW_LANE_NEAR_M 30.0f /* m: a pit lane's point at most this far from the mark */
static float crew_lane_edge(const float spos[3], float *lat) {
    int i, n = track_line_count(), lanes = track_pitlanes(), best = -1;
    float bd = CREW_LANE_NEAR_M * CREW_LANE_NEAR_M, l, far;
    TrackPoint p, q;
    for (i = 0; i < n; i++) {
        float dx, dz;
        if (!track_line(i, &p) || p.branch < 1 || p.branch > (lanes > 0 ? lanes : 1)) continue;
        dx = p.x - p.px * p.dry - spos[0];
        dz = p.z - p.pz * p.dry - spos[2];
        if (dx * dx + dz * dz < bd) {
            bd = dx * dx + dz * dz;
            best = i;
        }
    }
    *lat = 0.0f;
    if (best < 0 || !track_line(best, &q)) return -1.0f;
    /* the mark across the line (wp_pos, along wp_perp), the road on the line's other side */
    l = (spos[0] - (q.x - q.px * q.dry)) * q.px + (spos[2] - (q.z - q.pz * q.dry)) * q.pz;
    far = l > 0 ? q.width_l : q.width_r;
    *lat = fabsf(l);
    if (far > *lat - CREW_LANE_CAR_M) far = CREW_LANE_PASS_M;
    return *lat - far;
}

/* The animated crew (a port feature, crew.h CrewView.box_ahead, box_behind): the stall's box along the lane, from the
   track's pit spots alone: half-way from its mark to the nearest spot of its row ahead and behind (within
   CREW_BOX_ROW_M across its centre line); 0 none within CREW_BOX_REACH_M. */
#define CREW_BOX_ROW_M 3.0f
#define CREW_BOX_REACH_M 40.0f
static void crew_box_ends(CrewView *v, const float spos[3], float syaw) {
    int i, n = track_pit_count();
    float ahead = CREW_BOX_REACH_M, behind = CREW_BOX_REACH_M, p[3], y;
    for (i = 0; i < n; i++) {
        float dx, dz, along, across;
        if (!track_pit(i, p, &y)) continue;
        dx = p[0] - spos[0];
        dz = p[2] - spos[2];
        along = -(dx * sim_sinf(syaw) + dz * sim_cosf(syaw));
        across = dx * sim_cosf(syaw) - dz * sim_sinf(syaw);
        if (fabsf(across) > CREW_BOX_ROW_M || fabsf(along) < 0.5f) continue;
        if (along > 0.0f) ahead = minf(ahead, along);
        else behind = minf(behind, -along);
    }
    v->box_ahead = ahead < CREW_BOX_REACH_M ? 0.5f * ahead : 0.0f;
    v->box_behind = behind < CREW_BOX_REACH_M ? 0.5f * behind : 0.0f;
}

static void crew_view_others(CrewView *v, int self_ai);

/* The garage's side: its spot across the stall's x axis (the car's left); the stall's garage front, and the car's
   distance from its garage spot (crew_view_fill). */
static void crew_view_garage(CrewView *v, const float spos[3], float syaw) {
    int w;
    float g[3], gy;
    if (track_garage(stall_pit(), g_spawn_spot >= 0 ? g_spawn_spot : 0, g, &gy)) {
        SlotOffset go;
        v->garage_left = (g[0] - spos[0]) * v->stall[0] + (g[2] - spos[2]) * v->stall[2] > 0.0f;
        if (g_crew.front_at != g_crew.t_show) {
            /* the stall's garage front, once a call */
            unsigned us = crew_front_fill(g_crew.front, spos, syaw, v->garage_left);
            float best = -1.0f, at = 0.0f;
            for (w = 0; w < CREW_FRONT_N; w++) {
                if (g_crew.front[w] >= 0.0f && (best < 0.0f || g_crew.front[w] < best)) {
                    best = g_crew.front[w];
                    at = CREW_FRONT_FROM - (float)w * CREW_FRONT_STEP;
                }
            }
            g_crew.front_at = g_crew.t_show;
            g_crew.front_ok = 1;
            {
                float lat;
                char line[200];
                g_crew.lane_edge = crew_lane_edge(spos, &lat);
                snprintf(line, sizeof(line),
                         "pitcrew: crew 0: the fast lane: its line %.2f m across from the stall's mark, its edge "
                         "%.2f m across from the stall's centre line (-1: no pit lane near)", lat, g_crew.lane_edge);
                ai_note(line);
            }
            {
                /* port tool (journal): the front at the mark, and the nearest one along the rays */
                char line[240];
                float mark = g_crew.front[(int)(CREW_FRONT_FROM / CREW_FRONT_STEP + 0.5f)];
                snprintf(line, sizeof(line), "pitcrew: crew 0: the stall's garage front (%d rays, %u us): %.2f m across at the mark, the nearest %.2f m "
                         "across %.2f m %s it (-1: no wall within %.0f m)", CREW_FRONT_N, us, mark, best, at < 0 ? -at : at, at < 0 ? "behind" : "ahead of",
                         CREW_FRONT_REACH);
                ai_note(line);
            }
        }
        memcpy(v->front, g_crew.front, sizeof(v->front));
        v->front_ok = g_crew.front_ok;
        v->lane_edge = g_crew.lane_edge;
        v->lane_ok = g_crew.front_ok && g_crew.lane_edge > 0;
        /* the car on its garage spot (the AI parks it there after its stop, or Escape puts it back): its R from
           the spot */
        slot_offset(g, gy, &go);
        v->garage_dist = go.dist;
    }
}

/* The port's animated pit crew (crew.h): what this stop gives it, read only (no draw, no state of the race changes).
   The jacks' windows are pit_jacks': each wheel up once its lifts are full, down when the first of them drops, none
   after the jacks' time, held longer by the minimum stop (pit_min_stop); the fuel's flow as pit_update fills the tank;
   the stop/go alone as pit_update decides it (with Smart Pitcrew when the penalty is really served, otherwise when it
   is chosen, unless StopGoSimultaneous); the call and the approach as crew_step took them. */
static void crew_view_fill(CrewView *v, int st, int shown, int drawn, int served, const float car[12]) {
    float spos[3], syaw;
    int w;
    memset(v, 0, sizeof(*v));
    v->shown = shown;
    v->drawn = drawn;
    v->state = st;
    v->now = g_clock;
    memcpy(v->livery, g_crew_lv, sizeof(v->livery));
    v->approach = -1.0f;
    v->away = -1.0f;
    v->garage_dist = -1.0f;
    v->kind = -1;
    v->near = 1;
    v->call = g_crew.shown ? g_crew.t_show : -1.0f;
    v->app = g_crew.shown ? g_crew.t_app : -1.0f;
    if (!shown || !track_pit(stall_pit(), spos, &syaw)) {
        v->shown = 0;
        return;
    }
    v->stall[0] = sim_cosf(syaw);
    v->stall[2] = -sim_sinf(syaw);
    v->stall[4] = 1.0f;
    v->stall[6] = sim_sinf(syaw);
    v->stall[8] = sim_cosf(syaw);
    memcpy(v->stall + 9, spos, sizeof(spos));
    crew_box_ends(v, spos, syaw);
    crew_view_others(v, -1);
    memcpy(v->car, served ? car : v->stall, 12 * sizeof(float));
    {
        /* the wheels' centres from R, car axes */
        PhysRival r;
        float q[2];
        memset(&r, 0, sizeof(r));
        phys_state_rival(0, &r);
        phys_aiw_q(spin_front_z(0), q);
        for (w = 0; w < 4; w++) {
            v->wheel[w][0] = r.wc[w][0] - q[0];
            v->wheel[w][1] = r.wc[w][1];
            v->wheel[w][2] = r.wc[w][2] - q[1];
        }
    }
    crew_view_garage(v, spos, syaw);
    {
        SlotOffset o;
        slot_offset(spos, syaw, &o);
        if (st == 2) v->approach = o.dist3;
        /* the car's place now: the men go back once it has left the stall */
        v->away = fabsf(o.dist3);
    }
    /* the fuel tank (HDV FuelTankPos): the fuel man's filler point, Anchor=Filler */
    for (w = 0; w < 3; w++) v->tank[w] = phys_hdv("GENERAL", "FuelTankPos", w, 0.0f);
    {
        /* the car's own measures, its driver's eye the cockpit's (crew_view_car) */
        float eye[3];
        cockpit_eyepoint(eye);
        crew_view_car(v, 0, g_dp.player_pos, g_dp.player_rot, eye, -1);
    }
    {
        /* the damage crew's stop: the car's pieces off and hanging, the pit menu's DAMAGE line before the service, the
           service's repair once it began */
        const HubEntry *e = hub_hist_at(0, g_clock);
        const PitLine *p = &g_pl[PL_DAMAGE];
        AiPlayerStop as;
        v->gone = g_dp.player_gone;
        v->semi = hub_semi_parts(e ? e->semi | e->cut : 0);
        v->cut = e ? e->cut : 0;
        v->repair_level = served ? g_pit_repair : p->visible && p->count > 1 ? p->option : 0;
        v->repair_t = served ? g_pit_repair_t : 0.0f;
        v->susp = served ? g_pit_repair_susp : 0.0f;
        if (served && g_pit_ai_stop && ai_player_stop_view(&as)) {
            /* (the AI serving his car: its service's repair, its time, the suspension's for a full one, as the minimum
               stop reads them: race_pits.c) */
            v->repair_level = as.repair;
            v->repair_t = as.repair ? as.bd : 0.0f;
            v->susp = as.repair >= 2 ? 1.0f : 0.0f;
        }
    }
    {
        /* The tyres the stop will change, known at the request (the crew carries the new wheels out before the service):
           the player's pit menu as the service reads it (each tyre line's compound, DamagedTiresOnly), or, the AI
           driving his car, as race.c gives it to the AI's stop (ai_player_pit_plan: the lines chosen). */
        int l, k;
        v->plan_mask = 0;
        for (l = PL_TIRES; l <= PL_RR; l++) {
            if (pl_ai()) {
                if (g_pl[l].visible && g_pl[l].option > 0) v->plan_mask |= k_pl_wheels[l];
                continue;
            }
            if (pl_compound_of(l, g_pl[l].option) < 0) continue;
            for (k = 0; k < 4; k++) {
                if (!((k_pl_wheels[l] >> k) & 1)) continue;
                if (pitmenu("DamagedTiresOnly", 0, 0) && !phys_tyre_damaged(k)) continue;
                v->plan_mask |= 1 << k;
            }
        }
        v->plan_ok = 1;
    }
    v->started = served;
    if (!served) {
        int chosen = g_pl[PL_STOPGO].count > 1 && g_pl[PL_STOPGO].option == 0;
        int stopgo = chosen && pen_count(PEN_STOP_GO) > 0 && g_pit_green;
        v->stopgo = (settings_value("Smart Pitcrew", 1) > 0.5f ? stopgo : chosen) && !pitmenu("StopGoSimultaneous", 0, 0);
        return;
    }
    if (g_pit_ai_stop) {
        /* The AI's service of the player's car (pit_ai_object): its clocks, its fuel's flow and its jacks are the AI's
           (ai.c), not the player's service's. */
        AiPlayerStop s;
        v->t0 = g_pit_t0;
        v->release = g_pit_release;
        v->fuel0 = 0;
        v->fuel1 = -1.0f;
        if (ai_player_stop_view(&s) && s.flow && s.rate > 0 && s.to > s.from + 0.05f) {
            v->fuel0 = s.flow_t0;
            v->fuel1 = s.flow_t0 + (s.to - s.from) / s.rate;
        }
        if (!ai_player_crew_jacks(v->up, v->down)) {
            for (w = 0; w < 4; w++) {
                v->up[w] = 0;
                v->down[w] = 0;
            }
        } else {
            for (w = 0; w < 4; w++) {
                if (!(v->down[w] > v->up[w])) v->up[w] = v->down[w] = 0;
            }
        }
        return;
    }
    v->stopgo = g_pit_stopgo && !g_pit_service;
    v->t0 = g_pit_t0;
    v->release = g_pit_release;
    v->fuel0 = g_pit_fuel_t0;
    v->fuel1 = g_pit_fuel_t0 - 1.0f;
    if (g_pit_service && g_pit_fuel_to > g_pit_fuel_from + 0.05f && g_pit_fuel_rate > 0)
        v->fuel1 = g_pit_fuel_t0 + (g_pit_fuel_to - g_pit_fuel_from) / g_pit_fuel_rate;
    if (g_pit_service) {
        int lifted[4];
        pit_windows(v->up, v->down, lifted);
        for (w = 0; w < 4; w++) {
            if (v->down[w] > v->up[w] && g_pit_hold[w] > v->down[w]) v->down[w] = g_pit_hold[w];
        }
        if (g_pit_one_lift) jacks_one_window(v->up, v->down);
    }
}

int race_net_stop(AiCrewStop *s) {
    CrewView v;
    int st = stop_state(), w;
    memset(s, 0, sizeof(*s));
    s->call = s->app = -1.0f;
    s->t0 = s->until = -1.0f;
    s->flow_end = -1.0f;
    if (!g_active || g_rp_replay_mode || !g_crew.shown || !g_crew.called || st == 0) return 0;
    crew_view_fill(&v, st, 1, 0, g_crew.served, g_crew.car);
    if (!v.shown) return 0;
    /* the request and the lane (1, 2): the crew out and waiting, as an AI car's in the lane for its stall */
    s->heading = st == 1 || st == 2;
    s->stop = st == 3;
    s->call = v.call;
    s->app = v.app;
    s->plan = v.plan_mask;
    s->stopgo = v.stopgo;
    if (v.started) {
        s->t0 = v.t0;
        s->until = v.release;
        s->flow_t0 = v.fuel0;
        s->flow_end = v.fuel1;
        for (w = 0; w < 4; w++) {
            s->up[w] = v.up[w];
            s->down[w] = v.down[w];
        }
    }
    return 1;
}

/* A car's wheels in its crew's hands (crew.h crew_wheel_carry) into its SpinWheels: drawn where the crew holds them or put
   them down, each place the wheel's centre frame in the world, its car-space vertices from the model's wheel centre; a
   wheel put down on the track's ground (its own extent down along its axle). body: the car's model (0 the player's). */
static void crew_wheels(int slot, int body, SpinWheels *wh, int shown) {
    static unsigned rest_said; /* port tool: the player's wheels the journal saw resting this stop (bit per corner and place) */
    int c, k;
    if (!shown && slot == 0) rest_said = 0;
    for (c = 0; c < 4; c++) {
        float places[2][16], ground[2][2], g[3], rad, hw, nut;
        int n = crew_drawn() && shown ? crew_wheel_carry(slot, c, places, ground, &wh->carry_hide[c]) : 0;
        /* in an instant replay the car drawn is the replay's, with its own wheels; the men's stand as they were */
        if (!crew_drawn() || !shown || g_rp_instant) wh->carry_hide[c] = 0;
        wh->carry_n[c] = 0;
        if (!n || !(slot == 0 ? spin_wheel_geom(c, g, &rad) : spin_body_wheel_geom(body, c, g, &rad))) continue;
        if (!(slot == 0 ? spin_wheel_shape(c, &hw, &nut) : spin_body_wheel_shape(body, c, &hw, &nut))) hw = 0;
        for (k = 0; k < n; k++) {
            float *o = wh->carry[c][k], gy;
            memcpy(o, places[k], sizeof(places[k]));
            if (ground[k][1] > 0 && track_height_draw(o[12], o[14], o[13] + 1.0f, &gy, 0)) {
                /* on the track's ground: the wheel's own extent down along its axle (its model's x) */
                float l = sqrtf(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]), ay = l > 1e-6f ? fabsf(o[1]) / l : 0.0f;
                float ext = rad * sqrtf(sim_fmaxf(0.0f, 1.0f - ay * ay)) + hw * ay;
                o[13] += (gy + ext + ground[k][0] - o[13]) * ground[k][1];
                if (slot == 0 && ground[k][1] >= 1.0f && !(rest_said & (1u << (c * 2 + k)))) {
                    static const char *const k_wn[4] = {"LF", "RF", "LR", "RR"};
                    char line[320];
                    float at[3], hub[3], axle[3] = {o[0], o[1], o[2]}, yaw;
                    int m;
                    rest_said |= 1u << (c * 2 + k);
                    m = snprintf(line, sizeof(line),
                                 "pitcrew: crew 0: a %s wheel put down at %.2f s, its centre %.3f m over the track "
                                 "(radius %.3f, half width %.3f, its axle %.0f deg from the vertical)",
                                 k_wn[c], g_clock, o[13] - gy, rad, hw, sim_acosf(ay > 1.0f ? 1.0f : ay) * 57.2958f);
                    /* where: the stall's frame (x towards the car's far side, z its front, its nose at 0) and from its
                       hub */
                    if (m > 0 && m < (int)sizeof(line) && crew_wheel_place(slot, c, o + 12, axle, at, hub, &yaw))
                        snprintf(line + m, sizeof(line) - (size_t)m,
                                 ", at %.2f %.2f, %+.2f across and %+.2f along from its hub, its axle %.0f deg from "
                                 "across", at[0], at[2], at[0] - hub[0], at[2] - hub[2], yaw);
                    glview_log(line);
                }
            }
            o[12] -= o[0] * g[0] + o[4] * g[1] + o[8] * g[2];
            o[13] -= o[1] * g[0] + o[5] * g[1] + o[9] * g[2];
            o[14] -= o[2] * g[0] + o[6] * g[1] + o[10] * g[2];
        }
        wh->carry_n[c] = n;
    }
}

/* ~AI Pit Crews (port.h): each AI car's own animated crew at its own stall (crew.h slot CREW_SLOT_AI(i)), called when the
   car enters the lane for its stall (ai_pits.c crew_track: the call on the simulation's clock, the same the minimum stop
   reads), fed until its men are back in the garage after the car has left (crew_idle); the set of the car's own kind
   (~Pit Crew Car Kind on its model), its stall's garage side, its own wheels, box, filler and driver's eye (its cockpit
   file's Eyepoint, read once); posed only within the game's crew's LOD distance of the frame's camera (CrewView.near);
   its wheels in the men's hands drawn with the car, or alone when the frame does not draw the car (carry_only). The
   game makes no crew for an AI car (spec_stands 8.2): the views draw them as the player's car's crew (capture_crew): at
   the wheel, at the monitor, in an instant replay as they stood when it began, never in a file played back. With crew.ini
   Livery=, each wears its own car's livery maps of the pit crew's slots (lv: spin_slot_tex, looked for once per car).
   served, car: the car's frame latched at its service's start (its point R on the stall's mark, where begin_stop puts
   it). ending: its stop over by a new session (ai_crews_reset) while its men may still be out: they walk back to the
   garage (CrewView.ended), fed until crew_idle. */
typedef struct AiCrewSlot {
    int on, served, ending;
    float call, car[12];
    float front[CREW_FRONT_N]; /* its stall's garage front (crew_front_fill), measured at its call */
    float lane_edge;           /* its stall's fast lane's edge (crew_lane_edge), measured at its call */
    char veh[192];
    float eye[3];
    unsigned lv[CREW_LIVERY_SLOTS];
    int lv_ok;
} AiCrewSlot;
static AiCrewSlot *g_aic;
static int g_aic_n;

/* How near a car's model's box (placed at pos, rot) comes to a crew's stall: its nearest along the stall's centre line
   from its mark (0 over it), or < 0 when it is not within CREW_OTHERS_REACH_M of the mark along it and
   CREW_OTHERS_ACROSS_M across it. */
static float other_near_stall(const CrewView *v, const float pos[3], const float rot[9], const float lo[3],
                              const float hi[3]) {
    float along[2] = {1e9f, -1e9f}, across[2] = {1e9f, -1e9f};
    int c, k;
    for (c = 0; c < 8; c++) {
        float p[3], d[3];
        float b[3] = {(c & 1) ? hi[0] : lo[0], (c & 2) ? hi[1] : lo[1], (c & 4) ? hi[2] : lo[2]};
        for (k = 0; k < 3; k++) p[k] = pos[k] + rot[k] * b[0] + rot[3 + k] * b[1] + rot[6 + k] * b[2];
        v3_sub(d, p, v->stall + 9);
        /* (the stall's rows: x towards its left, z backwards) */
        along[0] = minf(along[0], -v3_dot(d, v->stall + 6));
        along[1] = maxf(along[1], -v3_dot(d, v->stall + 6));
        across[0] = minf(across[0], v3_dot(d, v->stall));
        across[1] = maxf(across[1], v3_dot(d, v->stall));
    }
    if (across[0] > CREW_OTHERS_ACROSS_M || across[1] < -CREW_OTHERS_ACROSS_M) return -1.0f;
    if (along[0] > CREW_OTHERS_REACH_M || along[1] < -CREW_OTHERS_REACH_M) return -1.0f;
    return along[0] > 0.0f ? along[0] : along[1] < 0.0f ? -along[1] : 0.0f;
}

/* The animated crew (a port feature, crew.h CrewView.other): the other cars by a crew's stall without a crew at work
   round them, the nearest CREW_OTHERS: the safety car shown, each AI car whose crew is not out, and for an AI car's
   crew the player's car while its crew is not out. self_ai: the AI car whose crew it is, -1 the player's. */
static void crew_view_others(CrewView *v, int self_ai) {
    float dist[CREW_OTHERS] = {0};
    int i, k, n = ai_count();
    v->nother = 0;
    for (i = -2; i < n; i++) {
        float pos[3], rot[9], lo[3], hi[3], d, *M;
        int body, at;
        if (i == self_ai) continue;
        if (i == -2) {
            if (!ai_sc_pose_shown(pos, rot)) continue;
            body = ai_sc_body();
        } else if (i == -1) {
            if (self_ai < 0 || g_crew.shown || !g_dp.player_vis) continue;
            memcpy(pos, g_dp.player_pos, sizeof(pos));
            memcpy(rot, g_dp.player_rot, sizeof(rot));
            body = 0;
        } else {
            if (i < g_aic_n && g_aic[i].on) continue;
            car_ai_pose(i, pos, rot);
            body = ai_own_body(i);
        }
        if (!spin_body_car_box(body, lo, hi) || (d = other_near_stall(v, pos, rot, lo, hi)) < 0.0f) continue;
        /* (kept by nearness: the farthest dropped) */
        at = v->nother;
        while (at > 0 && dist[at - 1] > d) at--;
        if (at >= CREW_OTHERS) continue;
        for (k = v->nother < CREW_OTHERS ? v->nother : CREW_OTHERS - 1; k > at; k--) {
            dist[k] = dist[k - 1];
            memcpy(v->other_m[k], v->other_m[k - 1], sizeof(v->other_m[k]));
            v3_copy(v->other_lo[k], v->other_lo[k - 1]);
            v3_copy(v->other_hi[k], v->other_hi[k - 1]);
        }
        if (v->nother < CREW_OTHERS) v->nother++;
        dist[at] = d;
        M = v->other_m[at];
        M[0] = rot[0], M[1] = rot[1], M[2] = rot[2], M[3] = 0;
        M[4] = rot[3], M[5] = rot[4], M[6] = rot[5], M[7] = 0;
        M[8] = rot[6], M[9] = rot[7], M[10] = rot[8], M[11] = 0;
        M[12] = pos[0], M[13] = pos[1], M[14] = pos[2], M[15] = 1;
        v3_copy(v->other_lo[at], lo);
        v3_copy(v->other_hi[at], hi);
    }
}

/* A sphere in a view's cone (its eye, its target, its vertical field in degrees, its width over its height): the
   diagonal's half angle and the sphere's own. */
static int cone_sees(const float eye[3], const float target[3], float vfov, float aspect, const float c[3], float r) {
    float d[3], f[3], dl, fl, ca, half;
    int k;
    for (k = 0; k < 3; k++) {
        d[k] = c[k] - eye[k];
        f[k] = target[k] - eye[k];
    }
    dl = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    fl = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (dl <= r || fl < 1e-6f) return 1;
    ca = (d[0] * f[0] + d[1] * f[1] + d[2] * f[2]) / (dl * fl);
    half = sim_atanf(sim_tanf(vfov * 0.5f * 3.14159265f / 180.0f) * sqrtf(1.0f + aspect * aspect)) + sim_asinf(r / dl);
    return half >= 3.14159265f || ca >= sim_cosf(half);
}

/* ~AI Pit Crews: an AI car's crew posed only when a view of the frame may draw it (port's cost choice: the game's crew is
   drawn within its STARTBOX.GMT's LODOut, 10 km on the installed tracks, so that its distance alone posed every crew):
   its stall, 10 m around (its men, their walk, its wheels), in the game's crew's LOD distance and in the cone of the main
   view or of the rear view; the men out of both are neither posed nor drawn, their stop's clock goes on. */
static int crew_seen(const float c[3]) {
    float aspect = g_dp.h > 1.0f ? g_dp.w / g_dp.h : 1.333f;
    if (!track_crew_near(c, g_dp.eye, 10.0f)) return 0;
    if (cone_sees(g_dp.eye, g_dp.target, track_lens_fov(g_dp.lens[0]), aspect, c, 10.0f)) return 1;
    return g_dp.mirror && cone_sees(g_dp.mirror_eye, g_dp.mirror_target, sim_fmaxf(g_dp.mirror_lens[0], g_dp.mirror_lens[1]), 1.0f, c, 10.0f);
}

/* Every AI car's stop over. walk: a new session (the cars placed again): its men still out walk back to the garage
   (capture_ai_crews: CrewView.ended); 0: a new race load, its crew gone at once (the track's crews go with it). */
void ai_crews_reset(int walk) {
    CrewView off;
    int i;
    memset(&off, 0, sizeof(off));
    off.now = g_clock;
    for (i = 0; i < g_aic_n; i++) {
        if (g_aic[i].on && walk) {
            g_aic[i].ending = 1;
        } else {
            if (g_aic[i].on) crew_set(CREW_SLOT_AI(i), &off);
            g_aic[i].on = g_aic[i].ending = 0;
        }
        /* the lent maps go with the race load (spin_pitbox_release) */
        g_aic[i].lv_ok = 0;
    }
}

/* An AI car's wheels in its crew's men's hands, with the car drawn this frame or alone (carry_only). */
static void ai_crew_wheels(int i, int slot, int drawn, const float pos[3], const float rot[9]) {
    SpinWheels *wh = 0;
    int j;
    for (j = 0; j < g_dp.ncars && !wh; j++) {
        if (g_dp.car[j].ai == i && !g_dp.car[j].wheels.carry_only) wh = &g_dp.car[j].wheels;
    }
    if (wh) {
        crew_wheels(slot, ai_body(i), wh, drawn);
    } else if (drawn) {
        SpinWheels tmp;
        memset(&tmp, 0, sizeof(tmp));
        ai_wheel_compounds(i, tmp.compound);
        crew_wheels(slot, ai_body(i), &tmp, 1);
        if (tmp.carry_n[0] || tmp.carry_n[1] || tmp.carry_n[2] || tmp.carry_n[3]) {
            DrawCar *d;
            if (g_dp.ncars >= g_dp.car_room) {
                g_dp.car_room = g_dp.ncars + 8;
                g_dp.car = xrealloc(g_dp.car, sizeof(DrawCar) * (size_t)g_dp.car_room);
            }
            d = &g_dp.car[g_dp.ncars++];
            memset(d, 0, sizeof(*d));
            memcpy(d->pos, pos, 3 * sizeof(float));
            memcpy(d->rot, rot, 9 * sizeof(float));
            d->wheels = tmp;
            d->wheels.carry_only = 1;
            ai_livery(i, d->dir, sizeof(d->dir), d->paint, sizeof(d->paint));
            d->ai = i;
            d->body = ai_body(i);
        }
    }
}

static void capture_ai_crews(void) {
    static VehCams vc; /* the cockpit file's eye of a car: read once per car and vehicle (static: large) */
    /* drawn as the player's crew is (capture_crew): in every view, never in a file played back */
    int i, n = ai_count(), on = port_on(PORT_AI_PIT_CREWS) && crew_drawn(), drawn = !(g_rp_replay_mode && !g_rp_instant);
    if (n > g_aic_n) {
        g_aic = xrealloc(g_aic, (size_t)n * sizeof(AiCrewSlot));
        memset(g_aic + g_aic_n, 0, (size_t)(n - g_aic_n) * sizeof(AiCrewSlot));
        g_aic_n = n;
    }
    for (i = 0; i < g_aic_n; i++) {
        AiCrewSlot *c = &g_aic[i];
        AiCrewStop s;
        CrewView v, off;
        float pos[3], rot[9], ref[3];
        int slot = CREW_SLOT_AI(i), k, w, started;
        memset(&off, 0, sizeof(off));
        off.now = g_clock;
        if (i >= n || !on || !ai_crew_stop(i, &s)) {
            /* the car no longer in the field: its crew gone at once (no place to walk back from) */
            if (c->on) crew_set(slot, &off);
            c->on = c->ending = 0;
            continue;
        }
        if (g_rp_instant) {
            /* An instant replay (the field paused): each crew as it stood when the replay began, its stall seen or not
               by the replay's camera; nothing of its stop is read again (the replayed car's place is not its car's). */
            if (c->on) {
                crew_hold(slot, crew_seen(s.stall));
                car_ai_pose(i, pos, rot);
                ai_crew_wheels(i, slot, drawn, pos, rot);
            }
            continue;
        }
        if (s.call >= 0 && c->on && s.call != c->call) {
            /* a new stop while the last one's men are still out: the crew called again */
            crew_set(slot, &off);
            c->on = c->ending = 0;
        }
        if (s.call >= 0 && !c->on) {
            c->on = 1;
            c->call = s.call;
            c->served = 0;
            crew_front_fill(c->front, s.stall, s.stall_yaw, garage_left_of(s.stall, s.stall_yaw, s.home));
            {
                float lat;
                c->lane_edge = crew_lane_edge(s.stall, &lat);
            }
        }
        if (!c->on) continue;
        if ((s.call < 0 || c->ending) && crew_idle(slot)) {
            crew_set(slot, &off);
            c->on = c->ending = 0;
            continue;
        }
        if (strcmp(c->veh, s.veh_file) != 0) {
            str_copy(c->veh, sizeof(c->veh), s.veh_file);
            load_vehicle_cams(&vc, s.veh_file, 1);
            memcpy(c->eye, vc.eyepoint, sizeof(c->eye));
            /* without an Eyepoint line, the cockpit's own default (cockpit.c) */
            if (c->eye[0] == 0 && c->eye[1] == 0 && c->eye[2] == 0) c->eye[1] = 0.8f;
            c->lv_ok = 0;
        }
        if (!c->lv_ok) {
            /* crew.ini Livery=: its car's maps of the pit crew's slots the sets' materials wear */
            unsigned lent = crew_livery_slots();
            c->lv_ok = 1;
            memset(c->lv, 0, sizeof(c->lv));
            if (lent) {
                char dir[PATH_CAP], paint[96];
                ai_livery(i, dir, sizeof(dir), paint, sizeof(paint));
                for (k = 0; k < CREW_LIVERY_SLOTS; k++) {
                    if ((lent >> k) & 1) c->lv[k] = spin_slot_tex(dir, paint, ai_slot(i), CREW_LIVERY_FIRST + k);
                }
            }
        }
        car_ai_pose(i, pos, rot);
        started = s.t0 >= c->call && (s.stop || s.until > s.t0);
        memset(&v, 0, sizeof(v));
        v.shown = 1;
        v.drawn = drawn;
        v.now = g_clock;
        memcpy(v.livery, c->lv, sizeof(v.livery));
        v.call = c->call;
        v.app = s.app;
        v.state = s.heading ? 2 : s.stop ? 3 : 4;
        v.stall[0] = sim_cosf(s.stall_yaw);
        v.stall[2] = -sim_sinf(s.stall_yaw);
        v.stall[4] = 1.0f;
        v.stall[6] = sim_sinf(s.stall_yaw);
        v.stall[8] = sim_cosf(s.stall_yaw);
        memcpy(v.stall + 9, s.stall, sizeof(s.stall));
        crew_box_ends(&v, s.stall, s.stall_yaw);
        crew_view_others(&v, i);
        if (started && !c->served) {
            c->served = 1;
            memcpy(c->car, rot, sizeof(rot));
            memcpy(c->car + 9, s.stall, sizeof(s.stall));
        }
        memcpy(v.car, started ? c->car : v.stall, sizeof(v.car));
        memcpy(v.wheel, s.wheel, sizeof(v.wheel));
        v.garage_left = garage_left_of(s.stall, s.stall_yaw, s.home);
        memcpy(v.front, c->front, sizeof(v.front));
        v.front_ok = 1;
        v.lane_edge = c->lane_edge;
        v.lane_ok = c->lane_edge > 0;
        /* its point R where it is drawn (its front on the CG axis: the wheel centres' frame) */
        for (k = 0; k < 3; k++) ref[k] = pos[k] + rot[6 + k] * s.front_z;
        {
            float dx = ref[0] - s.stall[0], dy = ref[1] - s.stall[1], dz = ref[2] - s.stall[2], gx = ref[0] - s.home[0], gz = ref[2] - s.home[2];
            v.approach = s.heading ? sqrtf(dx * dx + dy * dy + dz * dz) : -1.0f;
            v.away = sqrtf(dx * dx + dy * dy + dz * dz);
            v.garage_dist = sqrtf(gx * gx + gz * gz);
        }
        v.kind = -1;
        /* the car's own model (its wheels, box and kind), also while it is shown with the temporary vehicle (Delay Vehicle
           Graphics: a remote car's drawing only) */
        crew_view_car(&v, ai_own_body(i), pos, rot, c->eye, i);
        {
            /* its damage crew's stop (as the player's: crew_view_fill) */
            const HubEntry *e = hub_hist_at(1 + i, g_clock);
            v.gone = ai_parts_gone(i);
            v.semi = hub_semi_parts(e ? e->semi | e->cut : 0);
            v.cut = e ? e->cut : 0;
            v.repair_level = s.repair;
            v.repair_t = started ? s.repair_t : 0.0f;
            v.susp = started ? s.susp : 0.0f;
        }
        v.plan_mask = s.plan;
        v.plan_ok = 1;
        v.stopgo = s.stopgo;
        v.started = started;
        v.near = crew_seen(s.stall);
        if (started) {
            v.t0 = s.t0;
            v.release = s.until;
            v.fuel0 = s.flow_t0;
            v.fuel1 = s.flow_end;
            for (w = 0; w < 4; w++) {
                v.up[w] = s.down[w] > s.up[w] ? s.up[w] : 0.0f;
                v.down[w] = s.down[w] > s.up[w] ? s.down[w] : 0.0f;
            }
        }
        /* its stop over by a new session: the men walk back (crew.c keeps the stop's own view, this one's clock,
           drawing and car's place) */
        if (c->ending) v.ended = CREW_ENDED_SESSION;
        crew_set(slot, &v);
        ai_crew_wheels(i, slot, drawn, pos, rot);
    }
}

/* Port tool (journal): each car's kind for the animated crew, once a race load (the player's car, then every AI car of
   the field as it comes): its model's (~Pit Crew Car Kind), its HDV's Rules (~Pit Crew Stock Cars), the kind and the set
   it takes. */
static void crew_kinds_journal(void) {
    static int sc_said;
    int i, n = ai_count();
    if (!crew_active()) return;
    if (!g_crew_kinds_said) sc_said = 0;
    for (i = g_crew_kinds_said - 1; i < n || (!sc_said && i == n && ai_sc_body() >= 0 && ai_vehicle_file(-2)[0]); i++) {
        /* i == n: the safety car once it is set up (it never stops: its kind is only said) */
        int who = i == n ? -2 : i;
        char line[PATH_CAP + 400], name[24];
        const char *veh = who == -1 ? g_player_veh_path : ai_vehicle_file(who);
        int model = who == -1 ? spin_car_kind() : spin_body_car_kind(who == -2 ? ai_sc_body() : ai_body(who)), rules = ai_vehicle_rules(who);
        int kind = !port_on(PORT_PIT_CREW_CAR_KIND) ? -1 : crew_stock_of(model, who);
        if (who == -2) sc_said = 1;
        if (strrchr(veh, '/')) veh = strrchr(veh, '/') + 1;
        if (who >= 0) snprintf(name, sizeof(name), "ai%d", who);
        else str_copy(name, sizeof(name), who == -1 ? "player" : "safety car");
        if (crew_drawn() && port_value(PORT_PIT_CREW_TEAM_COLOURS) > 0 && (who == -1 || (who >= 0 && port_on(PORT_AI_PIT_CREWS)))) {
            /* ~Pit Crew Team Colours: the car's colours from its livery's body map (the generic slot wccarbody), once a
               race load, as the car comes (crew.h crew_team_livery) */
            uint8_t *data = 0;
            size_t size = 0;
            char file[112] = "";
            if (who == -1) {
                spin_player_slot_bytes(0, &data, &size, file, sizeof(file));
            } else {
                char dir[PATH_CAP], paint[96];
                ai_livery(who, dir, sizeof(dir), paint, sizeof(paint));
                spin_slot_bytes(dir, paint, ai_slot(who), 0, &data, &size, file, sizeof(file));
            }
            crew_team_livery(who == -1 ? 0 : CREW_SLOT_AI(who), kind, file, data, size);
            free(data);
        }
        snprintf(line, sizeof(line), "pitcrew: car kind: %s %s: its model %s, its HDV's Rules=%d%s: %s, set %s", name, veh,
                 model == 1 ? "open wheels" : model == 0 ? "closed wheels" : "not measured", rules, rules == 1 ? " (the game's stock car rules)" : "",
                 kind == 2 ? "a stock car" : kind == 1 ? "an open-wheeler" : kind == 0 ? "a closed car" : "of unknown kind (~Pit Crew Car Kind off or no model)",
                 crew_set_name(kind));
        glview_log(line);
    }
    if (n + 1 > g_crew_kinds_said) g_crew_kinds_said = n + 1;
}

/* The crew and the lane worker at their poses for the drawing, and the box outline (spec_stands 8.3, 8.4, 8.7). They
   are instances of the scene, shown or hidden by the pit object alone, and every view draws them as they are
   (spec_stands 15): at the wheel and at the monitor (its picture draws the scene's MAINVIEW); in an instant replay as
   they stood when it began (nothing runs the pit object of a replayed car, and the replay applies the crew's event to a
   remote car only); never in a file played back (the crew made hidden, nothing shows it). */
static void capture_crew(void) {
    float pos[3], yaw, rot[9] = {0, 0, 0, 0, 1, 0, 0, 0, 0};
    int st = stop_state(), shown, game, k, color = (int)settings_value("Box Outline", 16711680.0f), which = -1;
    int file = g_rp_replay_mode && !g_rp_instant;
    /* The crew (crew_step): on the stall's turn, its origin at R (0, 0.4, 2.1) from the stall; from the service's start
       on the car's turn, at the same offset from the car's point R. */
    game = g_crew.shown && track_pit(stall_pit(), pos, &yaw);
    shown = game && !file;
    if (shown) {
        if (g_crew.served) {
            memcpy(rot, g_crew.car, sizeof(rot));
            memcpy(pos, g_crew.car + 9, sizeof(pos));
        } else {
            rot[0] = sim_cosf(yaw);
            rot[2] = -sim_sinf(yaw);
            rot[6] = sim_sinf(yaw);
            rot[8] = sim_cosf(yaw);
        }
        for (k = 0; k < 3; k++) pos[k] += 0.4f * rot[3 + k] + 2.1f * rot[6 + k];
    }
    /* With the port's animated crew drawn (crew.h crew_drawn) its men are drawn in place of the game's instance, by the
       same rule. */
    track_actor_pose(TRACK_ACTOR_CREW, shown && !crew_drawn(), pos, rot);
    if (crew_drawn()) {
        CrewView v;
        if (g_rp_instant) {
            /* An instant replay: the crew as it stood when the replay began (its last view, the session's clock still);
               the replayed car's place is not the crew's to read. */
            crew_hold(0, 1);
        } else {
            /* The animated crew's call follows the game's crew (game) from its own call (called, crew_show), its
               drawing the views' rule (shown). Its stop over (the game's crew hidden, a new session) while its men are
               still out (crew_idle): they walk back to the garage (crew.h CrewView.ended), drawn in every view but a
               file played back. */
            int called = game && g_crew.called, ended = !called && !crew_idle(0) ? (g_crew.ended ? g_crew.ended : CREW_ENDED_HIDDEN) : 0;
            crew_view_fill(&v, st, called || ended, ended ? !file : shown, g_crew.served, g_crew.car);
            v.ended = v.shown ? ended : 0;
            crew_set(0, &v);
        }
    }
    /* The player's car's wheels in the crew's hands. */
    crew_wheels(0, 0, &g_dp.player_wheels, shown);
    /* The AI cars' own crews (~AI Pit Crews). */
    capture_ai_crews();
    crew_kinds_journal();
    /* The lane worker of his side, the other hidden: shown by the getting in alone (spec_stands 14.3), every placement
       (the return to the monitor's among them) hides him. */
    if (g_worker.state && !file) which = g_worker.side;
    track_actor_pose(TRACK_ACTOR_LEFT, which == 0, g_worker.pos, g_worker.rot);
    track_actor_pose(TRACK_ACTOR_RIGHT, which == 1, g_worker.pos, g_worker.rot);
    /* The box outline: Box Outline >= 0, the player driving; the stall in the states 1 and 2; the grid slot in a race
       in the reconnaissance (phase 1), or in the formation lap of a formation and standing start 30 s after it began
       (phase 3), while the car is not lined up on it. */
    g_dp.outline_on = 0;
    if (color < 0 || !g_driving || pl_ai() || rp_on()) return;
    if (st == 1 || st == 2) {
        if (!track_pit(stall_pit(), pos, &yaw)) return;
    } else {
        int ph = game_phase(), lined;
        SlotOffset o;
        if (!race_session_is_race() || !(ph == 1 || (ph == 3 && g_start_mode == START_FORMATION && g_clock >= g_formation_t0 + 30.0f))) return;
        if (!track_grid(g_weekend.grid_slot, pos, &yaw)) return;
        /* Lined up: in the lane; or under 1 m/s within 2 m of the slot, at most 1.375 m past it, the heading within
           acos 0.85. */
        slot_offset(pos, yaw, &o);
        lined = g_in_pits || (phys_speed() <= 1.0f && o.dist3 <= 2.0f && o.along <= 1.375f && o.dot >= 0.85f);
        if (lined) return;
    }
    {
        /* The car's feelers box (+2836..+2856): half its width + 0.25 m across, its length + 0.25 m behind the slot's
           mark, 0.025 m up. */
        float len = 0, wid = 0, x[3] = {sim_cosf(yaw), 0, -sim_sinf(yaw)}, z[3] = {sim_sinf(yaw), 0, sim_cosf(yaw)}, hw, l;
        float c[4][3];
        int j;
        phys_body_span(&len, &wid);
        hw = wid * 0.5f + 0.25f;
        l = len + 0.25f;
        pos[1] += 0.025f;
        for (k = 0; k < 3; k++) {
            c[0][k] = pos[k] + x[k] * hw;
            c[1][k] = pos[k] - x[k] * hw;
            c[2][k] = c[1][k] + z[k] * l;
            c[3][k] = c[0][k] + z[k] * l;
        }
        for (j = 0; j < 4; j++) {
            memcpy(g_dp.outline[2 * j], c[j], sizeof(c[j]));
            memcpy(g_dp.outline[2 * j + 1], c[(j + 1) & 3], sizeof(c[j]));
        }
        g_dp.outline_rgb[0] = (float)((color >> 16) & 255) / 255.0f;
        g_dp.outline_rgb[1] = (float)((color >> 8) & 255) / 255.0f;
        g_dp.outline_rgb[2] = (float)(color & 255) / 255.0f;
        g_dp.outline_on = 1;
    }
}

/* The outline's four segments as the game's line list in the main view: each a quad one pixel wide at its depth, facing
   the eye (the drawing interface has no lines), in the colour, depth tested, not written, no light, no map, the view's
   fog as it is. h: the view's height in pixels. */
static void outline_draw(const float eye[3], float h) {
    float fov = track_lens_fov(g_dp.lens[0]), px = 2.0f * sim_tanf(fov * 0.5f * 3.14159265f / 180.0f) / (h > 1 ? h : 1);
    float xyz[4 * 4 * 3], uv[4 * 4 * 2];
    uint16_t idx[4 * 6];
    int s, k, v = 0, n = 0;
    if (!g_dp.outline_on || !eye) return;
    for (s = 0; s < 4; s++) {
        const float *a = g_dp.outline[2 * s], *b = g_dp.outline[2 * s + 1];
        float seg[3], mid[3], side[3], sl, e;
        int j;
        for (k = 0; k < 3; k++) {
            seg[k] = b[k] - a[k];
            mid[k] = 0.5f * (a[k] + b[k]) - eye[k];
        }
        side[0] = seg[1] * mid[2] - seg[2] * mid[1];
        side[1] = seg[2] * mid[0] - seg[0] * mid[2];
        side[2] = seg[0] * mid[1] - seg[1] * mid[0];
        sl = sqrtf(side[0] * side[0] + side[1] * side[1] + side[2] * side[2]);
        if (sl < 1e-6f) continue;
        for (j = 0; j < 2; j++) {
            const float *p = j ? b : a;
            float dist = sqrtf((p[0] - eye[0]) * (p[0] - eye[0]) + (p[1] - eye[1]) * (p[1] - eye[1]) + (p[2] - eye[2]) * (p[2] - eye[2]));
            e = 0.5f * px * dist / sl;
            for (k = 0; k < 3; k++) {
                xyz[(v + 2 * j) * 3 + k] = p[k] + side[k] * e;
                xyz[(v + 2 * j + 1) * 3 + k] = p[k] - side[k] * e;
            }
        }
        idx[n++] = (uint16_t)v;
        idx[n++] = (uint16_t)(v + 1);
        idx[n++] = (uint16_t)(v + 2);
        idx[n++] = (uint16_t)(v + 1);
        idx[n++] = (uint16_t)(v + 3);
        idx[n++] = (uint16_t)(v + 2);
        v += 4;
    }
    if (!n) return;
    memset(uv, 0, sizeof(uv));
    gfx_bind_vertices(0);
    gfx_bind_indices(0);
    gfx_basic_modelview(track_view_mv());
    gfx_basic_texture(0);
    gfx_basic_lighting(0);
    gfx_basic_alpha_test(0, 0);
    gfx_blend(0);
    gfx_cull(0);
    gfx_depth_test(1);
    gfx_depth_write(0);
    gfx_basic_color(g_dp.outline_rgb[0], g_dp.outline_rgb[1], g_dp.outline_rgb[2], 1.0f);
    gfx_basic_arrays_on(GFX_ARR_POS | GFX_ARR_UV);
    gfx_basic_client(xyz, uv);
    gfx_draw_indexed_client(idx, n);
    gfx_basic_arrays_off(GFX_ARR_POS | GFX_ARR_UV);
    gfx_basic_color(1, 1, 1, 1);
    gfx_basic_texture(1);
    gfx_depth_write(1);
}

/* ~Rain Splashes: a car of the frame for the spray behind it (splash.h), with ~Spray Drops its model's tyres and box. */
static void spray_car(int id, int body, const float pos[3], const float rot[9]) {
    SplashCar c;
    int k;
    if (!port_on(PORT_RAIN_SPLASHES)) return;
    memset(&c, 0, sizeof(c));
    c.id = id;
    memcpy(c.pos, pos, sizeof(c.pos));
    memcpy(c.rot, rot, sizeof(c.rot));
    if (port_value(PORT_SPRAY_DROPS) > 0.0f) {
        for (k = 0; k < 4; k++) {
            float hw = 0.0f, nut = 0.0f;
            if (!spin_body_wheel_geom(body, k, c.wheel[k], &c.wheel[k][3]) || !(c.wheel[k][3] > 0.05f)) break;
            c.width[k] = spin_body_wheel_shape(body, k, &hw, &nut) && hw > 0.02f ? 2.0f * hw : 0.0f;
        }
        c.wheels = k == 4;
        if (!spin_body_car_box(body, c.lo, c.hi)) memset(c.hi, 0, sizeof(c.hi));
    }
    sky_spray_car(&c);
}

/* The beams of the frame (lights.c): every car on the track with its headlights shown, drawn or not. The rear view
   draws them with the driving and onboard cameras only. */
static void capture_beams(void) {
    LightsProjector p;
    int i, n = ai_count();
    lights_frame_begin(!g_spectator && (g_camera == CAM_COCKPIT || g_camera == CAM_NOSE || g_camera == CAM_TV_COCKPIT ||
                                        g_camera == CAM_ONBOARD));
    for (i = 0; i < n; i++) {
        float pos[3], rot[9];
        if (!ai_present(i)) continue;
        car_ai_pose(i, pos, rot);
        /* the port's spray behind the cars (~Rain Splashes) */
        spray_car(1 + i, ai_body(i), pos, rot);
        if (!spin_body_projector(ai_body(i), &p)) continue;
        lights_car(1 + i, &p, pos, rot, car_ai_head(i), g_follow_ai == i);
    }
    spray_car(0, 0, g_dp.player_pos, g_dp.player_rot);
    if (g_dp.sc_on && spin_body_projector(g_dp.sc_body, &p)) lights_car(-2, &p, g_dp.sc_pos, g_dp.sc_rot, wfx_sc_headlights(), 0);
    if (spin_body_projector(0, &p)) lights_car(0, &p, g_dp.player_pos, g_dp.player_rot, g_dp.player_state.headlights, g_follow_ai < 0);
}

/* The state the drawing reads of the track, its objects and the effects, as the steps left it (simthread.h). */
void publish(void) {
    int bad = objects_take_unfinite();
    track_publish();
    /* The port's rain, splashes and spray on the replayed moment's time while a replay plays (sky.h sky_scene_time). */
    sky_scene_time(rp_on(), replay_time());
    objects_publish();
    particles_publish();
    if (bad) {
        /* The objects' safety (objects.c obj_advance): it should never act; when it does, the log says so. */
        char line[120];
        snprintf(line, sizeof(line), "objects: %d free object(s) whose state was not a number, taken away", bad);
        ai_note(line);
    }
}

/* ---------- The number pylon (pylon.h; spec_circuits 11.1; from OnScreen's frame) ---------- Once a frame in a
   session: every second of real time, the car numbers of the first places on the scene's pylon. A car's number is its
   VEH's (the slot's copy, 7 characters), read once per session: index 0 the player, 1 + i AI i. */
static char (*g_pyl_num)[8];
static int g_pyl_num_n;
static unsigned g_pyl_frame;

void pylon_numbers_forget(void) {
    free(g_pyl_num);
    g_pyl_num = 0;
    g_pyl_num_n = 0;
}

static const char *pylon_car_number(int ai) {
    int k = ai + 1;
    if (k < 0) return "";
    if (k >= g_pyl_num_n) {
        int n = race_field_n() + 1, j;
        char(*grown)[8];
        if (n <= k) n = k + 1;
        grown = realloc(g_pyl_num, (size_t)n * sizeof(*grown));
        if (!grown) return "";
        for (j = g_pyl_num_n; j < n; j++) grown[j][0] = 1; /* 1: not read yet */
        g_pyl_num = grown;
        g_pyl_num_n = n;
    }
    if (g_pyl_num[k][0] == 1) {
        AiDash d;
        g_pyl_num[k][0] = 0;
        if (ai < 0) pylon_number_of(g_player_veh_path, g_pyl_num[k], sizeof(g_pyl_num[k]));
        else if (ai_dash(ai, &d)) pylon_number_of(d.veh_file, g_pyl_num[k], sizeof(g_pyl_num[k]));
    }
    return g_pyl_num[k];
}

/* ---------- The automatic director (camera.h; spec_cameras 7.2; in the camera manager's frame) ---------- While armed,
   at its time: the group picked pressed (twice when it is not the current mode), one time in three the car ahead
   watched; the camera commands are not read meanwhile. Its time runs on the session's clock (a replay's |step|). */
static float g_dir_clock = -1.0f;
unsigned g_dir_frame;
static int g_dir_test; /* test word "director": armed from the session's start, 1 to 15 s (the [AUTOLAUNCH] QuickRace's) */

static int director_mode(void) {
    int cam = view_cam();
    if (g_spectator || cam == CAM_TRACKSIDE) return 1;
    return cam == CAM_NOSE ? CAMMODE_DRIVING : cam == CAM_COCKPIT ? CAMMODE_COCKPIT : cam == CAM_TV_COCKPIT ? CAMMODE_TV
           : cam == CAM_ONBOARD ? CAMMODE_ONBOARD : CAMMODE_SWINGMAN;
}

static void director_press(int mode) {
    race_camera_press(mode == CAMMODE_DRIVING ? RACE_CAMS_DRIVING : mode == CAMMODE_SWINGMAN ? RACE_CAMS_SWINGMAN
                      : mode == CAMMODE_ONBOARD ? RACE_CAMS_ONBOARD : RACE_CAMS_TRACKING);
}

void director_frame(void) {
    float dt;
    int mode, twice, next;
    if (g_dir_test && !camera_director_armed() && g_session_count) camera_director_arm(1, 15);
    if (!camera_director_armed()) {
        g_dir_clock = -1.0f;
        return;
    }
    dt = g_dir_clock < 0.0f ? 0.0f : g_clock - g_dir_clock;
    g_dir_clock = g_clock;
    if (!camera_director_tick(dt < 0.0f ? -dt : dt, director_mode(), &mode, &twice, &next)) return;
    director_press(mode);
    if (twice) director_press(mode);
    if (next) {
        if (g_driving) {
            view_vehicle(-1, &g_drive_watch);
        } else {
            /* The monitor: the car one place ahead of the watched one (View Next Vehicle). */
            int cap = race_field_n(), n, i;
            RaceStanding *st = malloc((size_t)(cap > 0 ? cap : 1) * sizeof(RaceStanding));
            if (st) {
                n = race_standings(st, cap);
                for (i = 0; i < n; i++) {
                    if (st[i].ai == (g_watch >= 0 ? g_watch : -1)) {
                        g_watch = st[(i - 1 + n) % n].ai;
                        break;
                    }
                }
                free(st);
            }
        }
    }
}

void race_test_director(int on) {
    g_dir_test = on;
    if (!on) camera_director_disarm();
}

void pylon_frame(void) {
    unsigned frame = glview_frame_number();
    if (frame == g_pyl_frame && g_pyl_frame) return;
    g_pyl_frame = frame;
    if (pylon_due()) {
        int cap = race_field_n() + 1, n, i;
        RaceStanding *st = malloc((size_t)cap * sizeof(RaceStanding));
        const char **nums = malloc((size_t)cap * sizeof(const char *));
        if (st && nums) {
            n = race_standings(st, cap);
            for (i = 0; i < n; i++) nums[i] = pylon_car_number(st[i].ai);
            pylon_draw(nums, n);
        }
        free(st);
        free(nums);
    }
    track_set_scoreboard(pylon_texture());
}

/* The pieces knocked off the cars (their objects as objects_publish found them): each with its car's model and, for an
   AI car, its livery. A piece of a car no longer in the session is not drawn. */
/* A piece more drawn this frame (g_dp.piece). */
static DrawPiece *draw_piece_add(void) {
    if (g_dp.npieces >= g_dp.piece_room) {
        g_dp.piece_room = g_dp.piece_room ? g_dp.piece_room * 2 : 32;
        g_dp.piece = xrealloc(g_dp.piece, sizeof(DrawPiece) * (size_t)g_dp.piece_room);
    }
    return &g_dp.piece[g_dp.npieces++];
}

static void capture_pieces(void) {
    int n = objects_drawn_count(), na = ai_count(), id, k;
    g_dp.npieces = 0;
    if (na > g_dp.lv_room) {
        g_dp.lv = xrealloc(g_dp.lv, sizeof(DrawLivery) * (size_t)na);
        g_dp.lv_room = na;
    }
    for (k = 0; k < na; k++) g_dp.lv[k].ok = 0;
    for (id = 0; id < n; id++) {
        DrawPiece *d;
        float pos[3], rot[9];
        int car, type, index, shadow, ai, body;
        if (!objects_drawn_piece(id, &car, &type, &index, &shadow, pos, rot)) continue;
        if (car == AI_GRID_PLAYER) {
            ai = -1;
            body = 0;
        } else if (car == AI_GRID_SC) {
            if (!g_dp.sc_on) continue;
            ai = -2;
            body = g_dp.sc_body;
        } else {
            ai = car - AI_GRID_FIELD;
            if (ai < 0 || ai >= na || !ai_present(ai)) continue;
            body = ai_body(ai);
            if (!g_dp.lv[ai].ok) {
                ai_livery(ai, g_dp.lv[ai].dir, sizeof(g_dp.lv[ai].dir), g_dp.lv[ai].paint, sizeof(g_dp.lv[ai].paint));
                g_dp.lv[ai].ok = 1;
            }
        }
        d = draw_piece_add();
        memcpy(d->pos, pos, sizeof(d->pos));
        memcpy(d->rot, rot, sizeof(d->rot));
        d->ai = ai;
        d->body = body;
        if (ai >= 0) {
            ReplayView rv;
            d->gone = rp_view(ai, &rv) ? 0x3FFFFu & ~rv.parts : ai_parts_gone(ai);
        } else {
            d->gone = ai == -2 ? g_dp.sc_gone : g_dp.player_gone;
        }
        d->half = type != OBJ_WHEEL && index >= PHYS_CHUNK ? index / PHYS_CHUNK : 0;
        if (d->half) index %= PHYS_CHUNK;
        d->bit = type == OBJ_WHEEL ? index : type == OBJ_WING ? 4 + index : 6 + index;
        if (d->half) {
            /* A half the air tore off is drawn once its car's history has it torn off at or before the time drawn (a
               replay going back before its tear shows it on its car; its object would already stand at its first event
               after it), and then for good: a repair (at the pits, the car reloaded at the monitor) puts the piece back
               on the car while its old half lies on the track, as the game's pieces do (spec_circuits 10.6). */
            unsigned c = hub_hist_cut_by(ai >= 0 ? 1 + ai : ai == -1 ? 0 : -2, rp_on() ? (float)replay_time() : g_clock);
            if (!((c >> (2 * (d->bit - 4)) & 3u) & (unsigned)d->half)) {
                g_dp.npieces--;
                continue;
            }
        }
        /* (A half casts no shadow of its own: the shadow is the whole piece's.) */
        d->shadow = d->half ? 0 : shadow;
    }
}

/* The ends each crew has mended (crew.h crew_mended_ends): the cars' soft panels there drawn at rest from then. */
static void capture_crew_mended(void) {
    int k, na = ai_count();
    float z = 0.0f;
    unsigned ends = crew_mended_ends(0, &z);
    spin_car_soft_mend(0, ends, z);
    for (k = 0; k < na; k++) {
        z = 0.0f;
        ends = crew_mended_ends(CREW_SLOT_AI(k), &z);
        spin_car_soft_mend(1 + k, ends, z);
    }
}

/* The damage crews' pieces (crew.h crew_pieces: a car's own pieces in its men's hands, laid down or fitted) drawn as
   the pieces knocked off are, with their car's model and livery, and the pieces each crew is replacing left out of its
   car (crew_hidden_parts). After capture_crew and capture_cars. */
static void capture_crew_pieces(void) {
    CrewPiece cp[48];
    int n, k, na = ai_count();
    capture_crew_mended();
    if (!crew_drawn()) return;
    n = crew_pieces(cp, (int)(sizeof(cp) / sizeof(cp[0])));
    for (k = 0; k < n; k++) {
        int ai = cp[k].slot - CREW_SLOT_AI(0);
        DrawPiece *d;
        if (cp[k].slot == 0) {
            ai = -1;
        } else if (ai < 0 || ai >= na || ai >= g_dp.lv_room || !ai_present(ai)) {
            continue;
        } else if (!g_dp.lv[ai].ok) {
            ai_livery(ai, g_dp.lv[ai].dir, sizeof(g_dp.lv[ai].dir), g_dp.lv[ai].paint, sizeof(g_dp.lv[ai].paint));
            g_dp.lv[ai].ok = 1;
        }
        d = draw_piece_add();
        memcpy(d->pos, cp[k].pos, sizeof(d->pos));
        memcpy(d->rot, cp[k].rot, sizeof(d->rot));
        d->ai = ai;
        d->body = ai < 0 ? 0 : ai_body(ai);
        d->bit = cp[k].bit;
        d->shadow = 0;
        d->half = cp[k].half;
        d->gone = cp[k].gone;
    }
    g_dp.player_gone |= crew_hidden_parts(0);
    for (k = 0; k < g_dp.ncars; k++) g_dp.car[k].gone |= crew_hidden_parts(CREW_SLOT_AI(g_dp.car[k].ai));
}

/* The player's wheels' TREAD images (~Tread Per Wheel, port.h: each wheel its own compound's; the game's: the car's, on
   the four) and their compounds, whose tyres ~Compound Tyre Meshes draws. */
static void player_tyres(SpinWheels *wheels) {
    int i;
    if (port_on(PORT_TREAD_PER_WHEEL)) phys_tread_wheels(wheels->tread);
    else for (i = 0; i < 4; i++) wheels->tread[i] = phys_tread_image();
    phys_wheel_compounds(wheels->compound);
}

void capture_cars(void) {
    int i, n = ai_count();
    g_dp.ncars = 0;
    if (n > g_dp.car_room) {
        g_dp.car = xrealloc(g_dp.car, sizeof(DrawCar) * (size_t)n);
        g_dp.car_room = n;
    }
    for (i = 0; i < n; i++) {
        DrawCar *c;
        if (!g_ai_vis[i]) continue;
        if (!ai_present(i) || ai_remote_hidden(i)) continue;
        c = &g_dp.car[g_dp.ncars++];
        memset(&c->wheels, 0, sizeof(c->wheels));
        car_ai_wheels(i, c->wheels.steer, c->wheels.roll, c->wheels.offset);
        hub_draw(1 + i, &c->wheels, 1);
        car_ai_spin(i, &c->wheels);
        car_ai_pose(i, c->pos, c->rot);
        ai_livery(i, c->dir, sizeof(c->dir), c->paint, sizeof(c->paint));
        c->ai = i;
        c->body = ai_body(i);
        /* Its pieces knocked off: the replay's present parts when it plays, else its physics'. */
        {
            ReplayView v;
            c->gone = rp_view(i, &v) ? 0x3FFFFu & ~v.parts : ai_parts_gone(i);
        }
        c->brake = car_ai_brake(i);
        /* Its discs, hot from its own braking (spec_objets_etat 7, the AI's physics); in a replay, the glows recorded. */
        ai_disc_temps(i, c->disc_t);
        c->glow_on = rp_on() && 1 + i <= RP_CARS && g_fx_rp_on[1 + i];
        if (c->glow_on) vfx_state_glow(g_fx_rp_state[1 + i], c->glow);
        /* Its headlights, rain light and reverse light (spec_phares 3, 5). */
        c->head = car_ai_head(i);
        /* The rain light forced in the pit lane for a car whose engine has SpeedLimiter (spec_phares 3.4). */
        c->rain = wfx_rain_light(1 + i, g_clock, ai_rain_forced(i));
        /* A car whose driver has left it is shown empty (spec_replacements 8.3). */
        c->driver_out = ai_driver_out(i);
        c->reverse = car_ai_reverse(i);
        /* The steering wheel follows the AI's own steering command (spec_vue 5.1). */
        c->steer = car_ai_steer_input(i);
        c->parked = car_ai_parked(i);
        /* The image of its BACKFIRE instance (spec_effets 7.2). */
        c->backfire = vfx_backfire_frame(1 + i, rp_on() ? replay_time() : g_clock, spin_body_backfire_frames(c->body));
    }
    {
        /* The mod's safety car, from its rFm; during a replay, as recorded at its slot (spec_replay 8.3). Its wheels are
           an AI car's (spec_safetycar 3.3.2), each by its own suspension, and its steering wheel by its command. */
        float spin[4] = {0, 0, 0, 0};
        unsigned sc_rp_gone = 0;
        int spin_gate = 1, tread[4] = {0, 0, 0, 0};
        memset(&g_dp.sc_wheels, 0, sizeof(g_dp.sc_wheels));
        if (rp_on()) {
            ReplayView v;
            char path[PATH_CAP];
            g_dp.sc_on = replay_view(RP_SC_SLOT, &v) && (g_dp.sc_body = ai_sc_body()) >= 0 &&
                         apps_safety_car(path, sizeof(path), g_dp.sc_dir, sizeof(g_dp.sc_dir), g_dp.sc_paint, sizeof(g_dp.sc_paint));
            if (g_dp.sc_on) {
                memcpy(g_dp.sc_pos, v.pos, sizeof(g_dp.sc_pos));
                memcpy(g_dp.sc_rot, v.rot, sizeof(g_dp.sc_rot));
                rp_wheels(&v, g_dp.sc_wheels.steer, g_dp.sc_wheels.roll, g_dp.sc_wheels.offset);
                g_dp.sc_steer = v.steer;
                memcpy(spin, v.wheel, sizeof(spin));
                spin_gate = 0;
                sc_rp_gone = 0x3FFFFu & ~v.parts;
            }
        } else {
            g_dp.sc_on = ai_safety_car(g_dp.sc_pos, g_dp.sc_rot, 0, 0, &g_dp.sc_body, g_dp.sc_dir, sizeof(g_dp.sc_dir),
                                       g_dp.sc_paint, sizeof(g_dp.sc_paint));
            /* Drawn where the game draws it: its last tick carried to the frame's clock. */
            if (g_dp.sc_on) ai_sc_pose_shown(g_dp.sc_pos, g_dp.sc_rot);
            /* It is an AI car (type 1) for its blurred images (spec_objets_etat 2.2). */
            if (g_dp.sc_on) ai_wheel_spin(-1, spin, tread);
            if (g_dp.sc_on) ai_wheel_compounds(-1, g_dp.sc_wheels.compound);
            if (g_dp.sc_on) ai_wheels(-1, g_dp.sc_wheels.steer, g_dp.sc_wheels.roll, g_dp.sc_wheels.offset);
            g_dp.sc_steer = ai_steer_input(-1);
        }
        if (g_dp.sc_on) {
            memcpy(g_dp.sc_wheels.spin, spin, sizeof(spin));
            g_dp.sc_wheels.spin_set = 1;
            g_dp.sc_wheels.spin_gate = spin_gate;
            memcpy(g_dp.sc_wheels.tread, tread, sizeof(tread));
            hub_draw(-2, &g_dp.sc_wheels, 1);
            ai_disc_temps(-1, g_dp.sc_disc);
        }
        g_dp.sc_gone = g_dp.sc_on ? (rp_on() ? sc_rp_gone : ai_sc_parts_gone()) : 0;
        g_dp.sc_warn = 0;
        if (g_dp.sc_on) {
            AiYellowInfo yi;
            ai_yellow_info_peek(&yi);
            g_dp.sc_warn = yi.sc_on;
        }
    }
    {
        /* Our car. */
        SpinWheels *wheels = &g_dp.player_wheels;
        SpinCarState *state = &g_dp.player_state;
        PhysProbe probe;
        ReplayView rv;
        int replayed = rp_view(-1, &rv);
        phys_wheels(wheels->steer, wheels->roll, wheels->offset);
        /* On the full physics, its wheels' axles and carriers (camber, toe), as the game draws them. */
        wheels->full = phys_wheel_axes(wheels->axle, wheels->up);
        /* Its blurred images (spec_objets_etat 2.2): its wheels' spins, ungated on the full physics (type 0); driven by
           the AI (type 1), within the 400 m gate. */
        phys_wheel_spin(wheels->spin);
        player_tyres(wheels);
        wheels->spin_set = 1;
        wheels->spin_gate = pl_ai();
        phys_probe(&probe);
        memset(state, 0, sizeof(*state));
        state->headlights = race_headlights_shown();
        state->brake = pl_brake();
        state->ai_driven = pl_ai();
        state->reverse = phys_gear_shown() < 0;
        /* Lit by the weather, or forced by the pit limiter available and switched on (spec_phares 5.4, 5.5). */
        state->rain_light = wfx_rain_light(0, g_clock, phys_has_speed_limiter() && g_limiter);
        /* The steering wheel shows the steering input itself, not the speed-reduced wheel angle (spec_vue 5.1.2). */
        state->steer = g_driving ? sim_fmaxf(-1.0f, sim_fminf(1.0f, g_steer_input)) : 0;
        if (replayed) {
            /* Our car at the replay time. */
            rp_wheels(&rv, wheels->steer, wheels->roll, wheels->offset);
            wheels->full = 0;
            memcpy(wheels->spin, rv.wheel, sizeof(wheels->spin));
            wheels->spin_gate = 0;
            state->headlights = rv.headlights;
            state->brake = rv.brake;
            state->reverse = rv.gear < 0;
            state->steer = sim_fmaxf(-1.0f, sim_fminf(1.0f, rv.steer));
            /* Its discs' glow as recorded (spec_objets_etat 7). */
            state->glow_set = g_fx_rp_on[0];
            if (state->glow_set) vfx_state_glow(g_fx_rp_state[0], state->glow);
        }
        /* Its hubs (~Hub Damage): the full physics' wheels stand where its moved hubs hold them already. */
        hub_draw(0, wheels, !wheels->full);
        /* The game's Steering Wheel Range; the car's own rotation with ~Steering Per Car (steering.h) */
        state->wheel_range = steering_drawn_rotation();
        state->backfire = vfx_backfire_frame(0, rp_on() ? replay_time() : g_clock, spin_body_backfire_frames(0));
        memcpy(state->brake_temp, probe.brake_temp, sizeof(state->brake_temp));
        g_dp.player_watched = g_follow_ai < 0;
        g_dp.player_vis = g_player_vis && !g_no_player;
        g_dp.player_gone = replayed ? 0x3FFFFu & ~rv.parts : phys_parts_gone();
        player_shown(g_dp.player_pos, g_dp.player_rot);
    }
    capture_pieces();
    /* the port's rain on the cars (rainfx.h): the weather's quantities of the frame */
    rainfx_frame(sky_scene_clock());
    capture_beams();
    capture_crew();
    capture_crew_pieces();
}

/* The pieces knocked off the cars, each where its object is, with its car's model and livery (spec_circuits 4.9). */
static void draw_pieces_exec(void) {
    int k;
    for (k = 0; k < g_dp.npieces; k++) {
        const DrawPiece *d = &g_dp.piece[k];
        int ghost = d->ai != -1;
        if (g_x_eye) spin_set_camera(g_x_eye, g_x_target);
        if (d->ai >= 0) {
            spin_use_body(d->body);
            spin_set_ghost_slot(ai_slot(d->ai));
            spin_set_ghost_livery(g_dp.lv[d->ai].dir, g_dp.lv[d->ai].paint);
            spin_set_draw_id(1 + d->ai);
        } else if (d->ai == -2) {
            spin_use_body(d->body);
            spin_set_ghost_slot(-1);
            spin_set_ghost_livery(g_dp.sc_dir, g_dp.sc_paint);
            spin_set_draw_id(-2);
        }
        spin_set_parts_gone(d->gone);
        if (d->half) spin_draw_chunk(d->bit, d->half, d->pos, d->rot, ghost);
        else spin_draw_piece(d->bit, d->pos, d->rot, ghost);
        spin_set_parts_gone(0);
        if (ghost) {
            spin_set_ghost_livery(0, 0);
            spin_use_body(0);
        }
    }
    spin_set_draw_id(0);
}

/* The cars drawn in the view being drawn: all (0), or those within this distance of the main camera (the wet ground's
   own view, wet_view_cars). */
float g_cars_near;

static int car_near_eye(const float pos[3]) {
    float dx = pos[0] - g_dp.eye[0], dy = pos[1] - g_dp.eye[1], dz = pos[2] - g_dp.eye[2];
    return g_cars_near <= 0.0f || dx * dx + dy * dy + dz * dz <= g_cars_near * g_cars_near;
}

/* The AI cars and the safety car; main_view: the main picture (the monitor's watched car), not the rear view. */
void draw_ai_exec(int main_view) {
    float garage = settings_value("Garage Detail", 1.0f);
    int k;
    for (k = 0; k < g_dp.ncars; k++) {
        const DrawCar *c = &g_dp.car[k];
        int watched = main_view && c->ai == g_dp.mon_watch;
        if (!car_near_eye(c->pos)) continue;
        /* g7: the followed AI car in its camera's display mode, in either view (spec_retros_cockpit 3). */
        if (c->ai == g_dp.watch_ai) spin_set_display(g_dp.disp_mode, !main_view || g_dp.look_rear);
        spin_use_body(c->body);
        spin_set_ghost_slot(ai_slot(c->ai));
        spin_set_ghost_livery(c->dir, c->paint);
        spin_set_ghost_brake(c->brake);
        spin_set_ghost_discs(c->disc_t);
        spin_set_ghost_glow(c->glow_on ? c->glow : 0);
        spin_set_ghost_lights(c->head, c->rain);
        spin_set_ghost_reverse(c->reverse);
        spin_set_draw_id(1 + c->ai);
        spin_set_ghost_backfire(c->backfire);
        spin_set_ghost_steer(c->steer);
        spin_set_ghost_driver(!c->driver_out);
        if (watched && g_dp.mon_cockpit) spin_focus_cockpit(1);
        /* The car watched on the monitor: arms shown and, a port addition, its paint at full size. */
        spin_set_watched(watched);
        /* Garage Detail: the LOD distances of a car parked at its garage (spec_perf 3.5). */
        if (c->parked) spin_set_lod_scale(garage);
        spin_set_parts_gone(c->gone);
        draw_posed(c->pos, c->rot, &c->wheels, 1);
        spin_set_parts_gone(0);
        spin_set_display(-1, 0);
        spin_focus_cockpit(0);
        spin_set_watched(0);
        spin_set_ghost_livery(0, 0);
        spin_set_ghost_lights(0, 0);
        spin_set_ghost_reverse(0);
        spin_set_ghost_backfire(0);
        spin_set_ghost_driver(1);
        spin_set_ghost_discs(0);
        spin_set_ghost_glow(0);
        spin_use_body(0);
    }
    if (g_dp.sc_on && car_near_eye(g_dp.sc_pos)) {
        spin_use_body(g_dp.sc_body);
        spin_set_ghost_slot(-1);
        spin_set_ghost_livery(g_dp.sc_dir, g_dp.sc_paint);
        spin_set_ghost_brake(0);
        spin_set_ghost_discs(g_dp.sc_disc);
        spin_set_ghost_steer(g_dp.sc_steer);
        /* Its headlights: the AI's rule (spec_phares 3). Its warning lights: its byte +0x17AF, "leading" (spec_circuits
           11.3). */
        spin_set_ghost_lights(wfx_sc_headlights(), 0);
        spin_set_ghost_warning(g_dp.sc_warn);
        spin_set_draw_id(-2);
        spin_set_parts_gone(g_dp.sc_gone);
        draw_posed(g_dp.sc_pos, g_dp.sc_rot, &g_dp.sc_wheels, 1);
        spin_set_parts_gone(0);
        spin_set_ghost_warning(0);
        spin_set_ghost_lights(0, 0);
        spin_set_ghost_livery(0, 0);
        spin_set_ghost_discs(0);
        spin_use_body(0);
    }
    spin_set_draw_id(0);
    draw_pieces_exec();
}

/* Test word "carsolo" (race_test_car_solo): the cars alone; the scale on the watched car's LOD distances that keeps its
   near meshes from the camera's distance. */
int g_test_car_solo;
float g_car_solo_lod = 1.0f;

void draw_car_exec(void *ctx) {
    (void)ctx;
    if (!g_test_car_solo) draw_ai_exec(1);
    spin_set_car_state(&g_dp.player_state);
    spin_set_watched(g_dp.player_watched);
    if (g_dp.player_watched) spin_set_display(g_dp.disp_mode, g_dp.look_rear);
    spin_set_parts_gone(g_dp.player_gone);
    if (g_test_car_solo) spin_set_lod_scale(g_car_solo_lod);
    if (g_dp.player_vis) draw_posed(g_dp.player_pos, g_dp.player_rot, &g_dp.player_wheels, 0);
    spin_set_parts_gone(0);
    spin_set_display(-1, 0);
    spin_set_watched(0);
    /* The box outline, in the main view only (the game draws it in the main camera's view). */
    outline_draw(g_x_eye, g_dp.h);
}

/* The rear view's cars (spec_perf 1.7, spec_retros_cockpit 1.6): every car the frame selected, the watched one with
   the rear view's switches of its display mode (the Self In ... Rearview keys). */
void draw_mirror_cars_exec(void *ctx) {
    (void)ctx;
    draw_ai_exec(0);
    spin_set_car_state(&g_dp.player_state);
    spin_set_watched(g_dp.player_watched);
    if (g_dp.player_watched) spin_set_display(g_dp.disp_mode, 1);
    spin_set_parts_gone(g_dp.player_gone);
    if (g_dp.player_vis) draw_posed(g_dp.player_pos, g_dp.player_rot, &g_dp.player_wheels, 0);
    spin_set_parts_gone(0);
    spin_set_display(-1, 0);
    spin_set_watched(0);
}

/* ---- shadows (spec_ombres; shadows.c) ---- */

/* shadow_car_draw's index of the knocked-off pieces (their place in g_dp.piece added). */
#define SHADOW_DEBRIS_INDEX 1000

/* A car's casters into its shadow map (the callback of shadows_update): the car selected and posed as the main view
   draws it. index: the place in g_dp.car, g_dp.ncars the safety car, -1 our car. */
static void shadow_car_draw(int index, void *ctx) {
    (void)ctx;
    if (index >= SHADOW_DEBRIS_INDEX) {
        int k = index - SHADOW_DEBRIS_INDEX;
        if (k < g_dp.npieces) spin_shadow_draw_piece(g_dp.piece[k].body, g_dp.piece[k].bit, g_dp.piece[k].pos, g_dp.piece[k].rot);
        return;
    }
    if (g_x_eye) spin_set_camera(g_x_eye, g_x_target);
    if (index < 0) {
        spin_set_car_state(&g_dp.player_state);
        spin_set_watched(g_dp.player_watched);
        spin_set_parts_gone(g_dp.player_gone);
        spin_set_draw_id(0);
        spin_shadow_draw_car(g_dp.player_pos, g_dp.player_rot, &g_dp.player_wheels, 0);
        spin_set_parts_gone(0);
        spin_set_watched(0);
    } else if (index >= g_dp.ncars) {
        spin_use_body(g_dp.sc_body);
        spin_set_parts_gone(g_dp.sc_gone);
        spin_set_draw_id(-2);
        spin_shadow_draw_car(g_dp.sc_pos, g_dp.sc_rot, &g_dp.sc_wheels, 1);
        spin_set_draw_id(0);
        spin_set_parts_gone(0);
        spin_use_body(0);
    } else {
        const DrawCar *c = &g_dp.car[index];
        int watched = c->ai == g_dp.mon_watch;
        spin_use_body(c->body);
        if (watched && g_dp.mon_cockpit) spin_focus_cockpit(1);
        spin_set_watched(watched);
        if (c->parked) spin_set_lod_scale(settings_value("Garage Detail", 1.0f));
        spin_set_parts_gone(c->gone);
        spin_set_draw_id(1 + c->ai);
        spin_shadow_draw_car(c->pos, c->rot, &c->wheels, 1);
        spin_set_draw_id(0);
        spin_set_parts_gone(0);
        spin_focus_cockpit(0);
        spin_set_watched(0);
        spin_use_body(0);
    }
}

/* The cars of the main view into the sun's cascades (track_sun_shadows, ~Dynamic Shadows): every car the view draws, as
   it draws them (the player's car in its cockpit mode in a cockpit view), their opaque parts only (spin.c's caster
   pass). */
static void sun_cars_exec(void *ctx) {
    (void)ctx;
    draw_ai_exec(1);
    spin_set_car_state(&g_dp.player_state);
    spin_set_watched(g_dp.player_watched);
    if (g_dp.player_watched) spin_set_display(g_dp.disp_mode, g_dp.look_rear);
    spin_set_parts_gone(g_dp.player_gone);
    if (g_dp.player_vis) draw_posed(g_dp.player_pos, g_dp.player_rot, &g_dp.player_wheels, 0);
    spin_set_parts_gone(0);
    spin_set_display(-1, 0);
    spin_set_watched(0);
}

/* A car of the frame given to shadows.c: the sphere of its body's shadow mesh at its pose. */
static void shadow_car_add(int index, int id, int body, const float pos[3], const float rot[9]) {
    ShadowSpec spec;
    float c[3], w[3], r;
    int k;
    if (!spin_body_shadow(body, &spec, c, &r)) return;
    for (k = 0; k < 3; k++) w[k] = pos[k] + rot[k] * c[0] + rot[3 + k] * c[1] + rot[6 + k] * c[2];
    shadows_car(index, id, &spec, w, r, rot);
}

/* The frame's shadow maps for the main view prepared in g_dp (shadows_update through track_shadow_maps), once: before
   the frame's picture is begun when the view is already prepared (race_offscreen_execute), else right before the view
   (race_draw_execute). The cars that cast (spec_ombres 8): every car the view draws with Shadows 2 or more; a car
   seen from its own cockpit (ours, the monitor's watched one) only with Shadows 3 or more. */
void shadow_maps_exec(void) {
    int level = shadows_level(), k;
    if (!g_dp.view || g_dp.shadows_done) return;
    g_dp.shadows_done = 1;
    /* The port's rain on the cars: its tiled maps' steps (~Rain Car Drops, rainfx.h), the water on the followed car's
       glass (~Rain Windscreen) */
    rainfx_maps_frame();
    rainfx_glass_frame(g_dp.watch_ai >= 0 ? 1 + g_dp.watch_ai : 0, g_dp.cockpit_view, g_dp.eye);
    /* The port's clouds' shadow map (~Cloud Shadows) and sun cascades (~Dynamic Shadows), from the main view's camera:
       its LOD and its cars. */
    sky_cloud_shadow_render(g_dp.eye);
    if (track_sun_shadows_on()) {
        track_set_lens(g_dp.lens[0], g_dp.lens[1]);
        track_set_view_range(g_dp.range[0], g_dp.range[1]);
        if (g_dp.cockpit_view) spin_set_view(SPIN_VIEW_COCKPIT);
        g_x_eye = g_dp.eye;
        g_x_target = g_dp.target;
        track_sun_shadows(g_dp.eye, sun_cars_exec, 0);
        g_x_eye = g_x_target = 0;
        if (g_dp.attached) spin_set_view(SPIN_VIEW_OUTSIDE);
    }
    /* The port's cars' cover map (~Rain Car Shelter), from the main view's camera: its LOD and its cars, as they are drawn
       (spin.c's cover pass adds a car's outside body in a cockpit view). */
    if (track_car_cover_on()) {
        track_set_lens(g_dp.lens[0], g_dp.lens[1]);
        track_set_view_range(g_dp.range[0], g_dp.range[1]);
        if (g_dp.cockpit_view) spin_set_view(SPIN_VIEW_COCKPIT);
        g_x_eye = g_dp.eye;
        g_x_target = g_dp.target;
        {
            /* The main view's pictures, which alone read the map: a car they cannot show anything of is left out of it. */
            MainView mv[3];
            int n = main_views(mv), i;
            track_car_cover_view(0, 0, 0, 0, 0);
            for (i = 0; i < n; i++) track_car_cover_view(g_dp.eye, mv[i].target, mv[i].have_up ? mv[i].up : 0, mv[i].rect[2], mv[i].rect[3]);
        }
        track_car_cover(g_dp.eye, sun_cars_exec, 0);
        g_x_eye = g_x_target = 0;
        if (g_dp.attached) spin_set_view(SPIN_VIEW_OUTSIDE);
    }
    if (level <= 0) return;
    shadows_cars_begin();
    if (shadows_moving_allowed()) {
        for (k = 0; k < g_dp.ncars; k++) {
            const DrawCar *c = &g_dp.car[k];
            if (c->ai == g_dp.mon_watch && g_dp.mon_cockpit && level < 3) continue;
            shadow_car_add(k, 1 + c->ai, c->body, c->pos, c->rot);
        }
        if (g_dp.sc_on) shadow_car_add(g_dp.ncars, -2, g_dp.sc_body, g_dp.sc_pos, g_dp.sc_rot);
        if (g_dp.player_vis && (!g_dp.cockpit_view || level >= 3)) shadow_car_add(-1, 0, 0, g_dp.player_pos, g_dp.player_rot);
        {
            /* The knocked-off pieces that have a shadow of their own (spec_ombres 1.4). */
            ShadowSpec spec;
            float c[3], w[3], r;
            int n, k;
            for (n = 0; n < g_dp.npieces; n++) {
                const DrawPiece *d = &g_dp.piece[n];
                if (!d->shadow || !spin_piece_shadow(d->body, d->bit, &spec, c, &r)) continue;
                for (k = 0; k < 3; k++) w[k] = d->pos[k] + d->rot[k] * c[0] + d->rot[3 + k] * c[1] + d->rot[6 + k] * c[2];
                shadows_car(SHADOW_DEBRIS_INDEX + n, -3, &spec, w, r, d->rot);
            }
        }
    }
    track_set_lens(g_dp.lens[0], g_dp.lens[1]);
    track_set_view_range(g_dp.range[0], g_dp.range[1]);
    if (g_dp.cockpit_view) spin_set_view(SPIN_VIEW_COCKPIT);
    if (g_dp.have_up) track_set_camera_up(g_dp.up);
    g_x_eye = g_dp.eye;
    g_x_target = g_dp.target;
    track_shadow_maps(g_dp.w, g_dp.h, g_dp.eye, g_dp.target, shadow_car_draw, 0);
    g_x_eye = g_x_target = 0;
    if (g_dp.attached) spin_set_view(SPIN_VIEW_OUTSIDE);
}
