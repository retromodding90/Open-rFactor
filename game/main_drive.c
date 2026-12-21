/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The driving's frame: the controller file's commands in the car and on the monitor, the mouse and the focus, the
   pad's steering, the steps' inputs, the car's inputs, the frame of a session driven, and the menu of Escape. */

#include "addon.h"
#include "ai.h"

#include "apps.h"
#include "audio.h"
#include "camera.h"
#include "cartool.h"
#include "common.h"
#include "controls.h"
#include "display.h"
#include "drone.h"
#include "ffb.h"
#include "frametimes.h"
#include "glview.h"
#include "hud.h"
#include "hudwidgets.h"
#include "inputtest.h"
#include "lights.h"
#include "main_internal.h"
#include "net.h"
#include "occl.h"
#include "particles.h"
#include "physics.h"
#include "plat.h"
#include "port.h"
#include "prof.h"
#include "pylon.h"
#include "race.h"
#include "readahead.h"
#include "replay.h"
#include "settings.h"
#include "shadows.h"
#include "shot.h"
#include "simthread.h"
#include "sound.h"
#include "spin.h"
#include "steering.h"
#include "stepin.h"
#include "texcache.h"
#include "trace.h"
#include "track.h"
#include "ui.h"
#include "vidstats.h"

#include <math.h>

/* The time the last frame left unstepped: what its state is short of its game clock (race_set_display_lead). */
static float g_shown_lead_prev;

/* The "cmd timeacc:" line of every block of measures (5 s): steps run, paused frames, the most steps in a frame, and the
   time the 133 commands took to read. */
static int g_cmd_steps, g_cmd_paused_frames, g_cmd_most_steps;
static uint64_t g_cmd_read_us;

/* The main loop's own commands (spec_commandes 1.4): Pause (11.2) and Time Acceleration (11.3), at every frame, in the
   car and in the menus, never under the menu of Escape (this is not called there). Ctrl+T and Ctrl+G, the PC's fixed
   keys for x30 and x0.12, have no Vita key. */
const char *g_shot_root = "";
/* "mprules" and "mpeditgrid=T" (the multiplayer's rules page and Edit Grid: mp_rules, main_commands). */
int g_mp_rules;
float g_mp_editgrid = -1.0f;

/* Test word "shotevery=S" (port tool): the Screenshot command every S seconds of real time while a session is loaded,
   in the car and at the monitor (the pictures of a test, UserData/ScreenShots of the run's folder). */
float g_shot_every;
/* Test word "shotat=T1,T2,..." (port tool): the Screenshot command once the session's clock reaches each time (with
   steps=1 the same frames in two builds or two choices: the pictures of a comparison, tools/perf_bench.py --shots). */
float g_shot_at[SHOT_AT_MAX];
int g_shot_at_n;
/* Test word "shotstale=A1,A2,..." (port tool): a picture each time the latest state of the remote car the cameras
   follow grows older than A1, A2... seconds (a silent car: its height over the road, the cameras on it), 8 of each at
   most. */
float g_shot_stale[SHOT_STALE_MAX];
int g_shot_stale_n;

static void stale_shots(void) {
    static float last = -1;
    static int taken[SHOT_STALE_MAX];
    char line[200];
    float age = net_remote_age(race_follow_ai());
    int k;
    for (k = 0; k < g_shot_stale_n; k++) {
        if (!(last >= 0 && last < g_shot_stale[k] && age >= g_shot_stale[k] && taken[k] < 8)) continue;
        taken[k]++;
        shot_request(g_shot_root);
        snprintf(line, sizeof(line), "shotstale: picture asked at %.2f s, the watched car's state %.2f s old, view %s",
                 (double)race_clock(), (double)age, race_camera_name());
        log_line(line);
    }
    last = age;
}

void main_commands(const ControlState *cs) {
    char line[PATH_CAP + 64];
    int playback = race_active() && (race_instant_active() || race_replay_mode_on());
    /* Screenshot (spec_commandes 12.3): read at every frame, the menus too (shot.c). */
    if (cs->pressed[CTL_SCREENSHOT]) shot_request(g_shot_root);
    if (g_shot_every > 0 && race_active()) {
        static uint64_t last;
        uint64_t now = thread_now_us();
        if (!last) last = now;
        if (now - last >= (uint64_t)(g_shot_every * 1e6f)) {
            char clock[32];
            last = now;
            shot_request(g_shot_root);
            race_session_clock(clock, sizeof(clock));
            snprintf(line, sizeof(line), "shotevery: picture asked at %.2f s (%s), view %s", (double)race_clock(), clock, race_camera_name());
            log_line(line);
        }
    }
    if (g_shot_stale_n && race_active()) stale_shots();
    if (g_shot_at_n && race_active()) {
        static int next;
        if (next < g_shot_at_n && race_clock() >= g_shot_at[next]) {
            shot_request(g_shot_root);
            snprintf(line, sizeof(line), "shotat: picture asked at %.2f s, view %s", (double)race_clock(),
                     race_camera_name());
            log_line(line);
            next++;
        }
    }
    if (g_mp_editgrid >= 0 && race_active() && race_session_kind() == 6 && race_clock() >= g_mp_editgrid && net_role() == NET_ROLE_HOST) {
        /* "mpeditgrid=T": the host's Edit Grid in the warm-up (MP HOST MODIFY QUALIFICATION ORDER): the page opened, every
           car double-clicked from the left pane's end to the right one (the order reversed), a picture, Accept, a picture. */
        char text[600];
        int r;
        g_mp_editgrid = -1.0f;
        r = apps_test_editgrid(text, sizeof(text), 0);
        log_line(text);
        shot_request(g_shot_root);
        r = r && apps_test_editgrid(text, sizeof(text), 1);
        log_line(text);
    }
    if (g_clocktest && race_active()) {
        /* "clocktest" also follows the start (spec_mods_seuls 5): each change of view or of the lights, with the clock. */
        static char last_view[32];
        static int last_lit = -1, last_mode = -1;
        int count = 0, lit = 0, mode = race_start_lights(&count, &lit);
        if (strcmp(last_view, race_camera_name()) != 0 || lit != last_lit || mode != last_mode) {
            str_copy(last_view, sizeof(last_view), race_camera_name());
            last_lit = lit;
            last_mode = mode;
            snprintf(line, sizeof(line), "start: %.2f s, view %s, lights mode %d lit %d of %d, %s", (double)race_clock(), last_view, mode, lit,
                     count, race_driving() ? "in the car" : "at the monitor");
            log_line(line);
        }
    }
    {
        const char *done = shot_poll();
        if (done[0]) {
            snprintf(line, sizeof(line), "cmd: Screenshot written: %s", done);
            log_line(line);
        }
    }
    if (cs->pressed[CTL_PAUSE] && race_active()) {
        /* At the monitor a race past its green is not paused. */
        if (race_pause_command_ok()) {
            race_pause_command();
            snprintf(line, sizeof(line), "cmd: Pause, the session %s", race_paused() ? "is paused" : "goes on");
        } else {
            snprintf(line, sizeof(line), "cmd: Pause, refused at the monitor: a race past its green");
        }
        log_line(line);
    }
    {
        /* The main loop's fixed keys (the keyboard of the PC): left Ctrl held with T (Time Acceleration's 1 <-> 30) or
           G (1 <-> 0.12), at the key's press; neither they nor Time Acceleration are read in the playback mode (an
           instant replay, a file played back: the scale stays 1 there, race_frame_scale). */
        static unsigned char was_t, was_g;
        int ctrl = controls_key_held(29), t = controls_key_held(20), g = controls_key_held(34);
        if (playback) t = g = 0;
        if (ctrl && t && !was_t) {
            race_time_acc_command();
            snprintf(line, sizeof(line), "cmd: Ctrl+T, time scale %g", race_time_acc());
            log_line(line);
        }
        if (ctrl && g && !was_g) {
            race_time_slow_command();
            snprintf(line, sizeof(line), "cmd: Ctrl+G, time scale %g", race_time_acc());
            log_line(line);
        }
        was_t = (unsigned char)t;
        was_g = (unsigned char)g;
    }
    if (cs->pressed[CTL_TIME_ACCELERATION] && !playback) {
        race_time_acc_command();
        snprintf(line, sizeof(line), "cmd: Time Acceleration, time scale %g", race_time_acc());
        log_line(line);
    }
}

/* At the monitor (the session loaded, the player out of the car), once a frame: what the game's session loop reads
   there too (spec_commandes 1.4): Instant Replay (the monitor's replay, the tape delay) and the camera manager's
   commands and Toggle use of hardware plugins (race_monitor_commands). Port choice ~Monitor Pad Menus (the Vita): the
   pad and the touch screen are the monitor page's there, so none of this is read at the monitor. */
void monitor_commands(const ControlState *cs) {
    static const int looks[6] = {CTL_LOOK_LEFT, CTL_LOOK_RIGHT, CTL_LOOK_UP, CTL_LOOK_DOWN, CTL_LOOK_ROLL_LEFT, CTL_LOOK_ROLL_RIGHT};
    static uint64_t prev;
    uint64_t now = thread_now_us();
    float dt = prev ? (float)(now - prev) / 1e6f : 1.0f / 60.0f;
    RaceInput in;
    int c, game = controls_game_pairs();
    prev = now;
    if (!race_active() || race_driving() || port_on(PORT_MONITOR_PAD_MENUS)) return;
    if (dt > 0.1f) dt = 0.1f;
    if (cs->pressed[CTL_INSTANT_REPLAY]) race_instant_replay();
    memset(&in, 0, sizeof(in));
    for (c = 0; c < CTL_COUNT && c < RACE_COMMANDS; c++) {
        in.cmd_value[c] = cs->value[c];
        in.cmd_on[c] = cs->pressed[c];
    }
    for (c = 0; c < 6; c++) in.look[c] = game ? cs->value[looks[c]] : cs->value[looks[c]] > 0.5f ? 1.0f : 0.0f;
    in.driving_cameras = cs->pressed[CTL_DRIVING_CAMERAS];
    in.onboard_cameras = cs->pressed[CTL_ONBOARD_CAMERAS];
    in.swingman_camera = cs->pressed[CTL_SWINGMAN_CAMERA];
    in.spectator_cameras = cs->pressed[CTL_SPECTATOR_CAMERAS];
    in.tracking_cameras = cs->pressed[CTL_TRACKING_CAMERAS];
    in.select_gear = PHYS_NO_GEAR;
    race_monitor_commands(&in, dt);
}

/* The menus' space on the screen for this frame (display.h: the interface's zone, or the Vita's 4:3 box, port choice
   ~Menus 4:3), handed to ui.c. */
MenuMap g_menu_map;
void menu_view(void) {
    display_menu_map(&g_menu_map);
    ui_set_view(g_menu_map.ox, g_menu_map.oy, g_menu_map.sx, g_menu_map.sy, g_menu_map.zone);
}

/* The mouse (plat_mouse, a PC): a move puts the menus' cursor where it points in the zone's 800 x 600 (display.h,
   spec_pc_video 4.6); the left button pressed on the zone is held as a finger (it presses there, drags the sliders), a
   press in the bands is nothing (nothing there can be clicked); the wheel gives one event a frame, +1 forward, -1
   backward, however many messages came (9.4). The right and middle buttons do nothing by default (9.4). Returns 1 while
   the left button is held from a press on the zone (a finger, port choice ~Touch Gestures); held_now gives the buttons
   held now (PLAT_MOUSE_*: the game's mouse, spec_pc_video 9.8). */
int mouse_frame(int *cursor_x, int *cursor_y, int *wheel, unsigned *held_now) {
    static int px = -1, py = -1, held;
    static unsigned buttons;
    PlatMouse m;
    int x, y, on_zone;
    *wheel = 0;
    *held_now = 0;
    plat_mouse(&m);
    if (!m.present) return 0;
    *held_now = m.buttons;
    on_zone = display_mouse_to_menu(m.x, m.y, &x, &y) && m.inside;
    if (m.x != px || m.y != py) {
        *cursor_x = x;
        *cursor_y = y;
        px = m.x;
        py = m.y;
    }
    if (!(m.buttons & PLAT_MOUSE_LEFT)) held = 0;
    else if (!(buttons & PLAT_MOUSE_LEFT)) held = on_zone;
    buttons = m.buttons;
    *wheel = m.wheel > 0 ? 1 : m.wheel < 0 ? -1 : 0;
    /* The wheel over the drone camera's picture is its own (drone.h). */
    if (drone_wheel_owned(m.x, m.y)) *wheel = 0;
    return held;
}

/* The focus (spec_pc_video 2.3, 9.6; plat_focus): losing it with a session loaded, out of a replay and not paused
   already, pauses the session and its sounds (race_pause_command); getting it back resumes it when the loss paused it.
   The menus do nothing more. Returns the focus (the loop's sleep follows it, display_loop_sleep). The Vita always has
   the focus: nothing happens there. The PC's option NoFocusPause (plat_focus_pause 0) leaves out the pause alone. */
int focus_frame(void) {
    static int had = 1, paused_by_loss;
    int focus = plat_focus();
    if (focus != had) {
        had = focus;
        /* Never in a multiplayer session: it cannot be paused (spec_multijoueur 8.7); nor in a program's own mode, a
           session of its server's too (addon.h). */
        if (!focus && plat_focus_pause() && race_active() && !race_replay_mode_on() && !race_paused() && !net_active() &&
            !addon_on()) {
            race_pause_command();
            paused_by_loss = race_paused();
            display_note_focus_pause(paused_by_loss);
            if (paused_by_loss) log_line("display: the focus is lost, the session is paused");
        } else if (focus && paused_by_loss) {
            paused_by_loss = 0;
            if (race_paused()) {
                race_pause_command();
                log_line("display: the focus is back, the session goes on");
            }
        }
    }
    return focus;
}

/* The game time the player's steps have reached (s): every step of 1/60 s adds to it (stepin.h). */
static double g_phys_time;

/* The pad's steering column (port choice ~Pad FFB Steering, padsteer.h; PORTING "The pad's steering by the force
   feedback"): on when the choice is, the controller file's force feedback is the game's rumble pad (FFB Device Type 3,
   "Game Pad", the force feedback page's choice for a pad) and the steering is one axis of a controller; never
   otherwise (a wheel: FFB Device Type 1). Said in the log when that changes. Test word "padlog" (or "padlog=N"): the
   column's state every 30 (N) frames while it drives. */
int g_padlog, g_pad_was = -1;

static int pad_steering(void) {
    int on = stepin_pad_gate();
    if (on != g_pad_was) {
        char line[200];
        snprintf(line, sizeof(line), "padsteer: the pad's steering column %s (~Pad FFB Steering %d, FFB Device Type %d, the steering %s)", on ? "on" : "off",
                 port_on(PORT_PAD_FFB_STEERING), (int)settings_value("FFB Device Type", 0.0f),
                 controls_steer_one_axis() ? "one axis of a controller" : "not one axis of a controller");
        log_line(line);
        g_pad_was = on;
    }
    return on;
}

static void pad_log_frame(void) {
    static int n;
    PadSteer p;
    char line[260];
    if (!g_padlog || ++n % g_padlog != 0 || !stepin_pad(&p)) return;
    snprintf(line, sizeof(line),
             "padsteer: t %.2f u %.4f rate %.3f car %.4f stiffness %.3f hands %.4f yaw %.4f cut %.3f use %.3f room %.4f limit %.4f R %.2f power "
             "steering %.3f",
             race_clock(), p.u, p.v, p.q, p.k, p.hands, p.gyro, p.cut, p.use, p.room, p.limit, p.ref, p.ps);
    log_line(line);
}

/* The frame's reading for the player's steps (stepin.h): the 19 commands of the step, the analog values through the
   game's Analog Control Filter (one update a frame), a test word's forced commands, the controller file's keys the step
   reads; the game clock at the end of the frame's time and the real time it was set at. */
static void stepin_record(const ControlState *cs, const RaceInput *in, double clock, uint64_t real_us, float dt) {
    StepInFrame f;
    float flt[CTL_FILTERS];
    int i;
    memset(&f, 0, sizeof(f));
    f.clock = clock;
    f.real = (double)real_us * 1e-6;
    f.dt = dt;
    for (i = 0; i < SI_COUNT; i++) {
        int c = stepin_command(i);
        f.value[i] = cs->value[c];
        f.pressed[i] = cs->pressed[c];
        f.axis[i] = (unsigned char)controls_is_axis(c);
    }
    flt[CTL_FILTER_THROTTLE] = cs->value[CTL_ACCELERATE];
    flt[CTL_FILTER_BRAKE] = cs->value[CTL_BRAKE];
    flt[CTL_FILTER_HANDBRAKE] = cs->value[CTL_HANDBRAKE];
    flt[CTL_FILTER_STEER] = cs->value[CTL_STEER_RIGHT] - cs->value[CTL_STEER_LEFT];
    flt[CTL_FILTER_CLUTCH] = cs->value[CTL_CLUTCH];
    controls_analog_filter(flt);
    f.analog[SI_A_STEER] = flt[CTL_FILTER_STEER];
    f.analog[SI_A_THROTTLE] = flt[CTL_FILTER_THROTTLE];
    f.analog[SI_A_BRAKE] = flt[CTL_FILTER_BRAKE];
    f.analog[SI_A_HANDBRAKE] = flt[CTL_FILTER_HANDBRAKE];
    f.analog[SI_A_CLUTCH] = flt[CTL_FILTER_CLUTCH];
    if (in->forced) {
        f.forced = 1;
        f.forced_v[0] = in->steer;
        f.forced_v[1] = in->throttle;
        f.forced_v[2] = in->brake;
        f.forced_v[3] = in->handbrake;
    }
    f.weighted = settings_value("Keyboard Weighted", 0) > 0.5f;
    f.damping = settings_value("Keyboard Damping", 1.6f);
    f.k_steer = settings_value("Keyboard Steering", 0.2f);
    f.k_throttle = settings_value("Keyboard Throttle", 0.5f);
    f.k_brake = settings_value("Keyboard Brake", 0.5f);
    f.k_clutch = settings_value("Keyboard Clutch", 0.2f);
    f.gear_hold = settings_value("Gear Select Button Hold", 1.0f) > 0.5f;
    f.gears_bound = (unsigned char)controls_gears_assigned();
    f.neutral_bound = (unsigned char)controls_assigned(CTL_NEUTRAL);
    f.alt_neutral = settings_value("Alternate Neutral Activation", 0.0f) > 0.5f;
    f.fixed_rate = settings_value("Fixed Rate Inputs", 1.0f) > 0.5f && !port_on(PORT_FRAME_INPUTS);
    f.filter_mask = (int)settings_value("Analog Control Filter", 0.0f);
    f.filter_n = (int)settings_value("Filter Samples", 3.0f);
    f.pad = (unsigned char)pad_steering();
    if (f.pad) {
        float k = port_value(PORT_PAD_STICK_FORCE), b = port_value(PORT_PAD_FEEDBACK);
        f.pad_set.force = k < 0.5f ? 0.5f : k > 2.0f ? 2.0f : k;
        f.pad_set.feedback = b < 0.25f ? 0.25f : b > 2.0f ? 2.0f : b;
        f.pad_set.damper = settings_value("FFB steer damper coefficient", 0.1f);
        {
            float g = port_value(PORT_PAD_GRIP_LIMIT);
            f.pad_set.grip = g < 0 ? 0.0f : g > 1.0f ? 1.0f : g;
        }
        /* the car's rotation (no wheel bounds it: steering.h) and its power steering, as a wheel's force feedback takes it */
        f.pad_rotation = steering_drawn_rotation();
        steering_power(&f.pad_ps_assist, &f.pad_ps_speed);
    }
    stepin_frame(&f);
    pad_log_frame();
    /* The thread of Fixed Rate Inputs runs while the frame asks for it, on the game's path, where the platform can read
       its controllers off the main thread. */
    stepin_thread_update(f.fixed_rate && controls_game_pairs() && plat_joy_can_sample());
}

/* The frame's commands for the car (RaceInput) from the controls' reading: the 133 commands' values and presses,
   the looks, the cameras and the car's once-a-frame commands. A driving frame (drive_frame) and a frame of the box of
   Escape (exit_menu_frame: the session paused under it, the game's world loop still running) read them alike. */
static void car_input(const PlatPad *pad, const ControlState *cs, RaceInput *in) {
    /* The free look of the pad's right stick is the Vita's alone, whose pad is its commands' device (~Vita Pad Bindings:
       the game's pairs not read). A PC's gamepad acts in the car through the player's bindings only, as in the game: a
       look there is a look command bound to the stick (docs/PORTING_PC.md, "XInput pads", 6.9.5.1). */
    int vita_pad = !controls_game_pairs();
    float rx = vita_pad ? ((int)pad->rx - 128) / 127.0f : 0.0f;
    float ry = vita_pad ? ((int)pad->ry - 128) / 127.0f : 0.0f;
    int c;
    memset(in, 0, sizeof(*in));
    for (c = 0; c < CTL_COUNT; c++) {
        in->cmd_value[c] = cs->value[c];
        in->cmd_on[c] = cs->pressed[c];
    }
    if (rx > -0.15f && rx < 0.15f) rx = 0;
    if (ry > -0.15f && ry < 0.15f) ry = 0;
    /* The pedals, the steering, the paddles, Neutral, the direct gears and the clutch reach the player's steps through
       the input layer (stepin.h, stepin_record below); a test word that drives the car sets them here (forced). */
    in->look_x = rx;
    in->look_y = -ry;
    /* The keyboard's left Shift (DIK 42), a fixed key of the game: the seat commands move the mirror. */
    in->lshift = (unsigned char)(controls_key_held(42) || g_mirroradj);
    {
        /* The keyboard's Space (DIK 57), a fixed key of the game: "Press SPACE To Skip Formation Lap", at its press;
           the Vita, without a keyboard: the rear touch pad (port choice ~Skip Formation Pad). */
        static unsigned char was;
        int now = controls_key_held(57) || (port_on(PORT_SKIP_FORMATION_PAD) && (pad->buttons & PLAT_BTN_REAR_TOUCH));
        in->space = (unsigned char)(now && !was);
        was = (unsigned char)now;
    }
    {
        /* The mouse's move since the frame before (the free view's; nothing on the Vita). */
        static int mx, my, have;
        PlatMouse m;
        plat_mouse(&m);
        if (m.present && have) {
            in->mouse_dx = m.x - mx;
            in->mouse_dy = m.y - my;
        }
        mx = m.x;
        my = m.y;
        have = m.present;
    }
    /* Rear Look and the glances (Look Left / Right / Up / Down / Roll Left / Right, spec_reglages C.2): by default
       Rear Look and Look Left / Right are the right stick pushed past half way, whose smaller pushes are the free
       look; a look held replaces the free one. A stick look counts as pressed past half way. With Alternate Rearlook
       Activation (controller file, 1 by default), Look Left and Look Right held together are Rear Look (spec_commandes
       9); the port's default sticks cannot hold both. */
    if (cs->value[CTL_REAR_LOOK] > 0.5f ||
        (settings_value("Alternate Rearlook Activation", 1.0f) > 0.5f && cs->value[CTL_LOOK_LEFT] > 0.5f && cs->value[CTL_LOOK_RIGHT] > 0.5f))
        in->look_yaw = 3.14159f;
    {
        static const int looks[6] = {CTL_LOOK_LEFT, CTL_LOOK_RIGHT, CTL_LOOK_UP, CTL_LOOK_DOWN, CTL_LOOK_ROLL_LEFT, CTL_LOOK_ROLL_RIGHT};
        int k, any = 0;
        /* The game's glances take the commands' values: a look on an axis turns the head in proportion. On the Vita's
           path the right stick's smaller pushes are the port's free look: a look counts there past half way. */
        int game = controls_game_pairs();
        for (k = 0; k < 6; k++) {
            in->look[k] = game ? cs->value[looks[k]] : cs->value[looks[k]] > 0.5f ? 1.0f : 0.0f;
            any |= in->look[k] > 0.5f;
        }
        if (in->look_yaw != 0.0f || any || cs->value[CTL_SWINGMAN_CAMERA] > 0.5f) in->look_x = in->look_y = 0;
    }
    inputtest_padwatch_look(in->look_x, in->look_y);
    in->driving_cameras = cs->pressed[CTL_DRIVING_CAMERAS];
    in->swingman_camera = cs->pressed[CTL_SWINGMAN_CAMERA];
    in->onboard_cameras = cs->pressed[CTL_ONBOARD_CAMERAS];
    in->tracking_cameras = cs->pressed[CTL_TRACKING_CAMERAS];
    in->spectator_cameras = cs->pressed[CTL_SPECTATOR_CAMERAS];
    in->headlights = cs->pressed[CTL_HEADLIGHTS];
    in->speed_limiter = cs->pressed[CTL_SPEED_LIMITER];
    in->reset = cs->pressed[CTL_RESTART_RACE];
    /* Shift Up / Down, Neutral and the direct gears: held commands whose step makes its own requests (stepin.h); shift and
       select_gear carry the port's test words' requests only. */
    in->shift = 0;
    in->select_gear = PHYS_NO_GEAR;
    in->pit_request = cs->pressed[CTL_PIT_REQUEST];
    in->starter = cs->pressed[CTL_STARTER];
    in->ignition = cs->pressed[CTL_IGNITION];
}

/* The menu of Escape over a multiplayer session that goes on (the game pauses only off the network; the game's session
   loop runs the world and the vehicles with the box open): drawn over the frame drive_frame drew. */
static void exit_box_over(void) {
    const char *labels[4];
    int sel = 0, n = race_exit_menu(labels, 4, &sel);
    if (n <= 0) return;
    if (!port_on(PORT_EXIT_BOX_KEYS)) {
        PlatMouse m;
        plat_mouse(&m);
        sel = m.present && m.inside ? hud_exit_menu_line(labels, n, SCREEN_W, SCREEN_H, (float)m.x, (float)m.y) : -1;
    }
    hud_exit_menu(labels, n, sel, SCREEN_W, SCREEN_H);
}

/* One driving frame's measures for the "perf:" lines: t0 the steps' start, t1 their end on this thread (a serial
   frame) or the views' start (a parallel one), t2 the swap's start, t3 its end; the steps' time on this thread and on
   whichever core, the waits for them, the log's writing; the frame's steps, and whether they ran beside the drawing. */
typedef struct DriveFrameTimes {
    uint64_t t0, t1, t2, t3, main_steps, sim, wait, wait_early, log;
    int steps, par;
} DriveFrameTimes;

/* The block of measures of the "perf:" lines (every 5 s): its start, its totals and worsts, its frames by camera. */
typedef struct DrivePerfBlock {
    uint64_t p0, upd, draw, swap, worst, frame_worst, last_t3, main_steps, wait, logged;
    int frames, steps, worst_steps, par_frames, cam_frames[RACE_VIEW_KINDS], long_lines;
} DrivePerfBlock;

static DrivePerfBlock g_drive_perf;

/* HUD commands of the controller file; the pit menu keys reach the race through the MFD's pit page. The test words'
   drivers then act on the race's input. Returns the HUD's time step. */
static float drive_hud_input(const ControlState *cs, RaceInput *in, HudInput *hi) {
    static const int page_ctl[7] = {CTL_STANDARD_DISPLAY, CTL_STANDINGS_DISPLAY, CTL_PIT_DISPLAY, CTL_DRIVING_AIDS,
                                    CTL_VEHICLE_STATUS, CTL_EXTRA_INFO, CTL_RACE_INFO};
    static HoldKey dec = {-1.0f, 0}, inc = {-1.0f, 0};
    static uint64_t prev_hud;
    uint64_t now = thread_now_us();
    int k;
    float hud_dt;
    hud_dt = prev_hud ? (float)(now - prev_hud) / 1e6f : 1.0f / 60.0f;
    if (hud_dt > 0.1f) hud_dt = 0.1f;
    prev_hud = now;
    memset(hi, 0, sizeof(*hi));
    hi->page_key = -1;
    hi->display_mode = cs->pressed[CTL_DISPLAY_MODE];
    hi->toggle_stats = cs->pressed[CTL_TOGGLE_STATS];
    hi->toggle_tach = cs->pressed[CTL_TOGGLE_TACH];
    hi->toggle_mfd = cs->pressed[CTL_CYCLE_MFD];
    hi->toggle_labels = cs->pressed[CTL_VEHICLE_LABELS];
    hi->toggle_overlays = cs->pressed[CTL_TOGGLE_OVERLAYS];
    /* "Vehicle Status" opens the aids page and "Driving Aids" the status page, as in the game (spec_hud 6). */
    for (k = 0; k < 7 && hi->page_key < 0; k++) {
        if (cs->pressed[page_ctl[k]]) hi->page_key = k;
    }
    hi->menu_up = cs->pressed[CTL_PIT_MENU_UP];
    hi->menu_down = cs->pressed[CTL_PIT_MENU_DOWN];
    hold_key(&dec, cs->value[CTL_PIT_MENU_DEC], hud_dt, &hi->menu_dec, &hi->page_step, -1);
    hold_key(&inc, cs->value[CTL_PIT_MENU_INC], hud_dt, &hi->menu_inc, &hi->page_step, 1);
    hudtest_step(hi, in);
    fxdrive_step(in);
    limitdrive_step(in);
    walldrive_step(in);
    roam_step(in);
    cartool_input(in);
    geardrive_step(in);
    if (g_mppilot > 0 && !g_mppitswap_on) race_test_pilot(g_mppilot, g_mppilot_slot, in);
    ffbdrive_step(in);
    pitdrive_step(in);
    lanefollow_step(in);
    putwp_step();
    fuelat_step();
    {
        /* test word "padline": its driver's gear changes (inputtest.h) */
        int gs = inputtest_shift();
        if (gs) in->shift = gs;
    }
    if (g_soundrec_s > 0 && race_driving()) {
        char rec[PATH_CAP];
        snprintf(rec, sizeof(rec), "%s/soundrec.wav", plat_port_dir());
        audio_test_record(rec, g_soundrec_s);
        g_soundrec_s = 0;
    }
    lcdtest_drive(hi);
    if (g_pittest_page == 1) {
        settings_put("HUD MFD", 1);
        hi->page_key = 3;
        g_pittest_page = 2;
    }
    return hud_dt;
}

/* The frame's steps by the game's clock (frame_clock, the monitor's too); button presses act on the first step only.
   Then the steps' gear requests from the held bytes, and the once-a-frame commands of frames without a step (their
   cost counted with the commands' reading: "cmd timeacc: ... commands read in"). Returns the frame's steps. */
static int drive_steps_clock(const ControlState *cs, RaceInput *in, float scale, float *acc_left) {
    uint64_t frame_real = 0, t0;
    float frame, frame_game = 0;
    int steps = frame_clock(scale, &frame_real, &frame, &frame_game, acc_left);
    track_detail_frame(frame);
    t0 = thread_now_us();
    g_phys_time += (double)steps / 60.0;
    g_clock_steps += steps;
    stepin_record(cs, in, g_phys_time + *acc_left, frame_real, frame_game);
    stepin_steps(g_phys_time, steps);
    step_commands(in, steps, scale);
    g_cmd_read_us += thread_now_us() - t0;
    return steps;
}

/* A paused session (spec_commandes 11.2): "PAUSED" stays shown; no step runs, the camera commands and the looks of the
   frame are taken on this thread before the views are prepared. Returns its time, out of the steps' measure (a serial
   frame times them from its start). */
static uint64_t drive_pause_frame(RaceInput *in, float hud_dt, float scale, int steps) {
    uint64_t t0 = thread_now_us();
    race_pause_frame();
    /* The cameras' manager runs on the frame's real time (with "steps=N", a test, the frames' own 1/60 s each). */
    race_commands_frame(in, g_fixed_steps > 0 ? (float)g_fixed_steps / 60.0f : hud_dt);
    if (scale <= 0) race_paused_input(in);
    g_cmd_steps += steps;
    g_gearlog_steps = steps;
    if (steps > g_cmd_most_steps) g_cmd_most_steps = steps;
    if (scale <= 0) g_cmd_paused_frames++;
    cmdtest_state(scale, steps);
    return thread_now_us() - t0;
}

/* Between frames: the regions seen while driving, read ahead around the TV cameras the followed car calls now and
   next too (track.h). */
static void view_regions_frame(void) {
    float at[2][3];
    if (track_view_on()) track_view_warm((const float (*)[3])at, tcam_ahead_places(at));
    track_view_frame();
}

/* A frame whose steps run beside its drawing: the views prepared and the HUD noted from the state the last frame left,
   the steps started on core 1, the views and the HUD drawn and the frame swapped, then the wait for the steps. */
static void drive_frame_parallel(DriveFrameTimes *ft, RaceInput *in, HudInput *hi, float hud_dt, float acc_left) {
    uint64_t t0 = thread_now_us(), t1, t2, t2h, t3, t4, t5;
    /* The game draws every vehicle carried to its frame's game clock: the views read the state the last frame's
       steps left, short of that frame's clock by what it left unstepped. */
    race_set_display_lead(g_shown_lead_prev);
    race_offscreen_prepare();
    t1 = thread_now_us();
    race_draw_prepare(0, 0, SCREEN_W, SCREEN_H, 0);
    t2 = thread_now_us();
    glview_record_2d(1);
    /* the wiper tool shows the car alone: no HUD, no message */
    if (!cartool_on() && !addon_hud_hidden())
        hud_frame(hi, hud_dt, hud_camera_ok() && !(track_gpu_test() & 16), SCREEN_W, SCREEN_H);
    glview_record_2d(0);
    t2h = thread_now_us();
    prof_add(PROF_HUD, t2h - t2);
    /* The steps' own readers of the drawn poses (effects, cameras): this frame's clock. */
    race_set_display_lead(acc_left);
    sim_batch_start(in, ft->steps);
    race_offscreen_execute();
    t3 = thread_now_us();
    prof_add(PROF_OFFSCREEN, t1 - t0 + t3 - t2h);
    glview_begin();
    t4 = thread_now_us();
    race_draw_execute();
    race_virtual_mirrors();
    rec_frame();
    race_test_carlog_frame();
    race_test_wheelgap_frame();
    t5 = thread_now_us();
    prof_add(PROF_DRAW, t2 - t1 + t5 - t4);
    if (g_draw_slow_us > 0) {
        thread_sleep_us((unsigned)g_draw_slow_us);
        t5 = thread_now_us();
    }
    if (g_swap_serial) {
        /* Test word "oldswap": the wait for the steps before the HUD's drawing and the swap, as before. */
        sim_window_done();
        sim_stats_add_window(t5 - t2h);
        ft->sim = sim_batch_wait();
        ft->wait_early = thread_now_us() - t5;
        t5 += ft->wait_early;
    }
    glview_replay_2d();
    /* the HUD widgets' frame and panel over the HUD (drawn here: their font's pages are sent as they fill) */
    if (!cartool_on()) hudw_draw();
    prof_add(PROF_HUD, thread_now_us() - t5);
    drone_draw();
    cartool_frame();
    addon_draw_2d();
    fps_text();
    ft->t2 = thread_now_us();
    trace_stage('c');
    /* Max Framerate before the frame is presented (display.h; nothing on the Vita), counted with the swap. */
    display_limit();
    glview_swap();
    trace_stage('d');
    if (g_swap_slow_us > 0) thread_sleep_us((unsigned)g_swap_slow_us);
    ft->t3 = thread_now_us();
    /* The lines of the last block of measures, written while the steps run. */
    log_release();
    ft->log = thread_now_us() - ft->t3;
    if (!g_swap_serial) {
        sim_window_done();
        sim_stats_add_window(ft->t3 + ft->log - t2h);
        ft->wait = thread_now_us();
        ft->sim = sim_batch_wait();
        ft->wait = thread_now_us() - ft->wait;
    }
    ft->t1 = t0;
    race_simlog_take(log_line);
    /* The steps are over: the regions loaded while driving that no longer serve are freed, those seen while driving
       go on (track.h). */
    track_drive_frame();
    view_regions_frame();
    sound_test_take(log_line);
    if (audio_test_record_done()) log_line("soundrec: the recording is written (soundrec.wav)");
}

/* A frame that cannot run its steps beside the drawing (a replay, the Restart Race command, the first driving frame):
   the steps, then the drawing. */
static void drive_frame_serial(DriveFrameTimes *ft, RaceInput *in, HudInput *hi, float hud_dt, float acc_left) {
    race_set_display_lead(acc_left);
    race_run_steps(in, ft->steps);
    sim_stats_add_serial();
    ft->t1 = thread_now_us();
    ft->main_steps = ft->t1 - ft->t0;
    race_offscreen();
    prof_add(PROF_OFFSCREEN, thread_now_us() - ft->t1);
    glview_begin();
    {
        uint64_t t0 = thread_now_us();
        race_draw(0, 0, SCREEN_W, SCREEN_H, 0);
        race_virtual_mirrors();
        prof_add(PROF_DRAW, thread_now_us() - t0);
    }
    rec_frame();
    race_test_carlog_frame();
    race_test_wheelgap_frame();
    /* The steps' test lines ("simlog"), the sounds' ("soundlog"); the recording of "soundrec" once full. */
    race_simlog_take(log_line);
    track_drive_frame();
    view_regions_frame();
    sound_test_take(log_line);
    if (audio_test_record_done()) log_line("soundrec: the recording is written (soundrec.wav)");
    /* The game's HUD from rFHUD.mas (hud.c). */
    {
        uint64_t t0 = thread_now_us();
        if (!cartool_on()) {
            if (!addon_hud_hidden())
                hud_frame(hi, hud_dt, hud_camera_ok() && !(track_gpu_test() & 16), SCREEN_W, SCREEN_H);
            hudw_draw();
        }
        prof_add(PROF_HUD, thread_now_us() - t0);
    }
    if (net_active()) exit_box_over();
    drone_draw();
    cartool_frame();
    addon_draw_2d();
    fps_text();
    if (g_draw_slow_us > 0) thread_sleep_us((unsigned)g_draw_slow_us);
    ft->t2 = thread_now_us();
    trace_stage('c');
    display_limit();
    glview_swap();
    trace_stage('d');
    if (g_swap_slow_us > 0) thread_sleep_us((unsigned)g_swap_slow_us);
    ft->t3 = thread_now_us();
    log_release();
    ft->log = thread_now_us() - ft->t3;
}

/* The block's lines of the player's steps' commands, the threads, the work split inside the steps and each part's
   measures. */
/* The block's lines, each logged as it is made; the one that took the longest to make (since the line before it) is
   named in the next block's "perf:" line (a port tool: what of the block holds its frame). */
static struct {
    uint64_t at, slowest_us, said_us;
    char slowest[48], said[48];
    /* the frames the block's lines took (its own and those its groups were made in), the most in one */
    uint64_t frame_at, frame_most_us, said_frame_most_us;
    int frames, said_frames;
} g_block_line;

static void block_line_begin(void) {
    g_block_line.at = thread_now_us();
    g_block_line.slowest_us = 0;
    g_block_line.slowest[0] = 0;
    g_block_line.frame_most_us = 0;
    g_block_line.frames = 0;
}

/* A frame's part of the block's lines begun, and ended (its time kept). */
static void block_frame_begin(void) {
    g_block_line.frame_at = g_block_line.at = thread_now_us();
}

static void block_frame_end(void) {
    uint64_t us = thread_now_us() - g_block_line.frame_at;
    if (us > g_block_line.frame_most_us) g_block_line.frame_most_us = us;
    g_block_line.frames++;
}

static void block_line(const char *line) {
    uint64_t now = thread_now_us();
    if (now - g_block_line.at > g_block_line.slowest_us) {
        size_t n = strcspn(line, ":");
        g_block_line.slowest_us = now - g_block_line.at;
        snprintf(g_block_line.slowest, sizeof(g_block_line.slowest), "%.*s", (int)(n < 40 ? n : 40), line);
    }
    log_line(line);
    g_block_line.at = thread_now_us();
}

/* The block's slowest line and its frames kept for the next block's "perf:" line. */
static void block_line_end(void) {
    g_block_line.said_us = g_block_line.slowest_us;
    memcpy(g_block_line.said, g_block_line.slowest, sizeof(g_block_line.said));
    g_block_line.said_frame_most_us = g_block_line.frame_most_us;
    g_block_line.said_frames = g_block_line.frames;
}

/* The block's other lines, one group a frame over the frames after the block's (each the totals of as many frames as
   the block's, the same frames one or more later), so that no frame makes them all: with hundreds of cars they took 3
   to 4 ms of one frame every 5 s. Group k made and logged; 0 once k is past the last. */
/* The player's steps' commands (stepin.h): passes read, those that took an older frame (a frame without a step
   before them), those read from the input thread's samples, its samples, the frames kept at most, the lead of the
   aimed instants. */
static void prof_steps_line(float sec) {
    char cmd_line[320];
    int sp, so, ss, sn, sk;
    stepin_stats(&sp, &so, &ss, &sn, &sk);
    snprintf(cmd_line, sizeof(cmd_line),
             "cmd steps: %d passes, %d of an older frame, %d from the input thread (Fixed Rate Inputs %s), %d samples "
             "(%.1f a second), %d frames kept at most, lead %.2f ms",
             sp, so, ss, stepin_thread_running() ? "on" : "off", sn, (float)sn / sec, sk, stepin_lead() * 1000.0);
    block_line(cmd_line);
}

/* The threads (simthread.h): the steps' time on core 1 and core 0, core 1 waiting for work, core 0 drawing beside
   the steps and waiting for their end, the steps' exclusive requests; then stage E's work split inside the steps. */
static void prof_threads_lines(int frames, uint64_t main_steps) {
    char line[1600];
    SimStats st;
    float f = 1.0f / (float)frames;
    sim_stats_take(&st);
    snprintf(line, sizeof(line),
             "prof thr: %d frames with the steps on core 1, %d on core 0; steps %.2f ms on core 1, %.2f on core 0; "
             "core 1 idle %.2f, core 0 drawing and swapping beside the steps %.2f, waiting for them %.2f ms/frame; "
             "exclusive %d (wait %.2f ms%s%s)",
             st.batches, st.serial_frames, (float)st.sim_us / 1000.0f * f, (float)main_steps / 1000.0f * f,
             (float)st.sim_idle_us / 1000.0f * f, (float)st.window_us / 1000.0f * f,
             (float)st.main_wait_us / 1000.0f * f,
             st.exclusive, (float)st.excl_wait_us / 1000.0f, st.last_why[0] ? ", last " : "", st.last_why);
    block_line(line);
    {
        /* Stage E (simthread.h): the work split inside the steps, its time end to end and each lane's busy
           time (lane 0 the steps' own thread). */
        size_t n;
        int lane;
        uint64_t busy = 0;
        for (lane = 0; lane < SIM_LANES_MAX; lane++) busy += st.lane_us[lane];
        snprintf(line, sizeof(line),
                 "prof work: %d workers; steps %.3f ms/frame; pipeline %.2f cycles, %.1f pieces each, wait at its end "
                 "%.3f ms/frame; work %.3f ms/frame, by thread (0 the steps')",
                 st.workers, (float)(st.sim_us + main_steps) / 1000.0f * f, (float)st.drains * f,
                 st.drains ? (float)st.pushed / (float)st.drains : 0.0f, (float)st.drain_wait_us / 1000.0f * f,
                 (float)busy / 1000.0f * f);
        for (lane = 0; lane < st.work_lanes && lane < SIM_LANES_MAX; lane++) {
            n = strlen(line);
            snprintf(line + n, sizeof(line) - n, " %.3f", (float)st.lane_us[lane] / 1000.0f * f);
        }
        block_line(line);
    }
}

static int drive_prof_group(int k, int frames, float sec, uint64_t main_steps);

/* The groups still to make after a block (next: the next group, -1 none) and the block's figures they divide by. */
static struct {
    int next, frames;
    float sec;
    uint64_t main_steps;
} g_prof_spread = {-1, 0, 0.0f, 0};

/* The next group of the block's lines, at a frame's end (kept, written beside the next frame's steps). */
static void drive_prof_next(void) {
    log_hold();
    block_frame_begin();
    if (!drive_prof_group(g_prof_spread.next++, g_prof_spread.frames, g_prof_spread.sec, g_prof_spread.main_steps)) {
        g_prof_spread.next = -1;
        block_line_end();
        return;
    }
    block_frame_end();
}

static int drive_prof_group(int k, int frames, float sec, uint64_t main_steps) {
    char line[1600];
    switch (k) {
    case 0:
        prof_steps_line(sec);
        return 1;
    case 1:
        prof_threads_lines(frames, main_steps);
        return 1;
    case 2:
        prof_line(line, sizeof(line), frames);
        block_line(line);
        return 1;
    case 3:
        /* The player's physics, the AI tick and the track's queries part by part (port tool, spec in PORTING.md). */
        phys_prof_line(line, sizeof(line), frames);
        block_line(line);
        return 1;
    case 4:
        ai_prof_line(line, sizeof(line), frames);
        block_line(line);
        return 1;
    case 5:
        track_prof_line(line, sizeof(line), frames);
        block_line(line);
        return 1;
    case 6:
        /* The effects (spec_effets; PORTING "Special effects"): live particles, marks, draws, triangles, CPU,
           pixels. */
        particles_prof_line(line, sizeof(line), frames);
        block_line(line);
        return 1;
    case 7:
        /* The headlights' beams (lights.c, PORTING "Headlights (the game's rule)"): beams, receivers, triangles,
           the pass. */
        lights_prof_line(line, sizeof(line), frames);
        block_line(line);
        return 1;
    case 8:
        /* The player's pit crew and lane worker (track.c, PORTING "Pits: crew…"): their draws and time. */
        track_actor_prof_line(line, sizeof(line), frames);
        block_line(line);
        return 1;
    case 9:
        /* The pre-race presentation (race.c, PORTING "Pre-race presentation…"): phase 2's script and walk. */
        race_cinema_prof_line(line, sizeof(line), frames);
        block_line(line);
        return 1;
    case 10:
        /* The animated maps, the steward's lamps, the number pylon and the director (PORTING
           "Animated objects"). */
        track_anim_note(line, sizeof(line));
        block_line(line);
        return 1;
    case 11:
        snprintf(line, sizeof(line), "suspension: %u parts pulled in %d frames", spin_susp_pulls(), frames);
        block_line(line);
        return 1;
    case 12:
        /* The cars' draws on the processor (spin.c, PORTING "Cost of the cars' drawing on the console"). */
        spin_prof_line(line, sizeof(line), frames);
        block_line(line);
        return 1;
    case 13:
        pylon_report(line, sizeof(line));
        block_line(line);
        return 1;
    case 14:
        camera_director_note(line, sizeof(line));
        block_line(line);
        return 1;
    case 15:
        /* The shadows (shadows.c, PORTING "Shadows (the game's rule)"): maps made, shadows projected, receivers,
           times. */
        shadows_prof_line(line, sizeof(line), frames);
        block_line(line);
        return 1;
    case 16:
        /* Force feedback (ffb.c): the frames it updated and their cost (nothing to do on the Vita). */
        ffb_prof_line(line, sizeof(line), frames);
        block_line(line);
        return 1;
    case 17:
        /* The sound's mixer (audio.c): its blocks, their time, the voices they held. */
        audio_prof_line(line, sizeof(line));
        block_line(line);
        return 1;
    case 18:
        /* The player's engine as the sound took it (sound.c, PORTING "Engine sound on the console"). */
        sound_prof_line(line, sizeof(line));
        block_line(line);
        return 1;
    case 19:
        /* The replay's recorder and playback (replay.c, PORTING "Replay Studio"): passes, writes, memory held. */
        replay_prof_line(line, sizeof(line), frames);
        block_line(line);
        return 1;
    case 20:
        /* The display (display.h): its work a frame, the zone, the limiter, the cursor, the focus pauses. */
        display_prof_line(line, sizeof(line), frames);
        block_line(line);
        return 1;
    case 21:
        /* Draw calls, triangles, state changes and the drawing's parts (glview.c, "Optimisation du rendu"). */
        glview_stats_line(line, sizeof(line), frames);
        block_line(line);
        return 1;
    case 22:
        /* What the port's occlusion left out and what it cost (occl.h, "Occlusion culling"). */
        occl_stats_line(line, sizeof(line), frames);
        block_line(line);
        return 1;
    case 23:
        /* What the GPU heaps and the newlib heap have left (port tool, PORTING "Memory: sharing, safeguards and
           heavy mods"). */
        glview_mem_line(line, sizeof(line), "drive");
        block_line(line);
        return 1;
    default: return 0;
    }
}

/* The block's "perf:" lines, every 5 s: frame rate, steps per frame, the update, the drawing, the swap, the rest of
   the frame, the worsts, then the commands' line, the views, and the parts' lines; the block started again. */
static void drive_perf_lines(DrivePerfBlock *b, uint64_t perf_t3) {
    /* the block's totals */
    uint64_t p0 = b->p0, upd = b->upd, draw = b->draw, swap = b->swap, worst = b->worst, frame_worst = b->frame_worst;
    uint64_t main_steps = b->main_steps, wait = b->wait, logged = b->logged;
    int frames = b->frames, steps = b->steps, worst_steps = b->worst_steps, par_frames = b->par_frames;
    char line[1600], cmd_line[320];
    float sec = (float)(perf_t3 - p0) / 1e6f,
          other = sec * 1000.0f - (float)(main_steps + draw + wait + swap + logged) / 1000.0f;
    /* (a block of a frame rate under 5 fps: the groups of the block before made first) */
    while (g_prof_spread.next >= 0) drive_prof_next();
    /* Kept, and written by the next frame beside its steps (log_release). */
    log_hold();
    block_line_begin();
    block_frame_begin();
    /* The line of the normal log (without any test word): where the frames go (PC manual "The performance
       lines of the journal"). */
    perf_place_line(line, sizeof(line), PERF_DRIVE, frames, perf_t3 - p0, frame_worst, upd, "the drawing", draw, swap);
    if (line[0]) block_line(line);
    /* rest: the update without the player's physics, the AI and the weather (the race's own work: timing,
       flags, replay, sounds, objects...); other: the frame's time outside update, draw and swap (input, HUD
       inputs, the log), both per frame. */
    float rest = (float)upd / 1000.0f - prof_total_ms(PROF_PLAYER) - prof_total_ms(PROF_AI) - prof_total_ms(PROF_WEATHER);
    snprintf(line, sizeof(line),
             "perf: %.1f fps, %.2f steps/frame, update %.1f ms (rest %.1f; worst %.1f, %d steps), draw %.1f ms, swap %.1f ms, "
             "other %.1f ms (longest frame %.1f), ai %d; steps beside the drawing in %d%% of frames, main wait %.1f ms; a step "
             "%.2f ms, catch-up limited in %d frames; the block before: lines made over %d frames, at most %.1f ms in "
             "one (the slowest %.2f ms: %s), written in %.1f ms (beside the steps); views:",
             (float)frames / sec, (float)steps / (float)frames, (float)upd / 1000.0f / (float)frames, rest / (float)frames,
             (float)worst / 1000.0f, worst_steps, (float)draw / 1000.0f / (float)frames, (float)swap / 1000.0f / (float)frames,
             other / (float)frames, (float)frame_worst / 1000.0f, ai_count(), 100 * par_frames / frames,
             (float)wait / 1000.0f / (float)frames, g_step_cost_us / 1000.0f, g_catch_limited, g_block_line.said_frames,
             (float)g_block_line.said_frame_most_us / 1000.0f, (float)g_block_line.said_us / 1000.0f,
             g_block_line.said[0] ? g_block_line.said : "none", (float)logged / 1000.0f);
    /* The commands (spec_commandes 20.6, the "cmd timeacc:" line): the game's time scale, the game time the block
       ran against its real time, the paused frames, the steps a frame and the most in one, the frames the
       catch-up limit cut, the reading of the 133 commands. */
    snprintf(cmd_line, sizeof(cmd_line),
             "cmd timeacc: scale %g; real %.2f s, game %.2f s (x%.2f); paused %d frames; %.2f steps/frame, at most %d; "
             "catch-up limited in %d frames; commands read in %.1f us/frame",
             race_time_acc(), sec, (float)g_cmd_steps / 60.0f, (float)g_cmd_steps / 60.0f / sec, g_cmd_paused_frames,
             (float)g_cmd_steps / (float)frames, g_cmd_most_steps, g_catch_limited, (float)g_cmd_read_us / (float)frames);
    g_cmd_steps = g_cmd_paused_frames = g_cmd_most_steps = 0;
    g_cmd_read_us = 0;
    g_catch_limited = 0;
    {
        /* The frames of the block by camera, the rear view's share with them. */
        int k;
        for (k = 0; k < RACE_VIEW_KINDS; k++) {
            size_t n = strlen(line);
            if (b->cam_frames[k]) snprintf(line + n, sizeof(line) - n, " %s %d", race_view_kind_name(k), b->cam_frames[k]);
            b->cam_frames[k] = 0;
        }
    }
    block_line(line);
    block_line(cmd_line);
    /* Every frame's duration (frametimes.h) and what the program's threads took (plat_thread_census_line). */
    frametimes_line(line, sizeof(line), "drive");
    block_line(line);
    plat_thread_census_line(line, sizeof(line));
    if (line[0]) block_line(line);
    spin_bodies_line(line, sizeof(line));
    if (line[0]) block_line(line);
    block_frame_end();
    /* the other lines over the next frames */
    g_prof_spread.next = 0;
    g_prof_spread.frames = frames;
    g_prof_spread.sec = sec;
    g_prof_spread.main_steps = main_steps;
    b->p0 = perf_t3;
    b->frames = b->steps = b->par_frames = 0;
    b->upd = b->draw = b->swap = b->worst = b->frame_worst = b->main_steps = b->wait = b->logged = 0;
    b->long_lines = 0;
}

/* "perf long:" a driving frame above 50 ms (the test word longframe's bound) end to end (a stutter the player sees), with the session's clock and its
   parts: the time before its steps (since the last frame's end: the input, the sounds' requests, the log), the steps,
   the drawing and the swap. Three a block at most (twenty with longframe; docs/PORTING_PC.md, "No load during the
   race"). */
/* The last driving frames' durations, us (the test word jumpframe's median). */
#define JUMP_FRAMES 31
static struct {
    uint64_t us[JUMP_FRAMES];
    int n, at;
} g_recent;

/* A long frame's bound, us: 50 ms, or the test word longframe's, or jumpframe's over the recent frames' median (the
   frame's duration kept for the next ones). */
static uint64_t long_frame_us(uint64_t frame_us) {
    uint64_t sorted[JUMP_FRAMES], bound = g_auto.long_ms > 0 ? (uint64_t)(g_auto.long_ms * 1000.0f) : 50000ull;
    if (g_auto.jump_ms <= 0) return bound;
    if (g_recent.n == JUMP_FRAMES) {
        memcpy(sorted, g_recent.us, sizeof(sorted));
        qsort(sorted, JUMP_FRAMES, sizeof(sorted[0]), cmp_u64);
        bound = sorted[JUMP_FRAMES / 2] + (uint64_t)(g_auto.jump_ms * 1000.0f);
    }
    g_recent.us[g_recent.at] = frame_us;
    g_recent.at = (g_recent.at + 1) % JUMP_FRAMES;
    if (g_recent.n < JUMP_FRAMES) g_recent.n++;
    return g_recent.n == JUMP_FRAMES ? bound : UINT64_MAX;
}

static void drive_long_frame(DrivePerfBlock *b, const DriveFrameTimes *ft) {
    char line[320];
    if (b->long_lines >= (g_auto.jump_ms > 0 ? 40 : g_auto.long_ms > 0 ? 20 : 3)) return;
    b->long_lines++;
    snprintf(line, sizeof(line),
             "perf long: a frame of %.1f ms at the session's clock %.2f s (before its steps %.1f ms: the program's turn "
             "%.1f, the network %.1f, the models' bodies %.1f; the steps %.1f ms, the drawing %.1f ms, the swap %.1f ms)",
             (double)(ft->t3 - b->last_t3) / 1000.0, (double)race_clock(), (double)(ft->t0 - b->last_t3) / 1000.0,
             (double)g_frame_head.addon / 1000.0, (double)g_frame_head.net / 1000.0,
             (double)g_frame_head.bodies / 1000.0, (double)(ft->t1 - ft->t0) / 1000.0,
             (double)(ft->t2 - ft->t1) / 1000.0, (double)(ft->t3 - ft->t2) / 1000.0);
    log_line(line);
}

/* Every 5 s in log.txt (console and emulator): frame rate, 60 Hz steps per frame, time in the steps (physics and AI),
   in the drawing, in the swap (waiting for the GPU and the vsync), and the worst step time, with the AI count. */
static void drive_perf_frame(const DriveFrameTimes *ft) {
    DrivePerfBlock *b = &g_drive_perf;
    /* u: the steps' time, on whichever core; draw: the main thread's own time from the steps' end (serial) or the
       views' preparation (parallel) to the swap, its wait for the steps left out. */
    uint64_t u = ft->par ? ft->sim : ft->main_steps;
    /* the "perf drive:" line's totals of this frame (its steps are over) */
    perf_take(PERF_DRIVE);
    b->cam_frames[race_view_kind()]++;
    b->logged += ft->log;
    step_cost(u, ft->steps);
    b->frames++;
    b->par_frames += ft->par;
    b->steps += ft->steps;
    b->upd += u;
    b->main_steps += ft->main_steps;
    b->wait += ft->wait + ft->wait_early;
    /* In a parallel frame the wait for the steps comes after the swap; in a serial one there is none. */
    b->draw += ft->t2 - ft->t1 - ft->wait_early;
    b->swap += ft->t3 - ft->t2;
    if (u > b->worst) {
        b->worst = u;
        b->worst_steps = ft->steps;
    }
    /* Back from frames that were not driving ones: the block leaves out the time since the last driving frame. */
    if (g_off_drive) {
        g_off_drive = 0;
        if (b->p0 && b->last_t3 && ft->t0 > b->last_t3) b->p0 += ft->t0 - b->last_t3;
        b->last_t3 = 0;
    }
    /* The longest frame end to end (the time outside update, draw and swap included: input, sound, the log). */
    if (b->last_t3 && ft->t3 - b->last_t3 > b->frame_worst) b->frame_worst = ft->t3 - b->last_t3;
    if (b->last_t3 && ft->t0 >= b->last_t3 && ft->t3 - b->last_t3 > long_frame_us(ft->t3 - b->last_t3)) {
        drive_long_frame(b, ft);
    }
    b->last_t3 = ft->t3;
    if (!b->p0) b->p0 = ft->t3;
    /* the block's other lines, one group a frame */
    if (g_prof_spread.next >= 0) drive_prof_next();
    if (ft->t3 - b->p0 >= 5000000ull && b->frames > 0) {
        char line[400];
        drive_perf_lines(b, ft->t3);
        /* the texture cache's line on the car loads (main.c writes it in the menus; a load straight into a session, as
           the bench's, writes it here) */
        if (texcache_take_line(line, sizeof(line))) {
            log_line(line);
            /* the files read ahead for them (readahead.h) */
            if (readahead_take_line(line, sizeof(line))) log_line(line);
        }
    }
}

void drive_frame(const PlatPad *pad) {
    DriveFrameTimes ft;
    float acc_left = 0;
    RaceInput in;
    ControlState cs;
    HudInput hi;
    float hud_dt, scale;
    /* The steps' workers (stage E, simthread.h), set while no step runs; the player's tyres on them (physics.h). */
    sim_workers_set((int)port_value(PORT_SIMULATION_WORKERS));
    tyre_lanes_set();
    /* The test word "cmd=" holds its commands for this frame, then every command is read as the game reads it. */
    cmdtest_frame();
    raceshots_frame();
    controls_read(pad, &cs);
    g_cmd_read_us += controls_read_us();
    /* A program's own mode (addon.h): its frame here, on this thread while no step runs, and the commands it takes. */
    addon_drive(&cs);
    cmdtest_log(&cs);
    bindwatch_log(&cs, "car");
    gearlog_frame(&cs, g_gearlog_steps);
    /* The main loop's commands, Pause and Time Acceleration, then the frame's time scale. */
    main_commands(&cs);
    scale = race_frame_scale();
    car_input(pad, &cs, &in);
    hud_dt = drive_hud_input(&cs, &in, &hi);
    /* the HUD widgets: the mouse over them, the panel (hudwidgets.h) */
    hudw_input(hud_dt, SCREEN_W, SCREEN_H);
    /* Instant Replay (spec_replay 5.1): the command starts it, again ends it; meanwhile the replay keys drive it. */
    if (cs.pressed[CTL_INSTANT_REPLAY]) race_instant_replay();
    replaytest_step();
    softreplay_frame();
    if (race_instant_active() && !g_replaytest && g_srp_cmd < 0) replay_keys(pad->buttons);
    memset(&ft, 0, sizeof(ft));
    ft.t0 = thread_now_us();
    ft.steps = drive_steps_clock(&cs, &in, scale, &acc_left);
    /* A paused session (spec_commandes 11.2): "PAUSED" stays shown; no step runs, the camera commands and the looks of
       the frame are taken on this thread before the views are prepared. */
    ft.t0 += drive_pause_frame(&in, hud_dt, scale, ft.steps);
    /* The frame's steps beside its drawing ("Simulation on several cores" in PORTING.md): while no step runs, the
       views are prepared from the state the last frame left and the HUD reads that same state, its 2D drawing only
       noted (glview_record_2d); the steps then run on core 1 while core 0 draws the views, draws the HUD noted over
       them and swaps (the wait for the GPU and the screen included). A frame that cannot (a replay, the Restart Race
       command, the first driving frame) runs as before: the steps, then the drawing. */
    ft.par = g_par_mode && g_par_drawn && port_on(PORT_SIMULATION_THREADS) && race_parallel_ok(&in);
    if (ft.par) drive_frame_parallel(&ft, &in, &hi, hud_dt, acc_left);
    else drive_frame_serial(&ft, &in, &hi, hud_dt, acc_left);
    g_par_drawn = 1;
    g_shown_lead_prev = acc_left;
    /* Force feedback (ffb.c): once a frame, on this thread, after the frame's steps. */
    ffb_frame();
    glview_heap_watch("in a driving frame");
    drive_perf_frame(&ft);
}

/* The menu of Escape (spec_menus_seance_options 2.9): the session held (no physics, clock or field in single player), the
   race view and the HUD as they stood, the menu over them. */
void exit_menu_frame(const PlatPad *pad) {
    const char *labels[4];
    int sel = 0, n;
    HudInput hi;
    if (!port_on(PORT_EXIT_BOX_KEYS)) {
        /* The game's session loop runs its world loop and the vehicles' pass at every frame with the box open, the
           session paused under it: the car's commands (the aids, Pit Request, the limiter...), Headlights and the
           camera manager act as in the pause; the box itself reads only the mouse. The real game changes the aids and
           switches the headlights there (the user's check). With ~Exit Box Keys (the Vita) the pad is the box's: its
           frames read none, as before. */
        static uint64_t prev;
        uint64_t now = thread_now_us();
        float dt = prev ? (float)(now - prev) / 1e6f : 1.0f / 60.0f;
        ControlState cs;
        RaceInput in;
        prev = now;
        if (dt > 0.1f) dt = 0.1f;
        cmdtest_frame();
        controls_read(pad, &cs);
        cmdtest_log(&cs);
        bindwatch_log(&cs, "car");
        car_input(pad, &cs, &in);
        race_commands_frame(&in, g_fixed_steps > 0 ? (float)g_fixed_steps / 60.0f : dt);
        race_paused_input(&in);
        cmdtest_state(0, 0);
    }
    n = race_exit_menu(labels, 4, &sel);
    memset(&hi, 0, sizeof(hi));
    hi.page_key = -1;
    g_drive_paused = 1;
    g_off_drive = 1;
    g_par_drawn = 1;
    race_offscreen();
    glview_begin();
    race_draw(0, 0, SCREEN_W, SCREEN_H, 0);
    hud_frame(&hi, 0, hud_camera_ok(), SCREEN_W, SCREEN_H);
    if (!port_on(PORT_EXIT_BOX_KEYS)) {
        /* The game lights only the line under the pointer. */
        PlatMouse m;
        plat_mouse(&m);
        sel = m.present && m.inside ? hud_exit_menu_line(labels, n, SCREEN_W, SCREEN_H, (float)m.x, (float)m.y) : -1;
    }
    hud_exit_menu(labels, n, sel, SCREEN_W, SCREEN_H);
    vidstats_frame();
    display_limit();
    glview_swap();
    /* no "perf" line counts these frames */
    perf_take(-1);
}
