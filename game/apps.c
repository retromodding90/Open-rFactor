/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The menus' applications (the game's APP_ widgets of the pages): the catalogue's series and the profile, the game
   modes, the vehicle chosen, its upgrades and skins, the frame and the requests to the main loop. The rest is in the
   apps_*.c files (apps_internal.h). */

#include "apps.h"

#include "ai.h"
#include "apps_internal.h"
#include "career.h"
#include "common.h"
#include "content.h"
#include "controls.h"
#include "credits.h"
#include "display.h"
#include "fsutil.h"
#include "gamerand.h"
#include "garage.h"
#include "glview.h"
#include "lang.h"
#include "modfs.h"
#include "net.h"
#include "nethash.h"
#include "particles.h"
#include "physics.h"
#include "plat.h"
#include "port.h"
#include "profile.h"
#include "race.h"
#include "replay.h"
#include "rfm.h"
#include "settings.h"
#include "sound.h"
#include "spin.h"
#include "textinput.h"

#include <ctype.h>
#include <string.h>
#include <strings.h>

static void quoted_value(const char *text, const char *key, char *out, size_t cap);

const Menu *g_apps_menu;
char g_game_root[PATH_CAP];
char g_ui_dir[PATH_CAP];
/* The current profile's name ("" before the first profile is made). */
char g_player_name[48];
Catalog *g_cat;
RfmList g_rfms;
int g_rfm = -1;
/* The rFm season picked in the season list (-1: none), and the owned vehicle (its career ID) CONTINUE kept for the
   season about to be created (-1). */
int g_season = -1;
int g_season_vehicle = -1;
Career g_career;
/* Bumped at each change of the career (purchase, sale, season, filter, another rFm or profile): the lists computed from
   it (season states, owned vehicles found in the catalogue, the season's vehicles, statistics) are made again. */
unsigned g_career_gen = 1;
UpgradeSet g_upgrades;
char g_upgrades_for[PATH_CAP];
int g_upgrade_type = -1;
int g_upgrade_level = -1;
unsigned char g_up_open[UPG_TYPES];
unsigned char g_up_pkg_open;
/* The levels the showroom's car is shown with on the upgrades page (a list the game keeps): the car's installed levels
   (none for a car not owned) when the page comes or the car changes, a picked level's type set to it, a picked class's
   types to its levels; the tree marks those levels with " *". */
int g_up_prev[UPG_TYPES];
char g_up_prev_car[PATH_CAP];
/* Open flags of the vehicle and track tree folders, one per catalog row (as many as the catalog has). */
static unsigned char *g_tree_open_flags, *g_track_open_flags;
static int g_tree_open_n, g_track_open_n;
int g_game_mode;
VehicleDeal *g_deals;
int g_deal_count;
char g_msg[192];
static char g_status[96];
Row *g_rows;
int g_row_count, g_row_cap;
char *g_row_chars;
int g_scroll[LIST_KINDS];
/* The game's scroll boxes (the vehicle and upgrade trees, under the game's mouse): units of the menus' space past the
   first line shown (box_pos). */
int g_scroll_u[LIST_KINDS];
/* POPUP_CONTROL_SET is open over the controls page while the controls wait for an input. */
int g_control_popup;
int g_pressed_timer;
/* Frames left while the upgrade list is on screen; the picked level is previewed on the car meanwhile. */
int g_up_preview;
int g_request;
/* The multiplayer's pages (below, "the multiplayer's pages"): the server list's row picked, a server to open once its
   track is loaded, a join awaited. */
int g_mp_pick = -1, g_mp_host_pending, g_mp_join_pending, g_mp_team, g_mp_book = -1;
int g_qual[2][QUAL_N];
int g_qual_click_row = -1, g_qual_click_pane = -1;

const Rfm *current_rfm(void) {
    return g_rfm >= 0 && g_rfm < g_rfms.count ? &g_rfms.items[g_rfm] : 0;
}

/* The game's log lines (log.txt, main.c). */
void (*g_log_fn)(const char *line);

void apps_set_log(void (*fn)(const char *line)) {
    g_log_fn = fn;
}

void apps_log(const char *line) {
    if (g_log_fn) g_log_fn(line);
}

const struct Rfm *apps_rfm(void) {
    return current_rfm();
}

const char *apps_root(void) {
    return g_game_root;
}

const struct Catalog *apps_catalog(void) {
    return g_cat;
}

const struct RfmList *apps_rfm_list(void) {
    return &g_rfms;
}

/* ---- vehicle tree expansion ---- */

/* Flags for `need` rows; rows past the old size start closed. */
static unsigned char *fit_flags(unsigned char **flags, int *have, int need) {
    if (need > *have) {
        int cap = *have ? *have : 256;
        while (cap < need) cap *= 2;
        *flags = xrealloc(*flags, (size_t)cap);
        memset(*flags + *have, 0, (size_t)(cap - *have));
        *have = cap;
    }
    return *flags;
}

unsigned char *tree_open(void) {
    return fit_flags(&g_tree_open_flags, &g_tree_open_n, g_cat->row_count + 1);
}

unsigned char *track_open(void) {
    return fit_flags(&g_track_open_flags, &g_track_open_n, g_cat->track_row_count + 1);
}

static void open_ancestors_in(const TreeRow *rows, int count, unsigned char *open, int row) {
    int need;
    int i;
    if (row < 0 || row >= count) {
        return;
    }
    need = rows[row].depth - 1;
    for (i = row - 1; i >= 0 && need >= 0; i--) {
        if (rows[i].team_first < 0 && rows[i].depth == need) {
            open[i] = 1;
            need--;
        }
    }
}

void open_ancestors(int row) {
    open_ancestors_in(g_cat->rows, g_cat->row_count, tree_open(), row);
}

static int picked_track_row(void) {
    int i;
    for (i = 0; i < g_cat->track_row_count; i++) {
        if (g_cat->track_rows[i].team_first >= 0 && g_cat->track_rows[i].team_first == g_cat->track_pick) {
            return i;
        }
    }
    return -1;
}

/* Venue folders start closed except the ones holding the current track. */
void open_track_ancestors(void) {
    open_ancestors_in(g_cat->track_rows, g_cat->track_row_count, track_open(), picked_track_row());
}

void reset_tree(void) {
    memset(tree_open(), 0, (size_t)g_tree_open_n);
    open_ancestors(g_cat->row_pick);
    memset(track_open(), 0, (size_t)g_track_open_n);
    open_track_ancestors();
    memset(g_scroll, 0, sizeof(g_scroll));
}

void apps_set_game_mode(int mode) {
    /* The game mode is the player file's Settings Type: a new mode is written there. */
    if (mode != g_game_mode && g_player_name[0]) {
        char v[8];
        snprintf(v, sizeof(v), "%d", mode);
        if (profile_set_text("Game Options", "Settings Type", v)) profile_save();
    }
    g_game_mode = mode;
}

void apps_test_game_mode(int mode) {
    nav_set_game_mode(mode);
    g_game_mode = mode;
}

int apps_get_game_mode(void) {
    return g_game_mode;
}

int g_refill[LIST_KINDS];

/* The page where the birth date and location boxes edit the current profile (BASICPROFILEPAGE), and their texts as
   written in its player file. */
/* The single player modes' opponents' filter (PRACT, QUICK, GPRIX Allowed Vehicles; classes_ticks). */
char g_sp_filter[1024];
/* The menu's one current skin (the player file's Player Livery): the path of a skin entry, or ""; and the car it was
   last settled for (its catalog path, a pool string compared by pointer). */
char g_skin_entry[96];
static const char *g_skin_car;

/* The player's livery for the replay's entry (spec_replay 8.3): the current skin, 0 for the car's default. */
int apps_player_livery(char *out, size_t cap) {
    if (!g_skin_entry[0]) return 0;
    str_copy(out, cap, g_skin_entry);
    return 1;
}
static const Page *g_profile_page;
static char g_birth[TEXTINPUT_LEN], g_location[TEXTINPUT_LEN];
/* The quick chat's page (MULTIPLAYER_QUICKCHAT): TEXTINPUT_QUICKCHAT_nn edits the player file's Quick Chat #n ([ CHAT
   ]), read at the page's entry, kept at its exit and at Enter (spec_interface_restante 3.4). The game has twelve
   boxes, one class (the installed UI.OSC shows six, a mod's menus more; spec_pages_osc 1.6). */
#define QUICK_CHATS 12
static const Page *g_qc_page;
static char g_qc[QUICK_CHATS][TEXTINPUT_LEN];
static unsigned g_qc_mask; /* bit n: the page has box n */

static void quick_chat_key(int n, char *out, size_t cap) {
    snprintf(out, cap, "Quick Chat #%d", n + 1);
}

void apps_page_shown(const Page *page) {
    int i, has_name = 0, has_birth = 0;
    if (page && str_eq(page->name, "REPLAY_SAVE_OVERWRITE_CONFIRMATION")) {
        /* Save As proposes the name of the file played, without .Vcr. */
        const char *p = replay_loaded_path(), *b = p, *c;
        char name[256], *dot;
        for (c = p; *c; c++) {
            if (*c == '/' || *c == '\\') b = c + 1;
        }
        str_copy(name, sizeof(name), b);
        if ((dot = strrchr(name, '.')) != 0 && strcasecmp(dot, ".vcr") == 0) *dot = 0;
        textinput_set("APP_RF_SAVEAS_TEXT", name);
    }
    g_qc_page = 0;
    g_qc_mask = 0;
    for (i = 0; page && i < page->gizmo_count; i++) {
        const char *k = page->gizmos[i].kind;
        if (str_eq(k, "TEXTINPUT_NEWPROFILENAME")) has_name = 1;
        if (str_eq(k, "TEXTINPUT_BIRTHDATE")) has_birth = 1;
        if (strncmp(k, "TEXTINPUT_QUICKCHAT_", 20) == 0 && g_player_name[0]) {
            int n = atoi(k + 20) - 1;
            char key[24];
            if (n < 0 || n >= QUICK_CHATS) continue;
            quick_chat_key(n, key, sizeof(key));
            if (!profile_get(key, g_qc[n], sizeof(g_qc[n]))) g_qc[n][0] = 0;
            textinput_set(k, g_qc[n]);
            g_qc_mask |= 1u << n;
            g_qc_page = page;
        }
    }
    /* A page with the new profile's name is a creation form: its boxes start empty. Elsewhere the birth date and
       location are the current profile's ([ DRIVER ] Birth Date, Location). */
    g_profile_page = 0;
    if (has_name) {
        textinput_set("TEXTINPUT_NEWPROFILENAME", "");
        textinput_set("TEXTINPUT_BIRTHDATE", "");
        textinput_set("TEXTINPUT_LOCATION", "");
    } else if (has_birth && g_player_name[0]) {
        profile_get("Birth Date", g_birth, sizeof(g_birth));
        profile_get("Location", g_location, sizeof(g_location));
        textinput_set("TEXTINPUT_BIRTHDATE", g_birth);
        textinput_set("TEXTINPUT_LOCATION", g_location);
        g_profile_page = page;
    }
    for (i = 0; page && i < page->gizmo_count; i++) {
        ListKind kind = list_kind(page->gizmos[i].kind);
        if (kind == LIST_VEHICLE_TREE) {
            memset(tree_open(), 0, (size_t)g_tree_open_n);
            open_ancestors(g_cat->row_pick);
        } else if (kind == LIST_TRACK_TREE) {
            memset(track_open(), 0, (size_t)g_track_open_n);
            open_track_ancestors();
        } else if (kind == LIST_REPLAY_FILES) {
            g_rp_listed = 0;
        } else if (kind == LIST_SEASON_VEHICLES) {
            season_vehicle_show();
        } else if (kind == LIST_STANDINGS) {
            /* The drivers' standings are made again at each opening of the page (+0x5C, spec_championnat 13 No. 1). */
            standings_make();
        } else {
            if (str_eq(page->gizmos[i].kind, "APP_ANIMATION_CREDITS")) credits_reset();
            continue;
        }
        g_scroll[kind] = 0;
        g_refill[kind] = 1;
    }
    /* The controller presets of the page's PRESETS spinner are read again. */
    for (i = 0; page && i < page->gizmo_count; i++) {
        if (str_eq(page->gizmos[i].kind, "APP_DROPDOWNSPINBOX_CONTROLLERFILE")) {
            controls_presets_scan();
            break;
        }
    }
    /* The force feedback strength slider takes its value from the controller file's keys (+0x5C). */
    for (i = 0; page && i < page->gizmo_count; i++) {
        if (str_eq(page->gizmos[i].kind, "APP_SLIDER_FORCEFEEDBACKSTRENGTH")) {
            settings_ffb_strength_load();
            break;
        }
    }
    /* Every slider's refresh at the page's display (+0xA0): its pixel back to 0 (spec_pages_osc 1.5). */
    for (i = 0; page && i < page->gizmo_count; i++) {
        if (is_slider(page->gizmos[i].kind)) slider_page_shown(&page->gizmos[i]);
    }
    /* The setups page reads its folders again; the save dialog takes its proposed name. */
    if (page) garage_page_shown(page->name);
    g_refill[LIST_SETUP_FOLDERS] = g_refill[LIST_SETUP_FILES] = 1;
}

static void select_saved_vehicle(void) {
    char path[PATH_CAP];
    int i;
    if (g_career.single_player_vehicle[0]) {
        /* Relative to the game folder ("GAMEDATA\VEHICLES\..."), found without case. */
        career_full_path(&g_career, g_career.single_player_vehicle, path, sizeof(path));
        if (content_select_vehicle(g_cat, path)) {
            return;
        }
    }
    for (i = 0; i < g_cat->visible_count; i++) {
        const CatalogItem *car = &g_cat->vehicles[g_cat->visible[i]];
        if (career_owned(&g_career, car->path) && content_select_vehicle(g_cat, car->path)) {
            return;
        }
    }
}

/* A vehicle path in the form the game writes in the player file and the career: relative to the game folder, '\'
   separated, in capitals ("GAMEDATA\VEHICLES\NATIONALSTOCKCAR\...\NSC06_01.VEH"). */
static void game_vehicle_path(const char *path, char *out, size_t cap) {
    char *p;
    career_relative_file(&g_career, path, out, cap);
    for (p = out; *p; p++) *p = (char)toupper((unsigned char)*p);
}

/* The player file's [ DRIVER ] keys of the vehicle (Vehicle File, Team, Original Driver), as the game saves its player
   object. */
static void plr_vehicle(const CatalogItem *car) {
    char rel[256];
    if (!car || !g_player_name[0]) return;
    game_vehicle_path(car->path, rel, sizeof(rel));
    profile_set_text("DRIVER", "Vehicle File", rel);
    profile_set_text("DRIVER", "Team", content_field(car, "Team"));
    profile_set_text("DRIVER", "Original Driver", content_field(car, "Driver"));
    profile_save();
}

/* The right to drive, from the rFm's DriveAnyUnlocked: 0 an owned vehicle, 1 an unlocked one (experience at least
   UnlockExperience), 2 any vehicle. */
int vehicle_allowed(const CatalogItem *car) {
    const Rfm *rfm = current_rfm();
    int mode = rfm ? rfm->drive_any_unlocked : 1;
    if (!car) return 0;
    if (mode >= 2) return 1;
    if (mode == 0) return career_owned(&g_career, car->path) != 0;
    return career_owned(&g_career, car->path) != 0 || g_career.experience >= car->unlock_experience;
}

void remember_vehicle(void) {
    const CatalogItem *car = content_selected_vehicle(g_cat);
    if (!car) {
        return;
    }
    /* SinglePlayerVehicle: the game's form (relative to the game folder), kept as read when it names this car. */
    if (career_set_player_vehicle(&g_career, car->path)) career_save(&g_career);
    plr_vehicle(car);
    /* A locked car: the experience missing, in the message line (spec_menus_avant_piste 4.2). */
    if (!career_owned(&g_career, car->path) && g_career.experience < car->unlock_experience) {
        snprintf(g_msg, sizeof(g_msg), "%s %d", lang_tr("Additional experience points needed:"), car->unlock_experience - g_career.experience);
    }
}

/* A championship option changed: like the game's save of the player file, the career file gets it. */
void save_career(void) {
    if (g_career.path[0]) career_save(&g_career);
}

void refilter(void) {
    content_filter(g_cat, current_rfm(), owned_test, 0);
    reset_tree();
}

char g_folder_rfm[64];

/* The current rFm in the player file (Game Description), as the game saves its player object. */
void save_choice(void) {
    const Rfm *rfm = current_rfm();
    /* the player's own choice: a series only in a folder (online) is no longer the one in use (apps_mods_online) */
    g_folder_rfm[0] = 0;
    if (!g_player_name[0]) return;
    profile_set_text("DRIVER", "Game Description", rfm ? rfm->file : "");
    profile_save();
}

int g_classes_rfm = -2; /* the rFm whose class table is made (made when first needed) */

/* The seed of the game's generator when a mod loads: the clock in milliseconds, as the game's GetTickCount, unless a
   test run fixed it (apps_test_seed). */
static int g_seed_fixed;
static unsigned g_seed;

void apps_test_seed(unsigned seed) {
    g_seed_fixed = 1;
    g_seed = seed;
}

/* The championship's AI DRIVERS (APP_SPINBOX_CH_NUMOPPONENTS; spec_nombre_adversaires 2.3): from Min Championship
   Opponents to Max Opponents, the picked season's own keys first (the game's lookup), 2 and 19 without either; the
   value is brought into that range each time the spinner shows it, the low bound first. No more than the field the
   session takes (ai_opponents_max). */
void champ_opponents_bounds(void) {
    const Rfm *rfm = current_rfm();
    const RfmSeason *rs = rfm && g_season >= 0 && g_season < rfm->season_count ? &rfm->seasons[g_season] : 0;
    int most = rfm_max_opponents(rfm, rs);
    if (most > ai_opponents_max()) most = ai_opponents_max();
    settings_limit("GAMEOPT_opponents", (float)most);
    settings_floor("GAMEOPT_opponents", (float)rfm_min_champ_opponents(rfm, rs));
}

/* The career's deals: each installed vehicle's price and experience (the catalogue's pointers). */
void deals_build(void) {
    int i;
    g_deal_count = 0;
    free(g_deals);
    g_deals = xmalloc((size_t)(g_cat->vehicle_count + 1) * sizeof(VehicleDeal));
    for (i = 0; i < g_cat->vehicle_count; i++) {
        VehicleDeal *deal = &g_deals[g_deal_count++];
        deal->path = g_cat->vehicles[i].path;
        deal->stem = g_cat->vehicles[i].stem;
        deal->base_price = g_cat->vehicles[i].base_price;
        deal->unlock_experience = g_cat->vehicles[i].unlock_experience;
    }
}

/* The series' archive (port choice ~Mod Archives, modfs.h; PORTING "Mod archives (port choice)"): the archive that
   holds the rFm of the series opened is read before the game's folder and the other archives while it is the series.
   What the menus keep of the files that change is read again, as the game reads its mod's files when it loads one: the
   catalogue (its VEH, GDB, HDV... and the files they name; the career's deals with it), the cars' sounds and the
   menus' sounds, the models and physics kept, a MAS's directory (mas.c, at its next lookup). UIData's interface is read
   at the start only, as the game reads it, unless the port's choice ~Mod Menus gives the series its own menus: they
   are read again when the series changed UIData's files or names another menus' file in its ConfigOverrides
   (OptionsDir, OSCFile: apps_menus_file; apps_menus_changed, main.c menus_reload). The shaders are read at the start
   only too, unless the port's choice ~Series Refresh reads them again (series_refresh). */
static int g_menus_changed;
static char g_menus_file[PATH_CAP]; /* the menus' file read last (apps_menus_read) */

int apps_menus_file(const char *root, char *out, size_t cap) {
    char dir[PATH_CAP], name[64];
    if (port_on(PORT_MOD_MENUS) && rfm_config_dir(root, "OptionsDir", "UIData\\", dir, sizeof(dir))) {
        rfm_config_value(root, "OSCFile", "ui.osc", name, sizeof(name));
        if (find_ci(dir, name[0] ? name : "ui.osc", out, cap)) return 1;
    }
    snprintf(dir, sizeof(dir), "%s/UIData", root);
    return find_ci(dir, "UI.OSC", out, cap);
}

void apps_menus_read(const char *path) {
    str_copy(g_menus_file, sizeof(g_menus_file), path);
}

/* After a series' ConfigOverrides became current: its menus' file another one than the menus shown (~Mod Menus 1). */
static void menus_file_check(void) {
    char now[PATH_CAP];
    if (!port_on(PORT_MOD_MENUS) || !g_menus_file[0] || !apps_menus_file(g_game_root, now, sizeof(now))) return;
    if (strcasecmp(now, g_menus_file) != 0) {
        g_menus_changed = 1;
        apps_log("menus: the series names another menus' file (its OptionsDir, OSCFile): read again (~Mod Menus 1)");
    }
}

int apps_menus_changed(void) {
    int changed = g_menus_changed;
    g_menus_changed = 0;
    return changed;
}

void catalog_read_again(void) {
    /* The career of the series left is saved before its deals go with the catalogue (open_mod opens the new one). */
    if (g_career.path[0]) career_save(&g_career);
    career_close(&g_career);
    memset(&g_career, 0, sizeof(g_career));
    content_scan(g_game_root);
    deals_build();
    g_upgrades_for[0] = 0;
}

/* Car Tool's list: every mod read, no series' archive chosen (apps_every_mod); open_mod chooses the series' again. */
static int g_every_mod;

/* The series' archive chosen (none: rfm 0) and what read the files it changed read again; 1 when a file changed. */
static int series_files(const Rfm *rfm) {
    ModfsChange c;
    char line[400];
    const char *ui;
    uint64_t t0 = thread_now_us(), t_cat = 0;
    modfs_select(rfm ? rfm->path : "", apps_log, &c);
    if (!c.files) return 0;
    if (c.ui && port_on(PORT_MOD_MENUS)) g_menus_changed = 1;
    ui = g_menus_changed ? "read again with the menus (~Mod Menus 1), the shaders as read at the start"
                         : "stay as read at the start, the shaders too";
    if (c.catalog && g_cat) {
        uint64_t t1 = thread_now_us();
        catalog_read_again();
        t_cat = thread_now_us() - t1;
    }
    sound_files_changed();
    spin_drop_bodies();
    phys_defs_clear();
    snprintf(line, sizeof(line),
             "mods: the series' change read again: %s (%.1f ms), the cars' and the menus' sounds, the models and physics kept; %d of "
             "UIData's files %s %s; %.1f ms in all",
             c.catalog ? "the catalogue" : "not the catalogue (none of its files changed)", (double)t_cat / 1000.0,
             c.ui, ui,
             port_on(PORT_SERIES_REFRESH) ? "until ~Series Refresh reads them again" : "(~Series Refresh 0)",
             (double)(thread_now_us() - t0) / 1000.0 + (double)c.us / 1000.0);
    apps_log(line);
    return 1;
}

void apps_every_mod(void) {
    if (g_every_mod) return;
    g_every_mod = 1;
    apps_log("cartool: every mod read for the list of the cars (no series' archive chosen, as the game's own series)");
    /* What the series read from its archive goes as at a change of series (the models, the shaders, the sounds): the
       next open_mod reads it again from the series' own files. */
    if (series_files(0)) series_refresh(0);
}

/* The profile's series at the start, before the menus read their files (main.c): the full path of the rFm file the
   first profile's Game Description names (SRGrandPrix05.rfm without one, as load_profile), found under GamesDir at
   any depth; "" when none. */
static int rfm_file_under(const char *dir, const char *name, char *out, size_t cap, int depth) {
    PlatDirEntry ent;
    int d = plat_dir_open(dir), found = 0;
    if (d < 0) return 0;
    while (!found && plat_dir_read(d, &ent) > 0) {
        char path[PATH_CAP];
        snprintf(path, sizeof(path), "%s/%s", dir, ent.name);
        if (ent.st.is_dir) {
            if (depth < 8 && strcmp(ent.name, ".") && strcmp(ent.name, "..")) found = rfm_file_under(path, name, out, cap, depth + 1);
        } else if (strcasecmp(ent.name, name) == 0) {
            str_copy(out, cap, path);
            found = 1;
        }
    }
    plat_dir_close(d);
    return found;
}

/* The profile the program starts with when it is not the first one (apps_profile_want): the dedicated server's own. */
static char g_profile_want[64];

void apps_profile_want(const char *name) {
    str_copy(g_profile_want, sizeof(g_profile_want), name ? name : "");
}

void apps_start_series(const char *root, char *out, size_t cap) {
    char game[96] = "", rel[128], dir[PATH_CAP];
    uint8_t *data = 0;
    size_t size = 0, n;
    out[0] = 0;
    if (g_profile_want[0]) {
        snprintf(dir, sizeof(dir), "%s/UserData/%s/%s.PLR", plat_own_root(root), g_profile_want, g_profile_want);
        if (read_file(dir, &data, &size)) {
            quoted_value((const char *)data, "Game Description", game, sizeof(game));
            free(data);
        }
    } else if (profile_scan(root) > 0 && read_file(profile_path(0), &data, &size)) {
        quoted_value((const char *)data, "Game Description", game, sizeof(game));
        free(data);
    }
    if (!game[0]) str_copy(game, sizeof(game), "SRGrandPrix05.rfm");
    rfm_config_ini_value(root, "GamesDir", "rFm\\", rel, sizeof(rel));
    n = strlen(rel);
    while (n > 0 && (rel[n - 1] == '\\' || rel[n - 1] == '/')) rel[--n] = 0;
    if (resolve_from(root, rel, dir, sizeof(dir))) rfm_file_under(dir, game, out, cap, 0);
}

void open_mod(int index) {
    const Rfm *rfm;
    /* The system's cursor waits while the mod loads (shape 1; spec_pc_video 9.2), the normal one after. */
    display_cursor_wait(1);
    g_rfm = index;
    g_season = -1;
    g_season_vehicle = -1;
    rfm = current_rfm();
    series_files(rfm);
    g_every_mod = 0;
    /* As the game loading a mod (PORTING "The game's random generator"): the generator seeded with the clock, its two
       shared tables of 256 drawn, then one more draw and one step of their counter. */
    game_srand(g_seed_fixed ? g_seed : (unsigned)(thread_now_us() / 1000u));
    particles_random_tables();
    (void)game_rand();
    (void)particles_u();
    /* Its ConfigOverrides replace Config.ini's folders while it is active (spec_reglages E.4): the helmet list and
       the music folder are read again. */
    rfm_set_current(rfm);
    /* The language dictionary read again, its LanguagesDir / LanguagesFile from the rFm's ConfigOverrides first
       (spec_langue 1.2). */
    lang_load(g_game_root, glview_log);
    helmets_invalidate();
    sound_config_changed();
    spin_set_vehicles_dir(rfm ? rfm->vehicles_dir : "");
    menus_file_check();
    series_refresh(rfm);
    g_cat->only_owned = 0;
    content_filter(g_cat, rfm, owned_test, 0);
    g_classes_rfm = -2;
    /* The career of the rFm left is saved first (its current season takes the championship options), then the new
       one's current season gives them (spec_reglages E.3). A new career given a starting vehicle has every class of
       the rFm's vehicles as both its filters, the single and the multiplayer one; without one, both are empty (filled
       at once, career_filters_loaded). Without a profile (first start) there is no career file. */
    if (g_career.path[0]) career_save(&g_career);
    if (g_player_name[0]) {
        int opened = career_open(&g_career, g_game_root, g_player_name, rfm, g_deals, g_deal_count, "", "");
        {
            /* The multipliers with the player file's Season (spec_carriere 1.4). */
            char season_name[128] = "";
            profile_get("Season", season_name, sizeof(season_name));
            career_load_mults(season_name);
        }
        if (opened == 1) career_ai_to_settings(&g_career);
        if (opened == 2) {
            /* A new career: the class table is made now (else only when the opponents' page needs it). */
            ensure_classes();
            if (g_career.vehicle_count > 0) {
                classes_all(g_career.sp_filter, sizeof(g_career.sp_filter));
                str_copy(g_career.mp_filter, sizeof(g_career.mp_filter), g_career.sp_filter);
            }
            classes_ticks();
            career_save(&g_career);
            if (g_career.vehicle_count > 0) {
                /* The first starting vehicle becomes the player file's Vehicle File, then Auto-change Opponent List. */
                char first[PATH_CAP];
                career_full_path(&g_career, g_career.vehicles[0].file, first, sizeof(first));
                if (content_select_vehicle(g_cat, first)) {
                    remember_vehicle();
                    auto_opponents();
                }
            }
        }
    } else {
        career_close(&g_career);
        memset(&g_career, 0, sizeof(g_career));
        str_copy(g_career.game_root, sizeof(g_career.game_root), g_game_root);
        if (rfm) {
            g_career.money = rfm->starting_money;
            g_career.experience = rfm->starting_experience;
        }
    }
    /* The career's filters into the player file's at each loading of the mod, each checked against the rFm's vehicles
       (career_filters_loaded); without a profile, none. */
    if (g_player_name[0]) career_filters_loaded();
    else g_sp_filter[0] = 0;
    g_career_gen++;
    if (g_classes_rfm == g_rfm) classes_ticks();
    career_season_to_settings(&g_career);
    filter_to_plr();
    select_saved_vehicle();
    reset_tree();
    g_upgrades_for[0] = 0;
    {
        /* AI DRIVERS goes up to the rFm's Max Opponents, 19 when it has none (spec_menus_seance_options 6.2, C13;
           spec_nombre_adversaires 2.2), and no higher than the field the session will take (ai_opponents_max: the
           game's 103, the console's ~Max Opponents): the spinner offers no car that would not race. */
        int most = rfm && rfm->max_opponents > 0 ? rfm->max_opponents : 19;
        if (most > ai_opponents_max()) most = ai_opponents_max();
        settings_limit("QUICK Opponents", (float)most);
        settings_limit("Starting Pos", (float)most + 1);
        champ_opponents_bounds();
    }
    {
        /* Owned vehicles of the career file found among the installed ones, and the car taken. */
        int owned = 0, k;
        const CatalogItem *car = content_selected_vehicle(g_cat);
        for (k = 0; k < g_cat->vehicle_count; k++) {
            if (career_owned(&g_career, g_cat->vehicles[k].path)) owned++;
        }
        snprintf(g_status, sizeof(g_status), "%s: %d cars, %d tracks, owned %d/%d, %s", rfm ? rfm->name : "?", g_cat->visible_count,
                 g_cat->visible_track_count, owned, g_career.vehicle_count, car ? car->stem : "-");
    }
    display_cursor_wait(0);
}

/* Entering the menus (at start and when a session is left): a vehicle the player may not drive gives way to the first
   one he may, owned (DriveAnyUnlocked 0) or unlocked (1), with the game's message. M: the moment and the third message
   ("Reverted to previous vehicle") are not established. */
void apps_career_seat(const char *veh_path, int mirror, float a, float b) {
    OwnedVehicle *v = g_career.path[0] && veh_path && veh_path[0] ? career_owned(&g_career, veh_path) : 0;
    if (!v) return;
    if (mirror) {
        v->mirror[0] = a;
        v->mirror[1] = b;
    } else {
        v->seat[0] = a;
        v->seat[1] = b;
    }
}

void apps_menus_entered(void) {
    const CatalogItem *car = g_cat ? content_selected_vehicle(g_cat) : 0;
    const Rfm *rfm = current_rfm();
    int i;
    if (!g_cat || !rfm || !g_player_name[0] || (car && vehicle_allowed(car))) return;
    for (i = 0; i < g_cat->visible_count; i++) {
        const CatalogItem *c = &g_cat->vehicles[g_cat->visible[i]];
        if (vehicle_allowed(c) && content_select_vehicle(g_cat, c->path)) {
            open_ancestors(g_cat->row_pick);
            if (career_set_player_vehicle(&g_career, c->path)) career_save(&g_career);
            plr_vehicle(c);
            str_copy(g_msg, sizeof(g_msg), lang_tr(rfm->drive_any_unlocked == 0 ? "Reverted to owned vehicle" : "Reverted to unlocked vehicle"));
            return;
        }
    }
}

static void quoted_value(const char *text, const char *key, char *out, size_t cap) {
    const char *p = strstr(text, key);
    size_t n = 0;
    out[0] = 0;
    if (!p || !(p = strchr(p, '='))) {
        return;
    }
    p++;
    while (*p == ' ' || *p == '"') {
        p++;
    }
    while (p[n] && p[n] != '"' && p[n] != '\r' && p[n] != '\n' && n + 1 < cap) {
        out[n] = p[n];
        n++;
    }
    out[n] = 0;
}

/* The profile's series: Game Description of its PLR. Older builds kept it in UserData/<player>/rfvita.ini (the port's
   own file): that value, the one in use, goes to the PLR and the file is removed. */
static void profile_series(char *game, size_t cap) {
    char path[PATH_CAP];
    uint8_t *data = 0;
    size_t size = 0;
    game[0] = 0;
    profile_get("Game Description", game, cap);
    snprintf(path, sizeof(path), "%s/UserData/%s/rfvita.ini", plat_own_root(g_game_root), g_player_name);
    if (read_file(path, &data, &size)) {
        char old[96];
        quoted_value((char *)data, "Game Description", old, sizeof(old));
        free(data);
        if (old[0]) {
            str_copy(game, cap, old);
            profile_set_text("DRIVER", "Game Description", old);
            profile_save();
        }
        plat_remove(path);
    }
}

/* KnownRFMs.ini: the rFm files of GamesDir against SaveDir\KnownRFMs.ini. New ones rewrite the file and, unless it did
   not exist yet (the very first start), the first new one becomes the series. Returns the index of that series, -1. */
static int known_rfms(void) {
    static const char k_head[] = "// Known RFMs so we can detect new mods and automatically bring them up after they are installed";
    char path[PATH_CAP];
    uint8_t *data = 0;
    size_t size = 0;
    int i, first_new = -1, existed;
    snprintf(path, sizeof(path), "%s/UserData/KnownRFMs.ini", plat_own_root(g_game_root));
    existed = read_file(path, &data, &size);
    for (i = 0; i < g_rfms.count; i++) {
        const char *p = existed ? (const char *)data : "";
        int known = 0;
        size_t n = strlen(g_rfms.items[i].file);
        while (*p && !known) {
            const char *e = p;
            while (*e && *e != '\r' && *e != '\n') e++;
            if ((size_t)(e - p) == n && strncasecmp(p, g_rfms.items[i].file, n) == 0) known = 1;
            p = *e ? e + 1 : e;
        }
        if (!known && first_new < 0) first_new = i;
    }
    free(data);
    if (first_new >= 0 || !existed) {
        char *text = xmalloc(sizeof(k_head) + 4 + (size_t)g_rfms.count * 72);
        size_t n = (size_t)sprintf(text, "%s\r\n", k_head);
        for (i = 0; i < g_rfms.count; i++) n += (size_t)sprintf(text + n, "%s\r\n", g_rfms.items[i].file);
        write_file(path, text, n);
        free(text);
    }
    return existed ? first_new : -1;
}

/* The circuit of the menu at start: the player file's Scene File (its folder and name, without case), M. */
static void select_scene_file(void) {
    char scene[256], want[PATH_CAP], *p, *dot;
    const char *name, *folder;
    int i;
    if (!g_player_name[0] || !profile_get("Scene File", scene, sizeof(scene)) || !scene[0]) return;
    for (p = scene; *p; p++) {
        if (*p == '\\') *p = '/';
    }
    dot = strrchr(scene, '.');
    if (dot && !strchr(dot, '/')) *dot = 0;
    name = strrchr(scene, '/');
    if (!name) return;
    *(char *)name = 0;
    name++;
    folder = strrchr(scene, '/');
    folder = folder ? folder + 1 : scene;
    snprintf(want, sizeof(want), "%s/%s", folder, name);
    for (i = 0; i < g_cat->visible_track_count; i++) {
        const CatalogItem *t = &g_cat->tracks[g_cat->visible_tracks[i]];
        char dir[PATH_CAP];
        const char *f;
        parent_of(t->path, dir, sizeof(dir));
        f = strrchr(dir, '/');
        f = f ? f + 1 : dir;
        if (strcasecmp(t->stem, name) == 0 && strcasecmp(f, folder) == 0) {
            g_cat->track_pick = i;
            open_track_ancestors();
            return;
        }
    }
}

/* The player file's [ SCENE ] keys of the circuit loaded: Scene File and AI Database File relative to the game
   folder with TracksDir as written in Config.ini ("GAMEDATA\LOCATIONS\Brianza\Brianza_JR\Brianza_JR.SCN"), the folders
   and files with the case found on the card. */
void plr_scene(const CatalogItem *track) {
    char tracks_rel[128], tracks_abs[PATH_CAP], dir[PATH_CAP], file[PATH_CAP], value[400], *p;
    const char *rest;
    size_t n;
    if (!track || !g_player_name[0]) return;
    /* Config.ini's TracksDir (written in capitals by the game's Config.ini; the same when the card has no Config.ini). */
    rfm_config_value(g_game_root, "TracksDir", "GAMEDATA\\LOCATIONS\\", tracks_rel, sizeof(tracks_rel));
    n = strlen(tracks_rel);
    while (n > 0 && (tracks_rel[n - 1] == '\\' || tracks_rel[n - 1] == '/')) tracks_rel[--n] = 0;
    if (!resolve_from(g_game_root, tracks_rel, tracks_abs, sizeof(tracks_abs))) return;
    parent_of(track->path, dir, sizeof(dir));
    n = strlen(tracks_abs);
    if (strncasecmp(dir, tracks_abs, n) != 0) return;
    rest = dir + n;
    while (*rest == '/') rest++;
    {
        static const char *const ext[2] = {".scn", ".aiw"};
        static const char *const key[2] = {"Scene File", "AI Database File"};
        int k;
        for (k = 0; k < 2; k++) {
            char want[96];
            const char *base;
            snprintf(want, sizeof(want), "%s%s", track->stem, ext[k]);
            if (find_ci(dir, want, file, sizeof(file))) {
                base = strrchr(file, '/');
                base = base ? base + 1 : file;
            } else {
                /* Not on the card: the game's form, the extension in capitals. */
                snprintf(want, sizeof(want), "%s%s", track->stem, k ? ".AIW" : ".SCN");
                base = want;
            }
            snprintf(value, sizeof(value), "%s\\%s\\%s", tracks_rel, rest, base);
            for (p = value; *p; p++) {
                if (*p == '/') *p = '\\';
            }
            profile_set_text("SCENE", key[k], value);
        }
    }
    profile_set_text("SCENE", "Scene Description", track->stem);
    profile_save();
}

/* The player vehicle's classes as FavoriteAndFixedSetups.gal files them (with the upgrade class): each element of the
   VEH Classes (between spaces, commas, tabs) that is not a class of its upgrade file, each followed by a space, then
   the class its installed upgrades score; a last space dropped. */
static const char *gal_vehicle_classes(void) {
    static char out[256];
    const CatalogItem *car = content_selected_vehicle(g_cat);
    char list[256], *tok, *save = 0;
    size_t n = 0;
    out[0] = 0;
    if (!car) return out;
    refresh_upgrades();
    str_copy(list, sizeof(list), car->classes ? car->classes : "");
    for (tok = strtok_r(list, " ,\t\n", &save); tok; tok = strtok_r(0, " ,\t\n", &save)) {
        int k, upgrade_class = 0;
        for (k = 0; k < g_upgrades.class_count; k++) {
            if (strcasecmp(tok, g_upgrades.classes[k].name) == 0) upgrade_class = 1;
        }
        if (!upgrade_class && n + strlen(tok) + 2 < sizeof(out)) n += (size_t)snprintf(out + n, sizeof(out) - n, "%s ", tok);
    }
    snprintf(out + n, sizeof(out) - n, "%s", upgrades_score_class(&g_upgrades, career_owned(&g_career, car->path)));
    n = strlen(out);
    if (n > 0 && out[n - 1] == ' ') out[n - 1] = 0;
    return out;
}

/* The mod's tracks for the garage's Settings folders (the game's track list): GDB and SettingsFolder as written. */
static int mod_tracks(GarageTrack *out, int cap) {
    int i, n = 0;
    for (i = 0; i < g_cat->visible_track_count && n < cap; i++) {
        const CatalogItem *t = &g_cat->tracks[g_cat->visible_tracks[i]];
        out[n].gdb = t->path;
        out[n].folder = content_field(t, "SettingsFolder");
        n++;
    }
    return n;
}

/* A profile becomes the current one (start, the list, a creation, a deletion): its player file, options, garage
   folder, series (Game Description) and career, the circuit of its Scene File, then the right to drive. */
void load_profile(const char *name) {
    char game[96];
    int index;
    if (g_career.path[0]) career_save(&g_career);
    career_close(&g_career);
    memset(&g_career, 0, sizeof(g_career));
    g_player_name[0] = 0;
    game[0] = 0;
    if (name && name[0] && profile_open(g_game_root, name)) {
        str_copy(g_player_name, sizeof(g_player_name), profile_current());
        profile_series(game, sizeof(game));
        /* The current skin is the player file's Player Livery, settled on the car shown. */
        if (!profile_get("Player Livery", g_skin_entry, sizeof(g_skin_entry))) g_skin_entry[0] = 0;
        g_skin_car = 0;
        {
            /* The game mode of the last start: Settings Type (0 to 6, the player file's value as the game keeps it). */
            char v[16];
            int mode;
            if (profile_get("Settings Type", v, sizeof(v)) && (mode = atoi(v)) >= 0 && mode <= 6 && !race_active()) {
                nav_set_game_mode(mode);
                g_game_mode = mode;
            }
        }
    }
    settings_load(g_game_root, g_player_name);
    /* The profile's display keys (Delay Video Swap, Max Framerate, the sleeps, Sky Update Frames...; display.h). */
    display_plr_keys();
    /* The game's path of the commands reads the profile's controller file (nothing on the Vita's). */
    controls_set_player(g_game_root, g_player_name);
    garage_set_player(g_game_root, g_player_name, profile_header_line(g_game_root));
    {
        /* Keep Received Setups 2 ("keep until exit"): the game empties the received setups' folder at its start
           (Game::Enter), the profile's of the start. */
        static int start_done;
        if (!start_done && g_player_name[0] && (int)settings_value("Keep Received Setups",
            1) == 2) garage_received_clear();
        start_done |= g_player_name[0] != 0;
    }
    garage_set_sources(gal_vehicle_classes, mod_tracks);
    /* The game writes FavoriteAndFixedSetups.gal with the player file. */
    profile_set_save_hook(garage_gal_save);
    index = rfm_find(&g_rfms, game[0] ? game : "SRGrandPrix05.rfm");
    /* (the dedicated server reads the archives of Mods only: its profile's series only in a folder cannot be run) */
    if (index < 0) series_in_folder(game);
    if (index < 0) index = rfm_find(&g_rfms, "SRGrandPrix05.rfm");
    if (index < 0 && g_rfms.count > 0) index = 0;
    open_mod(index);
    select_scene_file();
    apps_menus_entered();
}

int apps_first_start(void) {
    return !g_player_name[0];
}

/* Port measure of the start: the catalogue, the profile (PLR, options, career, classes), KnownRFMs.ini, in ms. */
static unsigned g_init_ms[4];

void apps_init_timing(char *out, size_t cap) {
    snprintf(out, cap, "menu init: catalogue + rFm %u ms, profile (PLR, options, career, classes) %u ms, KnownRFMs %u ms, total %u ms",
             g_init_ms[0], g_init_ms[1], g_init_ms[2], g_init_ms[3]);
}

int apps_init(const char *root, const char *ui_dir, const Menu *menu) {
    int fresh;
    uint64_t t0 = thread_now_us(), t1, t2;
    g_apps_menu = menu;
    /* The session's chat box takes its line at Enter. */
    textinput_set_enter_hook(text_enter);
    str_copy(g_game_root, sizeof(g_game_root), root);
    str_copy(g_ui_dir, sizeof(g_ui_dir), ui_dir);
    g_cat = content_scan(root);
    rfm_scan(root, &g_rfms);
    deals_build();
    settings_on_season_change(save_career);
    race_set_next_hook(champ_next_session);
    race_set_career_hooks(career_race_start, career_session_close, career_restart);
    t1 = thread_now_us();
    /* The first *.PLR under UserData; none: the first start's pages (main.c opens FIRST_PROFILE_PAGE). */
    profile_scan(root);
    if (g_profile_want[0]) {
        /* The dedicated server's own profile (UserData/DedicatedServer/DedicatedServer.plr, spec_multijoueur 1.3, 7.2),
           which the profile lists leave out: made when it is missing, as the dedicated program's first start. */
        if (!profile_open(g_game_root, g_profile_want)) profile_create(g_game_root, g_profile_want, "", "", "");
        load_profile(g_profile_want);
    } else {
        load_profile(profile_count() > 0 ? profile_name(0) : "");
    }
    t2 = thread_now_us();
    fresh = known_rfms();
    if (fresh >= 0 && fresh != g_rfm) {
        open_mod(fresh);
        save_choice();
        apps_menus_entered();
    }
    g_init_ms[0] = (unsigned)((t1 - t0) / 1000u);
    g_init_ms[1] = (unsigned)((t2 - t1) / 1000u);
    g_init_ms[2] = (unsigned)((thread_now_us() - t2) / 1000u);
    g_init_ms[3] = (unsigned)((thread_now_us() - t0) / 1000u);
    return g_cat->vehicle_count;
}

ListKind list_kind(const char *kind) {
    static const struct { const char *kind; ListKind list; } map[] = {
        {"APP_SELBOX_SERIESLIST", LIST_SERIES},
        {"APP_SELBOX_VEHICLETREELIST", LIST_VEHICLE_TREE},
        {"APP_UNIQUE_SELBOX_VEHICLEFILELIST", LIST_VEHICLE_FILES},
        {"APP_SELBOX_VEHICLELIST", LIST_VEHICLES},
        {"APP_SELBOX_SEASONVEHICLELIST", LIST_SEASON_VEHICLES},
        {"APP_SELBOX_HELMETLIST", LIST_HELMETS},
        {"APP_SELBOX_NATIONALITYLIST", LIST_NATIONS},
        {"APP_UNIQUE_DISPLAY_TRACKSTATS", LIST_TRACKSTATS},
        {"APP_UNIQUE_DISPLAY_CAREERSTATS", LIST_CAREER_STATS},
        {"APP_TEXTVALUE_DRIVERSTATS", LIST_DRIVER_STATS},
        {"APP_SELBOX_TEAMLIST", LIST_TEAMS},
        {"APP_SELBOX_UPGRADETREELIST", LIST_UPGRADES},
        {"APP_SELBOX_TRACKTREELIST", LIST_TRACK_TREE},
        {"APP_SELBOX_TRACKLIST", LIST_TRACKS},
        {"APP_SELBOX_SKINLIST", LIST_SKINS},
        {"APP_SELBOX_SEASONLIST", LIST_SEASONS},
        {"APP_SELBOX_OPPONENTFILTER", LIST_OPP_FILTER},
        {"APP_SELBOX_OPPONENTLIST", LIST_OPP_CARS},
        {"APP_UNIQUE_SELBOX_CH_PRERACEDRIVERSTANDINGS", LIST_STANDINGS},
        {"APP_SELBOX_CH_DRIVERSTANDINGS", LIST_STANDINGS},
        {"APP_UNIQUE_SELBOX_RACEGRID", LIST_RACEGRID},
        {"APP_UNIQUE_SELBOX_RACEGRID_MONITOR_IRC", LIST_RACEGRID},
        {"APP_SELBOX_RFMDESCRIPTION", LIST_DESC_RFM},
        {"APP_SELBOX_VEHICLEDESCRIPTION", LIST_DESC_VEHICLE},
        {"APP_SELBOX_TRACKDESCRIPTION", LIST_DESC_TRACK},
        {"APP_SELBOX_UPGRADEDESCRIPTION", LIST_DESC_UPGRADE},
        {"APP_SELBOX_SKINDESCRIPTION", LIST_DESC_SKIN},
        {"APP_UNIQUE_SELBOX_CONTROLCONFIGLIST", LIST_CONTROLS},
        {"APP_UNIGUE_SELBOX_CONTROLCONFIGLISTRT", LIST_CONTROLS},
        {"APP_UNIQUE_SELBOX_REPLAYFILELIST", LIST_REPLAY_FILES},
        {"APP_SELBOX_REPLAYDESCRIPTION", LIST_DESC_REPLAY},
        {"APP_UNIQUE_SELBOX_GARAGESETTINGSFOLDERLIST", LIST_SETUP_FOLDERS},
        {"APP_UNIQUE_SELBOX_GARAGESETTINGSFOLDERCONTENTDISPLAY", LIST_SETUP_FILES},
        {"APP_SELBOX_MULTIPLAYERCHAT", LIST_CHAT},
        /* The multiplayer's pages (spec_multijoueur 3.2, 3.6): the server list, the host's and the client's grids. */
        {"APP_UNIQUE_SELBOX_MULTIPLAYER_GAMELIST", LIST_MP_GAMES},
        {"APP_SELBOX_MULTIPLAYER_GAMELIST_SLAVE", LIST_MP_GAMES},
        {"APP_UNIQUE_SELBOX_HOSTRACEGRID", LIST_RACEGRID},
        {"APP_UNIQUE_SELBOX_CLIENTRACEGRID", LIST_RACEGRID},
        /* CLIENT TEAM SELECT (spec_multijoueur 3.5): the server's series' vehicles, as the vehicle page's lists. */
        {"APP_UNIQUE_SELBOX_VEHICLEFILELIST_MP", LIST_VEHICLE_FILES},
        /* The favourites (MPLOBBY_FR_AND_BK, bookmarks.xml). */
        {"APP_SELBOX_MULTIPLAYER_BOOKMARK", LIST_MP_BOOKMARKS},
        {"APP_SELBOX_VEHICLETREELIST_MP", LIST_VEHICLE_TREE},
        /* Edit Grid (MP HOST MODIFY QUALIFICATION ORDER): its two panes. */
        {"APP_SELBOX_MULTIPLAYER_QUALORDER_LEFTPANE", LIST_QUAL_LEFT},
        {"APP_SELBOX_MULTIPLAYER_QUALORDER_RIGHTPANE", LIST_QUAL_RIGHT},
    };
    size_t i;
    for (i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
        if (str_eq(kind, map[i].kind)) {
            return map[i].list;
        }
    }
    return LIST_NONE;
}

int is_profile_spin(const char *kind) {
    return strncmp(kind, "APP_SPINBOX_PROFILE_", 20) == 0 || strncmp(kind, "APP_DROPDOWNSPINBOX_", 20) == 0;
}

int is_spinner(const char *kind) {
    const SettingDef *def;
    if (is_profile_spin(kind) || garage_is_spinner(kind)) {
        return 1;
    }
    /* RECORD REPLAYS is a toggle drawn as the page's other spinners. */
    def = strncmp(kind, "APP_SPINBOX_", 12) == 0 || str_eq(kind, "APP_TOGGLEBUTTON_REPLAY") ? settings_find(kind) : 0;
    return def && def->type != SET_SLIDER && def->type != SET_CHECK;
}

int is_slider(const char *kind) {
    const SettingDef *def;
    if (garage_is_slider(kind)) {
        return 1;
    }
    def = strncmp(kind, "APP_SLIDER_", 11) == 0 ? settings_find(kind) : 0;
    return def && def->type == SET_SLIDER;
}

int is_check(const char *kind) {
    const SettingDef *def;
    /* The server list's boxes of the allowed aids show the server picked: no setting of the player's, never pressed. */
    if (apps_mp_lobby_aid(kind, 0)) return 0;
    def = strncmp(kind, "APP_CHECKBOX_", 13) == 0 ? settings_find(kind) : 0;
    return def && def->type == SET_CHECK;
}

int apps_is_list(const char *kind) {
    return list_kind(kind) != LIST_NONE;
}

int apps_owns(const char *kind) {
    static const char *const kinds[] = {
        "APP_BUTTON_CAREER_BUYVEHICLE", "APP_BUTTON_CAREER_SELLVEHICLE", "APP_BUTTON_CAREER_BUYUPGRADE",
        "APP_BUTTON_CAREER_SELLUPGRADE", "APP_BUTTON_CAREER_INSTALLUPGRADE", "APP_TOGGLESHOWONLYOWNED",
        "APP_TEXTVALUE_CAREERCREDITS", "APP_TEXTVALUE_CARCLASS", "APP_TEXTVALUE_CURRENTTRACK",
        "APP_TEXTVALUE_GAMEMESSAGE", "APP_TEXTVALUE_PROFILENAME", "APP_BUTTON_CIRCUITSELECT", "APP_BUTTON_TOREALTIME",
        "APP_TEXTVALUE_SEASONSTATUS",
        "APP_TEXTVALUE_REPLAYCURRENTDRIVER", "APP_TEXTVALUE_CURRENTSESSION", "APP_TEXTVALUE_CURRENTSESSIONTIME",
        "APP_BUTTON_NEXTSESSION", "APP_BUTTON_FINISHSESSION", "APP_PICTURE_TRACKDEPENDENT",
        "APP_TEXT_RF_REPLAYTIME", "APP_TEXTVALUE_REPLAYSPEED", "APP_TEXTVALUE_REPLAYRPM", "APP_TEXTVALUE_REPLAYGEAR",
        "APP_TEXTVALUE_REPLAYLAPNUMBER", "APP_TEXTVALUE_REPLAYLAPTIME", "APP_TEXTVALUE_REPLAYSECTORNUMBER",
        "APP_TEXTVALUE_REPLAYSECTORTIME", "APP_TEXTVALUE_REPLAYUPGRADECODE", "APP_TEXTVALUE_INSTANTREPLAYSTATUS",
        "APP_TOGGLERELEVANTSETUPS", "APP_TEXTVALUE_WEATHERAMBIENTTEMP", "APP_TEXTVALUE_WEATHERTRACKTEMP",
        "APP_TEXTVALUE_WEATHERCURRENT", "APP_TEXTVALUE_WEATHERPROJECTED", "APP_TEXTVALUE_GRIDHEADINGTEAM", "APP_BUTTON_MULTIPLAYER_KICK",
        "APP_BUTTON_MULTIPLAYER_ADDAI", "APP_BUTTON_MULTIPLAYER_RESTART_RACE", "APP_BUTTON_MULTIPLAYER_RESTART_EVENT", "APP_TEXTVALUE_CONTROLCONFIGQUERY",
        "APP_TEXTVALUE_CONTROLCONFIGQUERYTWO", "APP_BUTTON_LOADCONTROLLER",
        "APP_TEXTVALUE_GAMEVERSION", "APP_PICTURE_GAMEICONDISPLAY", "APP_PICTURE_GAMEEXAMPLEDISPLAY",
        "APP_PICTURE_TEAMPARENTDIRECTORYDEPENDENT", "APP_PICTURE_TEAMTHEMEDDISPLAY", "APP_PICTURE_FLAGICONDISPLAY", "APP_PICTURE_TEAMTHEMEMAINBACKGROUND",
        "APP_ANIMATION_CREDITS", "APP_SELBOX_HELMETDESCRIPTION", "APP_BUTTON_RF_TIMELINE", "APP_BUTTON_RF_TIMELINE_POINTER",
        "APP_TOGGLEAUTOSCROLLCHATBOX",
        "APP_TEXTVALUE_MP_ENUM_STATUS", "APP_TEXTVALUE_MP_JOIN_FAILURE_MESSAGE", "APP_TEXTVALUES_MPINFO_DAMAGEMUL",
        "APP_TEXTVALUES_MPINFO_FLAGRULES", "APP_TEXTVALUES_MPINFO_TIME", "APP_TEXTVALUES_MPINFO_LAPS", "APP_TEXTVALUES_MPINFO_SESSION",
        "APP_TEXTVALUES_MPINFO_MODNAME",
    };
    size_t i;
    if (list_kind(kind) != LIST_NONE || is_spinner(kind) || is_slider(kind) || is_check(kind) || garage_owns(kind) ||
        strncmp(kind, "APP_PICTURE_TEST", 16) == 0 || strcasecmp(kind, "GENERIC_TEXT_BOX") == 0 ||
        /* the multiplayer's views of the server's rules (apps_mp.c) */
        strncmp(kind, "APP_TEXTVALUE_MPSETTING_", 24) == 0 || strncmp(kind, "APP_CHECKBOX_DRIVINGAID_", 24) == 0 ||
        str_eq(kind, "APP_CHECKBOX_FREEDRIVINGVIEWS")) {
        return 1;
    }
    for (i = 0; i < sizeof(kinds) / sizeof(kinds[0]); i++) {
        if (str_eq(kind, kinds[i])) {
            return 1;
        }
    }
    return 0;
}

/* ---- upgrades of the selected vehicle ---- */

void refresh_upgrades(void) {
    const CatalogItem *car = content_selected_vehicle(g_cat);
    const char *path = car ? car->upgrades : "";
    if (str_eq(g_upgrades_for, path)) {
        return;
    }
    str_copy(g_upgrades_for, sizeof(g_upgrades_for), path);
    upgrades_load(path, &g_upgrades);
    g_upgrade_type = -1;
    g_upgrade_level = -1;
    memset(g_up_open, 0, sizeof(g_up_open));
    g_up_pkg_open = 0;
    g_up_prev_car[0] = 0;
    g_scroll[LIST_UPGRADES] = 0;
    g_scroll[LIST_DESC_UPGRADE] = 0;
}

/* ---- skins (spec_modeles_voiture 6.4.2) ---- */

/* The menu's one current skin (g_skin_entry, defined above) is written to the player file's Player Livery when it changes, as
   the game keeps it there (the race's car takes it). */
static void skin_to_plr(void) {
    char was[96];
    if (!g_player_name[0]) return;
    if (profile_get("Player Livery", was, sizeof(was)) && strcmp(was, g_skin_entry) == 0) return;
    if (profile_set_text("Graphic Options", "Player Livery", g_skin_entry)) profile_save();
}

/* After a change of car: the current skin stays when it is an entry's path (without case), else the entry whose path is
   the DefaultLivery (without case, extension included), else the first entry; "" without entries. */
static void skin_settle(const CatalogItem *car) {
    const SkinEntry *e;
    const char *def = content_field(car, "DefaultLivery");
    int n = content_skins(car, &e), i;
    for (i = 0; i < n; i++) {
        if (strcasecmp(e[i].path, g_skin_entry) == 0) return;
    }
    for (i = 0; i < n; i++) {
        if (strcasecmp(e[i].path, def) == 0) {
            str_copy(g_skin_entry, sizeof(g_skin_entry), e[i].path);
            return;
        }
    }
    str_copy(g_skin_entry, sizeof(g_skin_entry), n > 0 ? e[0].path : "");
}

/* The selected car changed: a car of the career's garage gives its Skin=, then the skin is settled and becomes the
   imposed name of the car's next load. The skin list is made here the first time (content_skins). */
void skin_follow(const CatalogItem *car) {
    const OwnedVehicle *owned;
    if (!car || car->path == g_skin_car) return;
    g_skin_car = car->path;
    owned = career_owned(&g_career, car->path);
    if (owned) str_copy(g_skin_entry, sizeof(g_skin_entry), owned->skin);
    skin_settle(car);
    skin_to_plr();
    spin_set_skin(g_skin_entry);
    g_scroll[LIST_SKINS] = 0;
    g_scroll[LIST_DESC_SKIN] = 0;
    g_refill[LIST_SKINS] = 1;
}

/* A line of the skin list picked: it is the current skin, and the car's Skin= when the career owns the car; the
   showroom car takes it at once, without a reload. */
void skin_pick(int index) {
    const CatalogItem *car = content_selected_vehicle(g_cat);
    const SkinEntry *e;
    OwnedVehicle *owned;
    int n = car ? content_skins(car, &e) : 0;
    if (index < 0 || index >= n) return;
    str_copy(g_skin_entry, sizeof(g_skin_entry), e[index].path);
    skin_to_plr();
    owned = career_owned(&g_career, car->path);
    if (owned) {
        str_copy(owned->skin, sizeof(owned->skin), g_skin_entry);
        career_save(&g_career);
    }
    spin_set_skin(g_skin_entry);
    spin_skin_refresh();
    g_scroll[LIST_DESC_SKIN] = 0;
}

/* Test word "skin=NAME" (port tool): the selected car's skin whose file name (without its folder and extension) is NAME,
   picked as a line of the list is; 0 when the car has none of that name. */
int apps_test_skin(const char *name) {
    const CatalogItem *car = content_selected_vehicle(g_cat);
    const SkinEntry *e;
    int n = car ? content_skins(car, &e) : 0, k;
    for (k = 0; k < n; k++) {
        const char *b = e[k].path, *q;
        size_t len;
        for (q = e[k].path; *q; q++) {
            if (*q == '\\' || *q == '/') b = q + 1;
        }
        len = strcspn(b, ".");
        if (len == strlen(name) && strncasecmp(b, name, len) == 0) {
            skin_pick(k);
            return 1;
        }
    }
    return 0;
}

void apps_frame(void) {
    static SpinUpgradePick picks[UPG_TYPES];
    const CatalogItem *car = content_selected_vehicle(g_cat);
    const OwnedVehicle *owned;
    int i, n = 0;
    if (g_pressed_timer > 0) {
        g_pressed_timer--;
    }
    /* The wait for an input is over: its popup closes (Do_Last_Page). */
    if (g_control_popup && !controls_capturing()) {
        g_control_popup = 0;
        if (nav_is("POPUP_CONTROL_SET")) nav_back(1);
    }
    /* The garage: a new session is an arrival on the track, the tyres are recorded while driving. */
    garage_frame(race_active(), race_driving(), race_active() && race_session_is_race(), race_session_kind());
    {
        const char *line;
        while ((line = garage_take_log())[0]) apps_log(line);
    }
    if (g_profile_page && nav_page() == g_profile_page && !textinput_active()) {
        /* A birth date or location typed on the profile page goes to its player file. */
        const char *b = textinput_text("TEXTINPUT_BIRTHDATE"), *l = textinput_text("TEXTINPUT_LOCATION");
        if (strcmp(b, g_birth) != 0 || strcmp(l, g_location) != 0) {
            str_copy(g_birth, sizeof(g_birth), b);
            str_copy(g_location, sizeof(g_location), l);
            profile_set_text("DRIVER", "Birth Date", g_birth);
            profile_set_text("DRIVER", "Location", g_location);
            profile_save();
        }
    }
    if (g_qc_page && nav_page() == g_qc_page && !textinput_active()) {
        /* A quick chat message typed goes to the player file. */
        int n, changed = 0;
        for (n = 0; n < QUICK_CHATS; n++) {
            char kind[32], key[24];
            if (!(g_qc_mask & (1u << n))) continue;
            snprintf(kind, sizeof(kind), "TEXTINPUT_QUICKCHAT_%02d", n + 1);
            if (strcmp(textinput_text(kind), g_qc[n]) == 0) continue;
            str_copy(g_qc[n], sizeof(g_qc[n]), textinput_text(kind));
            quick_chat_key(n, key, sizeof(key));
            changed |= profile_set_text("CHAT", key, g_qc[n]);
        }
        if (changed) profile_save();
    }
    if (!car) {
        return;
    }
    /* The showroom's career overlay: purchased for an owned car, not_purchased for an unlocked one, locked
       otherwise. */
    spin_set_showroom_state(career_owned(&g_career, car->path) ? SHOWROOM_PURCHASED :
                            g_career.experience >= car->unlock_experience ? SHOWROOM_NOT_PURCHASED : SHOWROOM_LOCKED);
    refresh_upgrades();
    /* A new car settles the skin before its model is loaded below. */
    skin_follow(car);
    {
        /* The .svm header's vehicle: its VEH, VehicleClassSetting (the VEH's Classes) and upgrade types. */
        static char last[320];
        if (strcmp(last, car->path) != 0) {
            const char *types[UPG_TYPES];
            int counts[UPG_TYPES], k, nt = 0;
            for (k = 0; k < g_upgrades.type_count && k < UPG_TYPES; k++) {
                types[nt] = g_upgrades.types[k].name;
                counts[nt++] = g_upgrades.types[k].level_count;
            }
            garage_set_vehicle(car->path, car->classes, types, counts, nt);
            str_copy(last, sizeof(last), car->path);
        }
    }
    owned = career_owned(&g_career, car->path);
    for (i = 0; i < g_upgrades.type_count && n < UPG_TYPES; i++) {
        picks[n].type = g_upgrades.types[i].name;
        picks[n].level = career_level_installed(owned, g_upgrades.types[i].name);
        /* On the upgrades page the showroom shows the levels picked there (a list the game keeps). */
        if (g_up_preview > 0 && str_eq(g_up_prev_car, car->path)) picks[n].level = g_up_prev[i];
        n++;
    }
    if (g_up_preview > 0) {
        g_up_preview--;
    }
    /* The showroom's car, the menu's vehicle, into the player's model. Not while a file plays (the Replay Studio): its
       track and cars were loaded as a frozen session, the player's model with the file's player car (spin_race_model),
       and the game draws each slot with its entry's VEH; no page of the studio has a showroom (the vehicle pictures,
       APP_PICTURE_VEHICLEDISPLAY and APP_PICTURE_MAINPAGEVEHICLEDISPLAY, are the menus'). */
    if (!race_replay_mode_on() && !g_dedicated) spin_sync(car->path, picks, n);
}

const char *apps_message(void) {
    return g_msg;
}

const char *apps_status(void) {
    return g_status;
}

int apps_test_series(const char *file) {
    int index = file && file[0] ? rfm_find(&g_rfms, file) : -1;
    if (index < 0) return 0;
    /* As the series list does, without writing the profile's choice (rfvita.ini): a test leaves it as it was. The
       series in use is opened again when Car Tool's list read every mod (apps_every_mod). */
    if (index != g_rfm || g_every_mod) open_mod(index);
    return 1;
}

int apps_test_vehicle(const char *file) {
    const CatalogItem *car = vehicle_named(file);
    /* The series' list only: the car must be one the rFm shows. */
    return car && content_select_vehicle(g_cat, car->path);
}

int apps_test_vehicle_source(const char *file, char *out, size_t cap) {
    const CatalogItem *car = vehicle_named(file);
    uint8_t *b = 0, sha[32];
    size_t n = 0;
    char arc[256] = "", hex[17];
    int k;
    if (!car || !read_file(car->path, &b, &n)) return 0;
    net_sha256(b, n, sha);
    free(b);
    for (k = 0; k < 8; k++) snprintf(hex + 2 * k, 3, "%02x", sha[k]);
    if (!modfs_archive_of(car->path, arc, sizeof(arc)) || !arc[0]) str_copy(arc, sizeof(arc), "a loose file");
    snprintf(out, cap, "%s (%u bytes, SHA-256 %s..., from %s)", car->path, (unsigned)n, hex, arc);
    return 1;
}

int apps_test_vehicle_click(const char *file) {
    const CatalogItem *car = vehicle_named(file);
    int r, first, end, k;
    Row row;
    if (!car || !g_cat) return 0;
    for (r = 0; r < g_cat->row_count; r++) {
        if (!content_team_range(g_cat, r, &first, &end)) continue;
        for (k = first; k < end; k++) {
            if (&g_cat->vehicles[g_cat->visible[k]] != car) continue;
            /* its team's line in the tree, then its own line in the vehicle list, as the pointer does */
            memset(&row, 0, sizeof(row));
            row.type = ROW_LEAF;
            row.id = r;
            activate_row(LIST_VEHICLE_TREE, &row);
            if (g_cat->row_pick == r) {
                char msg[sizeof(g_msg)];
                str_copy(msg, sizeof(msg), g_msg);
                row.id = k - first;
                activate_row(LIST_VEHICLE_FILES, &row);
                /* (the tree's own refusal kept when the line says nothing more) */
                if (!g_msg[0]) str_copy(g_msg, sizeof(g_msg), msg);
            }
            return content_selected_vehicle(g_cat) == car;
        }
    }
    return 0;
}

int apps_mp_used_chosen(void) {
    return mp_used(content_selected_vehicle(g_cat), 0, 0);
}

void apps_skin_line(char *out, size_t cap) {
    const CatalogItem *car = content_selected_vehicle(g_cat);
    const SkinEntry *e;
    unsigned total, most;
    int lists, n, k;
    size_t len;
    content_skin_stats(&lists, &total, &most);
    if (!car) {
        snprintf(out, cap, "skin: no car");
        return;
    }
    skin_follow(car);
    n = content_skins(car, &e);
    len = (size_t)snprintf(out, cap, "skin: %s: %d entries, current \"%s\"", car->stem, n, g_skin_entry);
    for (k = 0; k < n && len < cap; k++) {
        char desc[160], *c;
        snprintf(desc, sizeof(desc), "Painted by: %s|%s", e[k].painter, e[k].lines);
        for (c = desc; *c; c++) {
            if (*c == '\n') *c = '|';
        }
        len += (size_t)snprintf(out + len, cap - len, "; %s%s label \"%s\" desc \"%s\"", strcasecmp(e[k].path, g_skin_entry) == 0 ? "*" : "",
                                e[k].path, e[k].label, desc);
    }
    if (len < cap) {
        snprintf(out + len, cap - len, "; lists %d built in %u us (longest %u us)", lists, total, most);
    }
}

void apps_set_message(const char *text) {
    str_copy(g_msg, sizeof(g_msg), text ? text : "");
}

int apps_take_request(void) {
    int r = g_request;
    g_request = APPS_REQ_NONE;
    return r;
}

/* Emulator test only: pick the first visible track whose path or name contains this text. */
int apps_pick_track(const char *name) {
    int i;
    if (!g_cat || !name || !name[0]) return 0;
    for (i = 0; i < g_cat->visible_track_count; i++) {
        const CatalogItem *t = &g_cat->tracks[g_cat->visible_tracks[i]];
        if (str_contains_ci(t->path, name) || str_contains_ci(t->label, name)) {
            g_cat->track_pick = i;
            return 1;
        }
    }
    return 0;
}

int apps_track_count(void) {
    return g_cat ? g_cat->visible_track_count : 0;
}

const char *apps_track_event(int i) {
    const CatalogItem *t;
    if (!g_cat || i < 0 || i >= g_cat->visible_track_count) return "";
    t = &g_cat->tracks[g_cat->visible_tracks[i]];
    return content_field(t, "EventName")[0] ? content_field(t, "EventName") : t->label;
}

int apps_track_pick(void) {
    return g_cat && g_cat->track_pick >= 0 && g_cat->track_pick < g_cat->visible_track_count ? g_cat->track_pick : -1;
}

int apps_pick_track_at(int i) {
    if (!g_cat || i < 0 || i >= g_cat->visible_track_count) return 0;
    g_cat->track_pick = i;
    return 1;
}

const char *apps_track_path(void) {
    const CatalogItem *track = content_selected_track(g_cat);
    return track ? track->path : "";
}

const char *apps_track_label(void) {
    const CatalogItem *track = content_selected_track(g_cat);
    return track ? track->label : "";
}

const char *apps_vehicle_path(void) {
    const CatalogItem *car = content_selected_vehicle(g_cat);
    return car ? car->path : "";
}

/* The multiplayer's Fixed Upgrades for the car loaded now (spec_multijoueur 9.4): a client's from the server's information
   (known before its track loads), a host's (the server about to open from the rules page's LOAD CIRCUIT or the test word
   "mphost", or open) from its own option. 0 offline. */
static int mp_fixed_upgrades(void) {
    if (net_role() == NET_ROLE_CLIENT) {
        const NetServerInfo *si = net_server();
        return si && net_join_state(0, 0) == NET_JOIN_ACCEPTED && si->fixed_upgrades;
    }
    if (net_role() == NET_ROLE_HOST || g_mp_host_pending || net_test_host()) return settings_value("Fixed Upgrades", 0) > 0.5f;
    return 0;
}

int apps_upgrade_levels(const char **types, int *levels, int cap) {
    const CatalogItem *car = content_selected_vehicle(g_cat);
    const OwnedVehicle *owned;
    int lv[UPG_TYPES], i, n = 0;
    const char *package;
    if (!car) {
        return 0;
    }
    refresh_upgrades();
    owned = career_owned(&g_career, car->path);
    /* The installed levels, or with the server's Fixed Upgrades the class package they score: the game loads a
       multiplayer car from its slot's record, whose code is the ready message's. */
    upgrades_net_levels(&g_upgrades, owned, mp_fixed_upgrades(), lv, &package);
    for (i = 0; i < g_upgrades.type_count && n < cap; i++) {
        types[n] = g_upgrades.types[i].name;
        levels[n] = lv[i];
        n++;
    }
    return n;
}

int apps_net_ready_code(unsigned char *code, char *package, size_t pcap) {
    const CatalogItem *car = content_selected_vehicle(g_cat);
    const OwnedVehicle *owned;
    int lv[UPG_TYPES], cls;
    const char *name = "";
    memset(code, 0, 8);
    if (package && pcap) package[0] = 0;
    if (!car) return 0;
    refresh_upgrades();
    owned = career_owned(&g_career, car->path);
    /* No owned record, no levels (the code stays zero); else its installed levels packed (from the owned record), or
       the class package's. */
    if (!owned) return 0;
    cls = upgrades_net_levels(&g_upgrades, owned, mp_fixed_upgrades(), lv, &name);
    upgrades_code_pack(&g_upgrades, lv, code);
    if (package) str_copy(package, pcap, name);
    return cls >= 0 ? 2 : 1;
}

/* Test only: the first visible car owned (1) or not (0) becomes the menu's car. */
void apps_test_pick(int owned) {
    int i;
    for (i = 0; g_cat && i < g_cat->visible_count; i++) {
        const CatalogItem *c = &g_cat->vehicles[g_cat->visible[i]];
        if ((career_owned(&g_career, c->path) != 0) == owned && content_select_vehicle(g_cat, c->path)) {
            open_ancestors(g_cat->row_pick);
            remember_vehicle();
            return;
        }
    }
}

int apps_test_upgrade_pick(const char *type, int level) {
    int t;
    char want[64], *p;
    str_copy(want, sizeof(want), type ? type : "");
    for (p = want; *p; p++) {
        if (*p == '_') *p = ' ';
    }
    refresh_upgrades();
    up_prev_sync(content_selected_vehicle(g_cat), 0);
    if (strcasecmp(want, "CLASS PACKAGES") == 0) {
        /* A class package, by its index: the folder opened at the tree's top, the showroom at its levels. */
        if (!g_upgrades.packages || level < 0 || level >= g_upgrades.class_count) return 0;
        g_upgrade_type = UP_PKG;
        g_upgrade_level = level;
        g_up_pkg_open = 1;
        for (t = 0; t < g_upgrades.type_count && t < UPG_TYPES; t++) g_up_prev[t] = upgrades_class_level(&g_upgrades, level, g_upgrades.types[t].name);
        g_scroll[LIST_UPGRADES] = 0;
        g_scroll_u[LIST_UPGRADES] = 0;
        return 1;
    }
    for (t = 0; t < g_upgrades.type_count; t++) {
        int k, row = 0;
        if (strcasecmp(g_upgrades.types[t].name, want) != 0) continue;
        g_upgrade_type = t;
        g_upgrade_level = level;
        g_up_open[t] = 1;
        if (level >= 0 && level < g_upgrades.types[t].level_count) g_up_prev[t] = level;
        /* The tree scrolled to the type's folder. */
        row = g_upgrades.packages ? 1 + (g_up_pkg_open ? g_upgrades.class_count : 0) : 0;
        for (k = 0; k < t; k++) row += 1 + (g_up_open[k] ? g_upgrades.types[k].level_count : 0);
        g_scroll[LIST_UPGRADES] = row;
        g_scroll_u[LIST_UPGRADES] = 0;
        return level >= 0 && level < g_upgrades.types[t].level_count;
    }
    return 0;
}

void apps_test_upgrade_line(char *out, size_t cap) {
    const CatalogItem *car = content_selected_vehicle(g_cat);
    const OwnedVehicle *owned = car ? career_owned(&g_career, car->path) : 0;
    const UpgradeType *t;
    char msg[96];
    size_t n;
    int k, ok;
    refresh_upgrades();
    n = (size_t)snprintf(out, cap, " | car %s owned %d | Money=%d", car ? car->stem : "-", owned != 0, g_career.money);
    if (n < cap && g_upgrade_type == UP_PKG && g_upgrade_level >= 0 && g_upgrade_level < g_upgrades.class_count) {
        /* A class package: its price, its tests, then each type: the class's level, the installed one, those owned. */
        int i;
        n += (size_t)snprintf(out + n, cap - n, " MoneySpent=%d | package \"%s\" Price %d | buy %s | sell %s | install %s |", owned ? owned->money_spent : 0,
                              g_upgrades.classes[g_upgrade_level].name, career_package_price(&g_career, deal_for(car), &g_upgrades, g_upgrade_level),
                              career_package_test(&g_career, deal_for(car), &g_upgrades, 0,
                              g_upgrade_level) ? "yes" : "no",
                              career_package_test(&g_career, deal_for(car), &g_upgrades, 1,
                              g_upgrade_level) ? "yes" : "no",
                              career_package_test(&g_career, deal_for(car), &g_upgrades, 2,
                              g_upgrade_level) ? "yes" : "no");
        for (i = 0; i < g_upgrades.type_count && n < cap; i++) {
            const UpgradeType *ty = &g_upgrades.types[i];
            n += (size_t)snprintf(out + n, cap - n, " %s %d/%d", ty->name, upgrades_class_level(&g_upgrades, g_upgrade_level, ty->name), career_level_installed(owned, ty->name));
            for (k = 0; k < ty->level_count && n < cap; k++) {
                if (k > 0 && career_level_owned(owned, ty->name, k)) n += (size_t)snprintf(out + n, cap - n, "+%d", k);
            }
            if (n < cap) n += (size_t)snprintf(out + n, cap - n, ",");
        }
        return;
    }
    if (n >= cap || g_upgrade_type < 0 || g_upgrade_type >= g_upgrades.type_count) return;
    t = &g_upgrades.types[g_upgrade_type];
    n += (size_t)snprintf(out + n, cap - n, " MoneySpent=%d | %s (Incremental %d, ResaleValue %.2f, %d levels) installed %d owned", owned ? owned->money_spent : 0,
                          t->name, t->incremental, (double)t->resale, t->level_count, career_level_installed(owned, t->name));
    for (k = 0; k < t->level_count && n < cap; k++) {
        if (career_level_owned(owned, t->name, k)) n += (size_t)snprintf(out + n, cap - n, " %d", k);
    }
    if (g_upgrade_level >= 0 && g_upgrade_level < t->level_count && n < cap) {
        n += (size_t)snprintf(out + n, cap - n, " | level %d \"%s\" Price %d", g_upgrade_level, t->levels[g_upgrade_level].name, t->levels[g_upgrade_level].price);
        for (k = 0; k < 3 && n < cap; k++) {
            ok = career_upgrade_test(&g_career, deal_for(car), &g_upgrades, k, g_upgrade_type, g_upgrade_level, msg, sizeof(msg));
            n += (size_t)snprintf(out + n, cap - n, " | %s %s%s%s", k == 0 ? "buy" : k == 1 ? "sell" : "install", ok ? "yes" : "no", msg[0] ? ": " : "", msg);
        }
    }
}

int apps_test_career_reread(char *out, size_t cap) {
    const CatalogItem *car = content_selected_vehicle(g_cat);
    uint8_t *data = 0;
    size_t size = 0, n = 0;
    char rel[256];
    const char *p;
    int in_car = 0;
    out[0] = 0;
    if (!car || !g_career.path[0] || !read_file(g_career.path, &data, &size)) return 0;
    data = xrealloc(data, size + 1);
    data[size] = 0;
    career_relative_file(&g_career, car->path, rel, sizeof(rel));
    n += (size_t)snprintf(out, cap, "%s:", g_career.path);
    for (p = (const char *)data; *p && n < cap;) {
        char line[512];
        size_t k = 0;
        while (*p && *p != '\n' && *p != '\r') {
            if (k + 1 < sizeof(line)) line[k++] = *p;
            p++;
        }
        while (*p == '\r' || *p == '\n') p++;
        line[k] = 0;
        if (strncmp(line, "Money=", 6) == 0 && !in_car) n += (size_t)snprintf(out + n, cap - n, " [CAREER] %s", line);
        if (strcmp(line, "[VEHICLE]") == 0) in_car = 0;
        if (strncmp(line, "File=\"", 6) == 0 && strncasecmp(line + 6, rel, strlen(rel)) == 0) in_car = 1;
        if (!in_car || !line[0]) continue;
        if (strncmp(line, "File=", 5) == 0 || strncmp(line, "MoneySpent=", 11) == 0 || strncmp(line, "UpgradeList:", 12) == 0 || strchr(line, ','))
            n += (size_t)snprintf(out + n, cap - n, " %s", line);
    }
    free(data);
    return 1;
}

/* Test log: the opponents' filter and pool, the season list's states, the season's vehicles, the car and its rights. */
void apps_test_line(char *out, size_t cap) {
    static const char *const st[] = {"in progress", "available", "locked", "funds", "need"};
    const Rfm *rfm = current_rfm();
    const CatalogItem *car = content_selected_vehicle(g_cat);
    const OwnedVehicle *owned = car ? career_owned(&g_career, car->path) : 0;
    size_t n;
    int i;
    ensure_classes();
    pool_fill();
    season_states_update();
    season_vehicles_update();
    refresh_upgrades();
    n = (size_t)snprintf(out, cap, " | rfm %s drive %d filter \"%s\" classes %d pool %d | season %d sv %d keep %d states", rfm ? rfm->stem : "-",
                         rfm ? rfm->drive_any_unlocked : -1, g_sp_filter, g_opp_count, g_pool_count, g_season, g_season_car_count, g_season_vehicle);
    for (i = 0; rfm && i < rfm->season_count && n < cap; i++) {
        n += (size_t)snprintf(out + n, cap - n, " %s", st[season_state(i)]);
    }
    if (n < cap) {
        snprintf(out + n, cap - n, " | car %s owned %d allowed %d class \"%s\" money %d exp %d seasons %d cur %d", car ? car->stem : "-", owned != 0,
                 car ? vehicle_allowed(car) : 0, owned ? upgrades_class(&g_upgrades, owned, car->category) : "", g_career.money, g_career.experience,
                 g_career.season_count, g_career.cur_season);
    }
}
