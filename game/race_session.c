/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* A session started and stopped: the race control's reset and the field's start, the session's start, the race's
   load and unload, the grid and the procedure, the drive's start and stop, the session's clock and the field's
   steps. */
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
#include "dedicated.h"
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
#include "weather_physics.h"
#include "camera.h"
#include "cinema.h"
#include "pylon.h"
#include "drone.h"

#include <math.h>
#include <stdlib.h>
#include <strings.h>

#include "simmath.h" /* last: the C library's transcendental functions are poisoned after it */

#include "race_internal.h"

static void race_control_reset(void) {
    g_speeding = 0;
    g_pit_state = PIT_NONE;
    g_pit_kept = 0;
    g_pit_kept_t0 = -1.0f;
    g_pl_approach = 0;
    g_pit_can_stop = g_pit_green = 1;
    g_pit_stopped = 0;
    g_pit_arrived = 0;
    g_pit_short_said = 0;
    g_lap_fuel = -1.0f;
    menu_reset();
}

/* Back to the garage with the car reloaded. The grid is only taken when a race is started. */
void to_start(void) {
    float pos[3] = {0, 0, 0};
    float yaw = 0;
    int placed = 0, pit, spot;
    /* The car reloaded and repaired, the pit opened: the drawing's models and track change (simthread.h). */
    sim_exclusive("reset");
    /* Driven by the AI: the full model back, without a transfer, before it is placed (spec_controle_ia 5.2). */
    ai_drop();
    g_in_pits = 0;
    g_left_garage = 0;
    /* Its garage for the weekend (spec_nombre_adversaires 3.3): searched at its first placement, then kept; without
       one, garage 0 of pit 0 (the index -1 bounded to 0). */
    if (g_no_player) pit = spot = -1;
    else ai_player_garage(g_pit_group, race_session_is_race(), g_weekend.grid_slot, &pit, &spot);
    g_spawn_pit = pit;
    g_spawn_spot = spot;
    placed = pit >= 0 ? track_garage(pit, spot, pos, &yaw) : track_garage(0, 0, pos, &yaw);
    g_in_pits = placed;
    /* In its garage the stop's state is 4, marked in the lane, the lane worker hidden; the crew left as it was (only a
       change to the state 0 hides it). The placement forgets the vehicle's waypoint. */
    g_garage4 = placed;
    g_pit_mark = placed;
    g_pit_wp = -1;
    g_worker.state = 0;
    if (placed && pit >= 0) track_open_pit(pit);
    if (!placed) placed = track_teleport(0, pos, &yaw);
    if (!placed) track_grid(0, pos, &yaw);
    /* The placement's start values take the session's weather (weather_restart at the session's start). */
    weather_push();
    phys_place_aiw(pos, yaw, spin_front_z(0));
    crash_reset();
    phys_repair();
    /* Its pieces mended (~Part Half Torn Off, ~Part Torn Off By The Air, ~Hub Damage): the history has it from now on, the
       replay records it (phys_repair's report), and the frame draws it so (spin_car_soft_reload below). */
    hubs_now();
    /* Back in the garage the car is prepared again: new tyres (spec_reglages D.2). */
    phys_new_tyres(15);
    spin_car_repair();
    /* The car reloaded (every part's record back on the car, the wings, the wheels and the DEBRIS; its physics read
       again from its files): the port's soft pieces back at rest on it too. The objects of its pieces and halves
       knocked off stay where they lie (spec_circuits 10.6). The body's dents go with the reset's message at the return
       to the monitor (body_reset; a new session emptied the lists before). */
    spin_car_soft_reload(0);
    phys_take_detached();
    memset(g_zone_dent, 0, sizeof(g_zone_dent));
    g_wing_gone[0] = g_wing_gone[1] = 0;
    g_wheel_lost = 0;
    phys_set_pit_lane(g_in_pits);
    refresh_pose();
    g_eye_valid = 0;
    g_limiter = 0;
    g_headlights = 0;
    race_control_reset();
    /* The stop's state written directly by the placement: the crew as it was (crew_placed). */
    crew_placed();
    /* The car reloaded: the vehicle's copy of its wheels for the sounds (grip, force, sliding speed, blocks) and its
       pending hit are those of a car at rest; its next 40 Hz pass writes them again. */
    memset(&g_snd_tyre, 0, sizeof(g_snd_tyre));
    g_hit_j = 0;
    /* Its gear put back by the reload is no gear change (sound_gear_owner); its horn's flag is cleared at the monitor
       (type 0, the game's monitor flag set). */
    g_sound_gear_car = -1;
    g_horn = 0;
}

/* The failures' time scale s of a race (spec_annexes_physique 2.3): the reference race lasts two hours, a shorter one
   wears engines and brakes faster. By laps (GDB RaceLaps known): (RaceLaps 120 / RaceTime + 1) / (laps + 1), RaceTime
   120 by default; by time: 7350 / (60 minutes + 150); the mean of those the race has, 1 without either and outside a
   race. */
float failure_scale(void) {
    const Session *se = session();
    /* RaceLaps and RaceTime (RaceTimeScaled first) by the rules' four levels (spec_seances 7.4). */
    float ref_laps = scoring("RaceLaps", 0), ref_time = scoring("RaceTimeScaled", -1.0f), sum = 0;
    int n = 0;
    if (!(ref_time > 0)) ref_time = scoring("RaceTime", 120.0f);
    if (!race_session_is_race()) return 1.0f;
    if (se->laps > 0 && ref_laps > 0 && ref_time > 0) {
        sum += (ref_laps * 120.0f / ref_time + 1.0f) / ((float)se->laps + 1.0f);
        n++;
    }
    if (se->seconds > 0) {
        sum += 7350.0f / (se->seconds + 150.0f);
        n++;
    }
    return n ? sum / (float)n : 1.0f;
}

/* ---------- the session's weather (spec_annexes_physique 6, weather.c) ----------
   Emulator test only ("weather=N" in autotest.txt): the Weather option of the test, -1 the player file's. */
int g_test_weather = -1;

void start_session(int index) {
    /* A session's start shows every car with its own graphics. */
    delayed_graphics_load("a session's start");
    g_serial++;
    g_session_how = g_next_how;
    g_next_how = 0;
    /* A change of session at the monitor (NEXT SESSION, Restart Race, Restart Weekend) ends an instant replay still
       playing there (Auto Monitor Replay's or the Instant Replay command's, the tape delay), as getting in does (the
       camera of its start back, no bars): it plays the recording of the session that ends here (rp_end), and a request
       left for it goes too. */
    if (g_rp_instant) {
        rp_instant_end();
        glview_log("replay: the monitor's instant replay ended by a change of session");
    }
    g_rp_monitor_req = 0;
    rp_end();
    g_session = index;
    g_sim_done = 0;
    g_exit_menu = 0;
    g_drive_own = g_drive_other = 0;
    /* The career counts the player's sessions; none without the player's car (the kiosk; the game tests its player
       flag). */
    if (g_start_hook && !g_rp_replay_mode && !g_no_player) g_start_hook(g_sessions[index].kind, g_weekend.grid_slot + 1);
    /* The results' block of the session (spec_menus_seance_options 3.1): its date, laps and minutes; the field is
       listed by start_field. */
    results_session_open(g_sessions[index].kind, g_sessions[index].laps, g_sessions[index].seconds / 60.0f);
    phys_set_failure_scale(failure_scale());
    g_net_wx.on = 0;
    weather_session_restart();
    g_green_said = 0;
    g_race_started = 0;
    g_green = 0;
    g_done = 0;
    g_finish_status = g_dnf_why = 0;
    g_finish_t = 0;
    g_monitor_at = -1.0f;
    g_after_end = 0;
    steward_reset();
    g_lights_t0 = -1.0f;
    g_left_slot = 0;
    g_fuel_per_lap = 0;
    g_start_mode = start_mode();
    g_arcade = (int)settings_value("ArcadeSupport", 0.0f);
    ai_set_arcade(g_arcade);
    /* The steward's restart: no Space seen, no skip; a race with reconnaissance laps (the PLR's Reconnaissance of the
       mode set) opens its pit exit at 30 s and starts its procedure Recon Pit Open + Recon Pit Closed seconds later. */
    g_space = g_skip = 0;
    g_skip_at = 0;
    g_cls_on = g_cls_seen = g_cls_banner = 0;
    ov_reset();
    gap_reset();
    g_recon = g_sessions[index].kind == SES_RACE && settings_value("Reconnaissance", 0) >= 0.5f ? 1 : 0;
    g_recon_t0 = 30.0f;
    g_recon_end = g_recon_t0 + recon_option("Recon Pit Open", 300.0f) + recon_option("Recon Pit Closed", 150.0f);
    g_recon_text[0] = 0;
    /* The grid of the session: [ALTGRID] in a race whose start location is not 0. */
    track_set_start_loc(g_sessions[index].kind == SES_RACE ? start_loc() : 0);
    sound_session(g_sessions[index].kind);
    g_clock = 0;
    /* Each new session puts the track's objects back (DynMan::Restart, spec_circuits 4.7) and sets the VisGroups of the
       session (spec 1.6). */
    objects_set_clock(0);
    objects_reset();
    /* And every car's body back at rest. */
    dents_clear();
    g_obj_acc = 0;
    memset(g_ai_mass, 0, sizeof(g_ai_mass));
    track_set_session(g_sessions[index].kind);
    g_over = 0;
    g_checkered = 0;
    g_best_lap = 0;
    g_prev_best = 0;
    memset(g_best_split, 0, sizeof(g_best_split));
    reset_timing();
    /* The server's race in multiplayer (the grid's places set: "Multiplayer mode: setting vehicle places for RACE"):
       every car's garage searched again in the slots' order; its clients take the result (spec_multijoueur 8.10). */
    if (g_net_mode == 1 && g_sessions[index].kind == SES_RACE) ai_garages_again(g_pit_group, g_weekend.grid_slot);
    to_start();
    crew_session_start();
    /* A new session: the lap's word from nothing, the AI's copy of the car made again at its first switch. */
    g_ctl_word = 0;
    g_ctl_next = 0;
    start_field(0);
    /* The race's loading makes the two files of a formation or a rolling start with the field where it stands (its
       garages with the reconnaissance): the player's car handed to the AI in the reconnaissance runs the formation's
       states on them (spec_formation 9). */
    if (race_session_is_race() && (g_start_mode == START_FORMATION || g_start_mode == START_ROLLING || g_start_mode == START_FAST_ROLLING))
        ai_files_load(g_start_mode == START_FORMATION ? 1 : 2, formation_vf(), race_pit_vp(), g_weekend.grid_slot);
    /* The race's script, its walkthrough's hostesses (spec_mods_seuls 5, 8). */
    phase2_session();
    rp_begin();
    /* The AI's line of the player's car once a second (aitoggle: bot ...) restarts with the session's clock. */
    g_ai_log_next = 0;
    {
        /* Port tool (log.txt): the session begun, and for a race how it will start, so that a log says at once which
           session a player was in (a freeze reported in a practice was taken for a stuck start). */
        static const char *const starts[5] = {"standing", "formation then standing", "rolling (safety car)", "track default", "fast rolling"};
        char line[256];
        if (race_session_is_race())
            snprintf(line, sizeof(line), "session: %s begins (type %d, %d AI); start %s, start location %d, walkthrough %d, reconnaissance %d",
                     race_session_name(), g_sessions[index].kind, ai_count(), starts[g_start_mode >= 0 && g_start_mode < 5 ? g_start_mode : 0], start_loc(),
                     walkthrough(), g_recon);
        else
            snprintf(line, sizeof(line), "session: %s begins (type %d, %d AI)", race_session_name(), g_sessions[index].kind, ai_count());
        glview_log(line);
    }
    /* A race without the local player's car (the kiosk's): nobody gets in, the start procedure goes on from state 7 of
       the start procedure at once (its phase: reconnaissance, walkthrough or the start, chosen without the player), as
       the game's session runs it; with a player it begins when the car is taken (race_start_drive). */
    if (g_no_player && !ded_on() && race_session_is_race() && !g_race_started && g_recon != 1 && g_recon != 2) race_procedure_begin();
}

/* A distance or time of the track (spec_reglages E.2): the GDB, then the rFm's DefaultScoring, then the rFm's root;
   fallback without any. */
static float track_reference(const char *key, float root, float fallback) {
    float v = scoring(key, -1.0e30f);
    if (v > -1.0e29f) return v;
    return root > 0 ? root : fallback;
}

/* The race's laps and minutes from the finish criterion (spec_reglages E.2, rounding to the nearest):
   0: laps = R(RaceLaps x Race Length), at least 2, minutes = R(Race Length x RaceTime + 0.25), both limits;
   1: the mode's laps, no time limit; 2: the mode's time, no lap limit; 3: both. RaceTimeScaled replaces RaceTime.
   The first limit reached ends the race. */
static void race_length(RaceWeekend *w) {
    const Rfm *rfm = w->rfm;
    int laps = w->race_laps;
    float minutes = w->race_minutes;
    switch (w->finish_criteria) {
    case 0: {
        float ref_laps = track_reference("RaceLaps", rfm ? (float)rfm->race_laps : 0, 5);
        float ref_time = track_reference("RaceTimeScaled", -1.0f, -1.0f);
        if (!(ref_time > 0)) ref_time = track_reference("RaceTime", rfm ? rfm->race_minutes : 0, 120);
        laps = (int)rintf(ref_laps * w->race_length);
        if (laps < 2) laps = 2;
        minutes = rintf(w->race_length * ref_time + 0.25f);
        break;
    }
    case 2:
        laps = 0;
        break;
    case 3:
        break;
    default:
        minutes = 0;
        break;
    }
    if (laps < 0) laps = 0;
    if (laps > 1500) laps = 1500;
    if (minutes < 0) minutes = 0;
    if (minutes > 1440) minutes = 1440;
    /* Laps and time both 0: a race without an end, as the game runs it (spec_seances 4.2). */
    w->race_laps = laps;
    w->race_minutes = minutes;
}

/* The player's aids' line and GarageDepth (below, before race_update). */
float g_garage_depth;

/* ---------- Pit boxes (spec_modeles_voiture 6.4.4) ---------- */

static char g_pitbox_note[128];

/* The player's car's livery maps of the pit crew's slots for the port's animated crew (crew.ini Livery=, CrewView.livery),
   0 each when the car has none or no set names the slot. */
unsigned g_crew_lv[CREW_LIVERY_SLOTS];

/* The player's car's livery on its crew (spec_modeles_voiture 6.7), once the car is loaded. The game makes its crew and
   lane worker inside the player's car's load, before the car's own scene, whose generic materials it then renames for
   the car and gives the car's livery files: a generic material of STARTBOX.GMT or a TRACKWORKER*.GMT (none on the
   installation) wears the player's car's map of its slot, by the car's own candidates, else keeps its own map. The
   port's animated crew (a port feature) takes the car's maps of the pit crew's slots its sets' crew.ini Livery=
   names. */
void crew_liveries(void) {
    unsigned mask = track_actor_liveries(), lent = crew_livery_slots();
    char line[300], file[112];
    int s;
    for (s = 0; s < 32; s++) {
        unsigned tex;
        int n;
        if (!(mask & (1u << s))) continue;
        tex = spin_player_slot_tex(s, file, sizeof(file));
        n = track_set_actor_livery(s, tex);
        snprintf(line, sizeof(line), "pitcrew: the game's crew's material %s: %s", spin_generic_name(s),
                 tex ? "the car's map" : "no file of the car: its own map");
        if (tex) snprintf(line + strlen(line), sizeof(line) - strlen(line), " %s (%d batches)", file, n);
        glview_log(line);
    }
    for (s = 0; s < CREW_LIVERY_SLOTS; s++) {
        g_crew_lv[s] = 0;
        if (!((lent >> s) & 1)) continue;
        g_crew_lv[s] = spin_player_slot_tex(CREW_LIVERY_FIRST + s, file, sizeof(file));
        snprintf(line, sizeof(line), "pitcrew: animated crew: the player's car's %s map: %s", spin_generic_name(CREW_LIVERY_FIRST + s),
                 g_crew_lv[s] ? file : "none (the set's own map)");
        glview_log(line);
    }
}

/* Called at each session start and when the race puts the field on the grid (start_field: car models loaded, pits
   given; the port's only moments for both). For every pit with a PITBOXnn box, the car with the lowest slot (the
   player 0, AI car i 1 + i), in the race the lowest grid place, puts its map on the material; a car without a map
   file leaves the box as it is; a pit without a car is not touched. Nothing in a replay. */
void pitboxes_update(void) {
    int who[52], key[52];
    int race = race_session_is_race(), n = ai_count(), boxes = 0, maps = 0, p, i;
    g_pitbox_note[0] = 0;
    if (g_rp_replay_mode || !track_pitbox_any()) return;
    for (p = 0; p < 52; p++) who[p] = -2;
    if (g_spawn_spot >= 0 && g_spawn_pit >= 0 && g_spawn_pit < 52) {
        who[g_spawn_pit] = -1;
        key[g_spawn_pit] = race ? g_weekend.grid_slot : 0;
    }
    for (i = 0; i < n; i++) {
        int pit, place, k;
        if (!ai_present(i) || !ai_pit_info(i, &pit, &place) || pit < 0 || pit >= 52) continue;
        k = race ? place : 1 + i;
        if (who[pit] == -2 || k < key[pit]) {
            who[pit] = i;
            key[pit] = k;
        }
    }
    for (p = 0; p < 52; p++) {
        unsigned tex;
        if (who[p] == -2 || !track_pitbox_ready(p)) continue;
        boxes++;
        if (who[p] == -1) {
            tex = spin_player_pitbox_tex(p + 1);
        } else {
            char dir[PATH_CAP], livery[96];
            ai_livery(who[p], dir, sizeof(dir), livery, sizeof(livery));
            tex = spin_pitbox_tex(dir, livery, p + 1);
        }
        if (track_set_pitbox(p, tex)) maps++;
    }
    snprintf(g_pitbox_note, sizeof(g_pitbox_note), "pitbox: %d occupied boxes, %d with a car's map, maps %u KiB", boxes, maps,
             spin_pitbox_bytes() / 1024u);
}

const char *race_pitbox_note(void) {
    return g_pitbox_note;
}

/* The loading screen once more, for the GPU memory budget's plans (glview_budget_settle). */
static TrackProgress g_settle_progress;

static void settle_frame(void *ctx) {
    if (g_settle_progress) g_settle_progress(ctx, 1.0f, "");
}

/* The player's car loaded with the track: the physics' tables and multipliers, its upgrades and its wake, its race
   model and its crew's livery, its physics and steering, the pieces that come off, its mass and its aids. */
static void race_player_load(const char *gdb_path, const char *veh_path, TrackProgress progress, int plan_cars) {
    phys_set_track_mults(track_gdb_value("PlayerTireWear", 1.0f), track_gdb_value("PlayerFuelMult", 1.0f));
    {
        /* The physics draws in the game's shared tables, the effects' (damage, parts, failures, misfires). */
        const float *tu, *tnu;
        unsigned char *tc;
        particles_shared_tables(&tu, &tnu, &tc);
        phys_set_shared_tables(tu, tnu, tc);
    }
    {
        /* The HDV is merged with the upgrade levels: the player's installed ones, then the track's TrackConfig
           entry, and the GDB may ask for the restrictor plate engine (spec_physique_inventaire 3.3, 4.15.1). */
        const char *types[32];
        int levels[32], n = 0;
        if (strcasecmp(apps_vehicle_path(), veh_path) == 0) n = apps_upgrade_levels(types, levels, 32);
        phys_set_track(gdb_path);
        phys_set_upgrades(types, levels, n);
    }
    {
        /* The series' Drafting{} for every vehicle's wake (spec_annexes_physique 4.2). */
        const Rfm *rfm = rfm_current();
        phys_set_drafting(rfm ? rfm->draft : 0, rfm ? rfm->draft_mask : 0);
    }
    /* The game's loading screen for the cars: a picture at 0.8, then one after each car of the session's (the
       player's, then each opponent's in ai_start). */
    if (progress) loadbar_vehicles_start(1 + plan_cars);
    /* The physics takes the wheels from the car's race model (LFTIRE..RRTIRE, spec_modeles_voiture 3.6), not from
       the showroom's spinner GEN: it is brought in first, its GEN tokens of the levels its HDV is merged with (the
       vehicle's list +0x5F30: the installed levels, or a replay's code, then the track's configuration;
       spec_son 19.3). */
    {
        static SpinUpgradePick picks[32];
        const char *types[32];
        int levels[32], n = phys_veh_levels(veh_path, 0, types, levels, 32), i;
        for (i = 0; i < n; i++) {
            picks[i].type = types[i];
            picks[i].level = levels[i];
        }
        spin_race_model(veh_path, picks, n);
    }
    /* Its livery on its crew (the game makes the crew inside this car's load). */
    crew_liveries();
    if (progress) loadbar_vehicle();
    /* The rear view's target at this cockpit's size, before the opponents load (GPU memory budget). */
    cockpit_reserve_mirror();
    glview_heap_watch("loading the player's car");
    phys_load(veh_path);
    /* Its steering wheel's rotation and power steering (~Steering Per Car; steering.h). */
    steering_car();
    {
        /* The pieces of its race model that can come off, before the field copies it. */
        PhysPartModel pm;
        if (spin_part_model(0, &pm)) phys_set_part_model(&pm);
    }
    g_mass = phys_hdv("GENERAL", "Mass", 0, 1000.0f);
    {
        /* The line and GarageDepth for the player's aids (spec_aides 0, 3.5). */
        static const PhysLine line = {aid_line_get, aid_line_nearest};
        phys_set_line(track_line_count() > 0 ? &line : 0);
        g_garage_depth = sim_fmaxf(0.0f, track_gdb_value("GarageDepth", 0));
        {
            /* The multiplayer's re-simulation (netreplay.h): the session's side of the player's physics, the same for
               the server's copy of a client's car and the self-test's. */
            const Rfm *rfm = rfm_current();
            NetReplayTrack rt;
            memset(&rt, 0, sizeof(rt));
            rt.gdb_path = gdb_path;
            rt.veh_path = veh_path;
            rt.tire_wear = track_gdb_value("PlayerTireWear", 1.0f);
            rt.fuel_mult = track_gdb_value("PlayerFuelMult", 1.0f);
            rt.draft = rfm ? rfm->draft : 0;
            rt.draft_mask = rfm ? rfm->draft_mask : 0;
            rt.line = track_line_count() > 0 ? &line : 0;
            rt.query = track_feelers_game;
            netreplay_set_log(glview_log);
            netreplay_track(&rt);
        }
    }
}

/* The player's car set up for the weekend: its cameras and its driver's head, the starting view, its pit group, the
   weather's file, the results, the first session and the car's sounds. */
static void race_player_setup(const char *gdb_path, const char *veh_path) {
    load_cameras(gdb_path, veh_path);
    {
        /* The driver's head rests at the cockpit's eye: Eyepoint + the COCKPIT camera's PositionOffset. */
        const LocalCam *ck = local_cam("COCKPIT");
        float eye[3] = {0, 0, 0};
        if (ck) v3_add(eye, g_eyepoint, ck->pos);
        phys_head_setup(veh_path, eye);
    }
    g_last_follow = -2;
    g_watch = -1;
    g_cam_pending = g_cam_lead = 0;
    apply_starting_view();
    veh_value(veh_path, "PitGroup");
    if (!g_veh_value[0]) veh_value(veh_path, "Team");
    str_copy(g_pit_group, sizeof(g_pit_group), g_veh_value);
    /* Weather 4: the game writes <track>weather.txt at the track's load (spec_meteo 8); the port in its data folder. */
    if (weather_option() == 4) wfx_mode4_prepare(apps_root(), gdb_path, g_weekend.rfm);
    if (!g_rp_replay_mode) results_open();
    results_on_cross(rp_cross);
    glview_heap_watch("setting the player's car up (physics, cameras)");
    {
        /* A championship's weekend starts at the season's session (LOAD CIRCUIT, then RaceSession). */
        int first = 0, i;
        for (i = 0; g_weekend.first_kind > 0 && i < g_session_count; i++) {
            if (g_sessions[i].kind == g_weekend.first_kind) {
                first = i;
                break;
            }
        }
        start_session(first);
    }
    glview_heap_watch("starting the first session (the field's models)");
    sound_car_mode(SOUND_CAR_MONITOR);
    g_sound_gear = phys_gear();
    g_sound_gear_car = -1;
}

int race_load(const char *gdb_path, const char *veh_path, const RaceWeekend *weekend, TrackProgress progress, void *ctx) {
    /* GPU memory budget (port, glview.h): what the textures of the cars took at the game's level the last time this
       car met this field, else twice the showroom car's (its race model adds the cockpit), as hints. */
    static char hint_key[400];
    static unsigned hint_player, hint_opp;
    char key[400];
    int plan_cars = 0, plan_models, k;
    /* The pit box maps of the last track go with it, and the car's maps lent to its crew (crew_liveries). */
    spin_pitbox_release();
    memset(g_crew_lv, 0, sizeof(g_crew_lv));
    ai_weekend_begin();
    /* The kiosk's bars over the monitor open (race_kiosk_begin closes them in its session). */
    g_mon_lb = g_mon_lb_to = 0;
    /* The player's pit crew is made with its vehicle at the track's load: a new instance, hidden, off the car. */
    g_crew.shown = g_crew.served = g_crew.state = g_crew.called = g_crew.ended = 0;
    g_crew_kinds_said = 0;
    g_crew.t0 = -1.0f;
    /* The port's AI cars' crews too (~AI Pit Crews). */
    ai_crews_reset(0);
    str_copy(g_cin_gdb, sizeof(g_cin_gdb), gdb_path ? gdb_path : "");
    str_copy(g_cin_veh, sizeof(g_cin_veh), veh_path ? veh_path : "");
    plan_models = g_rp_replay_mode ? 0 : ai_field_plan(&plan_cars);
    snprintf(key, sizeof(key), "%s|%d|%d", veh_path ? veh_path : "", plan_models, plan_cars);
    if (strcmp(key, hint_key) != 0) {
        /* First meeting: the showroom's car stands for the player's race model (measured: GT ONE 57.9 MiB in the
           showroom, 64.9 in the race; 32 MiB without one), and an opponent model for 5 MiB at Opponent Detail 2
           (RallyWorld's five: 0.8 to 9.7 MiB), 3.5 times more or less for each level of detail. */
        int od = (int)settings_value("Opponent Texture Override", -1.0f);
        if (od < 0) od = (int)settings_value("Opponent Detail", 1.0f);
        hint_player = veh_path ? spin_showroom_tex_kib(veh_path) : 0;
        if (!hint_player) hint_player = 32u * 1024u;
        hint_opp = (unsigned)plan_models * 5120u;
        for (k = od; k < 2; k++) hint_opp = hint_opp * 2u / 7u;
        for (k = od; k > 2; k--) hint_opp = hint_opp * 7u / 2u;
    }
    /* The showroom's car goes first, and vitaGL gives its memory back a few frames later (frames of the port, choice ~Load
       Pauses: the game presents nothing before its scene's first picture). */
    spin_release_showroom();
    for (k = 0; k < 6 && progress && port_on(PORT_LOAD_PAUSES); k++) progress(ctx, 0.0f, "");
    glview_budget_begin(plan_models, plan_cars, hint_player, hint_opp);
    g_settle_progress = progress;
    glview_budget_settle(progress ? settle_frame : 0, ctx);
    spin_budget_models(plan_models);
    /* The sounds first (port; they were read last): the samples stay for the whole session, and read after the track
       and the cars they sat at the top of the heap, above every hole the loads had left. The heap's top then rose with
       each big file read later (the safety car's 22 MiB GMT at the first tick of a race). The tyre wall's sample
       follows the track's TDF below (sound_tdf_coll). */
    sound_tdf_coll("", "");
    sound_tdf_road("", "");
    sound_car_load(veh_path);
    sound_track_load(gdb_path);
    glview_heap_watch("before the race load's sounds, or reading them");
    glview_mem_log("before the track");
    g_active = track_load(gdb_path, progress, ctx);
    /* The game's loading screen: the scene's end, a picture at 0.8 (loadbar.h). */
    if (progress && g_active) loadbar_scene_end();
    glview_heap_watch("loading the track");
    glview_mem_log("after the track's load");
    /* The player's collision pass meets the track's free objects (spec_collisions_joueur 12); the TDF's own collision
       sounds replace the tyre wall's (spec_circuits 3.5). */
    phys_set_objects(g_active ? objects_phys() : 0);
    /* The cars' pieces knocked off become objects (spec_circuits 4.9): their instances come from the cars' models. */
    objects_set_part_source(g_active ? piece_source : 0, g_active ? piece_slot_car : 0);
    /* The track's side of the collision passes in the game's order (spec_collisions_joueur 25); the objects' own pass
       around the player's when no general pass runs. */
    phys_set_track_query(g_active ? track_feelers_game : 0);
    phys_set_objects_tick(g_active ? obj_tick_advance : 0, g_active ? obj_tick_pass : 0);
    objects_record(!g_rp_replay_mode);
    sound_tdf_coll(track_coll_sound(0), track_coll_sound(1));
    sound_tdf_road(track_road_sound(0), track_road_sound(1));
    {
        /* The scene's sounding objects (spec_son 7): the crowd's regions and the like, and the start lights' place. */
        float p[3];
        int type, k;
        for (k = 0; track_sound_object(k, &type, p); k++) {
            if (type == 100) sound_lights_at(p);
            else sound_emitter(type, p);
        }
    }
    /* The AI reads the event's PitWindow / PitStopStrategies (GDB) and the AIW's line keys from these files. */
    ai_set_track_files(gdb_path);
    /* What Autocalibrate AI Mode says goes to the chat and the message centre (spec_petits_systemes 2). */
    ai_set_learn_hook(learn_event);
    /* The AI's stops given to the port's animated crews' minimum stop (~Pit Crew Sets The Minimum Stop). */
    ai_stop_hook(crew_stop_hook);
    /* The vehicles' recorded sounds and the storms reach the replay's recorder (spec_replay 10.1, 10.6). */
    sound_set_vehicle_ask_hook(rp_vehicle_sound);
    wfx_set_storm_hook(rp_storm);
    memset(g_rp_dent, 0, sizeof(g_rp_dent));
    g_rp_wx_t = -1.0e30;
    g_rp_sky_said = 0;
    g_driving = 0;
    g_message[0] = 0;
    if (weekend) {
        g_weekend = *weekend;
    } else {
        memset(&g_weekend, 0, sizeof(g_weekend));
        g_weekend.test_day = 1;
    }
    race_length(&g_weekend);
    build_sessions(&g_weekend);
    g_grid_slot0 = g_weekend.grid_slot;
    g_weekend_m = 0;
    str_copy(g_player_veh_path, sizeof(g_player_veh_path), veh_path ? veh_path : "");
    g_temp_body = -1;
    pylon_numbers_forget();
    /* The car's drivers (spec_stands 8.11) and the compounds held for the weekend (spec_stands 8.9). */
    drivers_read(g_player_veh_path);
    g_cmp_hold[0] = g_cmp_hold[1] = g_cmp_hold[2] = g_cmp_hold[3] = -1;
    /* A new weekend: its field is drawn at its first session (Add AI and Boot then change it), no qualifying grid; a
       championship's grid is the season's (spec_championnat 13 No. 6). */
    ai_weekend_begin();
    if (weekend && weekend->grid_of_slot && weekend->grid_n > 0) ai_set_grid(weekend->grid_of_slot, weekend->grid_n);
    g_weekend.grid_of_slot = 0;
    g_weekend.grid_n = 0;
    if (g_active) {
        race_player_load(gdb_path, veh_path, progress, plan_cars);
        race_player_setup(gdb_path, veh_path);
    } else {
        sound_car_unload();
        sound_track_unload();
    }
    /* The plan's needs become the next load's hints for the same car and field. */
    if (g_active) {
        str_copy(hint_key, sizeof(hint_key), key);
        hint_player = glview_budget_need_kib(GLM_PLAYER_TEX);
        hint_opp = glview_budget_need_kib(GLM_OPP_TEX);
    }
    spin_budget_models(0);
    /* The game's last picture, at 1 (its picture let go); the port's frames after it show the same. */
    if (progress) loadbar_finish();
    if (g_active) track_textures_finish(progress, ctx);
    else spin_restore_showroom();
    glview_budget_end();
    glview_budget_settle(0, 0);
    snprintf(g_race_status, sizeof(g_race_status), "%s | %s | cams %d+%d", track_status(), phys_status(), g_vc_player.count, g_tcam_count);
    /* Force feedback: the session's start (Reset FFB Time from now). */
    if (g_active) ffb_session_start();
    return g_active;
}

const char *race_status(void) {
    return g_race_status;
}

void race_unload(void) {
    steering_reset();
    g_drone = 0;
    drone_stop();
    /* Leaving the track (Steward::Post): a championship race not over is simulated to its end first (LEAVE TRACK,
       spec_menus_seance_options 2.6), then the session is closed and the results written. */
    if (g_active && !g_rp_replay_mode && g_session_count) {
        if (race_session_is_race() && g_green && settings_is_champ() && !g_sim_done) race_finish_session();
        session_close();
        results_weekend_close();
    }
    phys_set_line(0);
    netreplay_track(0);
    pylon_numbers_forget();
    /* A session left paused gives its sounds back. */
    if (g_paused) sound_pause_car(0);
    g_paused = 0;
    if (g_rp_instant) {
        replay_instant_close();
        g_rp_instant = 0;
    }
    rp_end();
    if (g_rp_replay_mode) {
        replay_file_close();
        /* The replayed vehicles' upgrade codes end with the replay. */
        phys_set_upgrade_code(0, 0, 0);
    }
    g_rp_replay_mode = 0;
    g_rp_mapped = 0;
    spin_focus_release();
    sound_car_mode(SOUND_CAR_OFF);
    sound_car_unload();
    sound_track_unload();
    phys_set_objects(0);
    objects_set_part_source(0, 0);
    phys_set_track_query(0);
    phys_set_objects_tick(0, 0);
    /* The weekend's car models go with the track (they were kept from session to session), and before it: their
       meshes may lie in the block the track keeps for big files (track.h). */
    spin_drop_bodies();
    track_unload();
    spin_pitbox_release();
    memset(g_crew_lv, 0, sizeof(g_crew_lv));
    g_active = 0;
    g_driving = 0;
    ai_reset();
    /* Force feedback: the session left for the menus (the effects made again at zero). */
    ffb_session_end();
}

int race_active(void) {
    return g_active;
}

/* The race's start procedure (the port starts it at the player's first drive, or at the end of the reconnaissance
   laps): the field onto its grid slots, the player's car too while driven (the game's phase change places every car not
   lined up), then the lights of a standing start or the formation, "Begin Formation Lap" with Recon Timer (phase 3). */
/* The player's car put on its grid slot (multiplayer: getting in before the green, the cars being on the grid from the
   race's loading in the game; or the server's grid changing the slot of a car already there): the placing of
   race_procedure_begin below, a car the AI drives given back to the AI on its slot, waiting for the green. */
void place_on_grid(void) {
    float pos[3], yaw = 0;
    int was_ai = pl_ai();
    if (!g_driving || !track_grid(g_weekend.grid_slot, pos, &yaw)) return;
    if (was_ai) ai_drop();
    phys_place_aiw(pos, yaw, spin_front_z(0));
    crash_reset();
    g_in_pits = 0;
    g_garage4 = 0;
    g_pit_mark = 0;
    g_pit_wp = -1;
    g_worker.state = 0;
    crew_placed();
    phys_set_pit_lane(0);
    refresh_pose();
    g_eye_valid = 0;
    if (was_ai && ai_player_take(g_pit_state, g_pl_approach, 0, g_clock, 1)) {
        ai_player_lap(g_lap, -1.0f);
        ai_player_to_slot();
        refresh_pose();
        ai_note("aitoggle: placed on the grid, still the AI's");
    }
}

void race_procedure_begin(void) {
    float pos[3], yaw = 0;
    /* The AI driving the player's car keeps it: the game's phase change places every car with its type kept and its
       AI's state 0. The port gives the full model back first (the field's start makes the session's bots again,
       ai_start, from the player's car as it is), places it, then the AI takes it again, waiting on its slot for the
       green (state 0); no message, no reset of the force feedback (the type never changed). */
    int was_ai = pl_ai();
    if (was_ai) ai_drop();
    start_field(1);
    if (g_driving && track_grid(g_weekend.grid_slot, pos, &yaw)) {
        phys_place_aiw(pos, yaw, spin_front_z(0));
        crash_reset();
        g_in_pits = 0;
        /* Placed on its slot: the stop's state 0, the lane worker of the getting in hidden. */
        g_garage4 = 0;
        g_pit_mark = 0;
        g_pit_wp = -1;
        g_worker.state = 0;
        crew_placed();
        phys_set_pit_lane(0);
        refresh_pose();
        g_eye_valid = 0;
    }
    if (was_ai && g_driving && ai_player_take(g_pit_state, g_pl_approach, 0, g_clock, 1)) {
        ai_player_lap(g_lap, -1.0f);
        ai_player_to_slot();
        refresh_pose();
        ai_note("aitoggle: placed for the start, still the AI's");
    }
    g_race_started = 1;
    g_formation_t0 = g_clock;
    g_still_since = g_roll_green = -1.0f;
    if (walkthrough()) {
        /* Phase 2 first (spec_mods_seuls 5): its end goes on below (procedure_go). */
        g_walk_on = 1;
        g_walk_cam = 0;
        g_walk_t0 = g_clock;
        g_walk_end = g_clock + 300.0f;
        ai_note("phase 2: the pre-race presentation");
        return;
    }
    procedure_go();
}

/* The procedure after phase 2 (or without it): the formation (phase 3) or the lights (phase 4), the hostesses taken
   away (phase above 2). */
void procedure_go(void) {
    /* The change of phase: the steward's +229 down; the first frame of the formation or of the lights gives the
       starting view back (start_update, phase2_view). */
    g_walk_cam = 0;
    girls_remove();
    g_formation_t0 = g_clock;
    g_still_since = g_roll_green = -1.0f;
    if (g_start_mode == START_STANDING) {
        /* A client waits for the server's launch (net_follow). */
        if (g_net_mode != 2 || (g_nc_on && g_nc.lights_t0 >= 0)) start_lights();
    } else {
        /* Formation: FormationSpeedKPH and RollingStartLoc. */
        int loc = (int)scoring("RollingStartLoc", 0);
        g_form_vf = formation_vf();
        ai_form_begin(g_start_mode == START_FORMATION ? 1 : 2, g_form_vf, race_pit_vp(), loc, g_weekend.grid_slot,
                      g_clock);
        phase_engines();
        if (settings_value("Recon Timer", 1.0f) > 0.5f) say(lang_tr("Begin Formation Lap"));
    }
}

/* The player's car reset with the first argument 0 (the return to the monitor, and the getting in): its message class
   1, sub-type 8, kept by the replay with the reset's clock as its payload, is handled at once by the frame's pass over
   the messages, as a replay reads it back: the body's full repair (type 2: every vertex at its rest place), its hull
   with it, in each list that holds an operation, and the HUD's eight places at 0 (spec_deformation 5). */
void body_reset(const char *why) {
    char line[200];
    int before = phys_dent_off();
    if (rp_rec_live() && rp_rec_slot(0) >= 0) replay_body_reset(g_clock, rp_rec_slot(0));
    phys_dent_clock(g_clock);
    phys_body_reset();
    /* Its operation to the drawing's queue now (dents_frame draws it from the next frame), the steps' way. */
    dents_take();
    memset(g_zone_dent, 0, sizeof(g_zone_dent));
    snprintf(line, sizeof(line), "body reset (%s; class 1, 8) at %.2f s: %d vertices of the hull off their rest places before, %d after", why,
             (double)g_clock, before, phys_dent_off());
    glview_log(line);
}

void race_start_drive(void) {
    if (g_active && (g_rp_replay_mode || g_no_player)) return;
    /* The port's start when every driver is ready (~MP Ready Start): DRIVE before its outcome says Ready, the driver left
       at the monitor until every ready driver gets in at once (net_ready.c). */
    if (g_active && g_net_mode && !g_driving && net_ready_hold_drive()) return;
    /* A client gets in once its own car's garage has come from the server, the car placed there first (the game loads
       the player's car with its own record, spec_multijoueur 8.10; net_drive_waits_garage). */
    if (g_active && g_net_mode && !g_driving && net_drive_waits_garage()) return;
    if (g_active) {
        /* Getting in ends an instant replay still playing at the monitor (Auto Monitor Replay's, the tape delay): the
           camera of its start back, no bars. */
        if (g_rp_instant) {
            rp_instant_end();
            glview_log("replay: the monitor's instant replay ended by getting in");
        }
        /* Getting in prepares the car again: its message of the reset, the body's full repair (a car already reset at
           the monitor keeps its rest; a list without an operation takes none). */
        body_reset("getting in");
        g_driving = 1;
        g_seat[0] = sim_fmaxf(-SEAT_BOUND, sim_fminf(SEAT_BOUND, settings_value("Seat Adjustment Aft", 0)));
        g_seat[1] = sim_fmaxf(-SEAT_BOUND, sim_fminf(SEAT_BOUND, settings_value("Seat Adjustment Up", 0)));
        g_mir_adj[0] = sim_fmaxf(-SEAT_BOUND, sim_fminf(SEAT_BOUND, settings_value("Mirror Adjustment Horizontal", 0)));
        g_mir_adj[1] = sim_fmaxf(-SEAT_BOUND, sim_fminf(SEAT_BOUND, settings_value("Mirror Adjustment Vertical", 0)));
        g_simlog_step = 0;
        /* Force feedback: the passage to real time (devices enumerated again after a change of its options). */
        ffb_session_drive();
        if (replay_recording() && !g_rp_said) {
            /* Once per session, getting in: the key of the Instant Replay command (spec_replay 5.1). */
            char key[48], line[96];
            controls_binding_text(CTL_INSTANT_REPLAY, key, sizeof(key));
            snprintf(line, sizeof(line), "%s %s", lang_tr("Instant Replay:"), lang_tr(key));
            say(line);
            g_rp_said = 1;
        }
        apply_starting_view();
        {
            /* Getting in: in the lane the worker holds the car (state 1); then his place. */
            g_worker.state = g_in_pits ? 1 : 0;
            g_worker.clock = 0;
            worker_place();
        }
        g_eye_valid = 0;
        g_sound_start = 1;
        sound_car_mode(SOUND_CAR_DRIVING);
        /* Getting in, the game builds the waypoints' speed profile again for the player's vehicle (reference mode):
           Brake Help reads it (spec_aides 4.1), with the car as it now is (setup, fuel, tyres). */
        ai_brake_help_build();
        /* The monitor watches the garage. Driving a race moves the field onto its grid slots, then the lights.
           Leaving the car (escape, reset) reloads only the player: the field is not recalled. A race with reconnaissance
           laps keeps the player's car in its garage: the procedure starts at their end (recon_step). */
        {
            /* AI Controls Driver (PLR [ DRIVER ], a bit per driver of the car, 2 by default) and Starting Driver: the
               starting driver's bit set, the AI drives the car from the moment it is prepared (only its type changes,
               no message, no reset of the force feedback, no reset of its AI: the placement's state 0 becomes the
               race's 6 where the car stands). The game prepares the car when the player gets in, before the start's
               procedure places it (a race: on its slot, waiting, below). */
            int drv = (int)settings_value("Starting Driver", 0.0f), bits = (int)settings_value("AI Controls Driver", 2.0f);
            /* The starting driver at the wheel (a number past the car's drivers keeps the first, port's reading), the
               menu's DRIVER line on him. */
            g_driver_cur = drv >= 0 && drv < g_driver_n ? drv : 0;
            g_pl[PL_DRIVER].option = g_pl[PL_DRIVER].posed = g_driver_cur;
            /* (A multiplayer client only with the server's Allow AI Toggle, as the command, spec_multijoueur 8.7.) */
            if (drv >= 0 && drv < 31 && ((bits >> drv) & 1) && !pl_ai() && net_ai_toggle_ok() &&
                ai_player_take(g_pit_state, g_pl_approach, 0, g_clock, 0))
                ai_player_lap(g_lap, -1.0f);
            /* Getting in: a car the AI drives starts with the AI's own starter (its engine stopped in the garage cranks
               StarterTiming, sounds 52 then 53). */
            if (pl_ai()) ai_player_starter();
            /* Then, outside a race's phases 2 to 4 (with the starter above), a car the player drives in the pit lane
               without a pit limiter is told the lane's limit (say_pit_speed_limit). */
            {
                int ph = game_phase();
                if (!(race_session_is_race() && ph >= 2 && ph <= 4) && g_in_pits && !pl_ai() && !phys_has_speed_limiter())
                    say_pit_speed_limit();
            }
        }
        if (race_session_is_race() && g_recon != 1 && g_recon != 2) {
            /* In multiplayer the start runs on the session's clock whoever is in his car (net_host_rule, net_follow):
               getting in before the green puts the car on its grid slot, the cars being on the grid from the race's
               loading in the game (the phase change's placings). */
            if (!g_net_mode) {
                if (!g_race_started) race_procedure_begin();
            } else if (!g_green) {
                place_on_grid();
            }
        }
    }
}

/* Back to the monitor (spec_menus_seance_options 2.9): the car is reloaded (repaired, refuelled, fresh tyres) in the
   garage; in a race after the green that is retiring; in a race before the green the session is closed (results,
   replay) and the race starts again (the game's further condition is not identified: not tested). */
void race_stop_drive(void) {
    g_exit_menu = 0;
    g_mon_t0 = -1.0f;
    /* With reconnaissance laps the race is not started again (the game reads Reconnaissance): the car goes back to its
       garage, the session goes on. */
    if (g_active && !g_rp_replay_mode && race_session_is_race() && g_race_started && !g_green && !g_recon && !g_net_mode) {
        snprintf(g_restart_note, sizeof(g_restart_note), "monitor before the green at %.1f s", g_clock);
        restart_race();
        return;
    }
    if (g_active && race_session_is_race() && g_green && !g_done) take_flag("Retired");
    /* Back at the monitor the delayed vehicles' graphics are loaded. */
    delayed_graphics_load("back at the monitor");
    /* Back in the garage from the track: a pit stop in the results. */
    if (g_active && g_driving && g_left_garage) results_pit(0);
    g_driving = 0;
    g_eye_valid = 0;
    g_view_valid = 0;
    sound_car_mode(SOUND_CAR_MONITOR);
    if (g_active) {
        /* The car reloaded in its garage (to_start), its body repaired by the reset's message (body_reset): back at the
           monitor the car is whole, as the real game shows it. */
        to_start();
        body_reset("back to the monitor");
        /* Every voice and stream stopped (a skid, a scrape, the spotter's phrase); then only what the cars still ask
           sounds. */
        sound_stop_all();
        g_lap_start = -1.0f;
        /* Auto Monitor Replay (spec_replay 11): an instant replay of the last seconds at the monitor. */
        if (!g_rp_replay_mode && settings_value("Auto Monitor Replay", 1) > 0.5f) g_rp_monitor_req = 1;
    }
}

int race_driving(void) {
    return g_driving;
}

/* Non-race sessions open at 30 s and take the chequered flag at 30 s + their length; each car then finishes at
   its next line crossing. A timed race runs its length from the green. */
void session_clock(float dt) {
    const Session *s = session();
    g_clock += dt;
    g_cin_dt = dt;
    /* A test day is green from the start and never ends; practice, qualifying and warm-up go green at 30 s and end at
       30 s + their length, without a message either time (spec_seances 3.2). A race's session ends with its first flag
       (phase 8), an AI car's too. */
    if (s->kind != SES_RACE) {
        if (!g_green && (s->kind == SES_TEST || g_clock >= GREEN_DELAY)) go_green();
        if (!g_over && s->kind != SES_TEST && s->seconds > 0 && g_clock >= GREEN_DELAY + s->seconds) g_over = 1;
    } else if (!g_over && ai_checkered()) {
        g_over = 1;
    }
    /* The winner's flag starts the classification (the first flag of a race). */
    if (s->kind == SES_RACE && !g_cls_seen && (g_checkered || ai_checkered())) {
        g_cls_seen = 1;
        ov_post(18);
    }
    ov_laps();
    ov_step(dt);
    gap_poll();
    if (g_message_time > 0) g_message_time -= dt;
}

/* The pit exit's light (spec_drapeaux_joueur 3.13), whatever Flag Rules: a test day open; practice, qualifying and
   warm-up red until the green and again once the session is over; a race red until, after the green, every car stands
   in the pit lane, or 2.5 + 0.4 N s have passed (N the session's cars) and a car has a lap or is past the first sector
   line in a lap it opened; it then stays open. The port has no reconnaissance laps (their own opening of the light,
   Reconnaissance 0 by default, spec_formation 3.2). */
int pit_exit_open(void) {
    const Session *s;
    if (!g_active || !g_session_count) return 1;
    s = session();
    if (s->kind == SES_TEST) return 1;
    if (s->kind != SES_RACE) return g_green && !g_over;
    /* The reconnaissance laps: open from their start until Recon Pit Open seconds later (phase 1). */
    if (g_recon == 2) return g_clock <= g_recon_t0 + recon_option("Recon Pit Open", 300.0f);
    return g_exit_green;
}

void exit_light_step(void) {
    int i, n = ai_count(), cars = 1, lane = g_in_pits || !g_driving, run;
    AiScore me;
    if (!race_session_is_race() || g_exit_green || !g_green) return;
    player_score(&me);
    run = g_lap > 0 || (me.mark != 0 && me.tsec != 0);
    for (i = 0; i < n; i++) {
        AiScore c;
        int laps = 0;
        float best, prog, spd;
        if (!ai_present(i)) continue;
        cars++;
        ai_timing(i, &laps, &best, &prog, &spd);
        ai_score(i, &c);
        if (laps > 0 || (c.mark != 0 && c.tsec != 0)) run = 1;
        if (!ai_in_lane(i)) lane = 0;
    }
    if (lane || (g_clock >= g_green_time + 2.5f + 0.4f * (float)cars && run)) g_exit_green = 1;
}

/* "Time Remaining: h:mm:ss" (spec_seances 4.6): a timed race at the green (phases 5 to 7), r the seconds left rounded;
   at 60, 300, 600 and 1800 s, and at each multiple of Race Timer (PLR, seconds, 0 off; 3600 in the player's file, the
   key's own default not read: M), posted again at each frame of that second (level 3). */
void time_remaining(void) {
    const Session *s;
    static int said = -1;
    int r, rt, ph;
    char text[48];
    if (!g_session_count || !race_session_is_race()) return;
    s = session();
    ph = game_phase();
    if (s->seconds <= 0 || !g_green || ph < 5 || ph > 7) return;
    r = (int)(CLK24(g_green_time + s->seconds - g_clock) + 0.5f);
    rt = (int)settings_value("Race Timer", 3600);
    if (r < 0 || !(r == 60 || r == 300 || r == 600 || r == 1800 || (rt > 0 && r % rt == 0))) return;
    snprintf(text, sizeof(text), "%s %d:%02d:%02d", lang_tr("Time Remaining:"), r / 3600, r / 60 % 60, r % 60);
    hud_message(text, 3);
    if (r != said) {
        int n = snprintf(g_msg_notes + g_msg_notes_len, sizeof(g_msg_notes) - (size_t)g_msg_notes_len, "msg: %s (t %.2f s)\n", text, g_clock);
        if (n > 0 && g_msg_notes_len + n < (int)sizeof(g_msg_notes)) g_msg_notes_len += n;
        else g_msg_notes[g_msg_notes_len] = 0;
        said = r;
    }
}

/* The AI form drift reads each car's place in the same order as the monitor. */
static void push_field_order(void) {
    RaceStanding st[race_field_n()];
    int cars = ai_count(), place[cars > 0 ? cars : 1];
    int n = race_standings(st, race_field_n()), i;
    memset(place, 0, sizeof(place));
    for (i = 0; i < n; i++) {
        if (st[i].ai >= 0 && st[i].ai < cars) place[st[i].ai] = i + 1;
    }
    ai_set_order(race_session_is_race(), place, cars, n);
}

/* Lights, race length and the flag, as the AI needs them. */
void push_race_control(void) {
    AiRace r;
    const Session *s = session();
    r.race = race_session_is_race();
    r.lights_t0 = (!g_green && g_lights_t0 >= 0) ? g_lights_t0 : -1.0f;
    r.laps = r.race ? laps_total() : 0;
    r.end_clock = (r.race && s->seconds > 0 && g_green) ? g_green_time + s->seconds : -1.0f;
    r.checkered = g_checkered;
    r.player_grid = r.race ? g_weekend.grid_slot : -1;
    r.qualifying = g_session_count > 0 && s->kind == SES_QUALIFY;
    r.kind = g_session_count > 0 ? s->kind : SES_TEST;
    if (!r.race) r.laps = s->laps;
    r.t_start = r.race ? (g_green ? g_green_time : -1.0f) : GREEN_DELAY;
    r.t_end = r.race ? r.end_clock : (s->seconds > 0 ? GREEN_DELAY + s->seconds : -1.0f);
    r.non_leader_laps = (int)scoring("TimedRaceNonLeaderLaps", 2);
    r.player_laps = g_lap;
    r.flag_rules = flag_rules();
    r.phase = game_phase();
    r.form_type = !r.race ? 0 : g_start_mode == START_FORMATION ? 1 : g_start_mode == START_ROLLING || g_start_mode == START_FAST_ROLLING ? 2 : 0;
    r.player_status = g_finish_status;
    /* The player's car's stop and fuel for the AI cars of its pit (the game walks every car, the player's included). */
    r.player_stop = stop_state();
    r.player_fuel = phys_fuel();
    r.player_in_pits = g_in_pits;
    ai_set_race(&r);
}
/* The field runs on the session clock, including while the player watches from the garage. The player's car is given
   while he drives, the pit lane and his garage included (the game's pack and lane register see him there, spec_peloton2
   9; push_race_control tells the AI he is in the pits); a car at the monitor is not. */
void step_field(float dt) {
    const float *who = g_driving ? g_pos : 0;
    push_field_order();
    push_race_control();
    {
        float x[3];
        if (g_driving) player_place(x);
        ai_player_timing(g_driving ? g_pos : 0, g_driving ? x : 0, g_driving ? g_trig_step : 0);
    }
    /* The time of the field's dents (spec_deformation: the body orders its operations by it). */
    phys_dent_clock(g_clock);
    ai_update(dt, race_session_is_race() ? g_green : 1, race_pit_vp(), g_clock, who, who ? phys_speed() : 0, pit_exit_open());
    /* Every car's operations of the step: the replay's messages, the drawing's (dents_frame). */
    dents_take();
    /* ~Standing Water: the water the wheels of the step threw out leaves their ponds (every car's steps done: no worker
       runs, and no pass of this step read the change). */
    if (water_present()) {
        uint64_t t0 = prof_now();
        int n = water_dry_apply();
        if (n > 0) water_cost_add(WATER_COST_DRY, prof_now() - t0, (unsigned)n);
        t0 = prof_now();
        n = water_eject_apply();
        water_cost_add(WATER_COST_WHEELS, prof_now() - t0, (unsigned)n);
    }
}

/* The glance angles (spec_reglages C.2), every update. On the nosecam, cockpit and TV cockpit the targets are
   pitch = Look Up/Down Angle x (Up - Down), heading = Exaggerate Yaw x Y + Glance Angle x (Right - Left) +
   Lookahead Angle x s, roll = Leanahead Angle x s + Look Roll Angle x (Roll Right - Roll Left), s the watched car's
   steering (-1 left .. 1 right); 0 on the other cameras. Each angle moves toward its target at Glance Rate rad/s at
   most, without a spring. Y: the slip angle b of the car's velocity (to the left of the nose +) as a tent, b up
   to 10 degrees, back to 0 at 180, faded out under 10 m/s. */
void glance_step(float dt) {
    int cam = view_cam(), k;
    float tgt[3] = {0, 0, 0}, rate = settings_value("Glance Rate", 7.0f) * dt;
    if (g_camera != CAM_TRACKSIDE && (cam == CAM_NOSE || cam == CAM_COCKPIT || cam == CAM_TV_COCKPIT)) {
        float s = g_follow_ai >= 0 ? car_ai_steer_input(g_follow_ai) : (g_driving ? g_steer_input : 0);
        float e = settings_value("Exaggerate Yaw", 0.2f), pos[3], rot[9], vel[3];
        s = sim_fmaxf(-1.0f, sim_fminf(1.0f, s));
        tgt[0] = settings_value("Look Up/Down Angle", 0.4f) * (g_look_cmd[2] - g_look_cmd[3]);
        tgt[1] = settings_value("Glance Angle", 0.75f) * (g_look_cmd[1] - g_look_cmd[0]) + settings_value("Lookahead Angle", 0) * s;
        tgt[2] = settings_value("Leanahead Angle", 0) * s + settings_value("Look Roll Angle", 0.75f) * (g_look_cmd[5] - g_look_cmd[4]);
        if (e != 0 && (g_follow_ai >= 0 ? car_ai_rival(g_follow_ai, pos, rot, vel) : (phys_body(pos, rot, vel), 1))) {
            float ux = vel[0] * rot[0] + vel[1] * rot[1] + vel[2] * rot[2];
            float uz = vel[0] * rot[6] + vel[1] * rot[7] + vel[2] * rot[8];
            float b = sim_atan2f(ux, -uz), g, vh = sqrtf(ux * ux + uz * uz);
            if (b > 0.175f) g = (3.14159265f - b) * 0.0589902f;
            else if (b < -0.175f) g = (-3.14159265f - b) * 0.0589902f;
            else g = b;
            tgt[1] += e * g * sim_fminf(1.0f, vh / 10.0f);
        }
    }
    for (k = 0; k < 3; k++) g_glance[k] += sim_fmaxf(-rate, sim_fminf(rate, tgt[k] - g_glance[k]));
}
