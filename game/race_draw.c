/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The frame's drawing: the views prepared, the mirrors, the instruments, the offscreen pass, the main views, the
   wet view and the lens's drops. */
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
#include "hudwidgets.h"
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

/* The view's camera as the steps and the sounds read it, and the picture to draw (race_draw_execute). */
static void prepare_view(float x, float y, float w, float h, const float eye0[3], const float target0[3]) {
    float eye[3], target[3];
    view_planes_said();
    memcpy(eye, eye0, sizeof(eye));
    memcpy(target, target0, sizeof(target));
    if (g_test_look_on) {
        /* Port tool (the sky's pictures): the line of sight's height and heading moved, world y up. */
        float f[3] = {target[0] - eye[0], target[1] - eye[1], target[2] - eye[2]}, hl, el, az, len;
        len = sqrtf(v3_dot(f, f));
        hl = sqrtf(f[0] * f[0] + f[2] * f[2]);
        el = sim_atan2f(f[1], hl) + g_test_look[0];
        az = sim_atan2f(f[2], f[0]) + g_test_look[1];
        if (el > 1.5f) el = 1.5f;
        target[0] = eye[0] + len * sim_cosf(el) * sim_cosf(az);
        target[1] = eye[1] + len * sim_sinf(el);
        target[2] = eye[2] + len * sim_cosf(el) * sim_sinf(az);
    }
    if (!(drone_on() && !g_cam_thumbs) && (g_free || g_cam_move[0] != 0 || g_cam_move[1] != 0 || g_cam_move[2] != 0)) {
        /* The free view's angles and offset (or the frame's Cam Move with it off) on the camera's own axes: heading about
           its up, pitch about its right, bank about its line of sight; the offset along its right, up and forward. */
        float f[3], u[3], r[3], f1[3], u1[3], len;
        static const float up0[3] = {0, 1.0f, 0};
        int k;
        for (k = 0; k < 3; k++) f[k] = target[k] - eye[k];
        len = sqrtf(v3_dot(f, f));
        if (len < 1e-6f) len = 1.0f;
        for (k = 0; k < 3; k++) f[k] /= len;
        memcpy(u, g_dp.have_up ? g_dp.up : up0, sizeof(u));
        /* The picture's right is up x forward in the game's world (its x axis points left). */
        v3_cross(r, u, f);
        len = sqrtf(v3_dot(r, r));
        if (len > 1e-6f) {
            for (k = 0; k < 3; k++) r[k] /= len;
            v3_cross(u, f, r);
            for (k = 0; k < 3; k++) eye[k] += r[k] * g_cam_move[0] - u[k] * g_cam_move[1] + f[k] * g_cam_move[2];
            if (g_free) {
                float ch = sim_cosf(g_free_ang[1]), sh = sim_sinf(g_free_ang[1]), cp = sim_cosf(g_free_ang[0]), sp = sim_sinf(g_free_ang[0]);
                float cb = sim_cosf(g_free_ang[2]), sb = sim_sinf(g_free_ang[2]);
                for (k = 0; k < 3; k++) eye[k] += r[k] * g_free_off[0] + u[k] * g_free_off[1] + f[k] * g_free_off[2];
                for (k = 0; k < 3; k++) {
                    float fh = f[k] * ch + r[k] * sh, rh = r[k] * ch - f[k] * sh;
                    f1[k] = fh * cp + u[k] * sp;
                    u1[k] = u[k] * cp - fh * sp;
                    r[k] = rh;
                }
                for (k = 0; k < 3; k++) {
                    u[k] = u1[k] * cb + r[k] * sb;
                    f[k] = f1[k];
                }
                memcpy(g_dp.up, u, sizeof(g_dp.up));
                g_dp.have_up = 1;
                if (g_dp.lens[0] > 0) g_dp.lens[0] *= g_free_zoom;
            }
            for (k = 0; k < 3; k++) target[k] = eye[k] + f[k];
        }
    }
    if (g_test_view_on) {
        /* Test word "viewat=" (port tool, the soft pieces' pictures): an eye and a target in the watched car's space. */
        int a;
        for (a = 0; a < 3; a++) {
            eye[a] = g_fpos[a] + g_frot[a] * g_test_view[0] + g_frot[3 + a] * g_test_view[1] + g_frot[6 + a] * g_test_view[2];
            target[a] = g_fpos[a] + g_frot[a] * g_test_view[3] + g_frot[3 + a] * g_test_view[4] + g_frot[6 + a] * g_test_view[5];
            /* "viewworld=" (the puddles' and the roofs' pictures): the eye and the target in the world */
            if (g_test_view_on == 2) eye[a] = g_test_view[a], target[a] = g_test_view[3 + a];
        }
        g_dp.have_up = 0;
        if (g_test_view_near > 0.0f && g_dp.lens[1] > g_test_view_near) g_dp.lens[1] = g_test_view_near;
    }
    if (g_campath_n) {
        /* Test word "campath=" (the trailer's moving cameras): at the frame's drawn clock, the clock of the poses its
           car's keys are placed on (the cameras' rule, cameras_frame). */
        float fov = campath_view(g_clock + follow_lead(), eye, target);
        if (fov > 0) g_dp.lens[0] = fov;
        g_dp.have_up = 0;
    }
    if (g_test_car_solo) {
        /* Test word "carsolo": the near plane 8 m short of the watched car and its meshes drawn as from 4 m, however far
           the camera (a long lens from far above keeps the depth's precision and the near detail); the view's up is the
           car's rear (its +z), so that a camera over the car draws it in its own frame, nose down. */
        float dx = eye[0] - g_fpos[0], dy = eye[1] - g_fpos[1], dz = eye[2] - g_fpos[2];
        float d = sqrtf(dx * dx + dy * dy + dz * dz);
        if (d > 16.0f) g_dp.lens[1] = d - 8.0f;
        g_car_solo_lod = d > 4.0f ? d / 4.0f : 1.0f;
        g_dp.up[0] = g_frot[6];
        g_dp.up[1] = g_frot[7];
        g_dp.up[2] = g_frot[8];
        g_dp.have_up = 1;
    }
    if (!g_cam_thumbs) {
        /* The view shown, for the drone camera's start (drone_begin): its eye's move since the picture before, when that
           was a frame ago. */
        uint64_t now = thread_now_us();
        float t = g_dv_ok && now > g_dv_us ? (float)((double)(now - g_dv_us) * 1e-6) : 0.0f;
        int k;
        for (k = 0; k < 3; k++) {
            g_dv_vel[k] = t > 0.0f && t < 0.1f ? (eye[k] - g_dv_eye[k]) / t : 0.0f;
            g_dv_eye[k] = eye[k];
            g_dv_target[k] = target[k];
            g_dv_up[k] = g_dp.have_up ? g_dp.up[k] : k == 1 ? 1.0f : 0.0f;
        }
        g_dv_fov = g_dp.lens[0];
        g_dv_us = now;
        g_dv_ok = 1;
    }
    memcpy(g_view_eye, eye, sizeof(g_view_eye));
    memcpy(g_view_target, target, sizeof(g_view_target));
    /* The view's up: the camera's own (a tilted or rolled one), else the world's. */
    g_view_up[0] = g_dp.have_up ? g_dp.up[0] : 0.0f;
    g_view_up[1] = g_dp.have_up ? g_dp.up[1] : 1.0f;
    g_view_up[2] = g_dp.have_up ? g_dp.up[2] : 0.0f;
    g_view_valid = 1;
    sound_listener(eye, target, race_camera_inside());
    {
        /* The camera manager's listener (spec_son 13.6): a trackside camera gives its ListenerPos (else its position)
           and its ListenerVol, and its own velocity; the vehicle's cameras give the watched car's velocity. */
        const TrackCam *tc = g_view_tc;
        g_view_tc = 0;
        if (tc) sound_listener_cam(tc->lpos_set ? tc->lpos : 0, 0, tc->lvol);
        else sound_listener_cam(0, drone_on() && !g_cam_thumbs ? g_drone_vel : g_fvel, 1.0f);
    }
    g_dp.view = 1;
    g_dp.shadows_done = 0;
    g_dp.x = x;
    g_dp.y = y;
    g_dp.w = w;
    g_dp.h = h;
    memcpy(g_dp.eye, eye, sizeof(g_dp.eye));
    memcpy(g_dp.target, target, sizeof(g_dp.target));
    track_sky_camera(eye);
    if (g_camlog && !g_cam_thumbs) camlog_frame(w, h);
}

/* g7: the game's display mode of the watched car for a camera: nosecam 3, cockpit 1, TV cockpit 2, any other 0
   (spec_retros_cockpit 3.1). */
static int disp_mode_of(int cam) {
    if (g_spectator || g_camera == CAM_TRACKSIDE) return 0;
    return cam == CAM_NOSE ? 3 : cam == CAM_COCKPIT ? 1 : cam == CAM_TV_COCKPIT ? 2 : 0;
}

/* g7: the rear view is drawn (spec_perf 1.3): nosecam, cockpit and TV cockpit with Rearview, the swingman with Allow
   Rearview In Swingman; never an onboard or the track's cameras. */
static int rear_view_on(int cam) {
    if (g_spectator || g_camera == CAM_TRACKSIDE) return 0;
    if (cam == CAM_NOSE || cam == CAM_COCKPIT || cam == CAM_TV_COCKPIT) return (int)settings_value("Rearview", 1.0f) != 0;
    if (cam == CAM_SWINGMAN) return settings_value("Allow Rearview In Swingman", 0.0f) != 0.0f;
    return 0;
}

/* The rear view's camera (spec_retros_cockpit 1.3 to 1.5): MirrorPos of the watched car looking back with the car's
   up, Rearview Height high; in the cockpit with Moving Rearview, the eye (Eyepoint, the head, Mirror Adjustment, the
   seat and the vibration) reflected in the mirror's plane: bit 1 the camera there, bit 2 its aim at the mirror's centre
   and the field the mirror makes. The game's fill of the map when the view goes off. */
static void mirror_prepare(int cam) {
    static int was_on;
    GlTarget *t;
    float local[3], back[3], up[3], vfov;
    static const float rear[3] = {0, 0, 1}, car_up[3] = {0, 1, 0};
    int k, on = rear_view_on(cam), bits = (int)settings_value("Moving Rearview", 3.0f);
    g_dp.mirror = 0;
    if (!on) {
        if (was_on) cockpit_mirror_off();
        was_on = 0;
        return;
    }
    was_on = 1;
    if (track_gpu_test() & 2) return; /* ~GPU Test (or its cycle) of the last 3D picture */
    if (!cockpit_mirror(&t, local)) return;
    /* The mirror's pose (spec_retros_cockpit 1.3 to 1.5): MirrorPos looking back; Mirror Adjustment and the seat
       (spec_commandes 8: g_mir_adj, g_seat, the commands' live values) move only the eye Moving Rearview reflects. */
    memcpy(local, g_vc->mirror_pos, sizeof(local));
    memcpy(back, rear, sizeof(back));
    memcpy(up, car_up, sizeof(up));
    vfov = settings_value("Rearview Height", 14.0f);
    if (cam == CAM_COCKPIT && bits != 0 && g_vc->mirror.valid) {
        /* Moving Rearview (bit 4 leaves out a head tracker's moves: the port has none, it changes nothing). */
        float eye[3], dp[3], dr[3], v;
        head_now(cam, dp, dr);
        v3_add(eye, g_eyepoint, dp);
        eye[0] += g_mir_adj[0];
        eye[1] += g_mir_adj[1] + g_seat[1];
        eye[2] += g_seat[0];
        v3_add(eye, eye, g_vib_local);
        if (rv_moving(&g_vc->mirror, eye, bits, local, back, up, &v) == 2) vfov = v * 57.2957795f;
    }
    cam_point(local, g_dp.mirror_eye);
    {
        float d[3];
        cam_dir(back, d);
        for (k = 0; k < 3; k++) g_dp.mirror_target[k] = g_dp.mirror_eye[k] + d[k];
        cam_dir(up, g_dp.mirror_up);
    }
    g_dp.mirror_lens[0] = settings_value("Rearview Width", 64.0f);
    g_dp.mirror_lens[1] = vfov;
    g_dp.mirror_lens[2] = settings_value("Rearview_Front_Clip", 0.5f);
    g_dp.mirror_lens[3] = settings_value("Rearview_Back_Clip", 0.0f);
    g_dp.mirror_t = t;
    g_dp.mirror = 1;
}

/* The mirror is a second full scene into the 1024x64 map, drawn every frame before the main view, as the game does
   (spec_perf 1.4); its cost is held down by the game's own rules: LOD x 0.5, the SCN's rear far plane, no shadows, and
   Rearview Cull. The other cars are culled against the mirror's camera. */
static void mirror_exec(void) {
    GlTarget *t = g_dp.mirror_t;
    /* the "perf" lines' zone of the rear view (gfx_gpu_zone; its sky the sky's) */
    int zone = gfx_gpu_zone(GFX_ZONE_MIRROR);
    glview_target_bind(t, 1);
    track_set_mirror_lens(g_dp.mirror_lens[0], g_dp.mirror_lens[1], g_dp.mirror_lens[2], g_dp.mirror_lens[3]);
    g_x_eye = g_dp.mirror_eye;
    g_x_target = g_dp.mirror_target;
    track_set_camera_up(g_dp.mirror_up);
    track_draw(0, 0, (float)t->w, (float)t->h, g_dp.mirror_eye, g_dp.mirror_target, draw_mirror_cars_exec, 0);
    g_x_eye = g_x_target = 0;
    if (port_on(PORT_RAIN_MIRROR_DROPS)) {
        /* ~Rain Mirror Drops (rainfx.h): the drops over the rear view just drawn, in its map */
        RainMirrorIn mi;
        float f[3], r[3], u[3];
        memset(&mi, 0, sizeof(mi));
        view_axes(g_dp.mirror_eye, g_dp.mirror_target, g_dp.mirror_up, f, r, u);
        mi.w = t->w;
        mi.h = t->h;
        mi.eye = g_dp.mirror_eye;
        mi.fwd = f;
        mi.right = r;
        mi.up = u;
        mi.hfov = g_dp.mirror_lens[0];
        mi.vfov = g_dp.mirror_lens[1];
        mi.flip = 1;
        rainfx_mirror_draw(&mi);
    }
    glview_target_bind(0, 0);
    gfx_gpu_zone(zone);
}

static void push_signals(void) {
    int count = 0, lit = 0, mode = 0;
    int closed = 0;
    if (g_active) {
        mode = race_start_lights(&count, &lit);
        /* The exit lamp: the pit exit's light (pit_exit_open). */
        closed = !pit_exit_open();
    }
    track_set_signals(mode, lit, closed);
}

/* The instruments of the watched car, every frame whatever the camera (spec_aiguilles 1.3, spec_lcd_tableau
   3): its type decides what powers them and what the LCD shows.
   - the player's car (type 0): powered by the ignition switch (on once the starter is launched, still on when the engine
     stalls, off with the Ignition command); the LCD shows the page;
   - an AI car (types 1, 2): powered while its engine runs; the LCD shows pages 0, 1 and 6 with its own data, "... N/A"
     for pages 2 to 5;
   - a replay, instant replay included (type 3): powered while the recorded rpm is above 0, gear and speed only; the LCD
     stays on its background. */
static void instruments(int ai, const AiDash *ad, int inside) {
    static CockpitLcd lcd;
    CockpitValues v;
    PhysProbe probe;
    ReplayView rv;
    int kind, page = hud_page(), shown = page == 0 || page == 1 || page == 6;
    /* The watched car's own instruments: its model's set (each vehicle loads its cockpit, spec_lcd_tableau 11), current
       until the next frame's (cockpit_render draws its faces). */
    cockpit_set_use(ai >= 0 ? spin_body_cockpit(ai_body(ai)) : 0);
    phys_probe(&probe);
    memset(&v, 0, sizeof(v));
    v.rev_limit = phys_rev_limit();
    v.rev_logic = phys_rev_logic();
    v.clock = g_clock;
    v.laps = race_session_is_race() ? laps_total() : 0;
    v.session = race_session_kind();
    if (ai >= 0) {
        RaceStanding st[race_field_n()];
        int n = race_standings(st, race_field_n()), k;
        kind = 1;
        v.speed = ad->speed;
        v.rpm = ad->rpm;
        /* For an AI car the game shows the player's engine temperatures and pressures and a fuel level of 0.5
           (spec_aiguilles). */
        v.water_c = probe.water_temp;
        v.oil_c = probe.oil_temp;
        v.oil_kpa = probe.oil_kpa;
        v.fuel_kpa = probe.fuel_kpa;
        v.fuel_frac = 0.5f;
        /* Its engine running (the game reads a field of the car's engine, spec_lcd_tableau 10.5). */
        v.powered = ad->rpm > 0.0f;
        v.pit_lights = ad->pit;
        v.gear = ad->gear;
        v.place = 1;
        v.vehicles = ai_count() + 1;
        v.lap = ad->laps;
        for (k = 0; k < n; k++) {
            if (st[k].ai == ai) v.place = k + 1;
        }
    } else {
        kind = 0;
        v.speed = phys_speed();
        v.rpm = probe.rpm;
        v.water_c = probe.water_temp;
        v.oil_c = probe.oil_temp;
        v.oil_kpa = probe.oil_kpa;
        v.fuel_kpa = probe.fuel_kpa;
        v.fuel_frac = phys_fuel_capacity() > 0 ? phys_fuel() / phys_fuel_capacity() : 0;
        v.fuel_l = phys_fuel();
        v.fuel_shown = 1;
        v.powered = phys_ignition();
        v.pit_lights = g_pit_state >= PIT_REQUESTED && g_pit_state <= PIT_SERVICE;
        v.gear = phys_gear_shown();
        v.place = g_driving && ai_count() > 0 ? race_place() : 1;
        v.vehicles = g_driving && ai_count() > 0 ? ai_count() + 1 : 1;
        v.lap = g_lap;
        v.flag_blue = (race_flags(0, 0) & RACE_FLAG_BLUE) != 0;
        /* The player's car under Toggle AI Control is an AI car to its instruments (control type 1). */
        if (pl_ai()) {
            kind = 1;
            v.powered = v.rpm > 0.0f;
        }
    }
    {
        /* The status LEDs' rules on the watched car, from what the HUD reads of it. */
        RaceHud hh;
        race_hud_car(ai, &hh);
        v.overheat = hh.overheat;
        v.fuel_low = hh.fuel_low;
        v.led_fr = hh.finish_status == 3 ? 2 : hh.penalty != 0;
        v.led_fy = hh.yellow_lit;
        /* The chaser of the RPM LEDs: the watched car is the player's and its launch control is not off. */
        v.chaser = ai < 0 && phys_launch_state() != 0;
        if (ai >= 0) {
            v.rev_limit = ad->rev_limit;
            v.rev_logic = ad->rev_logic;
        }
    }
    if (rp_view(ai, &rv)) {
        /* The gauges at the replay time. */
        kind = 3;
        v.speed = sqrtf(rv.vel[0] * rv.vel[0] + rv.vel[1] * rv.vel[1] + rv.vel[2] * rv.vel[2]);
        v.rpm = rv.engine * 9.5492966f;
        v.gear = rv.gear;
        v.powered = v.rpm > 0.0f;
        v.pit_lights = 0;
        v.fuel_shown = 0;
    }
    v.status_leds = v.powered && (kind == 0 || (kind == 1 && shown));
    v.place_laps = kind != 3;
    cockpit_update(&v);
    if (cockpit_lcd_wanted(inside)) {
        lcd.page = page;
        lcd.mode = LCD_EMPTY;
        lcd.pit_n = 0;
        lcd.dmg_serial = 0;
        lcd.pit_sel = -1;
        if (v.powered && kind == 0) lcd.mode = LCD_PAGE;
        else if (v.powered && kind == 1) lcd.mode = shown ? LCD_PAGE : LCD_NA;
        if (lcd.mode == LCD_PAGE) {
            RaceHud h;
            race_hud_car(ai, &h);
            hud_page_text(page, &h, ai, &lcd.text);
            /* The pit menu of the player's car, its selected line shared with the HUD. */
            if (page == 2) lcd.pit_n = race_pit_lines(lcd.pit, 28, &lcd.pit_sel);
            if (page == 3) {
                /* The damage picture composed once for the HUD and the LCD (HUDDAMAGEBKGD). */
                unsigned serial = 0;
                if (hud_damage_picture(&h, probe.tread_zone, 0, 0, 0, &serial)) lcd.dmg_serial = serial ? serial : 1;
            }
        }
        cockpit_lcd(&lcd);
    }
    if (cockpit_lap_time_wanted(inside)) {
        /* The second reading of the lap time (~Full Cockpit Displays): page 0's first line, when the LCD would show
           page 0 (the player's car or a watched AI car, powered). */
        char time[sizeof(lcd.text.line[0].value)] = "";
        if (v.powered && (kind == 0 || kind == 1)) {
            RaceHud h;
            HudPageText t;
            race_hud_car(ai, &h);
            hud_page_text(0, &h, ai, &t);
            str_copy(time, sizeof(time), t.line[0].value);
        }
        cockpit_lap_time(time);
    }
}

static void *ref_block(size_t bytes) {
    return glview_block_alloc(bytes, "occlusion reference (tests)");
}

/* The instruments, the rear view's camera and the cars, read while the steps do not run (see g_dp). */
void race_offscreen_prepare(void) {
    AiDash ad;
    int ai = -1, inside;
    /* after a lost graphics device, the scene's buffers whole again before anything is drawn */
    track_device_check();
    publish();
    g_dp.instr = g_dp.mirror = 0;
    push_signals();
    {
        /* Emulator tests: "occlref=N" in vita3k.txt, a reference picture of the views every N frames (occl.h);
           "occldump" also writes it as a picture. */
        static int ref_set;
        if (!ref_set) {
            ref_set = 1;
            occl_ref_memory(ref_block, glview_block_free);
            occl_ref_setup(glview_compat_value("occlref", 0), glview_compat_word("occldump"));
        }
        occl_ref_tick();
        if (occl_ref_on()) {
            char line[200];
            snprintf(line, sizeof(line), "occl ref frame: camera %s, watched %d, at %.1f %.1f %.1f, driving %d", race_camera_name(), g_follow_ai,
                     g_fpos[0], g_fpos[1], g_fpos[2], g_driving);
            glview_log(line);
        }
    }
    /* The game's camera tick, once a frame before any view (the rear view and the cockpit's vibration included). */
    if (g_active && (g_driving || g_monitor_seen)) cameras_frame();
    /* Once per frame, before any view: the cars every view draws. */
    if (g_active) select_visible();
    /* The cars' bodies take the steps' dents, at the time drawn (spec_deformation). */
    if (g_active) dents_frame();
    if (!g_active) return;
    if (!g_driving && !g_monitor_seen) return;
    /* The watched car's instruments (the game reads its watched car): the monitor's AI car, the car watched from ours
       while driving, or ours. */
    if (g_follow_ai >= 0 && ai_dash(g_follow_ai, &ad)) ai = g_follow_ai;
    if (ai < 0) memset(&ad, 0, sizeof(ad));
    inside = g_camera == CAM_COCKPIT;
    {
        /* g7: the frame's moving parts (spec_retros_cockpit 5, 6): the vibration's phases and the wipers moved by the
           game time of the frame's camera tick (just before), then the watched car's vibration: g = CockpitVibrationMag x
           |v - 2 w|^2, v its velocity and w its wake's mean (a replay: the recorded velocity), Mult1 for the eye's
           offset, Mult2 for its turn. */
        float q[3], w[3] = {0, 0, 0}, g;
        ReplayView rv;
        int k;
        rv_vibration_step(&g_vib, g_frame_time, settings_value("Cockpit Vibration Freq1", 31.0f), settings_value("Cockpit Vibration Freq2", 37.0f));
        spin_wipers_step(g_frame_time);
        g_frame_time = 0;
        if (!rp_view(g_follow_ai, &rv)) ai_wake_mean(g_follow_ai, w);
        for (k = 0; k < 3; k++) q[k] = g_fvel[k] - 2.0f * w[k];
        g = g_vc->vib_mag * (q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
        rv_vibration(&g_vib, g, settings_value("Cockpit Vibration Mult1", 1.0f), settings_value("Cockpit Vibration Mult2", 1.0f), g_vib_local, g_vib_rot);
        /* The cockpit's eye takes the offset along the world's axes, the rear view's eye along the car's. */
        memcpy(g_vib_world, g_vib_local, sizeof(g_vib_world));
        /* The rear view, drawn before the main view, takes the watched car's display mode now. */
        g_dp.disp_mode = disp_mode_of(view_cam());
        g_dp.watch_ai = g_follow_ai;
    }
    {
        /* An AI car's instruments are branched only with Load Opponent Cockpits (spec_aiguilles 4.1, 1.3): each model
           its own set (cockpit.h; a model of the player's GEN, or ~Shared Opponent Cockpits, the player's). */
        uint64_t t0 = prof_now();
        if (ai < 0 || settings_value("Load Opponent Cockpits", 1) >= 0.5f) {
            instruments(ai, &ad, inside);
            g_dp.instr = 1;
            g_dp.inside = inside;
        }
        prof_add(PROF_COCKPIT, prof_now() - t0);
    }
    {
        /* g7: the rear view in every camera that has it (spec_perf 1.3), not only the cockpit's. */
        uint64_t t0 = prof_now();
        mirror_prepare(view_cam());
        if (g_dp.mirror) capture_cars();
        prof_add(PROF_MIRROR, prof_now() - t0);
    }
}

/* The instruments' picture and the rear view, from g_dp. */
/* WORLDREF's car (spec_scene_reflets 5.4): a mode change of a car's display to 0 (outside) or 2 (TV cockpit) gives the
   mapper named WORLDREF that car's root instance. Every car but the watched one shows mode 0 (3 when it is not on the
   track); the watched one its camera's. The changes of a frame are taken as the game makes them: the cars that become 0
   in their order, then the watched one (the game puts the old one back to 0 first). The mapper then follows that car's
   place. Only while the scene has a mapper. */
static void worldref_frame(void) {
    static int8_t *mode;
    static int cap, follow = -3;
    int n = ai_count(), i, watched = g_follow_ai < 0 ? -1 : g_follow_ai;
    float pos[3], rot[9], vel[3];
    if (!track_mappers()) {
        follow = -3;
        track_mapper_follow(0);
        return;
    }
    if (n + 1 > cap) {
        int8_t *grown = realloc(mode, (size_t)(n + 1));
        if (!grown) return;
        memset(grown + cap, -1, (size_t)(n + 1 - cap));
        mode = grown;
        cap = n + 1;
    }
    for (i = -1; i < n; i++) {
        int m;
        if (i == watched) continue;
        m = (i < 0 || car_ai_rival(i, pos, rot, vel)) ? 0 : 3;
        if (m == mode[i + 1]) continue;
        mode[i + 1] = (int8_t)m;
        if (m == 0) follow = i;
    }
    if (watched >= -1 && watched < n && mode[watched + 1] != (int8_t)g_dp.disp_mode) {
        mode[watched + 1] = (int8_t)g_dp.disp_mode;
        if (g_dp.disp_mode == 0 || g_dp.disp_mode == 2) follow = watched;
    }
    if (follow == -1) track_mapper_follow(g_pos);
    else if (follow >= 0 && follow < n && car_ai_rival(follow, pos, rot, vel)) track_mapper_follow(pos);
    else track_mapper_follow(0);
}

void race_offscreen_execute(void) {
    if (g_mirror_clear) {
        cockpit_mirror_clear();
        g_mirror_clear = 0;
    }
    if (g_dp.instr) {
        uint64_t t0 = prof_now();
        cockpit_render(g_dp.inside);
        prof_add(PROF_COCKPIT, prof_now() - t0);
    }
    /* g7: the game's fill of the rear view's map, when it was made or the view switched off (spec_retros_cockpit 1.1). */
    cockpit_mirror_fill();
    if (g_dp.mirror) {
        uint64_t t0 = prof_now();
        mirror_exec();
        prof_add(PROF_MIRROR, prof_now() - t0);
    }
    /* The shadow maps of the main view, when it is prepared already (after the rear view: its lens is its own). */
    shadow_maps_exec();
}

void race_offscreen(void) {
    race_offscreen_prepare();
    race_offscreen_execute();
}

/* Test word "showlog" (port): each frame, AI car 0's move since the last frame as drawn (the game's carry to the
   frame's clock) and as its last tick left it, over the frame's time: a smooth picture moves at its speed in
   every frame. */
static void showlog_frame(void) {
    static float prev_s[3], prev_t[3];
    static uint64_t prev_us;
    float s[3], t[3], r[9], ds = 0, dt_ = 0, best, prog, spd = 0;
    uint64_t now = thread_now_us();
    int k, laps;
    ai_pose_shown(0, s, r);
    ai_pose(0, t, r);
    for (k = 0; k < 3; k++) {
        ds += (s[k] - prev_s[k]) * (s[k] - prev_s[k]);
        dt_ += (t[k] - prev_t[k]) * (t[k] - prev_t[k]);
    }
    if (prev_us && now > prev_us) {
        char line[160];
        float fr = (float)(now - prev_us) / 1e6f;
        ai_timing(0, &laps, &best, &prog, &spd);
        snprintf(line, sizeof(line), "showlog: frame %.4f s, lead %.4f s, drawn %.2f m/s, port's old carry %.2f m/s, speed %.2f m/s", fr,
                 g_shown_lead, sqrtf(ds) / fr, sqrtf(dt_) / fr, spd);
        glview_log(line);
    }
    memcpy(prev_s, s, sizeof(prev_s));
    memcpy(prev_t, t, sizeof(prev_t));
    prev_us = now;
}

/* The view's camera, lens and cars, read while the steps do not run (see g_dp). */
void race_draw_prepare(float x, float y, float w, float h, int monitor) {
    float eye[3], target[3];
    int cam;
    publish();
    g_dp.view = 0;
    push_signals();
    if (!g_active) {
        return;
    }
    /* "mpgap" (test): the remote cars as this frame draws them, at its game clock */
    if (!rp_on()) net_gap_drawn(g_clock + g_shown_lead);
    if (g_showlog && ai_count() > 0 && !rp_on()) showlog_frame();
    pylon_frame();
    if (glview_frame_number() != g_dir_frame) {
        g_dir_frame = glview_frame_number();
        director_frame();
    }
    if (monitor) {
        /* The monitor shows the car picked in the list (ours when none) through any camera. */
        if (g_watch >= ai_count()) g_watch = -1;
        g_monitor = 1;
        g_monitor_seen = 2;
    }
    follow_set(monitor);
    /* With "Allow Swingman in Pitlane" off, the pit lane shows TV Cockpit instead. */
    cam = view_cam();
    g_cam_now = cam;
    /* The scene's group method of the frame (spec_scene_reflets 6): the trackside cameras' Dynamic, the car's cameras'
       (cockpit, nose, TV cockpit, onboard, swingman) LinkSingle, as the game's cameras set it at each frame. */
    track_group_method(cam == CAM_TRACKSIDE && (g_tcam_count > 0 || drone_on()) ? 0x2000 : 0x1000);
    g_dp.mon_watch = g_monitor ? g_watch : -2;
    g_dp.mon_cockpit = cam == CAM_COCKPIT;
    {
        /* g7 (spec_retros_cockpit 2.1, 3): the watched car's display mode; looking back in a vehicle camera, the main view
           keeps the switches of the rear view drawn just before it; the virtual mirrors over the picture: the vehicle's
           cameras, nosecam and TV cockpit, the swingman with Allow Rearview In Swingman, the cockpit with Virtual Rearview
           In Cockpit, Rearview set, not looking back, the rear view there. */
        int rv = (int)settings_value("Rearview", 1.0f), vehicle = !g_spectator && g_camera != CAM_TRACKSIDE;
        int seen = cam == CAM_NOSE || cam == CAM_TV_COCKPIT || (cam == CAM_SWINGMAN && settings_value("Allow Rearview In Swingman", 0.0f) != 0.0f) ||
                   (cam == CAM_COCKPIT && settings_value("Virtual Rearview In Cockpit", 0.0f) != 0.0f);
        g_dp.disp_mode = disp_mode_of(cam);
        /* (a test's eye in the world, "viewworld=" and the crew's sheets: the car seen from outside, in the outside's
           display mode; before 14 December 2026 the cockpit's, its rear wheels left out of the crew's sheets) */
        if (g_test_view_on == 2) g_dp.disp_mode = 0;
        g_dp.watch_ai = g_follow_ai;
        /* The car WORLDREF follows (spec_scene_reflets 5.4), from the display modes' changes. */
        worldref_frame();
        /* spec_circuits 11.4: the suspension pulled during a replay on every car near the camera; none in a cockpit view
           for a car whose front wheels are not drawn there. */
        spin_set_susp_frame(rp_on(), vehicle && cam == CAM_COCKPIT);
        g_dp.look_rear = vehicle && g_rear_look && g_dp.mirror;
        g_dp.vmirror = vehicle && seen && rv >= 1 && rv <= 3 && !g_rear_look && !monitor && g_dp.mirror ? rv : 0;
    }
    g_dp.attached = g_dp.cockpit_view = g_dp.have_up = 0;
    {
        /* A cinematic script's walk along the grid shows its own TrackingCam (spec_mods_seuls 6). */
        float look[2], vfov, clip[2], lod, d[3];
        int k;
        if (cinema_walk_view(eye, look, &vfov, clip, &lod)) {
            track_cam_dir(look[0], look[1], d);
            for (k = 0; k < 3; k++) target[k] = eye[k] + d[k] * 10.0f;
            g_dp.lens[0] = vfov;
            g_dp.lens[1] = clip[0];
            g_dp.range[0] = clip[1];
            g_dp.range[1] = lod;
            prepare_view(x, y, w, h, eye, target);
            capture_cars();
            g_monitor = 0;
            return;
        }
    }
    if (cam == CAM_COCKPIT || cam == CAM_NOSE || cam == CAM_TV_COCKPIT || cam == CAM_ONBOARD) {
        const LocalCam *c = attached_cam(cam);
        float up[3];
        if (!c) c = local_cam("COCKPIT");
        attached_view(cam, eye, target, up);
        g_dp.lens[0] = attached_vfov(c->fov);
        g_dp.lens[1] = c->clip[0];
        g_dp.range[0] = vehicle_cam_far(c);
        g_dp.range[1] = c->lod;
        g_dp.attached = 1;
        g_dp.cockpit_view = cam == CAM_COCKPIT && g_follow_ai < 0;
        g_dp.speed = g_fspeed;
        g_dp.have_up = 1;
        memcpy(g_dp.up, up, sizeof(g_dp.up));
        prepare_view(x, y, w, h, eye, target);
        capture_cars();
        g_monitor = 0;
        return;
    }
    if (drone_on() && !g_cam_thumbs) {
        /* The drone camera (port choice ~Drone Camera): its eye, aim, up and lens; the near and far planes and the detail
           of the swingman's camera, the car's camera that looks from outside. */
        const LocalCam *c = local_cam("SWINGMAN");
        float up[3], fov;
        drone_view(eye, target, up, &fov, g_drone_vel);
        drone_picture(x, y, w, h);
        g_dp.lens[0] = fov;
        g_dp.lens[1] = c ? c->clip[0] : 0.1f;
        g_dp.range[0] = c ? vehicle_cam_far(c) : 2000.0f;
        g_dp.range[1] = c ? c->lod : 1.0f;
        g_dp.have_up = 1;
        memcpy(g_dp.up, up, sizeof(g_dp.up));
        prepare_view(x, y, w, h, eye, target);
        capture_cars();
        g_monitor = 0;
        return;
    }
    if (cam == CAM_TRACKSIDE && g_tcam_count > 0) {
        float fov;
        const TrackCam *c;
        trackside_view(eye, target, &fov);
        c = &g_tcam[g_tcam_cur < 0 ? 0 : g_tcam_cur];
        g_dp.lens[0] = fov;
        g_dp.lens[1] = c->clip[0];
        g_dp.range[0] = c->clip[1];
        g_dp.range[1] = c->lod;
        g_view_tc = c;
        prepare_view(x, y, w, h, eye, target);
        capture_cars();
        g_monitor = 0;
        return;
    }
    {
        /* Swingman: CameraTarget + PositionOffset on the car, orbited at Radius by the smoothed yaw and pitch. */
        const LocalCam *c = local_cam("SWINGMAN");
        float center_local[3], center[3];
        float radius = swing_radius(c);
        float yaw = g_swing_yaw + g_look_yaw, pitch = g_swing_pitch - g_look_pitch;
        if (!g_eye_valid) swingman_step(0);
        if (c) v3_add(center_local, g_cam_target, c->pos);
        else memcpy(center_local, g_cam_target, sizeof(center_local));
        cam_point(center_local, center);
        g_eye[0] = center[0] + radius * sim_sinf(yaw) * sim_cosf(pitch);
        g_eye[1] = center[1] - radius * sim_sinf(pitch);
        g_eye[2] = center[2] + radius * sim_cosf(pitch) * sim_cosf(yaw);
        g_dp.lens[0] = attached_vfov(c->fov);
        g_dp.lens[1] = c->clip[0];
        g_dp.range[0] = vehicle_cam_far(c);
        g_dp.range[1] = c->lod;
        prepare_view(x, y, w, h, g_eye, center);
        capture_cars();
    }
    g_monitor = 0;
}

/* The camera's axes as track_draw makes them from an eye, a target and an up (0: level with the horizon). */
void view_axes(const float eye[3], const float target[3], const float *up, float f[3], float r[3], float u[3]) {
    float len;
    int k, have_up = up != 0;
    for (k = 0; k < 3; k++) f[k] = target[k] - eye[k];
    len = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (len < 1e-6f) {
        f[0] = f[1] = 0;
        f[2] = 1;
    } else {
        for (k = 0; k < 3; k++) f[k] /= len;
    }
    if (have_up) {
        r[0] = up[1] * f[2] - up[2] * f[1];
        r[1] = up[2] * f[0] - up[0] * f[2];
        r[2] = up[0] * f[1] - up[1] * f[0];
        len = sqrtf(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
        if (len < 1e-4f) have_up = 0;
        else
            for (k = 0; k < 3; k++) r[k] /= len;
    }
    if (!have_up) {
        r[0] = f[2];
        r[1] = 0;
        r[2] = -f[0];
        len = sqrtf(r[0] * r[0] + r[2] * r[2]);
        if (len < 1e-6f) {
            r[0] = 1;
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

/* The main view's pictures, from g_dp, in their drawing's order. SubViews = 2 (Config.ini; spec_pc_video 9.10, read in
   the exe): while the interface's zone is narrower than the screen (three screens as one surface, or a wide screen
   with WidescreenUI 0), the main view takes the central third and two side views the left and right thirds: the same
   camera turned by plus and minus the centre's horizontal field about its own vertical axis, each a whole drawing of
   the scene with the same lens: three screens set in an arc. The whole-screen view only (the monitor's window keeps
   one); the console keeps one view (the port's choice PORT_ONE_VIEW). Each its rectangle, target and up. */
int main_views(MainView mv[3]) {
    const UiZone *z = display_zone();
    int rect[3][4], views = 1, k;
    if (g_dp.mon_watch == -2 && !port_on(PORT_ONE_VIEW) && g_dp.x == 0.0f && g_dp.y == 0.0f && (int)g_dp.w == z->screen_w &&
        (int)g_dp.h == z->screen_h)
        views = display_subviews(z, display_keys()->sub_views, rect);
    if (views == 3) {
        float f[3], r[3], u[3];
        float a = display_hfov(track_lens_fov(g_dp.lens[0]), (float)rect[0][2], (float)rect[0][3]) * (3.14159265f / 180.0f);
        float ca = sim_cosf(a), sa = sim_sinf(a);
        int side, i;
        view_axes(g_dp.eye, g_dp.target, g_dp.have_up ? g_dp.up : 0, f, r, u);
        for (i = 0; i < 3; i++) {
            /* The left view looks to the left of the centre (towards -right), the right one to the right; the centre
               last. */
            float s = i == 0 ? -sa : sa;
            side = i < 2 ? i + 1 : 0;
            for (k = 0; k < 4; k++) mv[i].rect[k] = (float)rect[side][k];
            for (k = 0; k < 3; k++) mv[i].target[k] = side ? g_dp.eye[k] + f[k] * ca + r[k] * s : g_dp.target[k];
            memcpy(mv[i].up, u, sizeof(u));
            mv[i].have_up = 1;
        }
        return 3;
    }
    mv[0].rect[0] = g_dp.x;
    mv[0].rect[1] = g_dp.y;
    mv[0].rect[2] = g_dp.w;
    mv[0].rect[3] = g_dp.h;
    memcpy(mv[0].target, g_dp.target, sizeof(mv[0].target));
    memcpy(mv[0].up, g_dp.up, sizeof(mv[0].up));
    mv[0].have_up = g_dp.have_up;
    return 1;
}

/* One 3D view of the picture: the prepared lens and range, the car's view, the camera's up. */
void view_draw(float x, float y, float w, float h, const float eye[3], const float target[3], const float *up) {
    /* the "perf" lines' zone of the main view (gfx_gpu_zone; its sky the sky's) */
    int zone = gfx_gpu_zone(GFX_ZONE_VIEW);
    track_set_lens(g_dp.lens[0], g_dp.lens[1]);
    track_set_view_range(g_dp.range[0], g_dp.range[1]);
    if (g_dp.cockpit_view) spin_set_view(SPIN_VIEW_COCKPIT);
    if (up) track_set_camera_up(up);
    g_x_eye = eye;
    g_x_target = target;
    track_draw(x, y, w, h, eye, target, draw_car_exec, 0);
    g_x_eye = g_x_target = 0;
    gfx_gpu_zone(zone);
}

/* ~Wet Mirror View (track.h track_wet_view): the cars of the wet ground's own view, as the main view draws them (the
   watched car in its camera's display mode, their LODs chosen from the main camera at half their distances, as the
   rear view's), without the box's outline; the others than ours only while they look big enough from the main camera
   to mirror more than a few pixels: a sphere of WV_CAR_R m over WV_CAR_SHARE of the picture's half height at least (12
   rows of 720; 102 m at the cockpit's 72.5 degrees, 425 m at a TV camera's 20). */
#define WV_CAR_R 2.5f
#define WV_CAR_SHARE (1.0f / 30.0f)
static void wet_view_cars(void *ctx) {
    float t = sim_tanf(track_lens_fov(g_dp.lens[0]) * 0.5f * (3.14159265f / 180.0f));
    (void)ctx;
    g_cars_near = WV_CAR_R / (WV_CAR_SHARE * (t > 0.01f ? t : 0.01f));
    draw_ai_exec(1);
    g_cars_near = 0.0f;
    spin_set_car_state(&g_dp.player_state);
    spin_set_watched(g_dp.player_watched);
    if (g_dp.player_watched) spin_set_display(g_dp.disp_mode, g_dp.look_rear);
    spin_set_parts_gone(g_dp.player_gone);
    if (g_dp.player_vis) draw_posed(g_dp.player_pos, g_dp.player_rot, &g_dp.player_wheels, 0);
    spin_set_parts_gone(0);
    spin_set_display(-1, 0);
    spin_set_watched(0);
}

/* The wet ground's own view before the main view (~Wet Mirror View): from the main camera (c: the centre's picture of
   three, the last), its plane the ground it looks at (under the watched car where no ground answers). */
static void wet_view_exec(const MainView *c) {
    if (!port_on(PORT_WET_MIRROR_VIEW) || !port_on(PORT_WET_REFLECTIONS)) return;
    if (g_dp.cockpit_view) spin_set_view(SPIN_VIEW_COCKPIT);
    /* the cars' LODs from the main camera (draw_posed) */
    g_x_eye = g_dp.eye;
    g_x_target = c->target;
    track_wet_view(g_dp.eye, c->target, c->have_up ? c->up : 0, g_dp.lens[0], g_dp.lens[1], g_dp.range[0], g_dp.range[1], g_fpos[1] - 0.3f,
                   c->rect[2], c->rect[3], wet_view_cars, 0);
    g_x_eye = g_x_target = 0;
}

/* The view prepared by race_draw_prepare, from g_dp. */
/* The wet look's line (~Wet Track Look and its kin, the port's: PORTING "Puddles, reflections, lamps in the rain and
   splashes (the port's own)"), "wet:" in log.txt every 5 s while the main view reads the wet look: under the player's
   car, the ground's terrain and the materials drawn there (a road of the TDF or not, its shader, whether its program
   reads the wet look), the open sky (~Rain Shelter), the wetness (~Dry Line's cell, else the game's w_off), the ponds'
   water and the puddle (~Standing Water, ~Puddles); then what the screen's reflections found since the last line (gfx.h
   gfx_wet_stats: the share of its wet pixels whose reflection was found in the last picture or in the wet ground's own
   view, how each march ended, and the luminance of what the others mirror against their surfaces'). Drawing's side
   only: it reads, writes nothing of the session. */
static void wet_line(void) {
    static uint64_t last;
    uint64_t now = thread_now_us();
    float pos[3], rot[9], vel[3], gy = 0.0f, nrm[3], pd[4], sw, open, pond;
    const TrackTerrain *ter = 0;
    char ground[480], line[2600];
    size_t n;
    GfxWetStats ws;
    int on;
    if (!port_on(PORT_WET_TRACK_LOOK) || !race_active()) return;
    on = weather_wet_on() > 0.01f || weather_rain() > 0.0f || (port_on(PORT_PUDDLES) && water_any()) || water_surface_any();
    if (!on) {
        last = 0;
        return;
    }
    if (last && now - last < 5000000u) return;
    if (!last) {
        /* the first line of a wet spell: the probes counted before it are another spell's */
        gfx_wet_stats(&ws);
        last = now;
        return;
    }
    last = now;
    phys_body(pos, rot, vel);
    /* the pure query (nothing of the track module written: the steps' own queries answer the same) */
    if (!track_surface_mt(pos[0], pos[2], pos[1] + 1.0f, &gy, nrm, &ter)) gy = pos[1];
    if (!track_wet_ground(pos[0], gy, pos[2], ground, sizeof(ground))) snprintf(ground, sizeof(ground), "none of the scene's batches holds the point");
    sw = water_surface_wet(pos[0], pos[2]);
    open = water_open(pos[0], gy + 0.05f, pos[2]);
    pond = water_depth(pos[0], pos[2]);
    sky_puddle_params(pd);
    snprintf(line, sizeof(line),
             "wet: t %.1f s, rain %.2f, the game's wetness %.2f on the path, %.2f off it; the player's car at (%.1f %.1f %.1f): the ground's terrain %s; "
             "drawn there: %s; open sky %.2f (~Rain Shelter), wetness %.2f (%s), the ponds' water %.1f mm (a puddle %.2f; the map %s)",
             (double)race_clock(), (double)weather_rain(), (double)weather_wet_on(), (double)weather_wet_off(), (double)pos[0], (double)gy, (double)pos[2],
             !ter ? "none" : ter->sound == TERRAIN_SOUND_DRY || ter->sound == TERRAIN_SOUND_WET || ter->sound == TERRAIN_SOUND_RUMBLE ? (ter->legal ? "paved (a road)" : "paved, not legal")
                                                                                                                                    : "not paved",
             ground, (double)open, (double)(sw >= 0.0f ? sw : weather_wet_off()), sw >= 0.0f ? "~Dry Line's cell" : "off the map: the game's w_off",
             (double)pond, (double)sky_puddle_at(pos[0], pos[2], pd), water_present() ? "read" : "absent");
    gfx_wet_stats(&ws);
    n = strlen(line);
    if (!ws.frames) {
        snprintf(line + n, sizeof(line) - n, "; reflections: no probe (%s)", port_on(PORT_WET_REFLECTIONS) ? "none counted since the last line" : "~Wet Reflections 0");
    } else {
        double q = ws.samples ? 100.0 / (double)ws.samples : 0.0, p = ws.pixels ? 100.0 / (double)ws.pixels : 0.0, d = ws.pixels ? 1.0 / (double)ws.pixels : 0.0;
        unsigned wv, wvf;
        double wvms;
        float wvp;
        track_wet_view_take(&wv, &wvf, &wvms, &wvp);
        snprintf(line + n, sizeof(line) - n,
                 "; the screen (%u probes, %u points): no wet look drawn %.1f %% (the sky, a mod's shader, unlit), not facing up %.1f %%, dry under a roof "
                 "or a car %.1f %%, wet %.1f %%; of the wet: puddles %.1f %%, roads of the TDF %.1f %%; their reflection found in the last picture %.1f %% "
                 "(the march's hit %.1f %%, the picture's sky %.1f %%), in the wet ground's own view %.1f %%, else the far scene along the ray's azimuth "
                 "%.1f %%, the nearest thing there %.1f %%, the horizon's light %.1f %%, no copy %.1f %%; the march in the last picture: a hit %.1f %%, "
                 "out of the picture %.1f %%, passed behind something %.1f %%, its steps run out %.1f %%, not traced %.1f %%; in the wet ground's own "
                 "view (~Wet Mirror View: %u drawn, %u not, %.2f ms each on the processor, its plane at %.2f m): a hit %.1f %%, nothing beyond the point "
                 "%.1f %%, out of its picture %.1f %%, the point hidden from its eye %.1f %%, passed behind something %.1f %%, its steps run out %.1f %%, "
                 "not traced %.1f %%; luminance: their surfaces %.3f, what they mirror %.3f (where not found %.3f), the light the water reflects %.4f",
                 ws.frames, ws.samples, ws.unread * q, ws.vertical * q, ws.dry * q, ws.pixels * q, ws.puddle * p, ws.road * p,
                 (ws.found[0] + ws.found[1]) * p, ws.found[0] * p, ws.found[1] * p, ws.found[6] * p, ws.found[2] * p, ws.found[3] * p, ws.found[4] * p,
                 ws.found[5] * p, ws.march[1] * p, ws.march[2] * p, ws.march[3] * p, ws.march[4] * p, ws.march[0] * p, wv, wvf, wv ? wvms / wv : 0.0,
                 (double)wvp, ws.mirror[1] * p, ws.mirror[2] * p, ws.mirror[3] * p, ws.mirror[4] * p, ws.mirror[5] * p, ws.mirror[6] * p,
                 ws.mirror[0] * p, ws.lum_surface * d, ws.lum_mirror * d, ws.fallback ? ws.lum_fallback / (double)ws.fallback : 0.0, ws.lum_reflected * d);
    }
    glview_log(line);
}

/* ~Rain Lens Drops (rainfx.h): the drops on the camera's lens over the main view just drawn; 1 when they are in charge
   of its drops. The kind of camera (the spec's 11.1, its choice per kind of camera): none in a closed cabin (the cockpit
   and TV cockpit views of a car whose glass's water saw it closed, else whose body covers its front tyres: spin.c's car
   kind), near on the car's other cameras (an open cockpit, the nose, the onboard and chase cameras), far on the track's
   cameras. */
static int lens_drops(void) {
    RainLensIn in;
    float f[3], r[3], u[3];
    int cam = g_cam_now, ai = g_follow_ai, body = 0;
    if (!port_on(PORT_RAIN_LENS_DROPS)) return 0;
    memset(&in, 0, sizeof(in));
    in.x = g_dp.x;
    in.y = g_dp.y;
    in.w = g_dp.w;
    in.h = g_dp.h;
    if (cam == CAM_TRACKSIDE && g_tcam_count > 0) {
        in.mode = 2;
    } else if (cam == CAM_COCKPIT || cam == CAM_TV_COCKPIT) {
        int closed = rainfx_glass_closed(ai >= 0 ? 1 + ai : 0);
        if (closed < 0) closed = spin_body_car_kind(ai >= 0 ? ai_body(ai) : 0) == 0;
        in.mode = closed ? 0 : 1;
    } else {
        in.mode = 1;
    }
    in.outside = cam != CAM_COCKPIT && cam != CAM_TV_COCKPIT;
    view_axes(g_dp.eye, g_dp.target, g_dp.have_up ? g_dp.up : 0, f, r, u);
    in.eye = g_dp.eye;
    in.fwd = f;
    in.right = r;
    in.up = u;
    in.fov_y = track_lens_fov(g_dp.lens[0]);
    /* the followed car's box: its cover keeps the rain off a camera outside it */
    if (ai >= 0 && ai < ai_count() && ai_present(ai)) {
        car_ai_pose(ai, in.car_pos, in.car_rot);
        body = ai_body(ai);
    } else {
        memcpy(in.car_pos, g_dp.player_pos, sizeof(in.car_pos));
        memcpy(in.car_rot, g_dp.player_rot, sizeof(in.car_rot));
    }
    in.have_car = spin_body_car_box(body, in.car_lo, in.car_hi);
    return rainfx_lens_draw(&in);
}

void race_draw_execute(void) {
    MainView mv[3];
    int views, k;
    if (!g_dp.view) return;
    shadow_maps_exec();
    if (track_mappers()) {
        /* The reflection mappers' maps, before the main view (the game renders them before each view), from its
           camera. */
        static const float k_up[3] = {0, 1, 0};
        uint64_t t0 = prof_now();
        track_mappers_frame(g_dp.eye, g_dp.target, g_dp.have_up ? g_dp.up : k_up, track_lens_fov(g_dp.lens[0]), g_dp.lens[1] > 0 ? g_dp.lens[1] : 0.5f,
                            g_dp.range[0] > 0 ? g_dp.range[0] : 1000.0f);
        prof_add(PROF_MIRROR, prof_now() - t0);
    }
    g_dp.view = 0;
    /* The port's rain and drops keep out of a closed car's cabin (sky_cabin: the cockpit view of a car with a body part
       above its front tyres, the pit crew's rule). */
    sky_cabin(g_dp.mon_watch == -2 && g_dp.cockpit_view && spin_car_kind() == 0);
    /* Its pictures (main_views): the centre last, what the frame keeps of a view (the HUD's, the sounds') is the main
       one's. */
    views = main_views(mv);
    /* The wet ground's own view (~Wet Mirror View), into its target before the world's picture opens */
    if (views > 0) wet_view_exec(&mv[views - 1]);
    /* The world's part of the frame (~Tone Mapping: its picture of floating point, glview_world): the views, the
       effects over them and their copies; the debug overlay and the HUD are the interface's. */
    glview_world(1, g_dp.x, g_dp.y, g_dp.w, g_dp.h);
    for (k = 0; k < views; k++)
        view_draw(mv[k].rect[0], mv[k].rect[1], mv[k].rect[2], mv[k].rect[3], g_dp.eye, mv[k].target, mv[k].have_up ? mv[k].up : 0);
    if (g_dp.attached) spin_set_view(SPIN_VIEW_OUTSIDE);
    /* the "perf" lines' zone of what follows the views (gfx.h GFX_ZONE_COPIES), then of the interface (GFX_ZONE_HUD) */
    gfx_gpu_zone(GFX_ZONE_COPIES);
    /* The port's copies of the view just drawn for the next frame's wet reflections (~Wet Reflections), then its drops
       on the screen in the cockpit view (~Raindrops On Screen), over it, before the 2D. */
    if (g_dp.mon_watch == -2) {
        /* The beams in the air over it first (~Beam In Air, lights.c), each picture with its own camera: the copies hold
           them. */
        float air_rect[3 * 4];
        for (k = 0; k < views; k++) memcpy(air_rect + k * 4, mv[k].rect, 4 * sizeof(float));
        lights_air_draw(views, air_rect);
        track_scene_copy(g_dp.x, g_dp.y, g_dp.w, g_dp.h, 0);
        /* the drops on the lens (~Rain Lens Drops) where they are drawn, else the drops on the screen */
        if (!lens_drops()) sky_drops_draw(g_dp.x, g_dp.y, g_dp.w, g_dp.h, g_dp.speed, g_dp.cockpit_view);
    } else {
        /* The monitor's view (a session watched, the replays) is a main view too: its copies for its next frame's
           reflections. */
        track_scene_copy(g_dp.x, g_dp.y, g_dp.w, g_dp.h, 0);
        /* its camera's lens takes the rain as the main view's (~Rain Lens Drops) */
        lens_drops();
    }
    /* The sky's effects over the world's picture (~Sky Haze, ~Sun Shafts, ~Lens Flare, ~Auto Exposure, ~Sky Grading:
       sky_post.c sky_post_frame), from the main view's cameras, for the world's pass that follows. */
    {
        float post_rect[3 * 4];
        for (k = 0; k < views && k < 3; k++) memcpy(post_rect + k * 4, mv[k].rect, 4 * sizeof(float));
        sky_post_frame(views < 3 ? views : 3, post_rect, race_camera_inside());
    }
    glview_world(0, 0, 0, 0, 0);
    gfx_gpu_zone(GFX_ZONE_HUD);
    shadows_debug_overlay();
    wet_line();
}

void race_draw(float x, float y, float w, float h, int monitor) {
    race_draw_prepare(x, y, w, h, monitor);
    race_draw_execute();
}

/* g7: the virtual mirrors (spec_retros_cockpit 2), right after the scene and before the HUD, whatever the HUD may show:
   the rear view's map on two triangles a mirror in the interface's zone (centre u 0.35 to 0.65, the sides 0 to 0.25 and
   0.75 to 1, turned by -0.08 and +0.08 rad), over a black frame 2 px larger drawn first. The map is drawn opaque (the
   game's MIRROR.BMP has no alpha). */
/* The mirrors' frames' bounds, pixels: lo the top left corner, hi the bottom right. */
static void mirrors_bounds(const RvQuad *q, int n, float lo[2], float hi[2]) {
    int i, k;
    lo[0] = lo[1] = 1e30f;
    hi[0] = hi[1] = -1e30f;
    for (i = 0; i < n; i++) {
        for (k = 0; k < 8; k++) {
            lo[k & 1] = sim_fminf(lo[k & 1], q[i].xy[k]);
            hi[k & 1] = sim_fmaxf(hi[k & 1], q[i].xy[k]);
        }
    }
}

void race_virtual_mirrors(void) {
    const UiZone *z = display_zone();
    HudwZone base = {(float)z->x, (float)z->y, (float)z->w, (float)z->h}, at;
    RvQuad frame[3], pic[3];
    unsigned tex = cockpit_mirror_tex();
    float lo[2], hi[2], box[4];
    int n, i;
    if (!g_dp.vmirror || !tex) return;
    /* The HUD's widget of the mirrors (hudwidgets.h; its on/off stays the game's): its box, the frames' bounds at the
       game's place, and the zone they are drawn in. */
    n = rv_virtual_quads(base.x, base.y, base.w, base.h, g_dp.vmirror, 1, frame);
    mirrors_bounds(frame, n, lo, hi);
    box[0] = (lo[0] - base.x) / base.w;
    box[1] = (lo[1] - base.y) / base.h;
    box[2] = (hi[0] - lo[0]) / base.w;
    box[3] = (hi[1] - lo[1]) / base.h;
    hudw_part(HUDW_MIRROR, &base, box, &at);
    if (memcmp(&at, &base, sizeof(at)) != 0) {
        n = rv_virtual_quads(at.x, at.y, at.w, at.h, g_dp.vmirror, 1, frame);
        mirrors_bounds(frame, n, lo, hi);
        /* moved: the world's part of the screen is the mirrors' own */
        glview_world(1, lo[0], lo[1], hi[0] - lo[0], hi[1] - lo[1]);
    } else {
        /* the rear view is the world's (~Tone Mapping: drawn with it, through the same curve) */
        glview_world(1, (float)z->x, (float)z->y, (float)z->w, (float)z->h);
    }
    rv_virtual_quads(at.x, at.y, at.w, at.h, g_dp.vmirror, 0, pic);
    for (i = 0; i < n; i++) glview_draw_quad_flat(frame[i].xy, 0xFF000000u);
    glview_flush();
    gfx_blend(0);
    for (i = 0; i < n; i++) glview_draw_quad(tex, pic[i].xy, pic[i].uv, 0xFFFFFFFFu);
    glview_flush();
    gfx_blend(1);
    glview_world(0, 0, 0, 0, 0);
}

float race_speed_kph(void) {
    return phys_speed() * 3.6f;
}
