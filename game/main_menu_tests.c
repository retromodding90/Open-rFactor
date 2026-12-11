/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The test words of the menus: the pages opened, the career, the championship, the controls, the garage, the
   buttons, the upgrades, the multiplayer's pages, the replays, the returns, the used cars, the navigation and the
   sessions. */

#include "ai.h"

#include "apps.h"
#include "common.h"
#include "controls.h"
#include "garage.h"
#include "glview.h"
#include "main_internal.h"
#include "menu.h"
#include "nav.h"
#include "net.h"
#include "plat.h"
#include "port.h"
#include "profile.h"
#include "race.h"
#include "replay.h"
#include "settings.h"
#include "textinput.h"

#include <ctype.h>

static uint64_t g_mpret_t0, g_mpret_seen;

static const Gizmo *shown_gizmo(const char *kind);

static const Gizmo *shown_gizmo(const char *kind);

/* Emulator test words that stay in the menus (autotest.txt): "page=A,B" opens these pages in turn 40 frames in ('+'
   stands for a space: "page=REPLAY+MINIMIZED,DELETE+REPLAY" shows the dialog over its page); "navtest" walks the
   navigation core, a step every 1.5 s, logging the page, the history depth and the text boxes after each step (Start,
   Circle, Do_Last_Page, the modal pages over their page, the bouncer, SimulateClick and the keyboard, EnterTarget, the
   game modes). Nothing is written: Rename and Delete are cancelled, the profile pages only change page. Add "noime" to
   type with the port's keyboard (the system dialog cannot be driven by the test). */
void autotest_open_pages(const char *list) {
    char name[MENU_NAME];
    int k = 0;
    for (;; list++) {
        if (*list == ',' || !*list) {
            name[k] = 0;
            if (k) {
                char line[160];
                snprintf(line, sizeof(line), "autotest: page %s %s", name, nav_open(name) ? "open" : "not found");
                log_line(line);
            }
            k = 0;
            if (!*list) break;
        } else if (k < MENU_NAME - 1) {
            name[k++] = *list == '+' ? ' ' : *list;
        }
    }
}

/* NT_NAME puts a name in the new profile's box (navtest: the current profile's, in capitals; proftest: the test
   profile's). */
enum { NT_LOG, NT_KEY, NT_CODE, NT_OPEN, NT_PRESS, NT_TAP, NT_ADJUST, NT_FN, NT_NAME };
typedef struct NavStep {
    int type;
    const char *arg;
    unsigned key;
    int x, y; /* NT_TAP: the point; NT_ADJUST: x is the arrow (-1, 1) on the spinner named by arg */
    void (*fn)(void); /* NT_FN */
} NavStep;
static const NavStep k_navtest[] = {
    {NT_LOG, "start", 0, 0, 0},
    {NT_KEY, "Start: EXIT GAME", PLAT_BTN_START, 0, 0},
    {NT_KEY, "Circle: back", PLAT_BTN_CIRCLE, 0, 0},
    {NT_CODE, "Check, then goto practice", 0, 0, 0},
    {NT_OPEN, "NO_OPPONENTS", 0, 0, 0},
    {NT_TAP, "bouncer", 0, 400, 150},
    {NT_OPEN, "CHAMPIONSHIP START NEW SEASON WANING", 0, 0, 0},
    {NT_TAP, "Cancel (Do_Last_Page)", 0, 325, 356},
    {NT_CODE, "Check, then goto Main", 0, 0, 0},
    {NT_CODE, "Check, then goto replay", 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_TODELETEREPLAY", 0, 0, 0},
    {NT_KEY, "Circle: back", PLAT_BTN_CIRCLE, 0, 0},
    {NT_PRESS, "APP_BUTTON_REPLAYRENAMESELECT", 0, 0, 0},
    {NT_KEY, "Circle: keyboard cancelled", PLAT_BTN_CIRCLE, 0, 0},
    {NT_KEY, "Circle: back", PLAT_BTN_CIRCLE, 0, 0},
    {NT_CODE, "Check, then goto Main", 0, 0, 0},
    {NT_OPEN, "BASICPROFILEPAGE", 0, 0, 0},
    {NT_OPEN, "PROFILE ADD", 0, 0, 0},
    {NT_PRESS, "TEXTINPUT_NEWPROFILENAME", 0, 0, 0},
    {NT_KEY, "Cross: A", PLAT_BTN_CROSS, 0, 0},
    {NT_KEY, "Right", PLAT_BTN_RIGHT, 0, 0},
    {NT_KEY, "Cross: B", PLAT_BTN_CROSS, 0, 0},
    {NT_KEY, "Circle: keyboard cancelled", PLAT_BTN_CIRCLE, 0, 0},
    /* The profile's own name in capitals: a name taken (compared without case), nothing is created. */
    {NT_NAME, "box: the profile's name", 0, 0, 0},
    {NT_PRESS, "TEXTINPUT_NEWPROFILENAME", 0, 0, 0},
    {NT_KEY, "Start: Enter (EnterTarget)", PLAT_BTN_START, 0, 0},
    {NT_KEY, "Circle: back", PLAT_BTN_CIRCLE, 0, 0},
    {NT_KEY, "Circle: back", PLAT_BTN_CIRCLE, 0, 0},
    {NT_KEY, "Circle: back", PLAT_BTN_CIRCLE, 0, 0},
    {NT_CODE, "Check, then goto championship", 0, 0, 0},
    {NT_KEY, "Circle: back", PLAT_BTN_CIRCLE, 0, 0},
    {NT_LOG, "done", 0, 0, 0},
};

/* "proftest=NAME" (autotest.txt): a test profile NAME is created through PROFILE ADD's Accept, the list goes to the
   next profile and back, then R_FACTOR_DELETE_PROFILE's Accept deletes it (writes and deletes UserData\NAME only). */
static const NavStep k_proftest[] = {
    {NT_LOG, "start", 0, 0, 0},
    {NT_OPEN, "BASICPROFILEPAGE", 0, 0, 0},
    {NT_OPEN, "PROFILE ADD", 0, 0, 0},
    {NT_NAME, "box: the test profile's name", 0, 0, 0},
    {NT_PRESS, "APP_UNIQUE_BUTTON_ADDPROFILE", 0, 0, 0},
    {NT_OPEN, "MAIN MENU", 0, 0, 0},
    {NT_OPEN, "BASICPROFILEPAGE", 0, 0, 0},
    {NT_ADJUST, "APP_DROPDOWNSPINBOX_PLAYERPROFILE", 0, 1, 0},
    {NT_ADJUST, "APP_DROPDOWNSPINBOX_PLAYERPROFILE", 0, -1, 0},
    {NT_OPEN, "R_FACTOR_DELETE_PROFILE", 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_DELETEPROFILE", 0, 0, 0},
    {NT_LOG, "done", 0, 0, 0},
};

/* navtest's and proftest's state line: the profile, the profiles on the card, the message line. */
static void profile_line(char *out, size_t cap) {
    snprintf(out, cap, " | profile \"%s\" of %d msg \"%s\"", profile_current(), profile_count(), apps_message());
}

static void ct_pick_unowned(void) {
    apps_test_pick(0);
}

static void ct_pick_owned(void) {
    apps_test_pick(1);
}

/* "careertest" (with "noime"): LOAD CIRCUIT with a car the rFm does not let the player drive (refused), the
   opponents' classes unticked (NO_OPPONENTS) then all ticked, the season list (first season the player may pick),
   Create and CONTINUE, without creating the season. It writes the career's SinglePlayerFilter and the PLR: back up
   UserData first. */
static const NavStep k_careertest[] = {
    {NT_LOG, "start", 0, 0, 0, 0},
    {NT_FN, "a car not owned", 0, 0, 0, ct_pick_unowned},
    {NT_CODE, "Check, then goto practice", 0, 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_CIRCUITSELECT", 0, 0, 0, 0},
    {NT_FN, "an owned car", 0, 0, 0, ct_pick_owned},
    {NT_OPEN, "OPPONENT INFORMATION", 0, 0, 0, 0},
    {NT_CODE, "Multi Filter remove all", 0, 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_CIRCUITSELECT", 0, 0, 0, 0},
    {NT_KEY, "Circle: back", PLAT_BTN_CIRCLE, 0, 0, 0},
    {NT_CODE, "Multi Filter add all", 0, 0, 0, 0},
    {NT_CODE, "Check, then goto Main", 0, 0, 0, 0},
    {NT_CODE, "Check, then goto championship", 0, 0, 0, 0},
    {NT_KEY, "Down: first season picked", PLAT_BTN_DOWN, 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_CH_SELECTSEASONCREATE", 0, 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_CH_SELECTVEHICLE", 0, 0, 0, 0},
    {NT_LOG, "done", 0, 0, 0, 0},
};

static void careertest_line(char *out, size_t cap) {
    size_t n = (size_t)snprintf(out, cap, " | msg \"%s\"", apps_message());
    if (n < cap) apps_test_line(out + n, cap - n);
}

/* "champtest" (with "noime" and "season=NAME", '_' for a space): a season created (CREATE SEASON) with the first owned
   vehicle it takes, then each race: NEXT RACE, LOAD CIRCUIT, Next Session to the race, LEAVE TRACK; the first weekend
   is left in the qualifying first and taken again there. Each line: the season (apps_champ_test_line). It writes the
   career and the PLR: run it on a copy of UserData. */

static void ct_champ_pick(void) {
    if (!apps_test_season(g_champ_season)) log_line("champtest: season not found or not pickable");
}

#define CT_RACE                                                                                                                  \
    {NT_PRESS, "APP_BUTTON_CH_RESUMESEASON", 0, 0, 0, 0}, {NT_PRESS, "APP_BUTTON_CIRCUITSELECT", 0, 0, 0, 0},                   \
        {NT_PRESS, "APP_BUTTON_NEXTSESSION", 0, 0, 0, 0}, {NT_PRESS, "APP_BUTTON_NEXTSESSION", 0, 0, 0, 0},                     \
        {NT_PRESS, "APP_BUTTON_NEXTSESSION", 0, 0, 0, 0}, {NT_PRESS, "APP_BUTTON_BACKTOMAIN", 0, 0, 0, 0}
static const NavStep k_champtest[] = {
    {NT_LOG, "start", 0, 0, 0, 0},
    {NT_CODE, "Check, then goto championship", 0, 0, 0, 0},
    {NT_FN, "season picked", 0, 0, 0, ct_champ_pick},
    {NT_OPEN, "CAREER_OPTIONS_SELECT", 0, 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_CH_NEWSEASON", 0, 0, 0, 0},
    /* The first weekend left in the qualifying, then taken again there. */
    {NT_PRESS, "APP_BUTTON_CH_RESUMESEASON", 0, 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_CIRCUITSELECT", 0, 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_NEXTSESSION", 0, 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_BACKTOMAIN", 0, 0, 0, 0},
    CT_RACE,
    CT_RACE,
    CT_RACE,
    CT_RACE,
    CT_RACE,
    CT_RACE,
    {NT_LOG, "done", 0, 0, 0, 0},
};

static void champtest_line(char *out, size_t cap) {
    size_t n = (size_t)snprintf(out, cap, " | session %d \"%s\"", race_active(), race_active() ? race_session_name() : "");
    if (n < cap) apps_champ_test_line(out + n, cap - n);
}

/* "ctltest" (with "noime"): the controls list and its popup (in use, wait again, confirmed, reserved key, Escape), a
   preset saved as "A" then refused, Basic Controls = PS Vita, Load, the Difficulty and Rules presets and their return to
   Custom. It writes the bindings, a preset A.ini and the options: back up UserData first. */
static const NavStep k_ctltest[] = {
    {NT_LOG, "start", 0, 0, 0},
    {NT_OPEN, "ADVANCED CONTROLS MAPPING AND KEYBOARD", 0, 0, 0},
    {NT_PRESS, "APP_UNIQUE_SELBOX_CONTROLCONFIGLIST", 0, 0, 0},
    {NT_KEY, "Cross: in use", PLAT_BTN_CROSS, 0, 0},
    {NT_KEY, "Triangle: wait again", PLAT_BTN_TRIANGLE, 0, 0},
    {NT_KEY, "Cross: in use", PLAT_BTN_CROSS, 0, 0},
    {NT_KEY, "Cross: confirmed", PLAT_BTN_CROSS, 0, 0},
    {NT_PRESS, "APP_UNIQUE_SELBOX_CONTROLCONFIGLIST", 0, 0, 0},
    {NT_KEY, "Volume up: reserved", PLAT_BTN_VOLUP, 0, 0},
    {NT_KEY, "Start: skip", PLAT_BTN_START, 0, 0},
    {NT_OPEN, "NAME CONTROLLER", 0, 0, 0},
    {NT_PRESS, "TEXTINPUT_NEWCONTROLLERNAME", 0, 0, 0},
    {NT_KEY, "Cross: A", PLAT_BTN_CROSS, 0, 0},
    {NT_KEY, "Start: Enter", PLAT_BTN_START, 0, 0},
    {NT_PRESS, "APP_BUTTON_ADDCONTROLLER", 0, 0, 0},
    {NT_OPEN, "NAME CONTROLLER", 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_ADDCONTROLLER", 0, 0, 0},
    {NT_KEY, "Circle: back", PLAT_BTN_CIRCLE, 0, 0},
    {NT_ADJUST, "APP_SPINBOX_GAMEOPT_BASICCONTROLS", 0, 1, 0},
    {NT_PRESS, "APP_BUTTON_LOADCONTROLLER", 0, 0, 0},
    {NT_ADJUST, "APP_SPINBOX_GAMEOPT_DIFFICULTY", 0, 1, 0},
    {NT_ADJUST, "APP_SPINBOX_GAMEOPT_DIFFICULTY", 0, -1, 0},
    {NT_ADJUST, "APP_SPINBOX_GAMEOPT_DIFFICULTY", 0, 1, 0},
    {NT_OPEN, "ADVANCED DIFFICULTY", 0, 0, 0},
    {NT_ADJUST, "APP_SPINBOX_DRIVINGAID_STEERINGHELP", 0, -1, 0},
    {NT_ADJUST, "APP_SPINBOX_GAMEOPT_BASICRULES", 0, -1, 0},
    {NT_ADJUST, "APP_SPINBOX_GAMEOPT_BASICRULES", 0, 1, 0},
    {NT_OPEN, "ADVANCEDRULESPAGE", 0, 0, 0},
    {NT_ADJUST, "APP_SPINBOX_GAMEOPT_OPPONENTS", 0, 1, 0},
    {NT_ADJUST, "APP_SPINBOX_GAMEOPT_OPPONENTS", 0, -1, 0},
    {NT_OPEN, "ADVDISPLAYWORLDPAGE", 0, 0, 0},
    {NT_ADJUST, "APP_SPINBOX_GAMEOPT_BASICDISPLAY", 0, 1, 0},
    {NT_ADJUST, "APP_SPINBOX_GRAPHOPT_VISIBLEVEHICLES", 0, 1, 0},
    {NT_LOG, "done", 0, 0, 0},
};

/* ctltest's state line: the popup, the command it waited for and its binding, the presets and some of their options. */
static void ctltest_line(char *out, size_t cap) {
    static char cmd[64];
    char q1[128], q2[128], row[128] = "", *dash;
    int i;
    controls_query_text(0, q1, sizeof(q1));
    controls_query_text(1, q2, sizeof(q2));
    dash = strstr(q1, ") - ");
    if (dash) str_copy(cmd, sizeof(cmd), dash + 4);
    for (i = 0; cmd[0] && i < controls_rows(); i++) {
        controls_row_text(i, row, sizeof(row));
        if (strncmp(row, cmd, strlen(cmd)) == 0 && row[strlen(cmd)] == '\t') break;
        row[0] = 0;
    }
    snprintf(out, cap, "| q1 \"%s\" q2 \"%s\" row \"%s\" | basic controls %g difficulty %g rules %g display %g | steer help %g "
             "damage %g realism %g fuel %g length %g opponents %g visible %g | preset \"%s\" msg \"%s\"", q1, q2, row,
             settings_value("Basic Controls", -1), settings_value("Difficulty", -1), settings_value("Basic Rules", -1),
             settings_value("Basic Display", -1), settings_value("Steering Help", -1), settings_value("QUICK Damage Multiplier", -1),
             settings_value("AI Realism", -1), settings_value("QUICK Fuel Consumption Multiplier", -1),
             settings_value("QUICK Race Length", -1), settings_value("QUICK Opponents", -1), settings_value("Max Visible Vehicles", -1),
             controls_preset_name(), apps_message());
}

static void gt_pick_track(void) {
    if (g_auto.track[0] && !apps_pick_track(g_auto.track)) log_line("autotest: track not found");
}

static void gt_pick_setup(void) {
    garage_pick_file(0);
}

/* The mouse's drag of a setup (spec_pages_osc T8): setup 0 held on the setups' list, let go over a shown row of the
   folders' list other than the current folder (a copy there), or over Delete (removed without the question). */
static void gt_drag(int to_delete) {
    const Gizmo *files, *to;
    char line[320];
    int w, h, tw, th, x = 0, y = 0, i, at = -1;
    garage_pick_file(0);
    files = shown_gizmo("APP_UNIQUE_SELBOX_GARAGESETTINGSFOLDERCONTENTDISPLAY");
    to = shown_gizmo(to_delete ? "APP_BUTTON_GARAGE_TODELETESETUP" : "APP_UNIQUE_SELBOX_GARAGESETTINGSFOLDERLIST");
    if (!files || !to || garage_file_picked() < 0) {
        log_line("gartest drag: no setup, list or button");
        return;
    }
    gizmo_box(files, &w, &h);
    gizmo_box(to, &tw, &th);
    apps_pointer(files, w, h, files->x + w / 4, files->y + h / 4, APPS_POINTER_HELD, 0.0f, 0.0f);
    if (to_delete) {
        x = to->x + tw / 2;
        y = to->y + th / 2;
    } else {
        for (i = 0; i < garage_folder_count() && at < 0; i++) {
            if (i != garage_folder_picked() && apps_list_row_point(to, tw, th, i, &x, &y)) at = i;
        }
    }
    snprintf(line, sizeof(line), "gartest drag: \"%s\" dragged %d, let go on %s at %d,%d (folder \"%s\")", garage_file_row(0),
             apps_drag_active(), to->kind, x, y, at >= 0 ? garage_folder_name(at) : "");
    log_line(line);
    apps_drop(to, tw, th, x, y);
}

static void gt_drag_folder(void) {
    gt_drag(0);
}

static void gt_drag_delete(void) {
    gt_drag(1);
}

/* "gartest track=Brianza_JR noime": a session loaded from the menus, Select on CHAT_EXPANDED's picture
   (REPLAY_FULLSCREEN and back), the garage's Save (new file, then the overwrite question and Accept), Assign of the
   first setup (FavoriteAndFixedSetups.gal, "Default:"), Delete (hidden without a setup picked), the mouse's drag of the
   first setup to another folder (a copy there) and, after Delete, to Delete, the menu's controller tabs with a session,
   the session's controls page. It writes and deletes setups in the track's folder, copies one to another folder and
   writes the .gal: back up UserData first. */
static const NavStep k_gartest[] = {
    {NT_LOG, "start", 0, 0, 0, 0},
    {NT_FN, "pick track", 0, 0, 0, gt_pick_track},
    {NT_CODE, "Check, then goto practice", 0, 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_CIRCUITSELECT", 0, 0, 0, 0},
    {NT_LOG, "session", 0, 0, 0, 0},
    {NT_OPEN, "CHAT_EXPANDED", 0, 0, 0, 0},
    {NT_KEY, "Select: full screen", PLAT_BTN_SELECT, 0, 0, 0},
    {NT_KEY, "Select: back", PLAT_BTN_SELECT, 0, 0, 0},
    {NT_OPEN, "BASIC GARAGE SETUPS", 0, 0, 0, 0},
    {NT_OPEN, "GARAGE_SAVE_FILE_TEXT_INPUT", 0, 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_GARAGE_SAVESETUP", 0, 0, 0, 0},
    {NT_OPEN, "GARAGE_SAVE_FILE_TEXT_INPUT", 0, 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_GARAGE_SAVESETUP", 0, 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_GARAGE_SAVESETUPCONFIRMATION", 0, 0, 0, 0},
    {NT_FN, "pick setup 0", 0, 0, 0, gt_pick_setup},
    {NT_FN, "drag setup 0 to a folder", 0, 0, 0, gt_drag_folder},
    {NT_PRESS, "APP_BUTTON_GARAGE_SETSETUPASDEFAULT", 0, 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_GARAGE_TODELETESETUP", 0, 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_GARAGE_DELETESETUP", 0, 0, 0, 0},
    {NT_OPEN, "GARAGE_SAVE_FILE_TEXT_INPUT", 0, 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_GARAGE_SAVESETUP", 0, 0, 0, 0},
    {NT_FN, "drag setup 0 to Delete", 0, 0, 0, gt_drag_delete},
    {NT_OPEN, "ADVANCED CONTROL 1", 0, 0, 0, 0},
    {NT_OPEN, "CONTROLS_MAPPING", 0, 0, 0, 0},
    {NT_LOG, "done", 0, 0, 0, 0},
};

/* "rptest noime" (with replay files A.Vcr, B.Vcr and a third in ReplayDir): Rename A to the existing B (REPLAY OVERWRITE
   CONFIRM, Yes), Delete of the picked file, PLAY REPLAY of the next one, the studio's maximized page shown bare by Select
   and back. It renames and deletes replay files: back up UserData first. */
static const NavStep k_rptest[] = {
    {NT_LOG, "start", 0, 0, 0, 0},
    {NT_CODE, "Check, then goto replay", 0, 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_REPLAYRENAMESELECT", 0, 0, 0, 0},
    {NT_KEY, "Right", PLAT_BTN_RIGHT, 0, 0, 0},
    {NT_KEY, "Cross: B", PLAT_BTN_CROSS, 0, 0, 0},
    {NT_KEY, "Start: Enter (EnterTarget)", PLAT_BTN_START, 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_REPLAYRENAMECONFIRM", 0, 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_TODELETEREPLAY", 0, 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_DELETEREPLAY", 0, 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_PLAYREPLAY", 0, 0, 0, 0},
    {NT_LOG, "studio", 0, 0, 0, 0},
    {NT_OPEN, "REPLAY STUDIO MAXIMIZED", 0, 0, 0, 0},
    {NT_KEY, "Select: bare", PLAT_BTN_SELECT, 0, 0, 0},
    {NT_KEY, "Select: studio", PLAT_BTN_SELECT, 0, 0, 0},
    {NT_LOG, "done", 0, 0, 0, 0},
};

static void gartest_line(char *out, size_t cap) {
    char cur[160] = "", def[160] = "";
    if (race_active()) {
        garage_text("APP_TEXTVALUE_CURRENTVEHICLESETUP", cur, sizeof(cur));
        garage_text("APP_TEXTVALUE_FAVORITEGARAGESETUP", def, sizeof(def));
    }
    snprintf(out, cap, "| setups %d pick %d first \"%s\" delete shown %d save \"%s\" | \"%s\" \"%s\" | controller tabs shown %d | "
             "controls rows %d | session %d msg \"%s\"", garage_file_count(), garage_file_picked(), garage_file_row(0),
             garage_visible("APP_BUTTON_GARAGE_TODELETESETUP"), textinput_text("TEXTINPUT_GARAGE_SAVEFILE"), cur, def,
             shown_gizmo("APP_BUTTON_ONLYSETUPPHASE") != 0, controls_rows(), race_active(), apps_message());
}

/* "basictest track=Brianza_JR" (port tool; PORTING "The sliders, the text boxes, the widgets' own Offset keys and the
   select boxes' lines (the game's rule)"): a session loaded from the menus, the garage's BASIC page shown, then the
   gearing slider pressed at the middle of its track, held at its right end and let go; at each step a line (each row's
   "Custom" or its value, the estimates) and a picture (<port dir>/basic_NN.tga). The real game's page to compare
   with. */
static const char *const k_bt_rows[4] = {"APP_SLIDER_GARAGE_BASICDOWNFORCE", "APP_SLIDER_GARAGE_BASICGEARING", "APP_SLIDER_GARAGE_BASICBALANCE",
                                         "APP_SLIDER_GARAGE_BASICRIDE"};
static int g_bt_shot;

static void bt_state(const char *what) {
    char line[512], est[3][48], txt[32], path[PATH_CAP];
    size_t n;
    int k;
    garage_text("APP_TEXTVALUE_GARAGETOPSPEED", est[0], sizeof(est[0]));
    garage_text("APP_TEXTVALUE_GARAGECORNERING", est[1], sizeof(est[1]));
    garage_text("APP_TEXTVALUE_GARAGEACCELERATION", est[2], sizeof(est[2]));
    n = (size_t)snprintf(line, sizeof(line), "basictest: %s:", what);
    for (k = 0; k < 4 && n < sizeof(line); k++) {
        int custom = garage_slider_text(k_bt_rows[k], txt, sizeof(txt));
        n += (size_t)snprintf(line + n, sizeof(line) - n, " %s %s", k_bt_rows[k] + 23, custom ? txt : "");
        if (!custom && n < sizeof(line)) n += (size_t)snprintf(line + n, sizeof(line) - n, "%.4f", (double)garage_slider_get(k_bt_rows[k]));
    }
    if (n < sizeof(line)) snprintf(line + n, sizeof(line) - n, " | %s | %s | %s", est[0], est[1], est[2]);
    log_line(line);
    snprintf(path, sizeof(path), "%s/basic_%02d.tga", plat_port_dir(), g_bt_shot++);
    glview_shot(path);
}

static const Gizmo *bt_gearing(int *x, int *y, int *right, int *w, int *h) {
    const Gizmo *g = shown_gizmo("APP_SLIDER_GARAGE_BASICGEARING");
    int l, t, r, b;
    if (!g) return 0;
    apps_slider_track(g, &l, &t, &r, &b);
    gizmo_box(g, w, h);
    *x = (l + r) / 2;
    *y = (t + b) / 2;
    *right = r + 6;
    return g;
}

static void bt_shown(void) {
    bt_state("the page shown");
}

static void bt_press(void) {
    int x, y, r, w, h;
    const Gizmo *g = bt_gearing(&x, &y, &r, &w, &h);
    if (!g) {
        log_line("basictest: no gearing slider");
        return;
    }
    apps_pointer(g, w, h, x, y, APPS_POINTER_PRESS, 0.0f, 0.0f);
    apps_pointer(g, w, h, r, y, APPS_POINTER_HELD, 0.1f, 0.0f);
    bt_state("the gearing pressed at its middle, held at its right end");
}

static void bt_release(void) {
    int x, y, r, w, h;
    const Gizmo *g = bt_gearing(&x, &y, &r, &w, &h);
    if (!g) return;
    apps_pointer(g, w, h, r, y, APPS_POINTER_RELEASE, 0.0f, 0.0f);
    bt_state("let go");
}

static void bt_after(void) {
    bt_state("a step after");
}

static const NavStep k_basictest[] = {
    {NT_LOG, "start", 0, 0, 0, 0},
    {NT_FN, "pick track", 0, 0, 0, gt_pick_track},
    {NT_CODE, "Check, then goto practice", 0, 0, 0, 0},
    {NT_PRESS, "APP_BUTTON_CIRCUITSELECT", 0, 0, 0, 0},
    {NT_LOG, "session", 0, 0, 0, 0},
    {NT_OPEN, "ADVANCED PAGE 7 GARAGE", 0, 0, 0, 0},
    {NT_FN, "the page shown", 0, 0, 0, bt_shown},
    {NT_FN, "press and drag", 0, 0, 0, bt_press},
    {NT_FN, "release", 0, 0, 0, bt_release},
    {NT_FN, "after", 0, 0, 0, bt_after},
    {NT_LOG, "done", 0, 0, 0, 0},
};

/* "upbuytest" (port tool, the upgrades' purchase; spec_physique_inventaire 3.4), with "upbuyveh=FILE.veh" (an owned car of
   the series' career), "upbuy=TYPE:LEVEL" and "upbuy2=TYPE:LEVEL" ('_' for a space in a type's name): that car's
   upgrades page (VEHICLE_PAGE_PARTS), the first level picked and its tests logged, a picture (<port dir>/upbuy_0.tga),
   Buy Upgrade pressed (a greyed button takes no press), the state logged, the career file read again from the disk, a
   picture (upbuy_1.tga); then the second level the same way (upbuy_2.tga, upbuy_3.tga); then, with "upbuy3=TYPE:LEVEL",
   a third with Install pressed (upbuy_4.tga, upbuy_5.tga). "CLASS_PACKAGES:N" picks the class package N (0 the first).
   It writes the career: run it on a copy of UserData. */
static void ub_log(const char *what) {
    char line[1600];
    size_t n = (size_t)snprintf(line, sizeof(line), "upbuytest: %s", what);
    apps_test_upgrade_line(line + n, sizeof(line) - n);
    log_line(line);
}

static void ub_shot(int k) {
    char path[PATH_CAP], line[PATH_CAP + 32];
    snprintf(path, sizeof(path), "%s/upbuy_%d.tga", plat_port_dir(), k);
    glview_shot(path);
    snprintf(line, sizeof(line), "upbuytest: picture %s", path);
    log_line(line);
}

static void ub_pick(int k) {
    char line[200];
    snprintf(line, sizeof(line), "upbuytest: level %d of \"%s\" picked: %s", g_upbuy_level[k], g_upbuy_type[k],
             apps_test_upgrade_pick(g_upbuy_type[k], g_upbuy_level[k]) ? "yes" : "not in the upgrade file");
    log_line(line);
    ub_log("before the press");
}

static void ub_after(void) {
    char line[2400];
    size_t n;
    ub_log("after the press");
    n = (size_t)snprintf(line, sizeof(line), "upbuytest: the career file read again: ");
    if (!apps_test_career_reread(line + n, sizeof(line) - n)) snprintf(line + n, sizeof(line) - n, "not read");
    log_line(line);
}

static void ub_car(void) {
    char line[160];
    snprintf(line, sizeof(line), "upbuytest: car %s %s", g_upbuy_veh, apps_test_vehicle(g_upbuy_veh) ? "picked" : "not found in the series");
    log_line(line);
}

static void ub_pick0(void) {
    ub_pick(0);
}

static void ub_pick1(void) {
    ub_pick(1);
}

static void ub_pick2(void) {
    ub_pick(2);
}

static void ub_shot4(void) {
    ub_shot(4);
}

static void ub_shot5(void) {
    ub_shot(5);
}

static void ub_shot0(void) {
    ub_shot(0);
}

static void ub_shot1(void) {
    ub_shot(1);
}

static void ub_shot2(void) {
    ub_shot(2);
}

static void ub_shot3(void) {
    ub_shot(3);
}

/* "mpcreatetest" and "mpjointest" (the multiplayer's pages, spec_multijoueur 3.4, 3.5; with "page" pictures in a
   window): CREATE, the circuit page (the track of "track="), its LOAD CIRCUIT to the rules page, the rules page's LOAD
   CIRCUIT (the track loaded, the server opened on it); JOIN (the LAN search on the loopback), the list's first server,
   LOAD GAME (the join), CLIENT TEAM SELECT and its LOAD CIRCUIT (the server's track loaded). A picture of each page:
   <port dir>/mppage_N.tga. */
static int g_mp_shot;
static void mp_shot(void) {
    char path[PATH_CAP], line[PATH_CAP + 64];
    snprintf(path, sizeof(path), "%s/mppage_%d.tga", plat_port_dir(), g_mp_shot++);
    glview_shot(path);
    snprintf(line, sizeof(line), "mppages: picture %s of page %s", path, nav_page() ? nav_page()->name : "?");
    log_line(line);
}

static void mp_track(void) {
    char line[160];
    snprintf(line, sizeof(line), "mppages: track %s %s", g_auto.track, apps_pick_track(g_auto.track) ? "picked" : "not found");
    log_line(line);
}

static void mp_first_server(void) {
    char line[160];
    snprintf(line, sizeof(line), "mppages: %d server(s) listed; the first one picked: %s", net_list_count(), apps_mp_pick(0) ? "yes" : "no");
    log_line(line);
}

/* "mprules" with "mpcreatetest": on the rules page, each of the server's options (the allowed aids and Forced Driving
   View, Multiplayer.ini's) stepped down once as a press on its left arrow does, the RaceCast rank's three rows stepped
   once too (the type and the minimum up, the maximum down), its text before and after and the value Multiplayer.ini
   then holds logged; a second picture of the page. */
static void mp_rules(void) {
    static const char *const kind[15] = {
        "APP_SPINBOX_MULTIALLOWEDAID_THROTTLE",      "APP_SPINBOX_MULTIALLOWEDAID_ANTILOCK",
        "APP_SPINBOX_MULTIALLOWEDAID_STABILITY",     "APP_SPINBOX_MULTIALLOWEDAID_AUTOSHIFT",
        "APP_SPINBOX_MULTIALLOWEDAID_AUTOCLUTCH",    "APP_SPINBOX_MULTIALLOWEDAID_INVULNERABLE",
        "APP_SPINBOX_MULTIALLOWEDAID_OPPOSITE",      "APP_SPINBOX_MULTIALLOWEDAID_STEERING",
        "APP_SPINBOX_MULTIALLOWEDAID_BRAKING",       "APP_SPINBOX_MULTIALLOWEDAID_SPINRECOVERY",
        "APP_SPINBOX_MULTIALLOWEDAID_AUTOPIT",       "APP_SPINBOX_MULTIFORCEDRIVINGVIEW",
        "APP_SPINBOX_GAMEOPT_MP_RCRANKTYPE",         "APP_SPINBOX_GAMEOPT_MP_RCRANKMIN",
        "APP_SPINBOX_GAMEOPT_MP_RCRANKMAX"};
    static const signed char dir[15] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 2, 1, 1, -1};
    int k;
    if (!g_mp_rules) return;
    for (k = 0; k < 15; k++) {
        const SettingDef *def = settings_find(kind[k]);
        char before[64], after[64], line[300];
        if (!def) {
            snprintf(line, sizeof(line), "mprules: %s: no setting", kind[k]);
            log_line(line);
            continue;
        }
        settings_text(def, before, sizeof(before));
        settings_step(def, dir[k]);
        settings_text(def, after, sizeof(after));
        snprintf(line, sizeof(line), "mprules: %s (%s): \"%s\" -> \"%s\", Multiplayer.ini's value %g", kind[k], def->key, before, after,
                 (double)net_option(def->key, -1));
        log_line(line);
    }
    mp_shot();
}

static const NavStep k_mpcreatetest[] = {
    {NT_LOG, "start", 0, 0, 0, 0},
    {NT_CODE, "Check, then goto multiplayer create", 0, 0, 0, 0},
    {NT_FN, "the creation page", 0, 0, 0, mp_shot},
    {NT_OPEN, "SELECTCIRCUITPAGE", 0, 0, 0, 0},
    {NT_FN, "the track", 0, 0, 0, mp_track},
    {NT_PRESS, "APP_BUTTON_CIRCUITSELECT", 0, 0, 0, 0},
    {NT_FN, "the rules page", 0, 0, 0, mp_shot},
    {NT_FN, "the rules page's server options", 0, 0, 0, mp_rules},
    {NT_PRESS, "APP_BUTTON_MULTIPLAYER_SETTINGSOKBUTTON", 0, 0, 0, 0},
    {NT_LOG, "the track loads", 0, 0, 0, 0},
};

static const NavStep k_mpjointest[] = {
    {NT_LOG, "start", 0, 0, 0, 0},
    {NT_CODE, "Check, then goto multiplayer join", 0, 0, 0, 0},
    {NT_FN, "the server list", 0, 0, 0, mp_first_server},
    {NT_FN, "the server list", 0, 0, 0, mp_shot},
    {NT_PRESS, "APP_BUTTON_MULTIPLAYER_JOIN", 0, 0, 0, 0},
    {NT_LOG, "joining", 0, 0, 0, 0},
    {NT_FN, "CLIENT TEAM SELECT", 0, 0, 0, mp_shot},
    {NT_PRESS, "APP_BUTTON_TEAMDRIVER", 0, 0, 0, 0},
    {NT_LOG, "the track loads", 0, 0, 0, 0},
};

/* The rows the server list shows (k_mpselfjoin), the first one that answered picked as a press on it; how each is
   reached and another version's mark written here only (the list shows the name alone). */
static void mp_list_rows(void) {
    char line[256];
    int i, n = net_list_count(), picked = -1;
    snprintf(line, sizeof(line), "mpselfjoin: %d server(s) listed, this machine's network role %d", n, net_role());
    log_line(line);
    for (i = 0; i < n; i++) {
        NetServerInfo si;
        char a[64];
        if (!net_list_entry(i, &si, a, sizeof(a), 0)) continue;
        char way[64] = "", other[48] = "";
        if (!net_list_way(i, way, sizeof(way))) way[0] = 0;
        if (!net_list_other(i, other, sizeof(other))) other[0] = 0;
        snprintf(line, sizeof(line), "mpselfjoin: row %d \"%s\" at %s%s%s%s%s%s%s", i, si.name, a, way[0] ? " [" : "", way, way[0] ? "]" : "",
                 other[0] ? " [" : "", other, other[0] ? "]" : "");
        log_line(line);
        if (picked < 0 && !net_list_pending(i)) picked = i;
    }
    if (picked >= 0) apps_mp_pick(picked);
}

static const NavStep k_mpselfjoin[] = {
    {NT_LOG, "start", 0, 0, 0, 0},
    {NT_CODE, "Check, then goto multiplayer join", 0, 0, 0, 0},
    {NT_FN, "the server list", 0, 0, 0, mp_list_rows},
    {NT_FN, "the server list", 0, 0, 0, mp_list_rows},
    {NT_FN, "the server list", 0, 0, 0, mp_shot},
    {NT_PRESS, "APP_BUTTON_MULTIPLAYER_JOIN", 0, 0, 0, 0},
    {NT_LOG, "joining", 0, 0, 0, 0},
};

/* "mpownlist=T" (test): the host at the monitor opens the server list as its page (the JOIN tab itself opens the
   monitor while a session is loaded), the list refreshed (his own server not in it: "mpselfjoin: N server(s) listed"),
   LOAD GAME: back to the monitor, the server kept. */
static void mp_list_refresh(void) {
    net_list_refresh();
}

static const NavStep k_mpownlist[] = {
    {NT_LOG, "start", 0, 0, 0, 0},
    {NT_OPEN, "MPLOBBY", 0, 0, 0, 0},
    {NT_FN, "the list refreshed", 0, 0, 0, mp_list_refresh},
    {NT_FN, "the server list", 0, 0, 0, mp_list_rows},
    {NT_FN, "the server list", 0, 0, 0, mp_shot},
    {NT_PRESS, "APP_BUTTON_MULTIPLAYER_JOIN", 0, 0, 0, 0},
    {NT_LOG, "after LOAD GAME", 0, 0, 0, 0},
};

static const NavStep k_upbuytest[] = {
    {NT_LOG, "start", 0, 0, 0, 0},
    {NT_FN, "the car", 0, 0, 0, ub_car},
    {NT_OPEN, "VEHICLE_PAGE_PARTS", 0, 0, 0, 0},
    {NT_FN, "the first level", 0, 0, 0, ub_pick0},
    {NT_FN, "picture before", 0, 0, 0, ub_shot0},
    {NT_PRESS, "APP_BUTTON_CAREER_BUYUPGRADE", 0, 0, 0, 0},
    {NT_FN, "after", 0, 0, 0, ub_after},
    {NT_FN, "picture after", 0, 0, 0, ub_shot1},
    {NT_FN, "the second level", 0, 0, 0, ub_pick1},
    {NT_FN, "picture before", 0, 0, 0, ub_shot2},
    {NT_PRESS, "APP_BUTTON_CAREER_BUYUPGRADE", 0, 0, 0, 0},
    {NT_FN, "after", 0, 0, 0, ub_after},
    {NT_FN, "picture after", 0, 0, 0, ub_shot3},
    {NT_FN, "the third level", 0, 0, 0, ub_pick2},
    {NT_FN, "picture before", 0, 0, 0, ub_shot4},
    {NT_PRESS, "APP_BUTTON_CAREER_INSTALLUPGRADE", 0, 0, 0, 0},
    {NT_FN, "after", 0, 0, 0, ub_after},
    {NT_FN, "picture after", 0, 0, 0, ub_shot5},
    {NT_LOG, "done", 0, 0, 0, 0},
};

static void upbuy_line(char *out, size_t cap) {
    apps_test_upgrade_line(out, cap);
}

static void rptest_line(char *out, size_t cap) {
    char *names = 0;
    const char *p;
    int n = replay_list(apps_root(), &names), i;
    size_t used = (size_t)snprintf(out, cap, "| %d replays:", n);
    for (i = 0, p = names; i < n && p && used < cap; i++, p += strlen(p) + 1) {
        used += (size_t)snprintf(out + used, cap - used, " \"%s\"", p);
    }
    free(names);
    if (used < cap) snprintf(out + used, cap - used, " | box \"%s\" replay mode %d bare %d msg \"%s\"", textinput_text("TEXTINPUT_RENAMEREPLAY"),
                             race_replay_mode_on(), g_bare_page != 0, apps_message());
}

/* The test scripts: word of autotest.txt (g_navtest is its index + 1), steps, extra state for the log line. */
static const struct {
    const NavStep *steps;
    int count;
    void (*line)(char *out, size_t cap);
} k_scripts[] = {
    {k_navtest, (int)(sizeof(k_navtest) / sizeof(k_navtest[0])), profile_line},
    {k_ctltest, (int)(sizeof(k_ctltest) / sizeof(k_ctltest[0])), ctltest_line},
    {k_gartest, (int)(sizeof(k_gartest) / sizeof(k_gartest[0])), gartest_line},
    {k_rptest, (int)(sizeof(k_rptest) / sizeof(k_rptest[0])), rptest_line},
    {k_proftest, (int)(sizeof(k_proftest) / sizeof(k_proftest[0])), profile_line},
    {k_careertest, (int)(sizeof(k_careertest) / sizeof(k_careertest[0])), careertest_line},
    {k_champtest, (int)(sizeof(k_champtest) / sizeof(k_champtest[0])), champtest_line},
    {k_basictest, (int)(sizeof(k_basictest) / sizeof(k_basictest[0])), gartest_line},
    {k_upbuytest, (int)(sizeof(k_upbuytest) / sizeof(k_upbuytest[0])), upbuy_line},
    {k_mpcreatetest, (int)(sizeof(k_mpcreatetest) / sizeof(k_mpcreatetest[0])), 0},
    {k_mpjointest, (int)(sizeof(k_mpjointest) / sizeof(k_mpjointest[0])), 0},
    {k_mpselfjoin, (int)(sizeof(k_mpselfjoin) / sizeof(k_mpselfjoin[0])), 0},
    {k_mpownlist, (int)(sizeof(k_mpownlist) / sizeof(k_mpownlist[0])), 0},
};

/* The gizmo of that kind on the current page or its layer, 0 when absent or hidden. */
static const Gizmo *shown_gizmo(const char *kind) {
    Layer *layer = nav_layer();
    Page *page = nav_page();
    int i;
    for (i = 0; page && i < page->gizmo_count; i++) {
        if (str_eq(page->gizmos[i].kind, kind) && !skip_gizmo(&page->gizmos[i])) return &page->gizmos[i];
    }
    for (i = 0; layer && i < layer->gizmo_count; i++) {
        if (str_eq(layer->gizmos[i].kind, kind) && !skip_gizmo(&layer->gizmos[i])) return &layer->gizmos[i];
    }
    return 0;
}

/* "mpreturns=N,G" (g_mpreturns): each frame, in the session the leave armed G s after the arrival; in the menus the
   JOIN tab, the server's row, LOAD GAME, a failed join tried again. */
static void mpreturns_frame(Nav *nav) {
    char line[200];
    uint64_t now = thread_now_us();
    if (race_active()) {
        g_mpret_st = 0;
        /* in the session (back; the server's clock taken): he leaves G s later */
        if (!g_mpreturn_in && g_mpleavetrack < 0 && g_mpreturn_n < g_mpreturns && net_role() == NET_ROLE_CLIENT && net_own_slot() >= 0 &&
            race_clock() > 2.0) {
            g_mpreturn_in = 1;
            g_mpleavetrack = (float)race_clock() + g_mpleave_gap;
            snprintf(line, sizeof(line), "mpreturns: in the session (return %d of %d) at %.1f s, leaves at %.1f s", g_mpreturn_n, g_mpreturns,
                     race_clock(), (double)g_mpleavetrack);
            log_line(line);
        }
        return;
    }
    g_mpreturn_in = 0;
    if (g_mpret_st == 3 && nav_page() && str_eq(nav_page()->name, "JOIN FAILURE PAGE")) {
        snprintf(line, sizeof(line), "mpreturns: the join of return %d failed: tried again from the list", g_mpreturn_n);
        log_line(line);
        run_code(nav, "Reset Main Nav Menu");
        nav_open(PAGE_MAIN);
        g_mpret_st = 1;
    }
    if (g_mpret_st == 1) {
        run_code(nav, "Check, then goto multiplayer join");
        g_mpret_st = 2;
        g_mpret_t0 = now;
        g_mpret_seen = 0;
    } else if (g_mpret_st == 2) {
        int i;
        for (i = 0; i < net_list_count(); i++) {
            NetServerInfo si;
            char a[64];
            if (!net_list_entry(i, &si, a, sizeof(a), 0) || strcmp(si.build, "another version") == 0 || net_list_pending(i)) continue;
            if (!g_mpret_seen) g_mpret_seen = now;
            if (now - g_mpret_seen < 1000000u) break;
            snprintf(line, sizeof(line), "mpreturns: the list shows \"%s\" at %s (%.1f s after it opened): LOAD GAME", si.name, a,
                     (double)(now - g_mpret_t0) * 1e-6);
            log_line(line);
            apps_mp_pick(i);
            apps_button("APP_BUTTON_MULTIPLAYER_JOIN");
            g_mpret_st = 3;
            break;
        }
        if (g_mpret_st == 2 && now - g_mpret_t0 > 90000000u) {
            log_line("mpreturns: the list showed no server in 90 s");
            g_mpret_st = 0;
        }
    }
}

/* "mpleavetrack=T": the session left at its clock T ("Check, then goto Main", then the button's "Reset Main Nav Menu",
   as LEAVE TRACK's Do_Page MAIN MENU); 1 when it was left. */
int mpleavetrack_frame(Nav *nav) {
    char line[128];
    if (g_mpreturns) mpreturns_frame(nav);
    if (g_mpleavetrack < 0 || !race_active() || race_clock() < g_mpleavetrack) return 0;
    snprintf(line, sizeof(line), "mpleavetrack: the session left at %.1f s, network role %d", (double)race_clock(), net_role());
    log_line(line);
    g_mpleavetrack = -1.0f;
    run_code(nav, "Check, then goto Main");
    run_code(nav, "Reset Main Nav Menu");
    if (g_mpreturns) {
        g_mpreturn_n++;
        g_mpret_st = 1;
        g_mpthenlist_on = 1;
    } else if (g_mpthenlist && !g_mpu.on)
        g_navtest = 12;
    snprintf(line, sizeof(line), "mpleavetrack: in the menus (page %s), network role %d", nav_page() ? nav_page()->name : "?", net_role());
    log_line(line);
    return 1;
}

/* ~MP Box Keys (port.h): the multiplayer's boxes the game's menus give no key (JOIN FAILURE PAGE, NO_PLAYER_CARS_PAGE,
   MULTI CLIENT PASSWORD ENTRY: no EnterTarget, no EscTarget; the game closes them with the mouse only): Enter or the
   pad's Cross presses the message's button (the failure's Back, the bouncer), Escape or Circle goes back to the server
   list (MPLOBBY; the password's page has no other way back). The password's Enter stays its box's ("Initiate
   multiplayer Join"). 1 when the key acted. */
int mp_box_key(Nav *nav, int esc) {
    static const char *const boxes[3] = {"JOIN FAILURE PAGE", "NO_PLAYER_CARS_PAGE", "MULTI CLIENT PASSWORD ENTRY"};
    static const char *const accept[2] = {"GENERIC_BUTTON_NORMAL", "GENERIC_BOUNCER"};
    const Page *page = nav_page();
    char line[160];
    int b, k;
    if (!port_on(PORT_MP_BOX_KEYS) || !page) return 0;
    for (b = 0; b < 3 && !str_eq(page->name, boxes[b]); b++) {
    }
    if (b == 3 || (esc ? page->esc_target[0] : page->enter_target[0])) return 0;
    if (esc) {
        snprintf(line, sizeof(line), "mp: %s closed by %s: the server list", page->name, "Escape / Circle");
        log_line(line);
        return nav_open("MPLOBBY");
    }
    if (b == 2) return 0;
    for (k = 0; k < 2; k++) {
        const Gizmo *g = shown_gizmo(accept[k]);
        if (!g) continue;
        snprintf(line, sizeof(line), "mp: %s closed by %s: its button", page->name, "Enter / Cross");
        log_line(line);
        press_gizmo(nav, g, 0);
        return 1;
    }
    return 0;
}

/* JOIN FAILURE PAGE opened (LOAD GAME's join refused, timed out or lost): its reason and whether its button shows. */
void join_failure_log(void) {
    char why[128], line[240];
    const Gizmo *g = shown_gizmo("GENERIC_BUTTON_NORMAL");
    net_join_state(why, sizeof(why));
    snprintf(line, sizeof(line), "mp: JOIN FAILURE PAGE: \"%s\"; its button %s", why, g ? "shown" : "hidden");
    log_line(line);
}

/* "mpusedtest" (g_mpu): the client's steps, each on the page it needs, timed from the page's opening. The main menu: the
   JOIN tab (at the start; with "mpthenlist" again once the session is left). The JOIN tab: the list's first row of this
   version that answered clicked 1 s after it shows (its cars in use asked), the page's picture 2 s later, then LOAD GAME.
   CLIENT TEAM SELECT, at each visit: its picture as it opens; at the first, with "mpusedveh=", a click on that car (the
   tree's team then its line), a picture, the car taken as the profile's and LOAD CIRCUIT pressed, a picture; then
   "mpusedfree=" clicked (at a later visit only when the car chosen is in use), a picture, at the first "mpusedhold="
   waited (a picture at its end), LOAD CIRCUIT. Pictures: <port dir>/mpused_N.tga, each logged with the cars in use known. */
static int g_mpu_clicked; /* (a click of mpused_frame this frame) */

static void mpu_shot(const char *what) {
    static int n;
    char path[PATH_CAP], used[400], line[PATH_CAP + 640];
    snprintf(path, sizeof(path), "%s/mpused_%d.tga", plat_port_dir(), n++);
    glview_shot(path);
    net_used_line(used, sizeof(used));
    snprintf(line, sizeof(line), "mpusedtest: picture %s (%s) of page %s; the cars in use: %s; the message \"%s\"", path, what,
             nav_page() ? nav_page()->name : "?", used, apps_message());
    log_line(line);
}

static void mpu_press(Nav *nav, const char *kind) {
    const Gizmo *g = shown_gizmo(kind);
    char line[160];
    snprintf(line, sizeof(line), "mpusedtest: %s %s", kind, g ? "pressed" : "hidden or absent");
    log_line(line);
    if (g) press_gizmo(nav, g, 0);
    g_mpu_clicked = 1;
}

static void mpu_click(const char *veh) {
    char line[400];
    int r = apps_test_vehicle_click(veh);
    g_mpu_clicked = 1;
    snprintf(line, sizeof(line), "mpusedtest: %s clicked: %s; the message \"%s\"", veh, r ? "chosen" : "not chosen", apps_message());
    log_line(line);
}

static void mpused_team(Nav *nav, double t) {
    int first = g_mpu.visits == 1, tried = first && g_mpu.veh[0];
    double b = tried ? 6.5 : 1.5, end = first && g_mpu.hold > b + 3.5 ? g_mpu.hold : b + 3.5;
    char line[200];
    switch (g_mpu.step) {
    case 0:
        if (t < 1.5) break;
        mpu_shot(first ? "CLIENT TEAM SELECT as it opens" : "CLIENT TEAM SELECT again");
        g_mpu.step = tried ? 1 : 5;
        break;
    case 1:
        if (t < 2.5) break;
        mpu_click(g_mpu.veh);
        g_mpu.step = 2;
        break;
    case 2:
        if (t < 4.0) break;
        mpu_shot("the car in use clicked");
        g_mpu.step = 3;
        break;
    case 3:
        if (t < 5.0) break;
        snprintf(line, sizeof(line), "mpusedtest: %s taken as the profile's car: %s", g_mpu.veh, apps_test_vehicle(g_mpu.veh) ? "yes" : "no");
        log_line(line);
        mpu_press(nav, "APP_BUTTON_TEAMDRIVER");
        g_mpu.step = 4;
        break;
    case 4:
        if (t < 6.5) break;
        mpu_shot("LOAD CIRCUIT pressed with the car in use");
        g_mpu.step = 5;
        break;
    case 5:
        if (t < b + 1.0) break;
        if (g_mpu.free[0] && (first || apps_mp_used_chosen())) mpu_click(g_mpu.free);
        g_mpu.step = 6;
        break;
    case 6:
        if (t < b + 2.5) break;
        mpu_shot("before LOAD CIRCUIT");
        g_mpu.step = 7;
        break;
    case 7:
        if (t < end) break;
        if (first && g_mpu.hold > 0) mpu_shot("after the wait");
        mpu_press(nav, "APP_BUTTON_TEAMDRIVER");
        g_mpu.step = 8;
        break;
    case 8:
        if (t < end + 2.0) break;
        mpu_shot("LOAD CIRCUIT refused");
        g_mpu.step = 9;
        break;
    default:
        break;
    }
}

int mpused_frame(Nav *nav) {
    static const Page *last;
    static uint64_t t0, seen;
    static int row = -1, picked;
    const Page *page = nav_page();
    double t;
    char line[200];
    g_mpu_clicked = 0;
    if (!g_mpu.on || !page) return 0;
    if (page != last || !t0) last = page, t0 = thread_now_us(), seen = 0, picked = 0;
    t = (double)(thread_now_us() - t0) * 1e-6;
    if (str_eq(page->name, "CLIENT TEAM SELECT")) {
        if (!g_mpu.in_team) {
            g_mpu.in_team = 1;
            g_mpu.visits++;
            g_mpu.step = 0;
        }
        mpused_team(nav, t);
        return g_mpu_clicked;
    }
    g_mpu.in_team = 0;
    if (net_role() != NET_ROLE_NONE || apps_mp_join_pending(0) || g_menu_rejoin.on || race_active()) {
        t0 = 0;
        return g_mpu_clicked;
    }
    if (str_eq(page->name, PAGE_MAIN)) {
        if (t >= 2.0 && (!g_mpu.started || (g_mpthenlist && g_mpu.joined))) {
            g_mpu.started = 1;
            g_mpu.joined = 0;
            log_line("mpusedtest: the JOIN tab");
            run_code(nav, "Check, then goto multiplayer join");
        } else if (g_mpu.started && g_mpu.joined && !g_mpthenlist && !g_mpu.menu_shot && t >= 3.0) {
            g_mpu.menu_shot = 1;
            mpu_shot("the main menu after the session");
        } else if (g_mpu.menu_shot && t >= 6.0) {
            log_line("mpusedtest: done, the run ends");
            net_shutdown();
            plat_exit();
        }
        return g_mpu_clicked;
    }
    if (!str_eq(page->name, "MPLOBBY") || g_mpu.joined) return g_mpu_clicked;
    if (!seen) {
        int i;
        for (i = 0; i < net_list_count(); i++) {
            NetServerInfo si;
            char a[64];
            if (!net_list_entry(i, &si, a, sizeof(a), 0) || net_list_pending(i) || strcmp(si.build, "another version") == 0) continue;
            row = i;
            seen = thread_now_us();
            break;
        }
        return g_mpu_clicked;
    }
    t = (double)(thread_now_us() - seen) * 1e-6;
    if (!picked && t >= 1.0) {
        picked = 1;
        snprintf(line, sizeof(line), "mpusedtest: the list's row %d clicked: %s", row, apps_mp_pick(row) ? "yes" : "no");
        log_line(line);
        g_mpu_clicked = 1;
    } else if (picked == 1 && t >= 3.0) {
        picked = 2;
        mpu_shot("the server list, the row clicked");
    } else if (picked == 2 && t >= 4.0) {
        picked = 3;
        g_mpu.joined = 1;
        mpu_press(nav, "APP_BUTTON_MULTIPLAYER_JOIN");
    }
    return g_mpu_clicked;
}

/* Called once per frame in the menus: the keys of the step due now, and the cursor moved for a tap or a press. */
unsigned navtest_frame(Nav *nav, int *cursor_x, int *cursor_y, int *tap) {
    static int frame, step;
    char line[768];
    unsigned keys = 0;
    const NavStep *steps;
    int n;
    if (!g_navtest) return 0;
    {
        /* (a script set later in the run, "mpownlist" then "mpthenlist": its steps from the first) */
        static int which;
        if (which != g_navtest) which = g_navtest, frame = step = 0;
    }
    steps = k_scripts[g_navtest - 1].steps;
    n = k_scripts[g_navtest - 1].count;
    if (step > n) return 0;
    ++frame;
    if (frame % 90 == 45 && step > 0) {
        /* Half way between two steps: the state the step left. */
        const Page *page = nav_page();
        Layer *ul = 0;
        const Page *under = nav_under(&ul);
        snprintf(line, sizeof(line), "navtest %d (%s): page \"%s\" depth %d modal %d under \"%s\" mode %d box \"%s\" keyboard %d", step,
                 steps[step - 1].arg, page ? page->name : "", nav_depth(), page ? page->modal : 0, under ? under->name : "",
                 nav_game_mode(), textinput_text("TEXTINPUT_NEWPROFILENAME"), textinput_active());
        if (k_scripts[g_navtest - 1].line) {
            size_t used = strlen(line);
            k_scripts[g_navtest - 1].line(line + used, sizeof(line) - used);
        }
        log_line(line);
        if (step == n) step++;
    }
    if (frame % 90 || step >= n) return 0;
    switch (steps[step].type) {
    case NT_KEY:
        keys = steps[step].key;
        break;
    case NT_CODE:
        run_code(nav, steps[step].arg);
        break;
    case NT_OPEN:
        nav_open(steps[step].arg);
        break;
    case NT_TAP:
        *cursor_x = steps[step].x;
        *cursor_y = steps[step].y;
        *tap = 1;
        break;
    case NT_NAME: {
        char name[48], *c;
        str_copy(name, sizeof(name), g_navtest == 5 ? g_proftest_name : profile_current());
        if (g_navtest != 5) {
            for (c = name; *c; c++) *c = (char)toupper((unsigned char)*c);
        }
        textinput_set("TEXTINPUT_NEWPROFILENAME", name);
        break;
    }
    case NT_FN:
        steps[step].fn();
        break;
    case NT_ADJUST: {
        const Gizmo *g = shown_gizmo(steps[step].arg);
        if (g) apps_adjust(g, steps[step].x);
        else {
            snprintf(line, sizeof(line), "navtest: %s hidden or absent", steps[step].arg);
            log_line(line);
        }
        break;
    }
    case NT_PRESS: {
        const Gizmo *g = shown_gizmo(steps[step].arg);
        if (g) {
            int w, h;
            gizmo_box(g, &w, &h);
            *cursor_x = g->x + w / 2;
            *cursor_y = g->y + h / 2;
            *tap = 1;
        } else {
            snprintf(line, sizeof(line), "navtest: %s hidden or absent", steps[step].arg);
            log_line(line);
        }
        break;
    }
    default:
        break;
    }
    step++;
    return keys;
}

/* "sessiontest" (autotest.txt, with track=...): the monitor's session buttons of a Grand Prix weekend and the menu of
   Escape, one step every 150 frames once the track is loaded, a line "sessiontest N (...)" after each (spec_menus_seance_
   options 10.7: Add AI, Boot, the lap list, Finish Session, Next Session to the qualifying, its simulation and the
   race grid, Escape before the green (the race again), after it (retired), Finish Session in the race, LEAVE TRACK and
   the results files). */
enum { SES_T_LOG, SES_T_PRESS, SES_T_ROW, SES_T_KEY, SES_T_GREEN };
static const struct {
    int type;
    const char *arg;
    unsigned key;
} k_sestest[] = {
    {SES_T_LOG, "practice 1", 0},
    {SES_T_ROW, "row 2", 1},
    {SES_T_PRESS, "APP_BUTTON_MULTIPLAYER_KICK", 0},
    {SES_T_LOG, "after Boot", 0},
    {SES_T_PRESS, "APP_BUTTON_MULTIPLAYER_ADDAI", 0},
    {SES_T_LOG, "after Add AI", 0},
    {SES_T_ROW, "row 1", 0},
    {SES_T_ROW, "row 1 again: lap list", 0},
    {SES_T_LOG, "lap list", 0},
    {SES_T_ROW, "back to the standings", 0},
    {SES_T_PRESS, "APP_BUTTON_FINISHSESSION", 0},
    {SES_T_LOG, "after Finish Session", 0},
    {SES_T_PRESS, "APP_BUTTON_NEXTSESSION", 0},
    {SES_T_LOG, "qualifying", 0},
    {SES_T_PRESS, "APP_BUTTON_NEXTSESSION", 0},
    {SES_T_LOG, "warm-up, grid from the qualifying", 0},
    {SES_T_PRESS, "APP_BUTTON_NEXTSESSION", 0},
    {SES_T_LOG, "race", 0},
    {SES_T_PRESS, "APP_BUTTON_TOREALTIME", 0},
    {SES_T_KEY, "Start in the car", PLAT_BTN_START},
    {SES_T_LOG, "menu of Escape", 0},
    {SES_T_KEY, "Cross: Exit To Monitor before the green", PLAT_BTN_CROSS},
    {SES_T_LOG, "race again", 0},
    {SES_T_PRESS, "APP_BUTTON_TOREALTIME", 0},
    {SES_T_GREEN, "green + 10 s", 0},
    {SES_T_KEY, "Start in the car", PLAT_BTN_START},
    {SES_T_LOG, "menu of Escape after the green", 0},
    {SES_T_KEY, "Cross: Exit To Monitor (retired)", PLAT_BTN_CROSS},
    {SES_T_LOG, "retired", 0},
    {SES_T_PRESS, "APP_BUTTON_FINISHSESSION", 0},
    {SES_T_LOG, "race simulated", 0},
    {SES_T_PRESS, "APP_BUTTON_BACKTOMAIN", 0},
    {SES_T_LOG, "track left", 0},
};

static const char *sestest_state(const char *kind) {
    Layer *layer = nav_layer();
    Page *page = nav_page();
    int i;
    for (i = 0; page && i < page->gizmo_count; i++) {
        if (str_eq(page->gizmos[i].kind, kind)) return nav_widget_state(&page->gizmos[i]) == WIDGET_HIDDEN ? "hidden" : "shown";
    }
    for (i = 0; layer && i < layer->gizmo_count; i++) {
        if (str_eq(layer->gizmos[i].kind, kind)) return nav_widget_state(&layer->gizmos[i]) == WIDGET_HIDDEN ? "hidden" : "shown";
    }
    return "absent";
}

static void sestest_log(int step, const char *what) {
    static const char *const buttons[7] = {"APP_BUTTON_TOREALTIME", "APP_BUTTON_FINISHSESSION", "APP_BUTTON_NEXTSESSION",
                                          "APP_BUTTON_MULTIPLAYER_KICK", "APP_BUTTON_MULTIPLAYER_ADDAI",
                                          "APP_BUTTON_MULTIPLAYER_RESTART_RACE", "APP_BUTTON_MULTIPLAYER_RESTART_EVENT"};
    char line[512], clock[48] = "";
    const char *labels[4];
    const Page *page = nav_page();
    int k, sel = 0, n, rows;
    if (race_active()) race_session_clock(clock, sizeof(clock));
    n = snprintf(line, sizeof(line), "sessiontest %d (%s): page \"%s\" session \"%s\" time \"%s\" driving %d green %d ai %d", step, what,
                 page ? page->name : "", race_active() ? race_session_name() : "", clock, race_driving(), race_green(), ai_count());
    for (k = 0; k < 7 && n < (int)sizeof(line); k++) n += snprintf(line + n, sizeof(line) - n, " %s=%s", buttons[k] + 11, sestest_state(buttons[k]));
    log_line(line);
    k = race_exit_menu(labels, 4, &sel);
    if (k > 0) {
        int i;
        n = snprintf(line, sizeof(line), "sessiontest menu:");
        for (i = 0; i < k && n < (int)sizeof(line); i++) n += snprintf(line + n, sizeof(line) - n, " %s\"%s\"", i == sel ? "*" : "", labels[i]);
        log_line(line);
    }
    for (rows = 0; rows < race_field_n(); rows++) {
        char row[200];
        if (!apps_grid_line(rows, row, sizeof(row))) break;
        snprintf(line, sizeof(line), "sessiontest grid %s", row);
        log_line(line);
    }
    snprintf(line, sizeof(line), "sessiontest results \"%s\" restart \"%s\"", race_results_file(), race_restart_note());
    log_line(line);
    {
        /* The safety car of every session but a test day (spec_safetycar 3.3.3): its states, where it stands, and its
           reference point beside its place (the game puts the one on the other, spec_safetycar 3.3.10). */
        float pos[3] = {0, 0, 0}, rot[9], ref[3] = {0, 0, 0}, place[3] = {0, 0, 0};
        int shown = race_active() && ai_safety_car(pos, rot, 0, 0, 0, 0, 0, 0, 0);
        if (shown) ai_safety_car_place(ref, place);
        snprintf(line, sizeof(line),
                 "sessiontest safety car: shown %d, states %d, at %.1f %.1f %.1f, reference point %.3f %.3f %.3f, place %.3f %.3f %.3f",
                 shown, ai_sc_bits(), (double)pos[0], (double)pos[1], (double)pos[2], (double)ref[0], (double)ref[1], (double)ref[2],
                 (double)place[0], (double)place[1], (double)place[2]);
        log_line(line);
    }
    {
        /* The garages (spec_nombre_adversaires 3.3): kept from session to session, Add AI searches, Boot frees. */
        char gar[200 + 48 * ai_count()];
        if (ai_garage_line(gar, sizeof(gar))) log_line(gar);
    }
}

/* Once per frame: the step due now (a press moves the cursor and taps; a key is given to the frame). */
unsigned sessiontest_frame(int *cursor_x, int *cursor_y, int *tap) {
    static int frame, step, green_wait;
    int n = (int)(sizeof(k_sestest) / sizeof(k_sestest[0]));
    unsigned keys = 0;
    if (!g_sessiontest || step >= n || g_auto.stage < 2) return 0;
    if (++frame % 150) return 0;
    switch (k_sestest[step].type) {
    case SES_T_LOG:
        sestest_log(step, k_sestest[step].arg);
        break;
    case SES_T_PRESS: {
        const Gizmo *g = shown_gizmo(k_sestest[step].arg);
        if (g && !race_driving()) {
            int w, h;
            gizmo_box(g, &w, &h);
            *cursor_x = g->x + w / 2;
            *cursor_y = g->y + h / 2;
            *tap = 1;
        } else {
            char line[160];
            snprintf(line, sizeof(line), "sessiontest %d: %s hidden or absent", step, k_sestest[step].arg);
            log_line(line);
        }
        break;
    }
    case SES_T_ROW:
        if (!race_driving()) apps_grid_press((int)k_sestest[step].key);
        break;
    case SES_T_KEY:
        keys = k_sestest[step].key;
        break;
    case SES_T_GREEN:
        /* Held until the green, then 10 s more; given up when the car is not driven any more. */
        if (!race_driving()) {
            sestest_log(step, "not driving while waiting for the green");
            break;
        }
        if (!race_green()) return 0;
        if (++green_wait < 4) return 0;
        if (g_st_laps > 0) {
            /* The AI's own laps first (to set against the simulated ones). */
            RaceStanding st[race_field_n()];
            if (race_standings(st, race_field_n()) < 1 || st[0].laps < g_st_laps) return 0;
        }
        break;
    default:
        break;
    }
    step++;
    if (step >= n) log_line("sessiontest done");
    return keys;
}
