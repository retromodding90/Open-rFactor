/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The AI's steps besides the traffic: the start's lanes and throttle, the recovery, the retirement, the warnings,
   the marks and the lane's journal, the stall's approach and the draft. */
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

/* Standing start, once per race at the green. The front row keeps its latitude. Each later row aims
   2 m to one side of the nearer lane of the row ahead: a coin picks the side to try first, a lane is
   taken only inside 3 m of the car and on the road, else the car keeps its own latitude. The lanes of
   a row are the references of the next. The offset holds 100 m, then fades (see ai_update). */
void start_lanes(const float *player, float clock) {
    int idx[g_count + 1], grid[g_count + 1];
    float lat[g_count + 1], lo[g_count + 1], hi[g_count + 1], lane[g_count + 1], dry[g_count + 1];
    float refs[2];
    int n = 0, nref = 0, i, j;
    for (i = -1; i < g_count && n < g_count + 1; i++) {
        const float *pos;
        TrackPoint p;
        int wp, g;
        if (i < 0) {
            if (!player || g_race.player_grid < 0) continue;
            pos = player;
            g = g_race.player_grid + 1;
            wp = nearest_branch(pos[0], pos[2], 0);
        } else {
            if (g_bot[i].state != ST_GRID || g_bot[i].grid <= 0) continue;
            pos = g_bot[i].pos;
            g = g_bot[i].grid;
            wp = ahead_of(&g_bot[i], 0);
        }
        if (wp < 0 || !wp_line(wp, &p)) continue;
        idx[n] = i;
        grid[n] = g;
        lat[n] = point_lat(&p, pos);
        dry[n] = p.dry;
        lo[n] = p.width_l > 0.5f ? -p.width_l : -1.0e6f;
        hi[n] = p.width_r > 0.5f ? p.width_r : 1.0e6f;
        n++;
    }
    /* Grid order. */
    for (i = 1; i < n; i++) {
        for (j = i; j > 0 && grid[j] < grid[j - 1]; j--) {
            int ti = idx[j], tg = grid[j];
            float tl = lat[j], tlo = lo[j], thi = hi[j], td = dry[j];
            idx[j] = idx[j - 1]; grid[j] = grid[j - 1]; lat[j] = lat[j - 1]; lo[j] = lo[j - 1]; hi[j] = hi[j - 1]; dry[j] = dry[j - 1];
            idx[j - 1] = ti; grid[j - 1] = tg; lat[j - 1] = tl; lo[j - 1] = tlo; hi[j - 1] = thi; dry[j - 1] = td;
        }
    }
    i = 0;
    while (i < n) {
        int row = (grid[i] - 1) / 2, end = i, k;
        while (end < n && (grid[end] - 1) / 2 == row) end++;
        for (k = i; k < end; k++) {
            lane[k] = lat[k];
            if (row > 0 && nref > 0) {
                float wlo = lat[k] - 3.0f, whi = lat[k] + 3.0f, ref = refs[0], first, second;
                if (wlo < lo[k]) wlo = lo[k];
                if (whi > hi[k]) whi = hi[k];
                if (nref > 1 && fabsf(refs[1] - lat[k]) < fabsf(refs[0] - lat[k])) ref = refs[1];
                first = (game_rand() & 1) ? ref - 2.0f : ref + 2.0f;
                second = 2.0f * ref - first;
                if (first >= wlo && first <= whi) lane[k] = first;
                else if (second >= wlo && second <= whi) lane[k] = second;
            }
        }
        nref = 0;
        for (k = i; k < end && nref < 2; k++) refs[nref++] = lane[k];
        i = end;
    }
    for (i = 0; i < n; i++) {
        Bot *b;
        if (idx[i] < 0) continue;
        b = &g_bot[idx[i]];
        b->line = 8;
        b->lat = lat[i];
        b->lat_e = lat[i] - dry[i];
        b->lat_set = 1;
        b->start_off = lane[i] - dry[i];
        b->start_run = 0;
        /* No line change for 0..9.98 s after the green. */
        b->line_lock = clock + (float)(game_rand() % 500) * 0.02f;
    }
}

/* One step of the blips' throttle (the game's table of 26 values): sin(0.05 k) to four decimals. */
static float blip_step(int k) {
    return rintf(sim_sinf(0.05f * (float)k) * 10000.0f) / 10000.0f;
}

/* A car waiting in a race's lights' phase (the controller's phase 4; spec_drapeaux 3.6), from the phase's
   start (the lights' launch, 3 s before the first light): brake 1 and the wheel straight as in
   any wait, neutral asked at every tick (grid_rev), and the throttle:
   - while the time since the first light (the steward's clock of the lights, so negative before it) is at most
     2.5 + 2 x (1/7) x (the car's index in the list of vehicles mod 8) s (+0x3EF8: the player's car 0, the field from 1 in
     the order the cars were added: Bot.slot), blips: at the end of a part (a placing's 0 at once) the next one begins,
     press and rest in turn, the tick of the change at 0; a press lasts (rand() % 100) x 0.01 s and reads the table
     rising, step floor(25 d) with d the time since the part began held to [0, 1]; a rest lasts 1 + (rand() % 100) x 0.02 s
     and reads it from its top down, step 25 - floor(25 d), then 0;
   - after that the revs held: 0.5 + 0.004 x ((launch speed +0x3174 + stored limit +0x317C) / 2 - the engine's speed
     +0x3178), speeds in rad/s, held to [0, 1].
   The real game's race 043 (the player's car under the AI, index 0): blips from the lights' launch (1.55 s) to 2.5 s
   after the first light, each rest from 0.949, then 14,614 rpm held at a throttle of 0.270, the middle of its launch
   speed (9,516.8 rpm) and its limit (18,615) less 57.4 rad/s.
   The phase reads the session's double (at 53 bits): the window, kept in the register, against the double
   less the first light's float; the part's end compared with the double, its start the double's float, the time into
   the part the double less that start stored as a float; a part's end the float of the double (stored across the
   rand() call) plus its length. */
static float grid_throttle(Bot *b, double clock) {
    float launch, limit, w, thr;
    if (2.5f + 2.0f * ((1.0f / 7.0f) * (float)(b->slot % 8)) >= clock - g_race.lights_t0) {
        float d;
        int k;
        if (clock >= b->blip_end) {
            b->blip_t0 = clock;
            b->blip_up = !b->blip_up;
            if (b->blip_up) b->blip_end = (float)(game_rand() % 100) * 0.01f + (float)clock;
            else b->blip_end = (float)(game_rand() % 100) * 0.02f + (float)clock + 1.0f;
            return 0;
        }
        d = clock - b->blip_t0;
        if (d < 0) d = 0;
        else if (d > 1.0f) d = 1.0f;
        k = (int)(d * -25.0f);
        return blip_step(b->blip_up ? -k : 25 + k);
    }
    phys_ai_rev_speeds(&launch, &limit, &w);
    thr = (float)((((double)limit + (double)launch) * 0.5 - (double)w) * (double)0.004f + 0.5);
    if (thr < 0) thr = 0;
    else if (thr > 1.0f) thr = 1.0f;
    return thr;
}

void grid_rev(Bot *b, float dt) {
    PhysInput in;
    /* In the tick: its buffer is the live car (capture saves it, nothing to copy). */
    phys_state_use(b->car);
    pull_car(b);
    /* Neutral at once (at every tick of the phase). */
    phys_ai_neutral();
    memset(&in, 0, sizeof(in));
    in.brake = 1.0f;
    in.select_gear = 0;
    in.throttle = grid_throttle(b, g_clock_s);
    wait_pedals(b, &in.throttle, &in.brake);
    b->brake = in.brake;
    /* The pedals sent (the sound's throttle, the telemetry's brake), the car stepped here. */
    b->thr_out = in.throttle;
    b->cmd = in;
    phys_set_pass_front(b->front_z);
    phys_step_ai(&in, dt, spin_passes());
    pull_car(b);
    capture(b);
}

/* Track heading at a waypoint, in the yaw convention (nose = (-sin, -cos)). */
float track_heading(const TrackPoint *p) {
    TrackPoint n;
    if (p->next < 0 || !wp_line(p->next, &n)) return 0;
    return sim_atan2f(-(n.x - p->x), -(n.z - p->z));
}

/* Target of the spin brake and of the reverse (modes 0 and 1, spec_erreurs 3.5): the nearer road edge, counted from the
   line point E (wl' = width_l - 1.5 + lp, wr' = width_r - 1.5 - lp): on its side, half way between the collision width
   (wp_dwidth) less 1.5 m and that edge, held to the road outside qualifying. Without wp_dwidth, the road edge. */
static float nearest_edge(int w, const TrackPoint *p, float lat) {
    float wl = p->width_l > 0.5f ? p->width_l : 5.0f;
    float wr = p->width_r > 0.5f ? p->width_r : 5.0f;
    float lp = p->dry, wlp = wl - 1.5f + lp, wrp = wr - 1.5f - lp, le = lat - lp, t;
    if (!g_aw_ok || w < 0 || w >= g_aw_n || !(g_aw_dl[w] > 0.5f) || !(g_aw_dr[w] > 0.5f))
        return fabsf(lat - wr) + 1.0f <= fabsf(lat + wl) ? wr : -wl;
    if (fabsf(le - wrp) + 1.0f <= fabsf(le + wlp)) t = 0.5f * ((g_aw_dr[w] - 1.5f) + wrp);
    else t = -0.5f * ((g_aw_dl[w] - 1.5f) + wlp);
    if (!g_race.qualifying) {
        if (t > wrp) t = wrp;
        if (t < -wlp) t = -wlp;
    }
    return lp + t;
}

/* After a spin or a stop the car rejoins on the edge line nearest it (inside - 3.5 m or
   outside + 3.5 m), off the racing line, and keeps it at least 5 s. */
static void realign(Bot *b, float clock) {
    TrackPoint p;
    b->rec = REC_NONE;
    b->rec_guard = clock + 2.0f;
    if (b->retired || b->wp < 0 || !wp_line(b->wp, &p)) return;
    if (g_lines <= 1) {
        b->line = 8;
        b->recovering = 1;
        return;
    }
    /* Mode 2: the nearer edge line, then 2 s before another line change (spec_erreurs 3.5). The game sets it at once;
       the port fades to it (0.005 per tick) so the aimed point does not jump 3.5 m. */
    {
        float lc = car_lat(b, &p);
        line_request(b, fabsf(lc - line_lat(&p, 6)) <= fabsf(lc - line_lat(&p, 10)) ? 6 : 10, 0.005f);
    }
    b->line_until = clock + 2.0f;
    b->recovering = 1;
}

/* Spin and stuck detection, then the recovery steps. Runs before the controls of the step.
   Spin: drift beta past 0.5 rad above 0.5 m/s adds 5 to a counter, otherwise it loses 1; past 50
   the car brakes. Stuck: less than 1 m in 4 s (outside the guard) starts a reverse. */
void recover_step(Bot *b, float clock) {
    TrackPoint p;
    float beta, head, gw[4], lat;
    int have = b->wp >= 0 && wp_line(b->wp, &p);
    beta = wrap_pi(sim_atan2f(-b->vel[0], -b->vel[2]) - b->yaw);
    /* The game runs the detection and the recovery at every tick its state machine drives the car (a state above 4, the
       state machine driving), whatever the state: the pit lane, the way out of the garage and of the stall included. */
    if ((b->state != ST_TRACK && b->state != ST_PIT) || b->retired || !have) {
        b->rec = REC_NONE;
        b->slip_n = 0;
        return;
    }
    head = wrap_pi(b->yaw - track_heading(&p));
    lat = car_lat(b, &p);
    phys_wheel_grip(gw);
    if (b->rec == REC_NONE) {
        if (fabsf(beta) > 0.5f && b->speed > 0.5f) b->slip_n += 5.0f;
        else if (b->slip_n > 0) b->slip_n -= 1.0f;
        if (b->slip_n > 50.0f) {
            b->slip_n = 0;
            if (g_lines > 1) b->rec = REC_BRAKE;
        }
    }
    if (b->rec == REC_NONE || b->rec == REC_UNSTICK) {
        if (clock >= b->stuck_next) {
            float dx = b->pos[0] - b->stuck_pos[0], dy = b->pos[1] - b->stuck_pos[1], dz = b->pos[2] - b->stuck_pos[2];
            if (b->rec == REC_UNSTICK) {
                /* The reverse ends at the deadline, whether the car moved or not (4 s at most), with the guard of 2 s
                   that keeps the same deadline from starting another. */
                b->rec = g_lines > 1 ? REC_STOP : REC_NONE;
                b->rec_guard = clock + 2.0f;
            } else if (b->stuck_next > 0 && dx * dx + dy * dy + dz * dz < 1.0f && clock > b->rec_guard) {
                b->rec = REC_UNSTICK;
                b->slip_n = 0;
            }
            memcpy(b->stuck_pos, b->pos, sizeof(b->stuck_pos));
            b->stuck_next = clock + 4.0f;
        }
    }
    switch (b->rec) {
    case REC_BRAKE:
        b->rec_lat = nearest_edge(b->wp, &p, lat);
        if (b->speed < 4.0f || (gw[2] > 0.9f && gw[3] > 0.9f)) {
            if (fabsf(beta) <= 1.5f) realign(b, clock);
            else if (fabsf(head) > 1.5f) {
                b->rec_guard = clock + 3.0f;
                b->rec = REC_BACK;
            } else if (b->speed < 0.2f) {
                realign(b, clock);
            }
        }
        break;
    case REC_BACK: {
        /* The step's flag "on the track" (0x5978). */
        int on_road = b->on_track;
        int sliding = b->speed >= 4.0f && (gw[2] <= 0.9f || gw[3] <= 0.9f);
        b->rec_lat = nearest_edge(b->wp, &p, lat);
        if (fabsf(head) < 0.5f) b->rec = REC_BRAKE;
        else if (!(clock <= b->rec_guard && ((fabsf(lat - b->rec_lat) >= 1.5f && on_road) || sliding))) b->rec = REC_STOP;
        break;
    }
    case REC_UNSTICK: {
        float bear = sim_atan2f(-(p.x - b->pos[0]), -(p.z - b->pos[2]));
        b->rec_lat = 0;
        if (fabsf(wrap_pi(bear - b->yaw)) < 0.5f) {
            b->rec = g_lines > 1 ? REC_STOP : REC_NONE;
            b->rec_guard = clock + 2.0f;
        }
        break;
    }
    case REC_STOP:
        b->rec_lat = 0;
        if (b->speed < 0.2f) realign(b, clock);
        break;
    default:
        break;
    }
}

/* Retirement, at the 5 s checks (spec_stands 3.6): mechanical state 2 (a failure that puts the car out: engine, brakes,
   suspension, a wheel torn off), the fuel gone, or fewer than four wheels (the port also keeps its broken engine). The
   car aims 5 m past the nearer road edge (or keeps going if already that far out) and brakes once inside the last
   quarter metre of the road. Stopped off the road, it is put in its garage; the safety car, which the game's checks do
   not leave out, stays there (ai_tick). The checks run for every driving state above 4 (for them all): on the track and
   in the pit lane alike, the ways out of the garage and of the stall included (the port's ST_PIT). So a car that
   Vehicle Removal put out of use in the lane (stuck there 30 s) retires at its next check and, outside a race, is put
   in its garage. */
static int retire_state(const Bot *b) {
    return b->state == ST_TRACK || b->state == ST_PIT;
}

void retire_check(Bot *b, float clock) {
    /* A retiring car in a race: its engine is cut again at each of its 5 s checks (the physics call applies it,
       spec_ai_physics 12). */
    if (b->retired == 1 && g_race.race && retire_state(b) && clock >= b->check_next) {
        b->check_next = clock + 5.0f;
        b->engine_cut = 1;
    }
    if (b->retired || !retire_state(b) || b->finished) return;
    if (clock >= b->check_next) {
        int wing;
        float susp;
        b->check_next = clock + 5.0f;
        if (phys_ai_mech(0) == 2 || b->fuel <= 0.001f || phys_engine_dead() || phys_damage_state(&wing, &susp) > 0) {
            b->retired = 1;
            if (g_race.race) b->engine_cut = 1;
        }
        /* Has to pit with its gearbox stuck, more than two laps from the end: it asks for the pits now (the same
           checks), where its race ends (begin_stop); the request is ignored in the lane (spec_stands 3.7). */
        else if (b->state == ST_TRACK && g_race.race && phys_ai_mech(0) == 1 && phys_ai_box_stuck() && b->laps + 2 < session_laps() && !b->want_pit && !b->to_box &&
                 !(g_ai_yel.pits_closed || g_ai_yel.state == 2))
            b->want_pit = 1;
    }
    if (b->retired) {
        /* The reason the monitor shows (spec_commissaire 2.1): the game keeps the first failure it saw (the car's own,
           spec_annexes_physique 2.12: engine 1, gearbox 2, suspension 4, brakes 5, a wheel torn off 6), then the dry
           tank. */
        b->dnf_why = phys_dnf_reason() ? phys_dnf_reason() : b->wheels_off > 0 ? 6 : b->fuel <= 0.001f ? 9 : 0;
        b->rec = REC_NONE;
    }
}

void retire_aim(Bot *b) {
    TrackPoint p;
    float lat, wl, wr;
    if (b->wp < 0 || !wp_line(b->wp, &p)) return;
    lat = car_lat(b, &p);
    /* The game's retirement reads the step's latitude (0x5744). */
    wl = p.width_l > 0.5f ? p.width_l : 5.0f;
    wr = p.width_r > 0.5f ? p.width_r : 5.0f;
    if (lat < -wl - 5.0f) b->rec_lat = lat - 0.5f;
    else if (lat > wr + 5.0f) b->rec_lat = lat + 0.5f;
    else b->rec_lat = fabsf(lat + wl + 5.0f) <= fabsf(lat - wr - 5.0f) ? -wl - 5.0f : wr + 5.0f;
}

int retire_braking(const Bot *b) {
    TrackPoint p;
    float lat;
    if (b->wp < 0 || !wp_line(b->wp, &p)) return 1;
    lat = car_lat(b, &p);
    return lat < -((p.width_l > 0.5f ? p.width_l : 5.0f) - 0.25f) || lat > (p.width_r > 0.5f ? p.width_r : 5.0f) - 0.25f;
}

/* Who warns the cars behind: a car rejoining until healthy (whatever its place), and, only while it is on the track
   (0x5978), a car in a recovery step, a retiring car, or an ordinary car on the main path well under its line speed for
   a while or pointing off the track (the game tests the flag before each mark). The flag is the step's own (0x5978,
   step_lat: the latitude of the car's point R at a new waypoint, held between), not one measured again from the car's
   origin at each tick. The ordinary car's mark is the waypoint step's (step = 1: every car before every controller,
   step_marks), the others the tick's (the tick's line block and the recovery and retirement steps it calls: step = 0,
   in the car's controller, before its passes). */
static float warn_ref(Bot *b) {
    AiVeh *const AV = veh_sel(b);
    return b->rec_target > 1.0f ? b->rec_target : ((b->wp < AV->lim_n && AV->lim) ? AV->lim[b->wp] * (b->pace_now > 0 ? b->pace_now : 1.0f) : AV->top);
}

void warn_behind(Bot *b, int self, float clock, int step) {
    TrackPoint p;
    float vref, head;
    if (b->state != ST_TRACK || b->wp < 0 || !wp_line(b->wp, &p)) return;
    vref = warn_ref(b);
    if (step) {
        if (b->speed > 0.8f * vref || b->speed > 40.0f) b->ok_t = clock;
        head = fabsf(wrap_pi(b->yaw - track_heading(&p)));
        if (b->rec == REC_NONE && !b->retired && b->on_track && p.branch == 0 && (clock - b->ok_t > 1.0f || head > 0.7f) &&
            vref - 5.0f > b->speed)
            post_mark(b, self);
        return;
    }
    if (b->recovering && ((clock - b->ok_t < 0.5f && b->speed > 0.75f * vref) || b->speed > 50.0f)) b->recovering = 0;
    if (b->recovering || b->rec == REC_STOP ||
        ((b->rec == REC_BRAKE || b->rec == REC_BACK || b->rec == REC_UNSTICK || b->retired == 1) && b->on_track && b->speed < vref))
        post_mark(b, self);
}

/* The lane's braking mark (at the end of every car's waypoint step): a car driving (not waiting, not stopped, not at
   rest in its garage) whose current waypoint is on branch 1, on the track there (0x5978: the widths + 1 m), braking
   harder than 5 m/s2 (0.2 (|v + a 1 s| - |v|) under -1) and faster than the formation's speed Vf (FormationSpeedKPH;
   strictly) marks its own waypoint full width at its speed for 0.25 s: the cars behind it on the pit branch see in
   their braking walk that it brakes. The safety car is left out as for the other marks of the port. */
static void lane_brake_mark(const Bot *b, int self) {
    TrackPoint p;
    float vf = g_ai_yel.vf > 1.0f ? g_ai_yel.vf : game_kph_ms(80.0f);
    if (b->state == ST_GRID || b->state == ST_GARAGE || b->state == ST_STOP || b->wp < 0 || !wp_line(b->wp, &p) || p.branch != 1)
        return;
    if (!(b->acc_trend < -1.0f) || !(b->speed > vf)) return;
    if (!b->on_track) return;
    post_full(b, self, 0.25f);
    if (g_lane_log) {
        char d[48];
        snprintf(d, sizeof(d), "acc=%.2f vf=%.1f", b->acc_trend, vf);
        lane_note(b, "mark", d);
    }
}

/* The waypoint step of every car before any controller (the game's general pass: the waypoint step for every car, then
   the controller for every car): its latitude and its flag "on the track" (step_lat), then the marks of its step, the
   lane's braking mark and the slow car's, from the car as its last passes left it (the waypoint passed after them,
   ai_tick's end). Every controller of the tick then reads the same latitudes and marks, whatever its place in the
   order. */
void step_marks(float clock, float dt) {
    AiVeh *av0 = AV;
    PerfT *pt0 = PT;
    int i;
    if (!(dt > 0) || !g_hold) return;
    for (i = -2; i < g_count; i++) {
        int is_sc = i == -2, is_pl = i == -1;
        Bot *b = is_sc ? sc_bot() : is_pl ? &g_bot[PL_ID] : &g_bot[i];
        if (is_sc && (!g_lead.shown || !b->car)) continue;
        if (is_pl && !g_pl_ai) continue;
        if (!b->car || b->state == ST_GRID || b->state == ST_GARAGE || b->state == ST_STOP) continue;
        rho_step(b);
        step_lat(b);
        if (is_sc) continue;
        warn_behind(b, is_pl ? PL_ID : i, clock, 1);
        lane_brake_mark(b, is_pl ? PL_ID : i);
    }
    AV = av0;
    PT = pt0;
}

/* "lanelog" (lane_note): the car's step on the pit branch going in, the wp_wpse point passed, and its new contact records
   in the lane with the nearest other car (the player, the field). Reads only. */
void lane_journal(Bot *b, const float *player, float player_speed) {
    TrackPoint p, q;
    char d[200];
    int br = (b->wp >= 0 && wp_line(b->wp, &p)) ? p.branch : 0, in = b->state == ST_PIT && !b->outbound;
    if (in && br != 0 && b->jl_br == 0) {
        b->jl_vmax = b->speed;
        lane_note(b, "enter", "");
    }
    if (in && br != 0 && b->speed > b->jl_vmax) b->jl_vmax = b->speed;
    if (b->wp != b->jl_wp && b->jl_wp >= 0 && wp_line(b->jl_wp, &q) && q.wpse && br != 0) {
        snprintf(d, sizeof(d), "vmax=%.1f", b->jl_vmax);
        lane_note(b, "wpse", d);
    }
    if (b->crec > b->jl_crec && (b->state == ST_PIT || b->state == ST_STOP || br != 0)) {
        float hx, hz, best = 1.0e9f, gd = 0, cl = 0, sd = 0;
        int j, who = -9, ost = -1, ole = 0;
        heading_fwd(b->yaw, &hx, &hz);
        for (j = -1; j < g_count; j++) {
            const float *pos, *vel;
            float dx, dz, d2;
            if (j >= 0 && (&g_bot[j] == b || !g_bot[j].car || g_bot[j].state == ST_GARAGE)) continue;
            if (j < 0 && !player) continue;
            pos = j < 0 ? player : g_bot[j].pos;
            vel = j < 0 ? g_player_rival.vel : g_bot[j].vel;
            dx = pos[0] - b->pos[0];
            dz = pos[2] - b->pos[2];
            d2 = dx * dx + dz * dz;
            if (d2 < best) {
                best = d2;
                who = j;
                gd = dx * hx + dz * hz;
                sd = dx * hz - dz * hx;
                cl = (b->vel[0] - vel[0]) * hx + (b->vel[2] - vel[2]) * hz;
                if (gd < 0) cl = -cl;
                ost = j < 0 ? -1 : g_bot[j].state;
                ole = j < 0 ? 0 : g_bot[j].lane_entry;
            }
        }
        snprintf(d, sizeof(d), "rec=%d other=%d ost=%d ole=%d dist=%.1f gap=%.1f side=%.1f close=%.1f pv=%.1f br=%d", b->crec - b->jl_crec,
                 who, ost, ole, sqrtf(best), gd, sd, cl, player_speed, br);
        lane_note(b, "contact", d);
    }
    if (!in && b->state != ST_STOP) b->jl_vmax = 0;
    b->jl_br = in ? br : 0;
    b->jl_wp = b->wp;
    b->jl_crec = b->crec;
}

/* The car its stall is taken by (an AI index, PL_ID the player's car; -1 the stall is free) and that car's stop state:
   the rule of hold_for_stall, read without acting (crew_track reads it too). */
int stall_taken_by(const Bot *b, int *state) {
    StallMate sm;
    float d3[3], my2;
    int j, self = (int)(b - g_bot);
    for (j = 0; j < 3; j++) d3[j] = (b->car ? b->cgw[j] : b->pos[j]) - b->stall[j];
    my2 = d3[0] * d3[0] + d3[1] * d3[1] + d3[2] * d3[2];
    for (j = -1; j < g_count; j++) {
        if (!stall_mate(b, j, &sm)) continue;
        if (sm.stop == 3 || sm.at_stall || sm.leaving || (sm.stop == 2 && (sm.d2 < my2 || (sm.d2 == my2 && sm.who < self)))) {
            if (state) *state = sm.stop;
            return sm.who;
        }
    }
    return -1;
}

/* ~Shared Stall Waits A Lap (port.h), in the lane: the game's approach ignores a car standing at its own stall (a car
   within sqrt 3 m of its garage spot or its stall is no neighbour), which for two cars of one pit is the deciding car's
   stall, so the second car of a pit drives into the first. With the choice, a car heading for its stall
   (approach_stall) while another car of its pit is served or waits there, stands on it, is on its way out of it (the
   game's states 10 and 19), or is in the lane for it nearer to it (it gets there first; the nearer of the two goes, the
   lower index at a tie) holds on the lane's line short of its stall, where the approach would start moving toward the
   stall (1.34 K from the mark, spec_garage 3.6): its ceiling A the distance left to that point, the lane's single-file
   law (spec_peloton 4.10: v_o + d' - 7) behind a car standing 7 m past it, then the brake 1 within 0.5 m of it (the
   stop's own test), until the stall is free; then it turns into its stall as usual, and only then calls its animated
   crew (crew_track). The cars behind it in the lane's file stop behind it (pit_file). A car meets this after the lap's
   wait (stall_wait_lap) only when it came in anyway: its fuel short of one more lap, a stop asked without the decision
   (the human player's own, a session's end, a retirement). 1 while it holds. */
static int hold_for_stall(Bot *b, const TrackPoint *lane) {
    char text[240], name[32];
    float dx, dz, s, k, gap;
    int by, st = 0;
    by = stall_taken_by(b, &st);
    if (by < 0) {
        if (b->hold_by > 0) {
            snprintf(text, sizeof(text), "goes on to its stall: free after %.2f s", g_ai_clock - b->hold_t0);
            stall_note(b, text);
            b->hold_by = 0;
        }
        return 0;
    }
    {
        float ref[2];
        bot_ref(b, ref);
        dx = b->stall[0] - ref[0];
        dz = b->stall[2] - ref[1];
    }
    s = point_lat(lane, b->stall);
    k = fabsf(s) + 10.0f;
    if (k > 28.0f) k = 28.0f;
    gap = sqrtf(dx * dx + dz * dz) - 1.34f * k;
    b->stall_hold = 1;
    b->hold_v = gap > 0 ? gap : 0;
    b->force_on = 0;
    b->stall_brake = 0;
    if (b->hold_by != by + 1) {
        snprintf(text, sizeof(text), "holds short of its stall, %.1f m from the point 1.34 K = %.1f m before its mark: %s of its pit (%d) there (state %d)",
                 gap, 1.34f * k, mate_name(by, name, sizeof(name)), b->team, st);
        stall_note(b, text);
        if (b->hold_by == 0) b->hold_t0 = g_ai_clock;
        b->hold_by = by + 1;
    }
    return 1;
}

/* Into the stall. A stall stub with its link (every pit of the installed AIWs but Brianza_JR's and a few of
   Barcelona_GP, Mills and NAS_BritishGP): with s the stall's latitude off the lane and K = min(|s| + 10, 28): from 1.34
   K the car moves toward the stall (s -/+ 5, not past the lane line), from K it aims 3 m beyond the stall, under 0.5 K
   at the stall itself. Under 0.5 m from it, or past it, full brake; stopped (under 0.5 m/s) the car is set on
   PitPos/PitOri and served. (The game measures that within -10 to 50 m of the stall along the lane, which its stub's
   stall always is when the car is that close; beyond, the same.) A stall waypoint without a link: below. */
void approach_stall(Bot *b) {
    TrackPoint lane, nx;
    float s, dx, dz, d, along, k, ldx = 0, ldz = -1, l;
    b->stall_aim0 = 0;
    b->stall_hold = 0;
    if (b->state != ST_PIT || b->outbound || b->stop_wp < 0 || b->to_box || !wp_line(b->stop_wp, &lane)) {
        if (b->exit_phase != 10) b->force_on = 0;
        b->stall_brake = 0;
        b->hold_by = 0;
        return;
    }
    if (approach_on(b) && b->wp >= 0) {
        /* The stall's distance the approach keeps (0x597C): the stall waypoint's lane distance less the car's
           waypoint's; within -10 to 50 m, with a link the horizontal distance from R to the stall waypoint, without one
           100. The port's choice ~AI Turns Into Its Stall (a stall without a stub approached as a stub's): the distance
           from R to PitPos. The walk reads it (walk_in). */
        float D = lane_d(b->stall_g) - lane_d(b->wp);
        if (D > -10.0f && D < 50.0f) {
            TrackPoint g;
            float ref[2], gx = b->stall[0], gz = b->stall[2];
            if (b->stall_lk >= 0 && wp_line(b->stall_g, &g)) {
                gx = g.x;
                gz = g.z;
            }
            bot_ref(b, ref);
            D = b->stall_lk >= 0 || b->stall_turn ? sqrtf((gx - ref[0]) * (gx - ref[0]) + (gz - ref[1]) * (gz - ref[1])) : 100.0f;
        }
        b->stall_d = D;
    }
    if (port_on(PORT_SHARED_STALL_WAITS) && hold_for_stall(b, &lane)) return;
    if (b->stall_lk < 0 && b->stall_g >= 0 && b->wp >= 0 && !b->stall_turn) {
        /* A stall waypoint without a link (no stall stub: Brianza_JR), the walk's [H]: its distance D along the lane
           less the car's waypoint's. Within -10 to 50 m the game takes D as 100 m (the straight distance to the
           waypoint as the "projection", always positive): no imposed latitude, no stop, and the walk has no point with
           the curvature 0.8; from 50 m on, nothing either. At 10 m past it (D <= -10): throttle 0, brake 1, the stall
           waypoint's own latitude (its wp_path, the lane's line) and the aim on the current waypoint; once under 0.5
           m/s the car is put on PitPos / PitOri and served. So the car drives past its stall at the lane's speed,
           brakes once its waypoint is 10 m beyond the stall's, and is set back on its stall at rest: what the real
           game's recordings 035, 037 and 039 show (the BMW at Brianza_JR stopped 15 m past its stall, the Hammer 44 m,
           both set on PitPos in the same 1/40 s). The game reads no session here (a race's approach is a
           practice's). */
        float D = lane_d(b->stall_g) - lane_d(b->wp);
        TrackPoint g;
        if (D > -10.0f) {
            b->force_on = 0;
            b->stall_brake = 0;
            return;
        }
        b->stall_brake = 1;
        if (b->speed < 0.5f) {
            b->force_on = 0;
            b->stall_brake = 0;
            begin_stop(b);
            return;
        }
        b->force_on = 1;
        b->force_lat = wp_line(b->stall_g, &g) ? g.path0 : 0;
        b->stall_aim0 = 1;
        return;
    }
    s = point_lat(&lane, b->stall);
    {
        float ref[2];
        bot_ref(b, ref);
        dx = b->stall[0] - ref[0];
        dz = b->stall[2] - ref[1];
    }
    d = sqrtf(dx * dx + dz * dz);
    if (lane.next >= 0 && wp_line(lane.next, &nx)) {
        ldx = nx.x - lane.x;
        ldz = nx.z - lane.z;
        l = sqrtf(ldx * ldx + ldz * ldz);
        if (l > 1.0e-3f) { ldx /= l; ldz /= l; }
    }
    along = dx * ldx + dz * ldz;
    k = fabsf(s) + 10.0f;
    if (k > 28.0f) k = 28.0f;
    if (d >= 1.34f * k) {
        b->force_on = 0;
    } else {
        b->force_on = 1;
        if (d >= k) b->force_lat = s > 0 ? sim_fmaxf(s - 5.0f, 0) : sim_fminf(s + 5.0f, 0);
        else if (d >= 0.5f * k) b->force_lat = s > 0 ? s + 3.0f : s - 3.0f;
        else {
            /* Within half K: the stall's latitude, and the aim on the current waypoint (its fraction kept): the walk
               sets the slot to 0 after the aim's own slot (spec_garage 3.6; read by the bounds, the lateral law and the
               steering of this tick). */
            b->force_lat = s;
            b->stall_aim0 = 1;
        }
    }
    if (d < 0.5f || along < 0) b->stall_brake = 1;
    if (b->stall_brake && b->speed < 0.5f) {
        b->force_on = 0;
        b->stall_brake = 0;
        begin_stop(b);
    }
}

/* Drafting (spec_annexes_physique 4.1, spec_aero_joueur 10): every car on the track (the player, the safety car, the
   field out of its garage) leaves a wake along its arc and samples the others'. X is the CG (the car's origin plus its
   vehicle's CG turned with it). The player's samples go to its physics now (the live car is the player's); each AI car
   keeps the mean of its two for its ticks. */

/* g7: the player's wake mean, kept for the cockpit's vibration (spec_retros_cockpit 6). */
float g_player_wake[3];

void draft_update(void) {
    PhysWakeCar w[g_count + 2];
    Bot *who[g_count + 2];
    int n = 0, i, k;
    if (g_player_on && g_hold && !g_pl_ai) {
        memset(&w[n], 0, sizeof(w[n]));
        /* The player's point for the wakes: its whole CG aimed at by the placement (physics_aero.c). */
        phys_draft_point(w[n].cg);
        for (k = 0; k < 3; k++) {
            w[n].z[k] = g_player_rival.rot[6 + k];
            w[n].vel[k] = g_player_rival.vel[k];
        }
        phys_accel(w[n].acc);
        w[n].def = 0;
        who[n++] = 0;
    }
    for (i = -2; i < g_count; i++) {
        Bot *b = i == -2 ? sc_bot() : i == -1 ? &g_bot[PL_ID] : &g_bot[i];
        float cg[3];
        if (i == -2 && !g_lead.shown) continue;
        if (i == -1 && !g_pl_ai) continue;
        if (!b->car || b->state == ST_GARAGE) continue;
        memset(&w[n], 0, sizeof(w[n]));
        sim_to_world(b->rot, veh_of(b)->cg, cg);
        for (k = 0; k < 3; k++) {
            w[n].cg[k] = b->pos[k] + cg[k];
            w[n].z[k] = b->rot[6 + k];
            w[n].vel[k] = b->vel[k];
            w[n].acc[k] = b->acc[k];
        }
        w[n].def = phys_state_def(b->car);
        who[n++] = b;
    }
    /* The player's car not among them (at the monitor, parked in its garage; or driven by the AI, which keeps its own
       in its bot): no wake of its own counted here, its mean is 0 (the game samples every vehicle, the parked one in
       its garage out of every wake). */
    if (!(g_player_on && g_hold && !g_pl_ai)) memset(g_player_wake, 0, sizeof(g_player_wake));
    if (n < 2) {
        for (i = 0; i < n; i++) memset(w[i].wake, 0, sizeof(w[i].wake));
    } else {
        phys_wake(w, n);
    }
    for (i = 0; i < n; i++) {
        if (!who[i]) {
            phys_set_wake(w[i].wake[0], w[i].wake[1]);
            for (k = 0; k < 3; k++) g_player_wake[k] = 0.5f * (w[i].wake[0][k] + w[i].wake[1][k]);
        } else
            for (k = 0; k < 3; k++) who[i]->wake[k] = 0.5f * (w[i].wake[0][k] + w[i].wake[1][k]);
    }
}
