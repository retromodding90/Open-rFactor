/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The menus' input on the widgets: a click (apps_click), the profile's buttons, the pages' buttons (apps_button),
   the widgets' states, a drag, and the game's mouse (port choice ~Touch Gestures off; spec_pc_video 9.8). */

#include "apps.h"

#include "apps_internal.h"
#include "career.h"
#include "common.h"
#include "content.h"
#include "controls.h"
#include "display.h"
#include "ffb.h"
#include "garage.h"
#include "glview.h"
#include "lang.h"
#include "menumouse.h"
#include "movie.h"
#include "net.h"
#include "profile.h"
#include "race.h"
#include "replay.h"
#include "rfm.h"
#include "settings.h"
#include "textinput.h"
#include "ui.h"

#include <ctype.h>
#include <math.h>
#include <string.h>
#include <strings.h>

static int g_drag_scroll;
static int g_drag_y;
/* Where the finger went down on a list (apps_drag): 0 its lines (they follow the finger), 1 its bar (the bar follows the
   finger, as a tap there), 2 an arrow of its bar (nothing more than the tap's line). */
static int g_drag_bar;

/* ---- input ---- */

static void upgrade_action(int action) {
    const CatalogItem *car = content_selected_vehicle(g_cat);
    const VehicleDeal *deal = deal_for(car);
    if (!deal || g_upgrade_level < 0) {
        return;
    }
    if (g_upgrade_type == UP_PKG) {
        career_package_action(&g_career, deal, &g_upgrades, action, g_upgrade_level);
        return;
    }
    if (g_upgrade_type < 0) return;
    if (action == 0) {
        career_buy_upgrade(&g_career, deal, &g_upgrades, g_upgrade_type, g_upgrade_level, g_msg, sizeof(g_msg));
    } else if (action == 1) {
        career_sell_upgrade(&g_career, deal, &g_upgrades, g_upgrade_type, g_upgrade_level, g_msg, sizeof(g_msg));
    } else {
        career_install_upgrade(&g_career, deal, &g_upgrades, g_upgrade_type, g_upgrade_level, g_msg, sizeof(g_msg));
    }
}

/* The career's buttons: the vehicle bought or sold, an upgrade bought, sold or installed. 0: not one of them. */
static int career_click(const char *k, const CatalogItem *car) {
    if (str_eq(k, "APP_BUTTON_CAREER_BUYVEHICLE")) {
        if (deal_for(car)) {
            career_buy_vehicle(&g_career, deal_for(car), g_msg, sizeof(g_msg));
            g_career_gen++;
        }
        return 1;
    }
    if (str_eq(k, "APP_BUTTON_CAREER_SELLVEHICLE")) {
        const OwnedVehicle *owned = car ? career_owned(&g_career, car->path) : 0;
        /* A vehicle raced in a season not abandoned: the warning page, the sale waits for its OK. */
        if (owned && career_seasons_using(&g_career, owned->file) > 0) {
            nav_open("CAREER_VEHICLE_IN_ACTIVE_SEASON");
            return -1;
        }
        if (deal_for(car)) {
            refresh_upgrades();
            career_sell_vehicle(&g_career, deal_for(car), &g_upgrades, g_msg, sizeof(g_msg));
            g_career_gen++;
            if (g_cat->only_owned) {
                refilter();
            }
        }
        return 1;
    }
    if (str_eq(k, "APP_BUTTON_CAREER_BUYUPGRADE")) {
        upgrade_action(0);
        g_career_gen++;
        return 1;
    }
    if (str_eq(k, "APP_BUTTON_CAREER_SELLUPGRADE")) {
        upgrade_action(1);
        g_career_gen++;
        return 1;
    }
    if (str_eq(k, "APP_BUTTON_CAREER_INSTALLUPGRADE")) {
        upgrade_action(2);
        g_career_gen++;
        return 1;
    }
    return 0;
}

/* LOAD CIRCUIT: a vehicle the player may not drive is refused; a championship loads its season's current race;
   otherwise the possible opponents are listed first, none opening NO_OPPONENTS. */
static int circuit_select_click(const CatalogItem *car) {
    if (!car) {
        str_copy(g_msg, sizeof(g_msg), "No vehicle selected");
        return 1;
    }
    if (!vehicle_allowed(car)) {
        str_copy(g_msg, sizeof(g_msg), lang_tr("You are not allowed to drive the current vehicle"));
        return 1;
    }
    /* In game mode 5 (CREATE, spec_multijoueur 3.4) the circuit chosen leads to the rules page, whose LOAD CIRCUIT
       loads it and opens the server (mp_button). */
    if (g_game_mode == GAME_MODE_MULTIPLAYER) {
        if (!content_selected_track(g_cat)) {
            str_copy(g_msg, sizeof(g_msg), "No circuit selected");
            return 1;
        }
        nav_open("MPRULESSETTINGS");
        return -1;
    }
    /* With a G27, the game's devices made again first. */
    ffb_start_button();
    if (g_game_mode == GAME_MODE_CHAMPIONSHIP) {
        season_prepare();
    } else {
        pool_fill();
        if (g_pool_count == 0) {
            nav_open("NO_OPPONENTS");
            return -1;
        }
    }
    if (content_selected_track(g_cat)) {
        plr_scene(content_selected_track(g_cat));
        g_request = APPS_REQ_LOAD_TRACK;
    } else {
        str_copy(g_msg, sizeof(g_msg), "No circuit selected");
    }
    return 1;
}

int apps_click(const Gizmo *g, int w, int h, int x, int y) {
    ListKind kind = list_kind(g->kind);
    const char *k = g->kind;
    const CatalogItem *car = content_selected_vehicle(g_cat);
    int done;
    if (kind != LIST_NONE) {
        return list_click(kind, g, w, h, x, y);
    }
    if (is_spinner(k)) {
        return spinner_click(g, w, h, x, y);
    }
    if (is_slider(k)) {
        /* The finger: a press then at once its release, the garage's slider giving its value (the touch has no release
           of its own; a drag follows with apps_drag). */
        int r = slider_press(g, x, y);
        if (garage_is_slider(k)) slider_release(g);
        return r;
    }
    if (is_check(k)) {
        if (!check_locked(k)) {
            settings_step(settings_find(k), 1);
        }
        return 1;
    }
    if (strncmp(k, "APP_PICTURE_", 12) == 0 || str_eq(k, "APP_ANIMATION_CREDITS") || str_eq(k, "APP_SELBOX_HELMETDESCRIPTION")) {
        return 0;
    }
    if (str_eq(k, "APP_BUTTON_RF_TIMELINE") || str_eq(k, "APP_BUTTON_RF_TIMELINE_POINTER")) {
        /* The release on the timeline places the time. */
        if (replay_file_active()) studio_place(g, w, x);
        return 1;
    }
    press(g, 2);
    done = career_click(k, car);
    if (done != 0) return done;
    if (str_eq(k, "APP_TOGGLESHOWONLYOWNED")) {
        g_cat->only_owned = !g_cat->only_owned;
        refilter();
        return 1;
    }
    if (str_eq(k, "APP_TOGGLEAUTOSCROLLCHATBOX")) {
        g_chat_auto = !g_chat_auto;
        return 1;
    }
    if (str_eq(k, "APP_BUTTON_FULLSCREENBINK")) {
        /* The button of a full-screen video (spec_pc_video 9.15): MovieDir + its Caption1, played over the interface
           whatever Play Movies; nothing when the file is not there. No installed page has one. */
        if (g->caption[0]) movie_play_dir(g->caption, 0);
        return 1;
    }
    if (str_eq(k, "APP_BUTTON_CIRCUITSELECT")) return circuit_select_click(car);
    if (str_eq(k, "APP_BUTTON_TOREALTIME")) {
        apps_test_drive();
        return 1;
    }
    if (str_eq(k, "APP_TOGGLERELEVANTSETUPS")) {
        int on = !garage_relevant_only();
        garage_set_relevant_only(on);
        settings_put("Relevant Setups Only", (float)on);
        g_refill[LIST_SETUP_FILES] = 1;
        return 1;
    }
    if (str_eq(k, "APP_BUTTON_NEXTSESSION")) {
        if (!race_next_session()) str_copy(g_msg, sizeof(g_msg), "No more sessions");
        return 1;
    }
    if (str_eq(k, "APP_BUTTON_FINISHSESSION")) {
        race_finish_session();
        return 1;
    }
    if (str_eq(k, "APP_BUTTON_LOADCONTROLLER")) {
        /* Load, a button without OSC actions: the preset chosen is read over the profile's controller file. A file not
           found loads nothing and says nothing, as in the game (the log says why: controls.c). */
        controls_preset_load();
        return 1;
    }
    /* The session's buttons (no OSC actions: pressed as the page's own). */
    if (session_button(k)) return 1;
    if (garage_click(k)) {
        /* Load, Assign, Defaults ("Factory Defaults Loaded" in the message line). */
        const char *m = garage_take_message();
        if (m[0]) str_copy(g_msg, sizeof(g_msg), m);
        g_refill[LIST_SETUP_FILES] = 1;
        return 1;
    }
    return 0;
}

/* Profile buttons (spec_menus_avant_piste 3.2, 3.3): Accept of PROFILE ADD and FIRST_PROFILE_PAGE creates the profile
   typed, Accept of R_FACTOR_DELETE_PROFILE deletes the current one (M). 1 when the button was one of them, -1 when its
   OSC actions are to be skipped. */
static int profile_button(const char *kind) {
    if (str_eq(kind, "APP_UNIQUE_BUTTON_ADDPROFILE") || str_eq(kind, "APP_BUTTON_ADDPROFILE")) {
        const Rfm *rfm = current_rfm();
        char name[TEXTINPUT_LEN], helmet[128], nat[128];
        int first = !g_player_name[0], r;
        str_copy(name, sizeof(name), textinput_text("TEXTINPUT_NEWPROFILENAME"));
        if (!name[0]) return -1;
        str_copy(helmet, sizeof(helmet), settings_string("Helmet", ""));
        str_copy(nat, sizeof(nat), settings_string("Nationality", ""));
        /* The career in use is saved before the player changes (spec_reglages E.3). */
        if (g_career.path[0]) career_save(&g_career);
        r = profile_create(g_game_root, name, textinput_text("TEXTINPUT_BIRTHDATE"), textinput_text("TEXTINPUT_LOCATION"), rfm ? rfm->file : "");
        if (r == PROFILE_EXISTS) {
            /* The name is taken (compared without case). */
            str_copy(g_msg, sizeof(g_msg), lang_tr("Profile already exists"));
            nav_open("PROFILE EXISTS PAGE");
            return -1;
        }
        if (r != PROFILE_CREATED) {
            str_copy(g_msg, sizeof(g_msg), "Profile could not be created");
            return -1;
        }
        /* Its controller file: Basic Controls from the controllers plugged in, a G25's or a G27's own. */
        {
            char line[200];
            if (controls_new_profile(g_game_root, name, line, sizeof(line))) glview_log(line);
        }
        load_profile(name);
        /* The presets written again for the new profile, DISPLAY made Ultra unless Custom. */
        settings_new_profile_presets(display_keys()->obj_detail, display_keys()->tex_detail);
        if (first) {
            /* The first start's spinners chose them before the profile existed. */
            if (helmet[0]) settings_set_string("Helmet", helmet);
            if (nat[0]) settings_set_string("Nationality", nat);
        }
        return 1;
    }
    if (str_eq(kind, "APP_BUTTON_DELETEPROFILE")) {
        char name[64];
        str_copy(name, sizeof(name), g_player_name);
        if (!name[0]) return 1;
        /* Its files go: nothing of it is saved again. */
        career_close(&g_career);
        memset(&g_career, 0, sizeof(g_career));
        profile_delete(g_game_root, name);
        if (profile_count() > 0) {
            load_profile(profile_name(0));
            return 1;
        }
        load_profile("");
        if (nav_open("FIRST_PROFILE_PAGE")) nav_root();
        return -1;
    }
    return 0;
}

int apps_button(const char *kind) {
    const Rfm *rfm = current_rfm();
    const RfmSeason *rs = rfm && g_season >= 0 && g_season < rfm->season_count ? &rfm->seasons[g_season] : 0;
    int r;
    if (session_button(kind)) return 0;
    r = mp_button(kind);
    if (r) return r < 0 ? -1 : 0;
    /* Save and Delete of the setups page, before their OSC page. */
    if (garage_button(kind) < 0) return -1;
    r = replay_button(kind);
    if (r) return r < 0 ? -1 : 0;
    if (str_eq(kind, "APP_BUTTON_ADDCONTROLLER")) {
        /* Ok of NAME CONTROLLER: a new file, else "Controller file already exists" and the dialog stays (its CONTROLLER
           EXISTS PAGE is not in UI.OSC). */
        r = controls_preset_save(textinput_text("TEXTINPUT_NEWCONTROLLERNAME"));
        if (r == 0) str_copy(g_msg, sizeof(g_msg), lang_tr("Controller file already exists"));
        return r > 0 ? 0 : -1;
    }
    r = profile_button(kind);
    if (r) return r < 0 ? -1 : 0;
    if (str_eq(kind, "APP_BUTTON_CAREER_SELLVEHICLEFORCE")) {
        /* CAREER_VEHICLE_IN_ACTIVE_SEASON's OK: every season not over whose player drives the vehicle is removed from
           the career, then the vehicle is sold. */
        const CatalogItem *car = content_selected_vehicle(g_cat);
        const OwnedVehicle *owned = car ? career_owned(&g_career, car->path) : 0;
        if (owned && deal_for(car)) {
            career_remove_seasons_using(&g_career, owned->file);
            refresh_upgrades();
            career_sell_vehicle(&g_career, deal_for(car), &g_upgrades, g_msg, sizeof(g_msg));
            g_career_gen++;
            if (g_cat->only_owned) refilter();
        }
        return 0;
    }
    if (str_eq(kind, "APP_BUTTON_CH_RESUMESEASON")) {
        /* NEXT RACE: the current race prepared; CAREER_NEXT_RACE shows its track. */
        season_prepare();
        return 0;
    }
    if (!rs) return 0;
    if (str_eq(kind, "APP_BUTTON_CH_SELECTSEASONCREATE")) {
        /* Create: no owned vehicle the season takes, or a season of that name running, opens its warning. */
        season_vehicles_update();
        if (g_season_car_count == 0) {
            nav_open("CAREER_NO_VEHICLE_FOR_SEASON");
            return -1;
        }
        if (career_season_index(&g_career, rs->name, 2) >= 0) {
            nav_open("CAREER_OVERWRITE_SEASON_WARNING");
            return -1;
        }
        return 0;
    }
    if (str_eq(kind, "APP_BUTTON_CH_SELECTVEHICLE")) {
        /* CONTINUE keeps the season's vehicle (M). */
        int k = season_vehicle_pick();
        if (k < 0) return -1;
        g_season_vehicle = g_career.vehicles[g_season_car_index[k]].id;
        return 0;
    }
    if (str_eq(kind, "APP_BUTTON_CH_NEWSEASON")) {
        /* CREATE SEASON: the season with the vehicle CONTINUE kept, the entry fee debited (spec_reglages E.3). */
        const OwnedVehicle *owned = 0;
        int i;
        for (i = 0; i < g_career.vehicle_count && !owned; i++) {
            if (g_career.vehicles[i].id == g_season_vehicle) owned = &g_career.vehicles[i];
        }
        if (!owned) {
            int k = season_vehicle_pick();
            if (k >= 0) owned = &g_career.vehicles[g_season_car_index[k]];
        }
        if (owned) {
            /* The opponents drawn once: N = the championship's Opponents option, among the season's Vehicle Filter, the
               season's vehicle taken. */
            const SettingDef *od = settings_find("APP_SPINBOX_CH_NUMOPPONENTS");
            int n = od ? (int)settings_get(od) : 0, got = 0, k;
            int *pick = xmalloc((size_t)(n > 0 ? n : 1) * sizeof(int));
            SeasonDrawn *drawn = xmalloc((size_t)(n > 0 ? n : 1) * sizeof(SeasonDrawn));
            char (*files)[256] = xmalloc((size_t)(n > 0 ? n : 1) * sizeof(*files));
            char classes[600], full[PATH_CAP], mine[256];
            const char *taken[1];
            season_vehicle_filter(rs, classes, sizeof(classes));
            pool_make(classes, 1);
            career_full_path(&g_career, owned->file, full, sizeof(full));
            taken[0] = full;
            if (n > 0) got = draw_from_pool(n, taken, 1, pick);
            for (k = 0; k < got; k++) {
                const CatalogItem *car = &g_cat->vehicles[pick[k]];
                char *p;
                /* VehiclesDir + the path found, in capitals, '\' (spec_championnat 13 No. 3). */
                career_relative_file(&g_career, car->path, files[k], sizeof(files[k]));
                for (p = files[k]; *p; p++) *p = (char)toupper((unsigned char)*p);
                drawn[k].driver = veh_driver(car);
                drawn[k].veh_file = files[k];
            }
            str_copy(mine, sizeof(mine), owned->file);
            g_pool_valid = 0;
            career_season_from_settings(&g_career);
            if (career_create_season(&g_career, rs->name, owned->id, g_player_name, mine, n, drawn, got)) {
                /* The entry fee of the season's block (no test of the funds here), saturated at the lowest int. */
                long long m = (long long)g_career.money - rs->entry_fee;
                g_career.money = m < INT32_MIN ? INT32_MIN : (int)m;
                g_career_gen++;
            }
            free(pick);
            free(drawn);
            free(files);
        }
    } else if (str_eq(kind, "APP_BUTTON_CH_SELECTSEASONRESUME")) {
        /* Resume: the first running season of that name becomes the current one; nothing is written (the championship
           options of the season left are kept in memory). */
        int i = career_season_index(&g_career, rs->name, 2);
        if (i < 0) return -1;
        career_season_from_settings(&g_career);
        g_career.cur_season = i;
        career_season_to_settings(&g_career);
        g_career_gen++;
    }
    return 0;
}

/* The tests of the vehicle and upgrade buttons, without their action: the game greys a button whose action would be
   refused. */
static int can_buy_vehicle(void) {
    const CatalogItem *car = content_selected_vehicle(g_cat);
    return car && !career_owned(&g_career, car->path) && g_career.experience >= car->unlock_experience &&
           g_career.money >= car->base_price && g_player_name[0];
}

static int upgrade_test(int action) {
    const CatalogItem *car = content_selected_vehicle(g_cat);
    refresh_upgrades();
    /* The game's tests (spec_physique_inventaire 3.4): any level of a type can be bought (an Incremental type's in
       order), an owned one sold (when its type has a ResaleValue) or installed; a class package's own. */
    if (g_upgrade_type == UP_PKG) return career_package_test(&g_career, deal_for(car), &g_upgrades, action,
        g_upgrade_level);
    return career_upgrade_test(&g_career, deal_for(car), &g_upgrades, action, g_upgrade_type, g_upgrade_level, 0, 0);
}

/* Hidden or greyed buttons (the classes' per-frame update in the game). Add a page's rules here. */
int apps_widget_state(const Gizmo *g) {
    const char *k = g->kind;
    /* NETWORK SETTINGS' CONNECTION TYPE, UPLOAD RATING and DOWNLOAD RATING (the declared connection, spec_multijoueur
       10.1): hidden, the modern network measures the line (~MP Net Rate, the author's choice). */
    if (str_eq(k, "APP_SPINBOX_MULTPLAY_CONNECTIONTYPE") || str_eq(k, "APP_SPINBOX_MULTPLAY_UPSTREAM") || str_eq(k, "APP_SPINBOX_MULTPLAY_DOWNSTREAM"))
        return WIDGET_HIDDEN;
    /* REPLAY MINIMIZED: PLAY REPLAY, Delete and Rename are hidden without a file to pick; RENAME REPLAY's Accept also
       without a typed name. */
    if (str_eq(k, "APP_BUTTON_PLAYREPLAY") || str_eq(k, "APP_BUTTON_TODELETEREPLAY") || str_eq(k, "APP_BUTTON_REPLAYRENAMESELECT")) {
        if (!g_rp_listed) replay_files_refresh();
        return g_rp_count > 0 ? WIDGET_SHOWN : WIDGET_HIDDEN;
    }
    if (str_eq(k, "APP_BUTTON_REPLAYRENAMECONFIRM")) {
        return g_rp_count > 0 && textinput_text("TEXTINPUT_RENAMEREPLAY")[0] ? WIDGET_SHOWN : WIDGET_HIDDEN;
    }
    /* NAME CONTROLLER: Ok is hidden while the name is empty. */
    if (str_eq(k, "APP_BUTTON_ADDCONTROLLER")) {
        return textinput_text("TEXTINPUT_NEWCONTROLLERNAME")[0] ? WIDGET_SHOWN : WIDGET_HIDDEN;
    }
    /* The tabs of the menu's controller pages are shown in the menus only, not with a session; the pages of the session
       use plain buttons. */
    if (str_eq(k, "APP_BUTTON_ONLYSETUPPHASE")) return race_active() ? WIDGET_HIDDEN : WIDGET_SHOWN;
    /* The session's buttons (spec_menus_seance_options 2.6), hidden as the game hides them. */
    if (strncmp(k, "APP_BUTTON_", 11) == 0) {
        int solo = g_game_mode >= GAME_MODE_PRACTICE && g_game_mode <= GAME_MODE_GRANDPRIX;
        /* In multiplayer the machine that runs the session, the server (spec_multijoueur 3.6). */
        int server = g_game_mode == GAME_MODE_MULTIPLAYER && net_role() == NET_ROLE_HOST;
        if (!race_active()) g_grid_pick = -2, g_lap_slot = -1;
        if (str_eq(k, "APP_BUTTON_TOREALTIME")) return race_can_drive() ? WIDGET_SHOWN : WIDGET_HIDDEN;
        if (str_eq(k, "APP_BUTTON_FINISHSESSION"))
            return g_game_mode >= GAME_MODE_QUICKRACE && g_game_mode <= GAME_MODE_CHAMPIONSHIP && race_can_finish() ? WIDGET_SHOWN : WIDGET_HIDDEN;
        if (str_eq(k, "APP_BUTTON_NEXTSESSION"))
            return (g_game_mode == GAME_MODE_GRANDPRIX || g_game_mode == GAME_MODE_CHAMPIONSHIP || server) && race_can_next()
                       ? WIDGET_SHOWN
                       : WIDGET_HIDDEN;
        if (str_eq(k, "APP_BUTTON_MULTIPLAYER_KICK"))
            return (solo || server) && race_active() && g_grid_pick != -2 ? WIDGET_SHOWN : WIDGET_HIDDEN;
        if (str_eq(k, "APP_BUTTON_MULTIPLAYER_ADDAI")) {
            /* The server's AI cars also stay under Multiplayer.ini's Maximum AI (32 at most: its AI slots). */
            int room = solo || (server && net_ai_room());
            return room && race_can_add_ai() ? WIDGET_SHOWN : WIDGET_HIDDEN;
        }
        if (str_eq(k, "APP_BUTTON_MULTIPLAYER_RESTART_RACE")) return race_active() && race_session_is_race() ? WIDGET_SHOWN : WIDGET_HIDDEN;
        if (str_eq(k, "APP_BUTTON_MULTIPLAYER_RESTART_EVENT"))
            return race_active() && !race_test_day() && !race_replay_mode_on() ? WIDGET_SHOWN : WIDGET_HIDDEN;
        /* Edit Grid: its entry only in the warm-up; Accept once the left pane is empty. */
        if (str_eq(k, "APP_BUTTON_GOTOMULTIPLAYERENACTQUALPOSITIONS"))
            return race_active() && race_session_kind() == 6 && net_role() != NET_ROLE_CLIENT ? WIDGET_SHOWN : WIDGET_DISABLED;
        if (str_eq(k, "APP_BUTTON_MULTIPLAYERENACTQUALPOSITIONS")) return g_qual[0][0] == -2 && g_qual[1][0] != -2 ? WIDGET_SHOWN : WIDGET_DISABLED;
    }
    if (strncmp(k, "APP_", 4) != 0) return WIDGET_SHOWN;
    /* Accept of a new profile: greyed while the name is empty. */
    if (str_eq(k, "APP_UNIQUE_BUTTON_ADDPROFILE") || str_eq(k, "APP_BUTTON_ADDPROFILE")) {
        return textinput_text("TEXTINPUT_NEWPROFILENAME")[0] ? WIDGET_SHOWN : WIDGET_DISABLED;
    }
    /* CAREER_SEASON_SELECT: Resume without a running season of the name picked, Create without a season picked.
       CONTINUE without a vehicle for the season (M). */
    if (str_eq(k, "APP_BUTTON_CH_SELECTSEASONRESUME")) {
        const Rfm *rfm = current_rfm();
        return season_pickable(g_season) && career_season_index(&g_career, rfm->seasons[g_season].name, 2) >= 0 ? WIDGET_SHOWN : WIDGET_DISABLED;
    }
    if (str_eq(k, "APP_BUTTON_CH_SELECTSEASONCREATE")) return season_pickable(g_season) ? WIDGET_SHOWN : WIDGET_DISABLED;
    /* NEXT RACE (each frame): hidden without a current season running (status 2). */
    if (str_eq(k, "APP_BUTTON_CH_RESUMESEASON")) {
        const CareerSeason *cs = career_current_season(&g_career);
        return cs && cs->status == 2 ? WIDGET_SHOWN : WIDGET_HIDDEN;
    }
    if (str_eq(k, "APP_BUTTON_CH_SELECTVEHICLE")) return season_vehicle_pick() >= 0 ? WIDGET_SHOWN : WIDGET_DISABLED;
    /* VEHICLE_PAGE and its tabs. */
    if (str_eq(k, "APP_BUTTON_CAREER_BUYVEHICLE")) return can_buy_vehicle() ? WIDGET_SHOWN : WIDGET_DISABLED;
    if (str_eq(k, "APP_BUTTON_CAREER_SELLVEHICLE")) {
        const CatalogItem *car = content_selected_vehicle(g_cat);
        return car && career_owned(&g_career, car->path) ? WIDGET_SHOWN : WIDGET_DISABLED;
    }
    if (str_eq(k, "APP_BUTTON_CAREER_BUYUPGRADE")) return upgrade_test(0) ? WIDGET_SHOWN : WIDGET_DISABLED;
    if (str_eq(k, "APP_BUTTON_CAREER_SELLUPGRADE")) return upgrade_test(1) ? WIDGET_SHOWN : WIDGET_DISABLED;
    if (str_eq(k, "APP_BUTTON_CAREER_INSTALLUPGRADE")) return upgrade_test(2) ? WIDGET_SHOWN : WIDGET_DISABLED;
    return WIDGET_SHOWN;
}

void apps_drag(const Gizmo *g, int w, int h, int x, int y, int start) {
    ListKind kind = list_kind(g->kind);
    if (kind != LIST_NONE) {
        ListGeom geom;
        list_geom(g, attr_of(g), w, h, &geom);
        if (start) {
            g_drag_scroll = g_scroll[kind];
            g_drag_y = y;
            g_drag_bar = !geom.has_bar ? 0 :
                         point_in_rect(x, y, geom.ux, geom.uy, geom.uw, geom.uh) || point_in_rect(x, y, geom.dx, geom.dy, geom.dw, geom.dh) ? 2 :
                         point_in_rect(x, y, geom.bx - 2, geom.by, geom.bw + 4, geom.bh) ? 1 : 0;
            return;
        }
        prepare_rows(kind, g, &geom, 0);
        if (g_drag_bar == 1) {
            /* The bar: the same place as a tap there (list_click), down the bar down the list. */
            g_scroll[kind] = (g_row_count - visible_rows(&geom)) * (y - geom.by) / (geom.bh > 1 ? geom.bh : 1);
        } else if (!g_drag_bar) {
            g_scroll[kind] = g_drag_scroll + (g_drag_y - y) / geom.row_h;
        }
        clamp_scroll(kind, &geom);
    } else if (is_slider(g->kind) && !start) {
        /* The finger's drag: the thumb follows its x wherever it is, the garage's value given at each move. */
        SliderState *st = slider_state(g);
        st->held = 1;
        slider_follow(g, st, x, 1);
        if (garage_is_slider(g->kind)) slider_garage_apply(g, st);
    }
}

/* ---- the game's mouse (port choice ~Touch Gestures off; spec_pc_video 9.8) ----
   main.c keeps the widget pressed until the release and calls here at the press, at every frame held and at the
   release. A list: an arrow of its bar moves one line at the press and, held more than 0.25 s, one more every frame; its
   bar above or under the thumb moves a page (the lines shown); the thumb taken follows the cursor the same way (down the
   bar, down the list), even out of the list; a line is picked at the press; nothing drags the lines. A spinner: left of
   its first Offset_Pair a step back, right of it a step on (the garage's, the value between the arrows: left of the
   value back, right of it on, the value nothing), at the press (the profile list at the release), again 0.85 s after
   the press and every 0.05 s while held. A slider: taken by a press on its bar, it follows the cursor. A check box:
   switched by a press inside its square (its first two Offset_Pairs). The class's buttons wait for a release over them
   (main.c then calls apps_click). */
static struct {
    int arrow;    /* a list's arrow held: -1 up, 1 down */
    int thumb;    /* a list's thumb taken, grab the cursor's distance below its top */
    int grab;
    int bar;      /* a scroll box's bar held above (-1) or under (1) its thumb */
    float grab_u; /* a scroll box's thumb: the cursor's distance below its top */
    int spin;     /* a spinner's arrow pressed: -1, 1 (0: its value) */
    float spin_t; /* its clock (menumouse_spin_repeat) */
    int slider;   /* a slider taken */
} g_ptr;

/* A scroll box under the game's mouse (spec_pc_video 9.8.11), its place in units: an arrow moves 10 units at the press
   and 10 more every frame it is held; its bar above or under the thumb 10 units every frame it is held, never past the
   place the cursor stands for; the thumb taken follows the cursor; a line is picked at the press. */
static int box_place(const ListGeom *geom, float y, int course) {
    float most = (float)box_most(geom);
    return (int)nearbyintf(y * most / (float)course);
}

static void box_pointer(ListKind kind, const Gizmo *g, const ListGeom *geom, const Attribute *a, int x, int y, int phase) {
    const FrameInfo *thumb = a && geom->thumb < a->frame_count ? &a->frames[geom->thumb] : 0;
    int th = thumb ? thumb->h : 20, course = geom->bh - th, most = box_most(geom), pos = box_pos(kind, geom);
    float top;
    if (course <= 0) course = 0x7FFFFFFF;
    top = (float)geom->by + (most > 0 ? (float)pos / (float)most * (float)course : 0.0f);
    if (phase == APPS_POINTER_PRESS) {
        if (geom->has_bar && point_in_rect(x, y, geom->ux, geom->uy, geom->uw, geom->uh)) {
            g_ptr.arrow = -1;
            pos -= 10;
        } else if (geom->has_bar && point_in_rect(x, y, geom->dx, geom->dy, geom->dw, geom->dh)) {
            g_ptr.arrow = 1;
            pos += 10;
        } else if (geom->has_bar && point_in_rect(x, y, geom->bx, geom->by, geom->bw, geom->bh) && most > 0) {
            if ((float)y < top) {
                g_ptr.bar = -1;
                pos -= 10;
                if (pos < box_place(geom, (float)(y - geom->by), course)) pos = box_place(geom, (float)(y - geom->by), course);
            } else if ((float)y > top + (float)th) {
                g_ptr.bar = 1;
                pos += 10;
                if (pos > box_place(geom, (float)(y - th - geom->by), course)) pos = box_place(geom, (float)(y - th - geom->by), course);
            } else {
                g_ptr.thumb = 1;
                g_ptr.grab_u = (float)y - top;
            }
        } else if (point_in_rect(x, y, geom->tx, geom->ty, geom->tw, geom->th)) {
            int index = (pos + y - geom->ty) / geom->row_h;
            if (index >= 0 && index < g_row_count && g_rows[index].type != ROW_PLAIN) {
                int opening = g_rows[index].type == ROW_FOLDER && !g_rows[index].open, depth = g_rows[index].depth;
                activate_row(kind, &g_rows[index]);
                if (opening) {
                    /* A folder opened: the box goes down by whole lines until its lines show, as many as the box holds
                       less one. */
                    int n = 0, most_lines = geom->th / geom->row_h - 1, bottom;
                    prepare_rows(kind, g, geom, 0);
                    while (index + 1 + n < g_row_count && g_rows[index + 1 + n].depth > depth) n++;
                    if (n > most_lines) n = most_lines;
                    bottom = (index + 1 + n) * geom->row_h;
                    pos = box_pos(kind, geom);
                    while (bottom - pos > geom->th) pos += geom->row_h;
                }
            }
            box_set(kind, geom, pos);
            return;
        }
    } else if (phase == APPS_POINTER_HELD) {
        if (g_ptr.arrow) {
            pos += 10 * g_ptr.arrow;
        } else if (g_ptr.thumb) {
            pos = box_place(geom, (float)(y - geom->by) - g_ptr.grab_u, course);
        } else if (g_ptr.bar < 0) {
            pos -= 10;
            if (pos < box_place(geom, (float)(y - geom->by), course)) pos = box_place(geom, (float)(y - geom->by), course);
        } else if (g_ptr.bar > 0) {
            pos += 10;
            if (pos > box_place(geom, (float)(y - th - geom->by), course)) pos = box_place(geom, (float)(y - th - geom->by), course);
        }
    }
    box_set(kind, geom, pos);
}

static int list_pointer(ListKind kind, const Gizmo *g, int w, int h, int x, int y, int phase, float held) {
    const Attribute *a = attr_of(g);
    ListGeom geom;
    int visible, most, ty, th, range;
    list_geom(g, a, w, h, &geom);
    if (scroll_box(kind)) {
        prepare_rows(kind, g, &geom, 0);
        box_pointer(kind, g, &geom, a, x, y, phase);
        return 1;
    }
    prepare_rows(kind, g, &geom, 0);
    visible = visible_rows(&geom);
    most = g_row_count - visible;
    range = list_thumb(kind, &geom, a, visible, &ty, &th);
    /* The game keeps the thumb at the nearest pixel, and the lines from the thumb at the nearest line. */
    if (most > 0 && range > 0) ty = geom.by + (int)((double)g_scroll[kind] / (double)most * (double)range + 0.5);
    if (phase == APPS_POINTER_PRESS) {
        if (geom.has_bar && point_in_rect(x, y, geom.ux, geom.uy, geom.uw, geom.uh)) {
            g_scroll[kind]--;
            g_ptr.arrow = -1;
        } else if (geom.has_bar && point_in_rect(x, y, geom.dx, geom.dy, geom.dw, geom.dh)) {
            g_scroll[kind]++;
            g_ptr.arrow = 1;
        } else if (geom.has_bar && point_in_rect(x, y, geom.bx - 2, geom.by, geom.bw + 4, geom.bh)) {
            if (most > 0 && y < ty) {
                g_scroll[kind] -= visible;
            } else if (most > 0 && y > ty + th) {
                g_scroll[kind] += visible;
            } else if (most > 0) {
                g_ptr.thumb = 1;
                g_ptr.grab = y - ty;
            }
        } else if (y > g->y && y < g->y + h && (!geom.has_bar || x < geom.bx - 2)) {
            /* Left of the bar, the line at that height, kept among the lines shown. */
            int at = (y - geom.ty) / geom.row_h, index;
            if (at > visible - 1) at = visible - 1;
            if (at < 0) at = 0;
            index = g_scroll[kind] + at;
            if (index < g_row_count && g_rows[index].type != ROW_PLAIN) activate_row(kind, &g_rows[index]);
        }
    } else if (phase == APPS_POINTER_HELD) {
        if (g_ptr.thumb && most > 0) {
            int pos = y - g_ptr.grab - geom.by;
            if (pos > range) pos = range;
            if (pos < 0) pos = 0;
            g_scroll[kind] = range > 0 ? (int)((double)pos / (double)range * (double)most + 0.5) : 0;
        } else if (g_ptr.arrow && menumouse_list_repeat(held)) {
            g_scroll[kind] += g_ptr.arrow;
        }
    }
    clamp_scroll(kind, &geom);
    return 1;
}

/* The spinner's side under x: -1 back, 1 on, 0 its value (the garage's value box). */
static int spinner_side(const Gizmo *g, int w, int x) {
    const Attribute *a = attr_of(g);
    int rx = x - g->x, bx0, by0, bx1, by1, split = w / 2 - 15;
    if (value_box(a, &bx0, &by0, &bx1, &by1)) return rx < bx0 ? -1 : rx > bx1 ? 1 : 0;
    if (a && a->offset_count >= 4) split = a->offsets[0][0];
    return rx < split ? -1 : 1;
}

static int spinner_pointer(const Gizmo *g, int w, int x, int phase, float dt) {
    /* The player profile's list steps at the release, where the button is let go. */
    int at_release = str_eq(g->kind, "APP_DROPDOWNSPINBOX_PLAYERPROFILE");
    if (phase == APPS_POINTER_PRESS) {
        if (garage_is_spinner(g->kind) && !garage_spin_live(g->kind)) return 0;
        g_ptr.spin = spinner_side(g, w, x);
        g_ptr.spin_t = 0.0f;
        if (g_ptr.spin) {
            if (!at_release) spin_step(g, g_ptr.spin);
            press(g, g_ptr.spin < 0 ? 3 : 4);
        }
    } else if (phase == APPS_POINTER_HELD && g_ptr.spin) {
        int n = menumouse_spin_repeat(&g_ptr.spin_t, dt);
        while (n-- > 0) spin_step(g, g_ptr.spin);
        press(g, g_ptr.spin < 0 ? 3 : 4);
    } else if (phase == APPS_POINTER_RELEASE && g_ptr.spin && at_release) {
        int side = spinner_side(g, w, x);
        if (side) spin_step(g, side);
    }
    return 1;
}

/* The game's drag and drop of a setup (the mouse; spec_pages_osc T8, spec_replay 14): held on the setups' list (the
   first frame held, its +0x3C) the picked row's name (up to its tab) is dragged as a "Garage Setting File" with the
   icon G_File0000.bmp; let go over a folder of the folders' list, Load, Delete or Assign, that widget takes it. */
static char g_drag_name[128];
static int g_drag_on;

static void setup_drag_begin(const Gizmo *g, int w, int x) {
    const char *row;
    char *tab;
    int pick = garage_file_picked();
    g_drag_on = 0;
    if (x >= g->x + w || pick < 0 || !(row = garage_file_row(pick)) || !row[0]) return;
    str_copy(g_drag_name, sizeof(g_drag_name), row);
    if ((tab = strchr(g_drag_name, '\t')) != 0) *tab = 0;
    g_drag_on = g_drag_name[0] != 0;
}

int apps_drag_active(void) {
    return g_drag_on;
}

void apps_drag_draw(int x, int y) {
    int iw, ih;
    if (g_drag_on && ui_surface_size("G_File0000.bmp", &iw, &ih)) ui_surface("G_File0000.bmp", x, y, iw, ih);
}

void apps_drop(const Gizmo *g, int w, int h, int x, int y) {
    int was = g_drag_on;
    g_drag_on = 0;
    if (!was || !g) return;
    if (str_eq(g->kind, "APP_BUTTON_GARAGE_LOADSETUP") || str_eq(g->kind, "APP_BUTTON_GARAGE_SETSETUPASDEFAULT")) {
        /* Load and Assign of the setup dragged: the picked one. */
        garage_click(g->kind);
    } else if (str_eq(g->kind, "APP_BUTTON_GARAGE_TODELETESETUP")) {
        garage_drop_delete();
    } else if (list_kind(g->kind) == LIST_SETUP_FOLDERS) {
        /* The folder of the row under the pointer. */
        ListGeom geom;
        list_geom(g, attr_of(g), w, h, &geom);
        prepare_rows(LIST_SETUP_FOLDERS, g, &geom, 0);
        if (point_in_rect(x, y, geom.tx, geom.ty, geom.tw, geom.th)) {
            int index = (g_scroll[LIST_SETUP_FOLDERS] * geom.row_h + g_scroll_u[LIST_SETUP_FOLDERS] + y - geom.ty) / geom.row_h;
            if (index >= 0 && index < g_row_count && g_rows[index].type != ROW_PLAIN) garage_drop_folder(g_rows[index].id, g_drag_name);
        }
    } else {
        return;
    }
    g_refill[LIST_SETUP_FOLDERS] = g_refill[LIST_SETUP_FILES] = 1;
}

void apps_slider_track(const Gizmo *g, int *l, int *t, int *r, int *b) {
    slider_track(g, attr_of(g), l, t, r, b);
}

int apps_list_row_point(const Gizmo *g, int w, int h, int row, int *x, int *y) {
    ListKind kind = g ? list_kind(g->kind) : LIST_NONE;
    ListGeom geom;
    int top;
    if (kind == LIST_NONE) return 0;
    list_geom(g, attr_of(g), w, h, &geom);
    prepare_rows(kind, g, &geom, 0);
    if (row < 0 || row >= g_row_count) return 0;
    top = geom.ty + row * geom.row_h - box_pos(kind, &geom);
    if (top < geom.ty || top + geom.row_h > geom.ty + geom.th) return 0;
    *x = geom.tx + geom.tw / 2;
    *y = top + geom.row_h / 2;
    return 1;
}

int apps_pointer(const Gizmo *g, int w, int h, int x, int y, int phase, float held, float dt) {
    ListKind kind = list_kind(g->kind);
    const char *k = g->kind;
    int r = 1;
    if (phase == APPS_POINTER_PRESS) memset(&g_ptr, 0, sizeof(g_ptr));
    if (phase == APPS_POINTER_HELD && held == 0.0f && kind == LIST_SETUP_FILES) setup_drag_begin(g, w, x);
    if (kind != LIST_NONE) {
        r = list_pointer(kind, g, w, h, x, y, phase, held);
    } else if (strcasecmp(k, "GENERIC_TEXT_BOX") == 0) {
        text_box_pointer(g, y, phase);
    } else if (is_spinner(k)) {
        r = spinner_pointer(g, w, x, phase, dt);
    } else if (is_slider(k)) {
        /* The game's mouse: the press, the thumb following the cursor while held, the release, which the held widget
           gets wherever the cursor is. */
        if (phase == APPS_POINTER_PRESS) {
            r = slider_press(g, x, y);
            g_ptr.slider = r;
        } else if (phase == APPS_POINTER_HELD && g_ptr.slider) {
            slider_follow(g, slider_state(g), x, 1);
        } else if (phase == APPS_POINTER_RELEASE && g_ptr.slider) {
            slider_release(g);
        }
    } else if (is_check(k)) {
        if (phase == APPS_POINTER_PRESS && !check_locked(k)) {
            const Attribute *a = attr_of(g);
            if (!a || a->offset_count < 2 ||
                (x > g->x + a->offsets[0][0] && x < g->x + a->offsets[1][0] && y > g->y + a->offsets[0][1] && y < g->y + a->offsets[1][1])) {
                settings_step(settings_find(k), 1);
            }
        }
    } else if (strstr(k, "BUTTON") || strncmp(k, "APP_TOGGLE", 10) == 0) {
        /* A button: its look at the press, its action at a release over it (apps_click). */
        if (phase == APPS_POINTER_PRESS) press(g, 2);
        r = APPS_POINTER_BUTTON;
    } else if (phase == APPS_POINTER_PRESS) {
        /* Texts and pictures: as a press of the finger. */
        r = apps_click(g, w, h, x, y);
    }
    if (phase == APPS_POINTER_RELEASE) memset(&g_ptr, 0, sizeof(g_ptr));
    return r;
}
