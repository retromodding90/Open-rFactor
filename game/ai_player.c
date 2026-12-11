/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The player's car under the AI (Toggle AI Control; spec_controle_ia): its bot made, synchronised, reset, taken
   and given back, and what the game reads of it. */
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

/* ---------- Toggle AI Control: the player's car driven by the AI (spec_controle_ia) ---------- */

/* What the player's car takes from the formation's files and the caution's queue, where it is the FORM_PLAYER entity
   (g_fpl): its file, rank, the car it follows, its position along them; its timing sector. */
void pl_sync(Bot *b, float clock) {
    (void)clock;
    if (g_fpl.on || g_files_load) {
        b->ffile = g_fpl.file;
        b->frank = g_fpl.rank;
        b->follow = g_fpl.follow;
        b->flaps = g_fpl.flaps;
        b->fprog = g_fpl.prog;
        b->fx = g_fpl.x;
    }
    b->tsec = g_fpl.tsec;
    b->sec1 = g_fpl.sec1;
    b->ystat = g_pl_ystat;
    /* Its formation's state comes from its reset (pl_reset, 17 or 25 with its slot aimed, in the phases 1 and 3) or,
       waiting on its slot in the formation's phase, from the state 0 (20, then 17 or 24, below in ai_tick); a car
       racing there (6: the pit exit's line turned its 25 into a 6) stays so. */
    b->yq = !g_form && g_fpl.on && b->state == ST_TRACK;
    if (b->yq && !b->yel) b->yel = b->ffile == 1 ? 21 : 22;
    /* Out of the files: as the field's cars, mode 21 or 22 ends at the restart's green (6); with no caution (0) it goes
       to mode 7 at this tick (yel_drive), and 14 keeps to the lane (yel_change). */
    if (!b->yq && (((b->yel == 21 || b->yel == 22) && g_ai_yel.state != 0) || (b->yel == 14 && g_ai_yel.state == 6))) b->yel = 0;
    if (g_pl_prologue) {
        /* The transition from the human, at the AI's first tick (the controller's prologue, spec_steer 3.9, spec_tick
           4.5): line 8; no imposed latitude; the lateral offset once the aim of the tick is known
           (pl_prologue_offset). */
        g_pl_prologue = 0;
        b->line = 8;
        b->force_on = 0;
        b->pro_o1 = 1;
    }
}

/* The prologue's lateral offset: the latitude of the velocity line at the aimed waypoint (the reachable range's t_v,
   0x5730) less the line's there, dropped if it would take the aim farther from the car's own latitude (the step's,
   0x5744) than the line is. */
void pl_prologue_offset(Bot *b) {
    TrackPoint pc;
    b->pro_o1 = 0;
    if (!b->aim_ok || !wp_line(b->aim_wp, &pc)) return;
    {
        float l = b->lam_car_e, d = b->t_vel - line_lat(&pc, 8);
        b->off1 = fabsf(l - d) > fabsf(l) ? 0 : d;
    }
}

/* The pole side of the grid (as ai_form_begin finds it): where the fourth slot's column lies from the pole's. */
static int pole_side_now(void) {
    float g0[3], g2[3], g3[3], yaw;
    if (track_grid(0, g0, &yaw) && track_grid(2, g2, &yaw) && track_grid(3, g3, &yaw))
        return (g0[0] - g2[0]) * (g3[2] - g2[2]) - (g3[0] - g2[0]) * (g0[2] - g2[2]) < 0;
    return 0;
}

/* The bot of the player's car, made at the first switch of a session: the player's vehicle and model, their pit, stall
   and garage, the talent of the player's name (spec 4.2), no plan (it pits for fuel or the end only, spec 4.4), no
   preferred line (spec 4.3). */
static void pl_bot_make(Bot *b) {
    float yaw;
    int pit = g_pl_pit >= 0 ? g_pl_pit : 0;
    bot_wipe(b);
    g_pl_phase = -1;
    apps_driver(b->name, sizeof(b->name), b->team_name, sizeof(b->team_name), b->cls, sizeof(b->cls));
    b->veh = 0;
    b->body = 0;
    b->slot = 0;
    b->front_z = spin_front_z(0);
    b->team = g_pl_pit;
    if (!track_pit(pit, b->stall, &b->stall_yaw)) memcpy(b->stall, b->pos, sizeof(b->stall));
    if (!(g_pl_pit >= 0 && track_garage(g_pl_pit, g_pl_spot >= 0 ? g_pl_spot : 0, b->home, &yaw)) && !track_garage(0, 0, b->home, &yaw)) {
        memcpy(b->home, b->stall, sizeof(b->home));
        yaw = b->stall_yaw;
    }
    b->home_yaw = yaw;
    stall_wp(b);
    b->grid = g_race.player_grid >= 0 ? g_race.player_grid + 1 : 0;
    b->fline = parity_line(b->grid, pole_side_now());
    /* Its grid slot's waypoint (a formation stop's aim) and the placement's file law output (99,999.9, no boost): the
       AI object of the player's car is placed with every car. */
    b->slot_wp = slot_wp_of(b, &b->slot_stub, b->slot_pos);
    b->fout = 99999.9f;
    b->fboost = 0;
    b->plan_ready = 1;
    b->plan_n = 0;
    b->pref = 8;
    b->pref_next = 1.0e30f;
    b->draft = -1;
    b->thr_cap = 1.0f;
    b->perf.ok = 0;
    b->perf_ref = 0;
    talent_player(b);
}

/* The state a reset of the AI gives from the session's phase (spec_tick 3.6): 0 in the phases 0, 2 and 4 (the car waits
   where it stands: the port's ST_GRID for the player's car, in its garage or anywhere); the formation's 17 (a rolling
   start) or 25 (a formation, then a standing start) in the phases 1 and 3, the car's own state with a standing start; 6
   (it races) in the phases 5, 7 and 8; 21 (the caution's queue) in the phase 6. */
enum { PH_WAIT, PH_RACE, PH_FORM, PH_QUEUE, PH_KEEP };

static int phase_state(void) {
    switch (g_race.phase) {
    case 0:
    case 2:
    case 4:
        return PH_WAIT;
    case 1:
    case 3:
        return g_race.form_type == 1 || g_race.form_type == 2 ? PH_FORM : PH_KEEP;
    case 5:
    case 7:
    case 8:
        return PH_RACE;
    case 6:
        return PH_QUEUE;
    default:
        return PH_KEEP;
    }
}

/* The player's service under way at its stall goes on under the AI (pl_reset at the stall: the game's state 2, which
   holds the car, brake 1, while the pit object's service runs on as it began, whatever drives the car; spec_controle_ia
   19): the AI's stop takes the service's own times (its start, its release with the crew's minimum stop, its jacks'
   tyre lines and time, the minimum stop's holds, the fuel's flow), not drawn again; its tyres and its repair put on the
   AI's car now (service_start: the game sets them at the service's start); no new stop is counted (race.c's pit object
   counts and ends it). At the release the car leaves as after its own stop (in a race the way out once the exit is
   allowed; outside a race its garage, its relay used). The car is live (ai_player_take). */
static void pl_serve_on(Bot *b, const AiPlayerService *s, float clock) {
    int w;
    b->state = ST_STOP;
    b->speed = 0;
    b->to_box = 0;
    b->want_pit = 0;
    b->leaving = 0;
    b->stall_d = 0;
    b->branch = 1;
    b->wp = near_on(b->pos, 1);
    if (b->wp < 0) b->wp = nearest_branch(b->pos[0], b->pos[2], 1);
    b->svc_kept = 1;
    b->svc_lines = s->lines;
    b->svc_t0 = s->t0;
    b->stop_until = s->until;
    b->svc_tyres = s->tyres;
    b->svc_jacks = 1;
    b->svc_mask = b->crew_mask = s->mask;
    b->svc_repair = s->repair;
    for (w = 0; w < 4; w++) {
        b->svc_hold[w] = s->hold[w];
        b->svc_down0[w] = s->down0[w];
        b->svc_lifted[w] = s->lifted[w];
    }
    b->svc_jack_delay = s->jack_delay;
    b->svc_one_lift = s->one_lift;
    b->svc_flow = s->flow;
    b->svc_from = s->from;
    b->svc_flow_t0 = s->flow_t0;
    b->fuel_target = s->to;
    b->svc_be = b->svc_bp = b->svc_bd = 0;
    /* the stop's end as after the AI's own (begin_stop, at the release): its laps then, its relay used */
    b->n0 = b->laps;
    if (!g_race.race) {
        int ends = b->relay < 6 && b->plan_end[b->relay];
        b->relay++;
        if (!ends || g_race.player_status != 0 || b->relay > b->plan_n || (g_race.qualifying && session_laps() <= b->laps + 2)) b->done = 1;
        b->need_fuel = 1;
        b->need_service = 1;
        b->garage_until = clock + 180.0f;
        b->garage_test = 0;
    } else if (b->relay < b->plan_n) {
        b->relay++;
    }
    if (b->car) {
        service_start(b);
        phys_state_save(b->car);
    }
}

/* The AI's reset of the car (spec_controle_ia 3.1 point 4, spec_tick 3.6), when it takes the car and, for a car waiting
   (state 0) outside a race, at the session's green: its state from the session's phase first (phase_state); then in the
   lane, its point R within 1.75 m of its stall's mark (3D) with the stop under way (the pit object's state neither 0
   nor 4): held there to be served (2: the service under way goes on, pl_serve_on; asked or coming in, it stops there
   and its stop begins), and no more of the reset (no line lock drawn); its R within GarageDepth of its garage's spot, a
   racing state drives out of it (11: straight out, then the lane), elsewhere in the lane it goes on through the lane
   (9); waiting, it stays where it is, brake on, until the session's green (in its garage before a session's start: it
   does not go out under the exit's red light); on the track it races, waits for the green, or runs the formation's or
   the caution's mode; no aimed waypoint, nothing imposed, the line 8 at once with no fade and no start lane, the
   offsets dropped, a line lock of 5 + 0.1 U{0..29} s, the steering centred. */
void pl_reset(Bot *b, int pit_state, int approach, const AiPlayerService *svc, double clock) {
    float gd = sim_dist3(b->ref, b->home), sd = sim_dist3(b->ref, b->stall);
    int lane = pits_at(b->pos), w, ps = phase_state(), at_stall = lane && pit_state != 0 && pit_state != 4 && sd <= 1.75f;
    /* With a standing start the phases 1 and 3 keep the car's state: 0 since the car was last placed (every placement),
       the port's other states as their game's (6 racing, 9 or 11 in the lane, 13 in the garage). */
    if (ps == PH_KEEP) ps = b->state == ST_GRID ? PH_WAIT : b->state == ST_GARAGE ? PH_KEEP : PH_RACE;
    b->rec = REC_NONE;
    b->recovering = 0;
    b->leaving = 0;
    b->exit_phase = 0;
    b->force_on = 0;
    b->stall_brake = 0;
    b->want_pit = 0;
    b->to_box = 0;
    b->lat_set = 0;
    b->aim_ok = 0;
    b->pass_w0 = -1;
    b->hist_on = 0;
    b->brake = 1.0f;
    b->steer = 0;
    b->lo_b = -100.0f;
    b->hi_b = 100.0f;
    b->wob_rho = 0;
    b->off1 = b->off2 = 0;
    b->start_off = 0;
    b->fade_w = 0;
    /* The game's reset ends with the grid's parity line (7 or 9 with several driving lines), Toggle AI Control then
       sets 8; the reset at the green does not. The player's grid number outside a race (+0x3D18, set at the session's
       start) is not read: the port keeps 8 (spec_garage 9.6). */
    b->line = 8;
    b->sigma = 0;
    b->draft = -1;
    /* (held at its stall the game's reset ends there, before its line lock's draw and the grace below) */
    if (!at_stall) {
        /* The slow-car tests' last good instant (+0x57E4) the session's double + 5 s: the car posts no slow-car mark
           (the clock's copy less it over 1 s; the human car's 3 s) in the 6 s after the reset unless it points off the
           track, and is healthy again at once in a recovery (under 0.5 s). */
        b->ok_t = (float)(clock + 5.0);
        b->line_lock = (float)clock + 5.0f + 0.1f * (float)(game_rand() % 30);
    }
    b->place_t = clock;
    b->form = 0;
    b->keep_file = 0;
    /* The formation's phase state (phases 1 and 3): before a standing start the grid slot is aimed at (0x57BC, the slot
       of grid + pitlanes, approach 40 m), whatever comes next; nothing else of the formation is set (the file law's
       output and boost stay as the last placement left them). */
    if (ps == PH_FORM && g_race.form_type == 1) {
        b->slot_armed = b->slot_wp >= 0;
        b->slot_in = 0;
    }
    if (at_stall && svc && pit_state == 3) {
        /* At its stall during its service: held there, the service going on (state 2), whatever the phase. */
        b->lane_out = 0;
        b->lane_entry = 1;
        b->outbound = 0;
        pl_serve_on(b, svc, clock);
        return;
    } else if (at_stall) {
        /* At its stall, the stop asked or coming in: stopped there and served (state 2), whatever the phase; past the
           XPITIN line. */
        b->state = ST_PIT;
        b->lane_out = 0;
        b->lane_entry = 1;
        b->branch = 1;
        b->wp = near_on(b->pos, 1);
        b->outbound = 0;
    } else if (lane && ps == PH_RACE && g_ai_garage_depth > 0 && gd < g_ai_garage_depth) {
        /* In its garage: out, straight along its garage's heading for GarageDepth, then the lane (state 11). */
        int br;
        b->state = ST_PIT;
        b->lane_out = 0;
        b->lane_entry = 0;
        b->outbound = 1;
        b->leaving = 1;
        br = 1;
        w = lane_join(b, &br);
        b->branch = w >= 0 ? br : 1;
        b->wp = w >= 0 ? w : near_on(b->pos, 1);
    } else if (lane && ps == PH_KEEP) {
        /* Waiting in its garage for its way out (13, after a stop outside a race): it stays so. */
        b->branch = 1;
        b->wp = near_on(b->pos, 1);
    } else if (lane) {
        /* In the lane: on through it (state 9); waiting (0), where it stands; the formation's or the caution's mode
           (17, 25, 21) without the lane's limit, as on the track. With its approach flag (the lane's entry line
           crossed, which the reset leaves) and its stop asked or coming in (the pit object's state 1 or 2), the 9
           approaches its stall: it stops there and is served. (The same flag after the stop, the pit object's state 4,
           would stop the car at its stall again and put it back on it before it leaves, read, not seen in the game, not
           ported: it goes on through the lane.) */
        b->state = ps == PH_RACE ? ST_PIT : ps == PH_WAIT ? ST_GRID : ST_TRACK;
        b->lane_out = 0;
        b->branch = 1;
        b->wp = near_on(b->pos, 1);
        b->outbound = 1;
        if (ps == PH_RACE && approach && (pit_state == 1 || pit_state == 2) && b->stop_wp >= 0) {
            b->outbound = 0;
            b->lane_entry = 1;
        }
    } else {
        /* On the track: racing, waiting (wherever it stands: on its grid slot before a race's start), or the
           formation's or the caution's mode. */
        b->branch = 0;
        b->wp = near_on(b->pos, 0);
        b->state = ps == PH_WAIT ? ST_GRID : ST_TRACK;
    }
    if (b->wp < 0) b->wp = nearest_branch(b->pos[0], b->pos[2], b->branch);
    /* The formation's states 17 (a rolling start) and 25 (a formation, then a standing start), in the garage, the lane
       or on the track: the parity line, no lateral offset, the file law (the controller, b->form). In the
       reconnaissance (phase 1) the files are those of the loading (ai_files_load). */
    if (ps == PH_FORM && b->state == ST_TRACK) b->form = g_race.form_type == 2 ? 17 : 25;
}

/* The car's type changed to the AI's without a reset of its AI (the type's change alone: the getting in with AI
   Controls Driver; the finish with No AI Control 0; the classification's end). In a session under way the type change
   refreshes the car's waypoint and resets the controller's state: the imposed latitude 0 and, from the state 0 every
   placement leaves, the race's 6, where the car stands: in its garage or the pit lane too (no way out of the garage, no
   lane limit: it does not wait for the session's green; outside a race the exit's red light fines only a human). A
   state the AI had kept stays. */
static void pl_type_ai(Bot *b, float clock) {
    int lane = pits_at(b->pos);
    b->force_on = 0;
    if (b->state == ST_GRID) {
        /* The placement's values: the line 8, the offsets and the lateral bounds, nothing aimed. */
        b->state = ST_TRACK;
        b->branch = lane ? 1 : 0;
        b->rec = REC_NONE;
        b->recovering = 0;
        b->leaving = 0;
        b->exit_phase = 0;
        b->stall_brake = 0;
        b->want_pit = 0;
        b->to_box = 0;
        b->lane_out = 0;
        b->outbound = 1;
        b->lat_set = 0;
        b->aim_ok = 0;
        b->pass_w0 = -1;
        b->hist_on = 0;
        b->brake = 1.0f;
        b->steer = 0;
        b->lo_b = -100.0f;
        b->hi_b = 100.0f;
        b->off1 = b->off2 = 0;
        b->start_off = 0;
        b->fade_w = 0;
        b->line = 8;
        b->form = 0;
        b->keep_file = 0;
        b->place_t = clock;
    }
    b->wp = near_on(b->pos, b->branch);
    if (b->wp < 0) b->wp = nearest_branch(b->pos[0], b->pos[2], b->branch);
}

int ai_player_take(int pit_state, int approach, const AiPlayerService *svc, double clock, int reset) {
    Bot *b = &g_bot[PL_ID];
    if (g_pl_ai || !g_hold || !g_bytes || !g_veh0.on) return 0;
    if (!phys_player_to_ai(g_tick_acc, g_veh0.even, g_veh0.spring, g_veh0.damp)) return 0;
    if (!b->car) {
        pl_bot_make(b);
        b->car = xmalloc((size_t)g_bytes);
    }
    phys_state_save(b->car);
    /* The compound it runs on (the setup's, or the one its crew mounted), for the port's weather tyres. */
    b->compound = phys_wheel_compound(0);
    b->wx_back = -1;
    b->wx_asked = 0;
    b->wline = -1.0f;
    pull_car(b);
    memcpy(b->tpos, b->pos, sizeof(b->tpos));
    memcpy(b->trot, b->rot, sizeof(b->trot));
    memcpy(b->prev, b->pos, sizeof(b->prev));
    b->prev_valid = 1;
    b->retired = 0;
    b->svc_kept = 0;
    if (reset) pl_reset(b, pit_state, approach, svc, clock);
    else pl_type_ai(b, clock);
    /* The transition from the human at the AI's first tick (the type changed: the controller's prologue, pl_sync). */
    g_pl_prologue = 1;
    g_pl_ai = 1;
    return 1;
}

int ai_player_serving(void) {
    const Bot *b = &g_bot[PL_ID];
    return g_pl_ai && b->state == ST_STOP && b->svc_kept;
}

/* The getting in of a car the AI drives (the vehicle of the AI's type): its starter armed, in its copy; the loaded car
   stays that copy. */
void ai_player_starter(void) {
    Bot *b = &g_bot[PL_ID];
    if (!g_pl_ai || !b->car) return;
    phys_state_load(b->car);
    phys_ai_starter_arm();
    phys_state_save(b->car);
}

/* The car the AI drives placed for a race's start (the phase's change): put as the AI's car (placed on the object: its
   engine running) onto its grid slot, stopped, waiting for the green (state 0). The loaded car stays its copy. */
int ai_player_to_slot(void) {
    Bot *b = &g_bot[PL_ID];
    if (!g_pl_ai || !b->car || b->grid <= 0) return 0;
    put_on_slot(b);
    b->form = 0;
    b->form_done = 0;
    b->force_on = 0;
    /* The placement's AI: no slot aimed, the file law's output 99,999.9, no boost; the record's byte goes with the
       formation's (sec1). */
    b->slot_armed = 0;
    b->fout = 99999.9f;
    b->fboost = 0;
    g_fpl.sec1 = 0;
    b->sec1 = 0;
    b->state = ST_GRID;
    b->speed = 0;
    opp_place_reset(b);
    return 1;
}

int ai_player_give(int *limiter, float *service_left) {
    Bot *b = &g_bot[PL_ID];
    int lim = 0;
    float left = 0;
    if (!g_pl_ai) return 0;
    /* Its limiter as it hands over: on in the lane for its stall, at it or leaving it, unless stopped within 2 m of its
       place. Served at its stall: what the crew does is done now, the brakes held for the rest of its time (spec 3.2
       points 1, 8). */
    if ((b->state == ST_PIT || b->state == ST_STOP) && pit_limited(b)) {
        float sx = b->pos[0] - b->stall[0], sz = b->pos[2] - b->stall[2];
        lim = !(b->speed < 1.0f && sx * sx + sz * sz < 4.0f);
    }
    if (b->state == ST_STOP || b->need_fuel || b->need_service) {
        /* Also a service done before the car was put in its garage outside a race, owed to its next step there
           (begin_stop, serve_home): the player gets the car as the crew left it. */
        int stop = b->state == ST_STOP;
        if (stop) {
            left = b->stop_until - g_ai_clock;
            if (left < 0) left = 0;
        }
        phys_state_load(b->car);
        /* At its stall the tank is what the flow has put in so far: the rest flows on, the player's side (race.c), as
           the game's service goes on whatever the type. */
        if (stop ? !b->svc_flow : b->need_fuel) phys_set_fuel(b->fuel_target > 0 ? b->fuel_target : g_veh0.cap);
        /* The tyres and the repair: done at the service's start (service_start). */
        if (b->svc_jacks) {
            static const float down[4] = {0, 0, 0, 0};
            phys_ai_jacks(down);
        }
        b->svc_mask = b->svc_repair = b->svc_jacks = 0;
        b->need_fuel = b->need_service = 0;
        if (stop) {
            b->state = ST_PIT;
            b->lane_out = 0;
            b->outbound = 1;
        }
    }
    if (!phys_player_from_ai(g_tick_acc)) return 0;
    g_pl_ai = 0;
    b->svc_kept = 0;
    b->cmd_on = 0;
    if (limiter) *limiter = lim;
    if (service_left) *service_left = left;
    return 1;
}

int ai_player_driven(void) {
    return g_pl_ai;
}

/* The bot leaves the car (a new session, the car placed again): made again at its next switch. */
void ai_player_session(void) {
    g_pl_ai = 0;
    g_pl_prologue = 0;
    /* Placed again (for every car): its AI's state 0, which a reset in the phases 1 and 3 of a standing start keeps
       (phase_state). */
    g_bot[PL_ID].state = ST_GRID;
    g_bot[PL_ID].form = 0;
    g_bot[PL_ID].slot_armed = 0;
    opp_place_reset(&g_bot[PL_ID]);
    g_bot[PL_ID].fout = 99999.9f;
    g_bot[PL_ID].fboost = 0;
    g_pl_stops = 0;
    g_pl_home = 0;
    g_pl_fuel_to = -1.0f;
    g_pl_mask = g_pl_repair = 0;
    /* The car is placed again as the player's, with its setup's fuel and tyres: nothing of a service of the AI's is
       still owed to it. The game sets the tank and the tyres within the service itself; the port's owed fuel and
       service (need_fuel, need_service, done at the car's next step under the AI) must not outlive the placement. */
    g_bot[PL_ID].need_fuel = 0;
    g_bot[PL_ID].need_service = 0;
    g_bot[PL_ID].svc_mask = g_bot[PL_ID].svc_repair = g_bot[PL_ID].svc_jacks = 0;
    g_bot[PL_ID].svc_flow = 0;
}

void ai_player_pose(float pos[3], float rot[9]) {
    pose_now(&g_bot[PL_ID], pos, rot);
    pose_model(&g_bot[PL_ID], pos, rot);
}

float ai_player_steer_input(void) {
    return g_pl_ai ? sim_fmaxf(-1.0f, sim_fminf(1.0f, g_bot[PL_ID].cmd.steer)) : 0;
}

float ai_player_brake(void) {
    return g_pl_ai ? g_bot[PL_ID].brake : 0;
}

float ai_player_throttle(void) {
    return g_pl_ai ? g_bot[PL_ID].thr_out : 0;
}

void ai_player_lap(int laps, float clock) {
    Bot *b = &g_bot[PL_ID];
    b->laps = laps;
    /* The pit decision 2 s after the line (spec_stands 3.4); clock < 0: the laps alone (the car just taken). */
    if (g_pl_ai && clock >= 0) b->line_check = clock + 2.0f;
}

void ai_player_pit_plan(float fuel_to, int mask, int repair) {
    g_pl_fuel_to = fuel_to;
    g_pl_mask = mask;
    g_pl_repair = repair;
}

int ai_player_stops(void) {
    return g_pl_stops;
}

int ai_player_stop_view(AiPlayerStop *s) {
    const Bot *b = &g_bot[PL_ID];
    const AiVeh *v = veh_of(b);
    if (!s) return 0;
    memset(s, 0, sizeof(*s));
    if (!g_pl_ai) return 0;
    s->asked = b->want_pit || b->to_box;
    s->stop = b->state == ST_STOP;
    s->t0 = b->svc_t0;
    s->until = b->stop_until;
    s->flow = b->svc_flow;
    s->from = b->svc_from;
    s->to = b->fuel_target > 0 ? b->fuel_target : v->cap;
    s->flow_t0 = b->svc_flow_t0;
    s->rate = v->fill;
    s->be = b->svc_be;
    s->bp = b->svc_bp;
    s->bd = b->svc_bd;
    s->fuel_conc = v->fuel_conc;
    s->tire_conc = v->tire_conc;
    s->dmg_conc = v->dmg_t[3];
    s->repair = b->svc_repair;
    return 1;
}

/* The port's animated pit crew (crew.h, not the game's): each wheel's jacks of the AI's service of the player's car as
   jack_lifts lifts them, the clock its lift is full and the clock it drops (the end of its line or of the tyres' part);
   a wheel whose tyre is not changed keeps down <= up. 0 when the AI is not serving the car at its stall. */
int ai_player_crew_jacks(float up[4], float down[4]) {
    const Bot *b = &g_bot[PL_ID];
    int w, lifted[4];
    for (w = 0; w < 4; w++) {
        up[w] = 1e9f;
        down[w] = -1e9f;
    }
    if (!g_pl_ai || b->state != ST_STOP) return 0;
    bot_jack_windows(b, b->svc_mask, up, down, lifted);
    for (w = 0; w < 4; w++) {
        if (down[w] > up[w] && b->svc_hold[w] > down[w]) down[w] = b->svc_hold[w];
    }
    if (b->svc_one_lift) jacks_one_window(up, down);
    return 1;
}

int ai_crew_stop(int index, AiCrewStop *s) {
    const Bot *b;
    int w, lifted[4], repair = 0;
    if (index < 0 || index >= g_count || !s) return 0;
    b = &g_bot[index];
    memset(s, 0, sizeof(*s));
    if (b->remote) {
        /* a remote car: its stop as its machine serves it (ai_remote_stop), none without one */
        if (b->rm_stop_on) {
            *s = b->rm_stop;
        } else {
            s->call = s->app = -1.0f;
            s->t0 = s->until = -1.0f;
            s->flow_end = s->flow_t0 - 1.0f;
        }
    } else {
        s->heading = b->crew_on && b->state != ST_STOP && b->state == ST_PIT && !b->outbound;
        s->stop = b->state == ST_STOP;
        s->call = b->crew_on ? b->crew_call : -1.0f;
        s->app = b->crew_on ? b->crew_app : -1.0f;
        s->t0 = b->svc_t0;
        s->until = b->stop_until;
        s->flow_t0 = b->svc_flow_t0;
        s->flow_end = b->svc_flow_t0 - 1.0f;
        if (b->svc_flow) {
            const AiVeh *v = veh_of(b);
            float to = b->fuel_target > 0 ? b->fuel_target : v->cap;
            if (v->fill > 0 && to > b->svc_from + 0.05f) s->flow_end = b->svc_flow_t0 + (to - b->svc_from) / v->fill;
        }
        /* the tyres: its last service's, or before it its plan as the stop will draw it (service_plan, nothing written) */
        if (b->crew_on && !(b->svc_t0 >= b->crew_call)) {
            service_plan_of(b, veh_of(b), &s->plan, &repair);
            s->repair = repair;
        } else {
            s->plan = b->crew_mask;
            s->repair = b->svc_repair;
            s->repair_t = b->svc_repair ? b->svc_bd : 0.0f;
            s->susp = b->svc_susp;
        }
        bot_jack_windows(b, b->crew_mask, s->up, s->down, lifted);
        for (w = 0; w < 4; w++) {
            if (s->down[w] > s->up[w] && b->svc_hold[w] > s->down[w]) s->down[w] = b->svc_hold[w];
        }
        if (b->svc_one_lift) jacks_one_window(s->up, s->down);
    }
    memcpy(s->stall, b->stall, sizeof(s->stall));
    s->stall_yaw = b->stall_yaw;
    memcpy(s->home, b->home, sizeof(s->home));
    s->home_yaw = b->home_yaw;
    memcpy(s->wheel, b->crew_wheel, sizeof(s->wheel));
    s->front_z = b->front_z;
    s->body = b->body;
    str_copy(s->veh_file, sizeof(s->veh_file), b->veh_file);
    return 1;
}

void ai_remote_stop(int index, const AiCrewStop *s) {
    Bot *b;
    if (index < 0 || index >= g_count || !s || !g_bot[index].remote) return;
    b = &g_bot[index];
    if (s->call >= 0 && (!b->rm_stop_on || b->rm_stop.call != s->call)) b->rm_wheels_due = 1;
    b->rm_stop = *s;
    b->rm_stop_on = s->call >= 0;
}

int ai_player_home(void) {
    int home = g_pl_ai && g_pl_home;
    g_pl_home = 0;
    return home;
}

int ai_player_retired(int *why) {
    const Bot *b = &g_bot[PL_ID];
    if (!g_pl_ai || !b->retired) return 0;
    if (why) *why = b->dnf_why;
    return b->retired;
}

int ai_player_debug_line(char *out, size_t cap) {
    const Bot *b = &g_bot[PL_ID];
    TrackPoint p;
    float cl = 0;
    if (!g_pl_ai || !out) return 0;
    if (b->wp >= 0 && wp_line(b->wp, &p)) cl = point_lat(&p, b->pos);
    snprintf(out, cap, "aitoggle: bot st=%d v=%.1f x=%.2f z=%.2f wp=%d br=%d ln=%d lat=%.2f off=%.2f g=%d rpm=%.0f thr=%.2f brk=%.2f sw=%.3f pit=%d box=%d out=%d "
             "rec=%d ret=%d fm=%d yel=%d yq=%d fpl=%d ys=%d yst=%d fuel=%.1f pace=%.3f aggr=%.3f fl=%d fol=%d fx=%.1f pe=%d pp=%.1f slot=%d/%d sec1=%d fo=%.2f",
             b->state, b->speed, b->pos[0], b->pos[2], b->wp, b->branch, b->line, cl, b->off1, b->gear, b->rpm, b->thr_out, b->brake, b->cmd.steer,
             b->want_pit, b->to_box, b->outbound, b->rec, b->retired, b->form, b->yel, b->yq, g_fpl.on, g_pl_ystat, g_ai_yel.state, b->fuel, b->pace_now, b->aggr,
             g_files_load, b->follow, b->fx, form_partner(b->ffile, b->frank),
             form_partner(b->ffile, b->frank) >= 0 ? ent_prog(form_partner(b->ffile, b->frank)) : 0.0f, b->slot_armed, b->slot_wp, b->sec1, b->fout);
    return 1;
}
