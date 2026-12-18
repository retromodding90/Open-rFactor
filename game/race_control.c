/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* Who drives the cars: the aids' line, the AI's control of the player's car (Toggle AI Control), the player's
   commands of each step and the AI's steps. */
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

/* ---------- what the player's driving aids read (spec_aides) ---------- The AIW line (phys_set_line): each waypoint's
   line point E, wp_pos (E - perp x the dry latitude), perpendicular, the wet line's latitude (wp_path[1], for the
   wheels' wetness) and road widths, and the line's braking speed for Brake Help (waypoint +0xD0: the backward pass of
   the speed profile, built by ai_field.c for the player's vehicle, ai_brake_help_speed; -1 before it is built). The nearest
   waypoint is the game's (track_nearest_wp). */
int aid_line_get(int index, PhysWaypoint *o) {
    TrackPoint p;
    if (!track_line(index, &p)) return 0;
    o->e[0] = p.x;
    o->e[1] = p.y;
    o->e[2] = p.z;
    o->perp[0] = p.px;
    o->perp[1] = p.py;
    o->perp[2] = p.pz;
    o->wp[0] = p.x - p.px * p.dry;
    o->wp[1] = p.y - p.py * p.dry;
    o->wp[2] = p.z - p.pz * p.dry;
    o->wet = p.wet;
    o->width_l = p.width_l;
    o->width_r = p.width_r;
    o->v_brake = ai_brake_help_speed(index);
    o->prev = p.prev;
    o->next = p.next;
    return 1;
}

/* The game's search (with the collision widths, as every call of the game passes; track_nearest_wp). */
int aid_line_nearest(const float pos[3], int hint) {
    return track_nearest_wp(pos, hint, 0);
}

/* At 53 bits, as the game's world pass runs them (spec_multicorps 23): the aids' context of the player's step and the
   controls' second. Evaluated so on the PC (simeval.h, PORT_AI_FLOAT_EVAL), until simeval_end.h; the rest of this file
   as the game's frame, at Direct3D's 24 bits (in float). */
#include "simeval.h"
/* The session's side of the aids, before each step: the player's stop as the team sees it (2 to the stall, 3 at
   it, 4 done), the stall and the garage spot, GarageDepth, the flag taken, and Hold Clutch On Start's window: a race's
   start lights, and the 0.33 s after the green of a standing start (spec_aides 9.4). */
void aid_context(void) {
    PhysAidCtx x;
    float pos[3], yaw;
    int team = stall_pit();
    memset(&x, 0, sizeof(x));
    x.pit_state = stop_state() >= 2 ? stop_state() : 0;
    /* Autopit's holds after the service (spec_stands 8.5, 8.6): the lane worker (the game makes one for the player's car
       even when Pitcrew Detail draws none) that has not waved for 0.1 s; the exit's light at red, its objects and the
       line's direction at the car's waypoint. */
    x.crew_hold = !(g_worker.state == 2 && g_worker.clock > 0.1f);
    x.exit_red = !pit_exit_open();
    if (x.exit_red) {
        static int hint = -1;
        TrackPoint p, q;
        int wp = aid_line_nearest(g_pos, hint);
        hint = wp;
        x.exit_n = track_pit_exit_objects(x.exit_obj);
        if (wp >= 0 && track_line(wp, &p) && p.next >= 0 && track_line(p.next, &q)) {
            float d[3] = {q.x - p.x, q.y - p.y, q.z - p.z}, len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            int k;
            for (k = 0; k < 3; k++) x.line_dir[k] = len > 0 ? d[k] / len : 0;
        }
    }
    if (track_pit(team, pos, &yaw)) {
        x.stall_ok = 1;
        memcpy(x.stall, pos, sizeof(x.stall));
        x.stall_dir[0] = -sim_sinf(yaw);
        x.stall_dir[2] = -sim_cosf(yaw);
    }
    phys_aiw_q(spin_front_z(0), x.ref_q);
    if (g_spawn_spot >= 0 && track_garage(g_spawn_pit, g_spawn_spot, pos, &yaw)) {
        x.garage_ok = 1;
        memcpy(x.garage, pos, sizeof(x.garage));
    }
    x.garage_depth = g_garage_depth;
    x.finished = g_done;
    x.start_hold = race_session_is_race() && g_race_started &&
                   ((!g_green && g_lights_t0 >= 0) ||
                    (g_green && g_clock - g_green_time < 0.33f && g_start_mode != START_ROLLING && g_start_mode != START_FAST_ROLLING));
    /* ArcadeSupport (spec_petits_systemes 1): in a race with a standing start (types 0 and 1), brake and clutch held in
       the phases 0, 2 and 4 and the 0.33 s after the green: no false start. */
    if (g_arcade && race_session_is_race() && (g_start_mode == START_STANDING || g_start_mode == START_FORMATION)) {
        int ph = game_phase();
        x.arcade_hold = ph == 0 || ph == 2 || ph == 4 || (ph == 5 && g_clock - g_green_time < 0.33f);
    }
    phys_set_aid_ctx(&x);
}

/* A line of the switch's journal (test log; race_simlog_take writes it). */
void ai_note(const char *text) {
    int n = snprintf(g_ai_notes + g_ai_notes_len, sizeof(g_ai_notes) - (size_t)g_ai_notes_len, "%s\n", text);
    if (n > 0 && g_ai_notes_len + n < (int)sizeof(g_ai_notes)) g_ai_notes_len += n;
}

/* The player's part of the word: bit 1 and the highest effective level of each aid. */
static void ctl_player(void) {
    static const struct {
        int aid, shift, bits;
    } k[] = {{PHYS_AID_TC, 2, 3},        {PHYS_AID_ABS, 4, 3},          {PHYS_AID_STABILITY, 6, 3},  {PHYS_AID_SHIFT, 8, 3},
             {PHYS_AID_STEERING, 10, 3}, {PHYS_AID_BRAKING, 12, 3},     {PHYS_AID_CLUTCH, 14, 1},    {PHYS_AID_INVULNERABLE, 15, 1},
             {PHYS_AID_OPPOSITE, 16, 1}, {PHYS_AID_SPIN, 17, 1},        {PHYS_AID_AUTOPIT, 18, 1},   {PHYS_AID_LIFT, 19, 1},
             {PHYS_AID_BLIP, 20, 1}};
    size_t i;
    g_ctl_word |= 2u;
    for (i = 0; i < sizeof(k) / sizeof(k[0]); i++) {
        unsigned lv = (unsigned)(phys_aid_level(k[i].aid) > 0 ? phys_aid_level(k[i].aid) : 0);
        unsigned cur = (g_ctl_word >> k[i].shift) & (unsigned)k[i].bits;
        if (k[i].aid == PHYS_AID_SHIFT) lv = cur | (lv & 3u);
        else if (lv > (unsigned)k[i].bits) lv = (unsigned)k[i].bits;
        if (lv > cur) g_ctl_word = (g_ctl_word & ~((unsigned)k[i].bits << k[i].shift)) | (lv << k[i].shift);
    }
}

/* Once a second of the session: the AI's bit or the player's. */
void ctl_second(void) {
    if (g_clock < g_ctl_next) return;
    g_ctl_next = g_clock + 1.0f;
    if (pl_ai()) g_ctl_word |= 1u;
    else ctl_player();
}
#include "simeval_end.h"

/* The switch itself: to the AI, its bit, the force feedback reset, the AI's reset (ai.c); back, the player's bit, the
   AI's limiter kept silently, the brakes held for the rest of a service at the stall. */
void ai_switch(void) {
    char line[200];
    if (!pl_ai()) {
        AiPlayerService svc;
        int serving = g_pit_state == PIT_SERVICE;
        if (serving) {
            /* During the service: its repair is the car's from its start (put on the full model now, which waits; ai.c
               puts it on the AI's car), the full model off its jacks (the AI's car stands on its own). */
            static const float down[4] = {0, 0, 0, 0};
            pit_service_view(&svc);
            if (g_pit_service) service_repair();
            phys_set_jacks4(down);
        }
        if (!ai_player_take(g_pit_state, g_pl_approach, serving ? &svc : 0, g_clock, 1)) return;
        ai_player_lap(g_lap, -1.0f);
        if (serving && ai_player_serving()) {
            /* At its stall (its point R within 1.75 m of the mark): the AI holds it there (the game's state
               2) and the service goes on as it began (whatever the type): its time, its information, the
               crew's work; at its release the AI takes the car away (pit_ai_object). */
            g_pit_kept = 1;
        } else if (serving) {
            /* Further from it (the car stopped up to 5 m past the mark): the AI goes on through the lane (9). */
            g_pit_state = PIT_APPROACH;
            hud_message_remove_containing(lang_tr("Pit Timer:"));
        }
        g_ctl_word |= 1u;
        ffb_reset();
        g_steer_input = 0;
        g_ai_stops = ai_player_stops();
        snprintf(line, sizeof(line), "aitoggle: to the AI at t %.3f, speed %.2f m/s, gear %d, stop state %d, approach flag %d%s", g_clock,
                 phys_speed(), phys_gear(), g_pit_state, g_pl_approach, g_pit_kept ? ", held at its stall: its service goes on" : "");
    } else {
        int lim = 0;
        float left = 0, before[3];
        AiPlayerStop sv;
        memcpy(before, g_pos, sizeof(before));
        ai_player_stop_view(&sv);
        if (!ai_player_give(&lim, &left)) return;
        g_limiter = lim;
        ctl_player();
        if (g_pit_kept) {
            /* The player's own service the AI held: it goes on on the player's side as it began (its jacks, its flow,
               its end: pit_update). */
            g_pit_kept = 0;
        } else if (left > 0) {
            /* The service goes on whatever the type: its start, its description and the rest of the fuel's flow are the
               AI's service's. */
            g_pit_state = PIT_SERVICE;
            g_pit_ai_stop = 1;
            g_pit_service = 0;
            g_pit_stopgo = 0;
            g_pit_t0 = sv.stop ? sv.t0 : g_clock;
            g_pit_release = g_clock + left;
            g_pit_fuel_t0 = 1e9f;
            if (sv.stop && sv.flow) {
                g_pit_fuel_from = sv.from;
                g_pit_fuel_to = sv.to;
                g_pit_fuel_rate = sv.rate;
                g_pit_fuel_t0 = sv.flow_t0;
            }
        }
        refresh_pose();
        snprintf(line, sizeof(line), "aitoggle: to the player at t %.3f, speed %.2f m/s, gear %d, rpm %.0f, limiter %d, service left %.1f s, fuel %.2f, pose moved %.3f m",
                 g_clock, phys_speed(), phys_gear(), phys_rpm(), lim, left, phys_fuel(),
                 sqrtf((g_pos[0] - before[0]) * (g_pos[0] - before[0]) + (g_pos[1] - before[1]) * (g_pos[1] - before[1]) +
                       (g_pos[2] - before[2]) * (g_pos[2] - before[2])));
    }
    ai_note(line);
}

/* Each step, at the command's place (spec 2.3): a press with nothing waiting sets the clock (now to the AI, after
   Driver Hotswap Delay back); while a switch waits, the countdown is posted again (the two texts taken out by their
   part first), and once its clock is passed the switch happens; "Vehicle is now controlled by AI" when the AI has the
   car. */
static void toggle_ai(int pressed) {
    if (pl_ai() && ai_player_home()) {
        /* The AI put the car in its garage at the end of a stop with the car finished or disqualified: the game makes
           it the player's car again there (the full model takes the car as the AI left it, at rest in its garage),
           without a message or a countdown (a switch still waiting is dropped), unless the starting driver's bit of AI
           Controls Driver gives it to the AI again (not ported, the AI keeps it parked). */
        int drv = (int)settings_value("Starting Driver", 0.0f), bits = (int)settings_value("AI Controls Driver", 2.0f);
        if (!(drv >= 0 && drv < 31 && ((bits >> drv) & 1))) {
            int lim = 0;
            float left = 0;
            if (ai_player_give(&lim, &left)) {
                char line[160];
                /* Placed in its garage: the stop's state 4, the worker hidden; the crew as it was. */
                g_pit_state = PIT_NONE;
                g_pit_ai_stop = 0;
                g_garage4 = 1;
                g_pit_mark = 1;
                g_pit_wp = -1;
                g_worker.state = 0;
                crew_placed();
                g_limiter = 0;
                ctl_player();
                refresh_pose();
                hud_message_remove_containing(lang_tr("AI Control:"));
                hud_message_remove_containing(lang_tr("Player Control:"));
                g_ai_due = -1.0f;
                g_ai_shown[0] = 0;
                snprintf(line, sizeof(line), "aitoggle: to the player in its garage at t %.3f (status %d)", g_clock, g_finish_status);
                ai_note(line);
                return;
            }
        }
    }
    if (g_ai_due < 0) {
        g_ai_shown[0] = 0;
        if (pressed) {
            float delay = settings_value("Driver Hotswap Delay", 3.0f);
            if (delay < 0) delay = 0;
            if (delay > 10000.0f) delay = 10000.0f;
            g_ai_due = pl_ai() ? g_clock + delay : g_clock;
        }
        return;
    }
    hud_message_remove_containing(lang_tr("AI Control:"));
    hud_message_remove_containing(lang_tr("Player Control:"));
    if (g_ai_due >= g_clock) {
        char text[48];
        int n = (int)floorf(g_ai_due + 0.5f - g_clock);
        snprintf(text, sizeof(text), "%s %d %s", lang_tr(pl_ai() ? "Player Control:" : "AI Control:"), n, lang_tr(n <= 1 ? "second" : "seconds"));
        hud_message(text, 3);
        if (strcmp(text, g_ai_shown) != 0) {
            /* Recorded once per text (the game posts it again every frame); the race's last message for the test log. */
            str_copy(g_message, sizeof(g_message), text);
            g_message_time = 4.0f;
            replay_message(g_clock, 0, text, 3);
            str_copy(g_ai_shown, sizeof(g_ai_shown), text);
        }
        return;
    }
    g_ai_due = -1.0f;
    g_ai_shown[0] = 0;
    ai_switch();
    if (pl_ai()) say(lang_tr("Vehicle is now controlled by AI"));
}

/* The car leaves the AI without a transfer (placed again, a new session): the full model back. */
void ai_drop(void) {
    if (pl_ai()) ai_note("aitoggle: the car back to the player without a transfer (placed again)");
    g_pit_kept = 0;
    ai_player_session();
    phys_player_ai_session();
    g_ai_due = -1.0f;
    g_ai_shown[0] = 0;
}
/* The car's commands of a step, in the order the game reads them each frame (spec_commandes 1.4): Reset Force Feedback,
   the 11 aids, Pit Request, Speed Limiter, brake bias, boost, Ignition, Starter, seat and mirror, Toggle AI Control,
   Driver Hot Swap; then Toggle use of hardware plugins (each frame of the session). The commands read once a frame
   count on the frame's first step only (race_run_steps); the held ones on every step, whose dt adds up to the frame's
   game time. Pit Request is served by pit_update, the headlights above. The places marked "lot N" are those of the
   commands the next lots port (spec_commandes 20.3); they read in->cmd_value / cmd_on. */
_Static_assert(RACE_COMMANDS == CTL_COUNT, "RaceInput holds every command of the controller file");

/* Bias Forward / Rearward's own repeat, on the frame's time: the first press steps at once; held, a step after 0.5 s,
   then one every 0.06 s. */
static float g_bias_t[2];

static int bias_repeat(float *t, float dt) {
    if (*t == 0) {
        *t = 1.0e-9f;
        return 1;
    }
    if (*t > 0) {
        *t += dt;
        if (*t > 0.5f) {
            *t = 0.5f - *t;
            return 1;
        }
        return 0;
    }
    *t -= dt;
    if (*t < -0.06f) {
        *t += 0.06f;
        return 1;
    }
    return 0;
}

/* One step of the brake bias: "Brake Bias (F:R) f:r" after the messages holding "Brake Bias (F:R)" are taken out; a car
   or a session that does not allow it says so. */
static void bias_command(int dir) {
    float r;
    char text[64];
    if (phys_brake_bias(dir, (garage_adjust_mask() & 0x20) != 0, &r)) {
        snprintf(text, sizeof(text), "%s %4.1f:%4.1f", lang_tr("Brake Bias (F:R)"), 100.0 - (double)r * 100.0, (double)r * 100.0);
        hud_message_remove_containing(lang_tr("Brake Bias (F:R)"));
        say(text);
    } else {
        say(lang_tr("Onboard brake bias adjustment not available"));
    }
}

/* One step of the boost chosen: "Engine Boost: k/n" after the messages holding "Engine Boost:" are taken out. */
static void boost_command(int dir) {
    int k, n;
    char text[48];
    if (phys_boost_step(dir, (garage_adjust_mask() & 0x80) != 0, &k, &n)) {
        snprintf(text, sizeof(text), "%s %d/%d", lang_tr("Engine Boost:"), k, n);
        hud_message_remove_containing(lang_tr("Engine Boost:"));
        say(text);
    } else {
        say(lang_tr("Engine boost adjustment not available"));
    }
}

/* Toggle use of hardware plugins (spec_commandes 15; every frame of the session, in the car and at the monitor): the
   Vita has none; the switch and its messages, each taking the other out. */
void hw_plugins_command(const unsigned char *on) {
    if (!on[CTL_HW_PLUGINS]) return;
    g_hw_plugins = !g_hw_plugins;
    hud_message_remove(lang_tr(g_hw_plugins ? "Hardware Plugins Disabled" : "Hardware Plugins Enabled"));
    say(lang_tr(g_hw_plugins ? "Hardware Plugins Enabled" : "Hardware Plugins Disabled"));
}

/* At 53 bits, as the game's world pass runs them (spec_multicorps 23): the car's commands. Evaluated so on the PC
   (simeval.h, PORT_AI_FLOAT_EVAL), until simeval_end.h; the rest of this file as the game's frame, at Direct3D's 24
   bits (in float). */
#include "simeval.h"
void car_commands(const RaceInput *in, float dt) {
    const unsigned char *on = in->cmd_on;
    /* Reset Force Feedback (spec_commandes 16): the game's message, then the effects made again (ffb.c; nothing to
       reset on the Vita, which has no motor). */
    if (on[CTL_RESET_FFB]) {
        say(lang_tr("Force Feedback Reset"));
        ffb_reset();
    }
    /* The 11 aids, CTL_STEERING_HELP ... CTL_AUTO_CLUTCH (spec_commandes 13): lot 6. */
    /* Speed Limiter (spec_commandes 6.3): the switch turns over only with the ignition on, the Autopit aid off (the
       car's aid byte +0xA0: Autopit drives the switch itself, limiter_autopit) and on a car that has a limiter
       (SpeedLimiter, +0x278C), its sound (VS_SPEED_LIMITER_TOGGLE) when it changes; then, on such a car, the messages
       holding "Speed Limiter:" go (the centre is not emptied) and its state is said, changed or not; a car without one
       says "Pitlane speed limiter is not available on this vehicle". */
    if (in->speed_limiter) {
        int has = phys_has_speed_limiter();
        /* Any press puts out the physics' hint for the rest of the run. */
        g_limiter_hint = 0;
        if (has && phys_ignition() && phys_aid_level(PHYS_AID_AUTOPIT) == 0) {
            g_limiter = !g_limiter;
            sound_event(SOUND_EV_LIMITER);
        }
        if (has) {
            char text[96];
            /* "Speed Limiter:" then "On" or "Off", each through the dictionary. */
            snprintf(text, sizeof(text), "%s %s", lang_tr("Speed Limiter:"), lang_tr(g_limiter ? "On" : "Off"));
            hud_message_remove_containing(lang_tr("Speed Limiter:"));
            say(text);
        } else {
            say(lang_tr("Pitlane speed limiter is not available on this vehicle"));
        }
    }
    /* Bias Forward / Rearward (6.1): each held one steps with its repeat; both held, the garage's step at every frame
       and the two repeats armed again. */
    {
        int fwd = on[CTL_BIAS_FORWARD] != 0, rwd = on[CTL_BIAS_REARWARD] != 0;
        if (fwd && rwd) {
            bias_command(0);
            g_bias_t[0] = g_bias_t[1] = 1.0e-9f;
        } else if (fwd) {
            if (bias_repeat(&g_bias_t[0], dt)) bias_command(-1);
            g_bias_t[1] = 0;
        } else {
            g_bias_t[0] = 0;
            if (rwd) {
                if (bias_repeat(&g_bias_t[1], dt)) bias_command(1);
            } else {
                g_bias_t[1] = 0;
            }
        }
    }
    /* Increment / Decrement Boost (6.2), and Temporary Boost held: the boost's last step applied while held. */
    if (on[CTL_INCREMENT_BOOST]) boost_command(1);
    if (on[CTL_DECREMENT_BOOST]) boost_command(-1);
    phys_boost_temporary(on[CTL_TEMPORARY_BOOST] != 0, (garage_adjust_mask() & 0x80) != 0);
    /* Ignition (6.4), Starter (6.5). A stalled engine restarts by itself unless a control is bound to Starter
       (spec_freins_moteur 2.6). */
    phys_set_starter_bound(controls_bound(CTL_STARTER));
    /* While the AI drives, these act on the frozen full model in the game, which the switch back overwrites (immediate
       starter): nothing here. */
    if (in->ignition && !pl_ai()) phys_ignition_toggle();
    if (in->starter && !pl_ai()) {
        phys_starter();
        g_sound_start = 1;
    }
    /* Adjust Seat Fore / Aft / Up / Down (8): only with the car watched in its cockpit view. Each held
       command moves its key by 0.02 m a second of the frame's time (Fore: Aft less, Aft: Aft more, Up and Down: Up),
       held to the bounds, nothing at a bound; with the keyboard's left Shift held, the mirror's instead (Horizontal,
       Vertical). When something moved: the sound VS_SEAT (60) or VS_MIRROR (59), and "Seat Position:  x / y" (or
       "Mirror Position:  x / y") in millimetres, x = -1000 Aft (-1000 Horizontal), y = 1000 Up (1000 Vertical), after the
       messages holding "Seat Position: " (or "Mirror Position: ") are taken out; the values go to the career's
       [VEHICLE] entry of the car (race_commands_frame). The game's text is "%s %d / %d" on "Seat Position: ". */
    if (view_cam() == CAM_COCKPIT) {
        int mirror = in->lshift != 0, moved = 0;
        float *a = mirror ? &g_mir_adj[0] : &g_seat[0], *b = mirror ? &g_mir_adj[1] : &g_seat[1], k = 0.02f * dt;
        if (on[CTL_SEAT_FORE] && *a != -SEAT_BOUND) {
            *a = sim_fmaxf(-SEAT_BOUND, sim_fminf(SEAT_BOUND, *a - k));
            moved = 1;
        }
        if (on[CTL_SEAT_AFT] && *a != SEAT_BOUND) {
            *a = sim_fmaxf(-SEAT_BOUND, sim_fminf(SEAT_BOUND, *a + k));
            moved = 1;
        }
        if (on[CTL_SEAT_UP] && *b != SEAT_BOUND) {
            *b = sim_fmaxf(-SEAT_BOUND, sim_fminf(SEAT_BOUND, *b + k));
            moved = 1;
        }
        if (on[CTL_SEAT_DOWN] && *b != -SEAT_BOUND) {
            *b = sim_fmaxf(-SEAT_BOUND, sim_fminf(SEAT_BOUND, *b - k));
            moved = 1;
        }
        if (moved) {
            const char *what = lang_tr(mirror ? "Mirror Position: " : "Seat Position: ");
            char text[80];
            sound_event(mirror ? SOUND_EV_MIRROR : SOUND_EV_SEAT);
            snprintf(text, sizeof(text), "%s %d / %d", what, (int)floorf(-1000.0f * *a + 0.5f), (int)floorf(1000.0f * *b + 0.5f));
            hud_message_remove_containing(what);
            say(text);
            g_seat_dirty |= mirror ? 2 : 1;
        }
    }
    /* Toggle AI Control (14; spec_controle_ia 2.3): read in any session, the garage and the lane included. */
    /* A multiplayer client only with the server's Allow AI Toggle (spec_multijoueur 8.7, spec_controle_ia 2.5). */
    toggle_ai(on[CTL_TOGGLE_AI] && net_ai_toggle_ok());
    /* Driver Hot Swap (15): offline the server's permission (Allow Hotswaps) never comes; the game says so. In a
       multiplayer session the swap to a co-driver riding the car (net_hotswap, spec_multijoueur 6.2). */
    if (on[CTL_DRIVER_HOT_SWAP] && !(g_net_mode && net_hotswap())) say(lang_tr("HotSwapping Disallowed"));
    hw_plugins_command(on);
}
#include "simeval_end.h"

/* The glances' commands: Look Left / Right / Up / Down / Roll Left / Right, and with the free view off the Cam Turn and
   Tilt commands added (Turn Left to Look Left, Turn Right to Look Right, Tilt Up / Down to Look Up / Down, Tilt Left /
   Right to the rolls). */
void looks_of(const RaceInput *in) {
    memcpy(g_look_cmd, in->look, sizeof(g_look_cmd));
    if (!g_free) {
        const float *v = in->cmd_value;
        g_look_cmd[0] += v[CTL_CAM_TURN_LEFT];
        g_look_cmd[1] += v[CTL_CAM_TURN_RIGHT];
        g_look_cmd[2] += v[CTL_CAM_TILT_UP];
        g_look_cmd[3] += v[CTL_CAM_TILT_DOWN];
        g_look_cmd[4] += v[CTL_CAM_TILT_LEFT];
        g_look_cmd[5] += v[CTL_CAM_TILT_RIGHT];
    }
}

/* Rearview of the player file as it is now: the value a command set this frame (written by commands_save), else the
   file's. */
static int rearview_now(void) {
    return g_rearview_set >= 0 ? g_rearview_set : (int)settings_value("Rearview", 1);
}

/* Toggle Mirror (spec_commandes 7.3; the cameras' manager): on the car's cameras (nosecam, cockpit, TV cockpit,
   swingman) with a rear view, Rearview of the player file goes 0 <-> 1 in the cockpit without Virtual Rearview In
   Cockpit, else 0 -> 1 -> 2 -> 3 -> 0; the rear view on or off at once (written by race_commands_frame, its picture
   cleared once when it goes off). */
void toggle_mirror(void) {
    int cam = view_cam(), v = rearview_now();
    if (cam != CAM_COCKPIT && cam != CAM_NOSE && cam != CAM_TV_COCKPIT && cam != CAM_SWINGMAN) return;
    if (!cockpit_has_mirror()) return;
    if (cam == CAM_COCKPIT && settings_value("Virtual Rearview In Cockpit", 0) < 0.5f) v = v ? 0 : 1;
    else v = (v + 1) % 4;
    g_rearview_set = v;
}

int race_mirror_on(void) {
    return rearview_now() != 0;
}

void race_mirror_switch(void) {
    static int kind = 1;
    int v = rearview_now();
    if (v) kind = v;
    g_rearview_set = v ? 0 : kind;
}

void commands_save(void) {
    if (g_seat_dirty) {
        const char *veh = g_follow_ai < 0 ? g_player_veh_path : 0;
        if (g_seat_dirty & 1) {
            settings_store("Seat Adjustment Aft", g_seat[0]);
            settings_store("Seat Adjustment Up", g_seat[1]);
            apps_career_seat(veh, 0, g_seat[0], g_seat[1]);
        }
        if (g_seat_dirty & 2) {
            settings_store("Mirror Adjustment Horizontal", g_mir_adj[0]);
            settings_store("Mirror Adjustment Vertical", g_mir_adj[1]);
            apps_career_seat(veh, 1, g_mir_adj[0], g_mir_adj[1]);
        }
        g_seat_dirty = 0;
        g_seat_unsaved = 1;
        g_seat_quiet = 0;
    } else if (g_seat_unsaved && ++g_seat_quiet > 30) {
        settings_save();
        g_seat_unsaved = 0;
    }
    if (g_rearview_set >= 0) {
        settings_put("Rearview", (float)g_rearview_set);
        if (g_rearview_set == 0) g_mirror_clear = 1;
        g_rearview_set = -1;
    }
}

/* PhysInput.pass of the player's car: the step's commands from the input layer; at the stall being serviced the crew
   holds the car (no throttle, full brake). */
void race_pass_input(void *ctx, float h, PhysInput *out) {
    stepin_pass(ctx, h, out);
    if (g_pit_state == PIT_SERVICE) {
        out->throttle = 0;
        out->brake = 1.0f;
    }
    /* The re-simulation's recorder: the step's commands as the physics takes them. */
    netreplay_pass(out);
}

/* The pit object of the player's car while the AI drives it (pitcrew.cpp runs it for every car, whoever drives it;
   spec_stands 8.3, 11.1, 14): the AI's request (the state 1 from 0 or 4, without a message) and its withdrawal, the
   request given up after Preparation[0]; the entry and the exit of the lane are timing's (pit_object_in,
   pit_object_out); the AI's service at the stall is the state 3, its start and end the service's, its description the
   AI's times (no preparation for a car of the AI's type), "Pit Timer" posted at each step (the local player's stall);
   its end the state 4 (a stop of 0 s too). The fuel's flow is the AI's (ai.c). */
static void pit_ai_object(void) {
    AiPlayerStop s;
    static int asked_by_ai;
    if (!ai_player_stop_view(&s)) return;
    if (g_pit_kept) {
        /* The player's service the AI took over: the pit object's own goes on, its information posted, its end at its
           release (service_done, the AI's car keeping its jacks and tank; the AI's stop ends then too). */
        if (g_pit_state != PIT_SERVICE) {
            g_pit_kept = 0;
            return;
        }
        pit_timer_say();
        if (g_clock >= g_pit_release) service_done();
        return;
    }
    if (s.asked && (g_pit_state == PIT_NONE || g_pit_state == PIT_LEAVING)) {
        g_pit_state = PIT_REQUESTED;
        g_pit_request = g_clock;
        crew_show();
        asked_by_ai = 1;
    } else if (g_pit_state == PIT_REQUESTED && ((asked_by_ai && !s.asked) ||
                                                CLK24(g_clock - g_pit_request) > phys_hdv("PITMENU", "Preparation", 0, 150.0f))) {
        g_pit_state = PIT_NONE;
    }
    if (g_pit_state != PIT_REQUESTED) asked_by_ai = 0;
    if (s.stop && s.t0 != g_pit_kept_t0 && (g_pit_state != PIT_SERVICE || g_pit_t0 != s.t0)) {
        g_pl_approach = 0;
        g_pit_state = PIT_SERVICE;
        g_pit_ai_stop = 1;
        g_pit_service = 0;
        g_pit_stopgo = 0;
        g_pit_t0 = s.t0;
        g_pit_release = s.until;
        g_pit_fuel_t0 = 1e9f;
        pit_desc_ai(&s);
    }
    if (g_pit_state == PIT_SERVICE) {
        if (s.stop) pit_timer_say();
        else {
            g_pit_state = PIT_LEAVING;
            g_pit_ai_stop = 0;
        }
    }
    if (ai_player_stops() != g_ai_stops && !s.stop && g_pit_state != PIT_SERVICE) {
        /* A stop of 0 s (the arrival's state 3 ends at once): the state 4. */
        g_pit_state = PIT_LEAVING;
    }
}

/* A step while the AI drives the player's car (spec_controle_ia 4): no step of the full model (frozen), no aid, no
   CrashRecovery or removal of the player's own (the AI's are ai.c's), no lane speeding counted; the player's pit menu
   given to the AI's stops; the rest of the session as when the player drives. The AI's tick steps the car (step_field). */
void ai_steps(float dt) {
    int why = 0;
    {
        /* The player's pit menu as the AI's stop will serve it: fuel to (litres), tyre wheels, repair level. */
        float from = phys_fuel(), to = relative_fuel() ? sim_fminf(phys_fuel_capacity(), sim_fmaxf(1.0f, from + fuel_choice())) : fuel_choice();
        int l, mask = 0;
        for (l = PL_TIRES; l <= PL_RR; l++) {
            if (g_pl[l].visible && g_pl[l].option > 0) mask |= k_pl_wheels[l];
        }
        ai_player_pit_plan(to, mask, g_pl[PL_DAMAGE].visible && g_pl[PL_DAMAGE].count > 1 ? g_pl[PL_DAMAGE].option : 0);
    }
    follow_set(0);
    cameras_pending(dt);
    session_clock(dt);
    weather_step(dt);
    start_update();
    timing();
    steward_update(dt);
    step_field(dt);
    refresh_pose();
    pit_ai_object();
    crew_step(dt);
    /* The steering wheel drawn follows the AI's steering command (spec_controle_ia 4.8). */
    g_steer_input = ai_player_steer_input();
    if (ai_player_stops() != g_ai_stops) {
        /* A stop of the AI at the stall: the menu moves on as after the player's (service_done's bookkeeping; the results'
           pit stop is the AI's). */
        PhysSetting *ns = phys_setting_find("GENERAL.NumPitstops");
        int planned = ns ? (int)phys_setting_value(ns) : 0;
        g_ai_stops = ai_player_stops();
        g_stops_done++;
        if (planned > 0) fuel_option_from(planned_fuel(g_stops_done + 1 > 3 ? 3 : g_stops_done + 1));
        damage_line();
    }
    if (ai_player_retired(&why) && !g_done && race_session_is_race() && g_green) take_flag("Retired");
    {
        /* The tyre sounds of the car as the AI's last pass left it. */
        PhysFx fx;
        phys_fx(&fx);
        snd_tyre_take(&fx);
    }
    fx_record();
    objects_step(dt);
    track_animate(dt);
    car_sound(dt);
    ctl_second();
    if (g_clock >= g_ai_log_next) {
        char line[400];
        g_ai_log_next = g_clock + 1.0f;
        if (ai_player_debug_line(line, sizeof(line))) {
            char out[640];
            snprintf(out, sizeof(out), "%s t=%.2f due=%.2f gear=%d rpm=%.0f kph=%.1f lap=%d green=%d s1=%d lapstart=%.1f sector=%d pits=%d mon=%.1f phase=%d exit=%s status=%d",
                     line, g_clock, g_ai_due, phys_gear(), phys_rpm(), phys_speed() * 3.6f, g_lap, g_green, g_s1_seen, g_lap_start, g_cur_sector,
                     g_in_pits, g_mon_t0, game_phase(), pit_exit_open() ? "green" : "red", g_finish_status);
            ai_note(out);
        }
    }
}

/* The limiter's switch at each step of the player's car (spec_aides 12 point 2): with the Autopit aid (the car's aid
   byte +0xA0), on in the pit lane and off everywhere else, on any car; without it, off on a car that has no limiter
   (SpeedLimiter 0), left to the command on one that has. The sound when it changes on a car with a limiter (the game's
   switch called not silent). */
void limiter_autopit(void) {
    int autopit = phys_aid_level(PHYS_AID_AUTOPIT) != 0, has = phys_has_speed_limiter(), on;
    if (autopit) on = g_in_pits;
    else if (!has) on = 0;
    else return;
    if (g_limiter != on) {
        g_limiter = on;
        if (has) sound_event(SOUND_EV_LIMITER);
    }
}
