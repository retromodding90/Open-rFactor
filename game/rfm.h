/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The game's rFm files (rfm.c): a mod's seasons, its scoring, its rules and its session's start, and the current rFm.
   */
#pragma once
#include "common.h"

#include <stddef.h>

#define RFM_SCENES 24
#define RFM_PIT_GROUPS 52
#define RFM_SCORE_KEYS 72
#define RFM_CONFIG_KEYS 26
#define RFM_DRAFT_KEYS 7
#define RFM_ROOT_KEYS 48

typedef struct RfmSeason {
    char name[64];
    char full_name[80];
    char vehicle_filter[128];
    /* The season's own Max Opponents and Min Championship Opponents (has_*: the block gives the key; rfm_max_opponents,
       rfm_min_champ_opponents). */
    int max_opponents, min_opponents;
    unsigned char has_max_opponents, has_min_opponents;
    int min_experience;
    int entry_fee;
    char scenes[RFM_SCENES][48];
    int scene_count;
    /* The block's <Session>Start (TestDay, Practice1..4, Qualify, Warmup, Race) as written, "" without. */
    char ses_start[8][10];
} RfmSeason;

/* A numeric (or true / yes / false / no) key of a Season block, as written, and the season it belongs to. */
typedef struct RfmSeasonKey {
    char key[28];
    float val;
    int season;
} RfmSeasonKey;

typedef struct Rfm {
    char path[PATH_CAP]; /* the file, full path (the key lookups of the championship and the career read it) */
    char file[64];
    char stem[64];
    char name[80];
    /* The root's Mod Name and Game Name given (the stalls' logos read them, spec_mods_seuls 9); Game Name as written. */
    unsigned char has_mod_name, has_game_name;
    char game_name[80];
    char vehicle_filter[160];
    char track_filter[128];
    char safety_car[64];
    unsigned char safety_car_empty; /* the file gives the key with no name: SafetyCar = "" */
    char vehicles_dir[96];  /* ConfigOverrides VehiclesDir, root-relative; empty keeps Config.ini's */
    int max_opponents;
    int min_championship_opponents;
    unsigned char has_max_opponents, has_min_championship_opponents; /* the file gives the key */
    int starting_money;
    int starting_experience;
    /* Loading Bar Color (atol of the value, 0xRRGGBB; has_*: the file gives the key; 0xFF9900 without, loadbar.c). */
    long loading_bar_color;
    unsigned char has_loading_bar_color;
    /* Every StartingVehicle line, as many as the file gives (the game walks them all; manual, "The rFm's seasons and
       starting vehicles: no bound"). A list that only grows: the scan keeps it from one rFm to the next. */
    char (*starting_vehicles)[96];
    int starting_vehicle_count, starting_vehicle_cap;
    int drive_any_unlocked; /* 0 own to drive, 1 unlocked to drive (a missing key), 2 drive anything */
    /* Session lengths in minutes: Practice1..4, Qualify, Warmup; 0 when the rFm leaves them out. */
    float session_minutes[6];
    int qualify_laps, race_laps;
    float race_minutes;
    float race_pit_kph, normal_pit_kph;
    /* DefaultScoring start keys; formation_set is 0 when FormationAndStart is absent. */
    int formation_set, formation_and_start;
    float formation_kph;
    int rolling_loc;
    /* PitGroupOrder: the pit (AIW TeamIndex) of each VEH PitGroup, and how many vehicles share it. The game keeps the
       whole name (a node value, up to 255 characters) and compares it with the slot's copy of the VEH's PitGroup, 63
       characters at most: 64 are kept here, so that a longer name never equals a slot's. */
    char pit_groups[RFM_PIT_GROUPS][65];
    unsigned char pit_share[RFM_PIT_GROUPS];
    int pit_group_count;
    int pit_by_qualifying;
    /* Every numeric key of DefaultScoring, as written (rules of flags and cautions). */
    char score_key[RFM_SCORE_KEYS][28];
    float score_val[RFM_SCORE_KEYS];
    int score_count;
    /* DefaultScoring's <Session>Day and <Session>Start as written (TestDay, Practice1..4, Qualify, Warmup, Race),
       "" without: the weather's mode 4 (spec_meteo 8.2). */
    char ses_day[8][12], ses_start[8][12];
    /* Every Season block, in the file's order, then those of the *.aos files: no bound, as the game (same manual
       section); kept from one scan to the next as the starting vehicles. */
    RfmSeason *seasons;
    int season_count, season_cap;
    char scenes[RFM_SCENES][48];
    int scene_count;
    /* ConfigOverrides (spec_reglages E.4): the Config.ini [COMPONENTS] keys the game accepts there, the first line of
       a key winning; folders end with a backslash. */
    char config_key[RFM_CONFIG_KEYS][24];
    char config_val[RFM_CONFIG_KEYS][96];
    int config_count;
    /* Drafting{} (spec_annexes_physique 4.2): BaseDropoff, LeadingExponent, FollowingExponent, VehicleWidth, SideEffect,
       SideLeadingExponent, SideFollowingExponent; bit k of draft_mask when the file gives key k. */
    float draft[RFM_DRAFT_KEYS];
    unsigned draft_mask;
    /* The rules' other levels (spec_seances 2): every numeric (or true / yes / false / no) key of the file's root and
       of each Season block, as written. */
    char root_key[RFM_ROOT_KEYS][28];
    float root_val[RFM_ROOT_KEYS];
    int root_count;
    RfmSeasonKey *season_keys;
    int season_key_count, season_key_cap;
    char root_ses_start[8][12]; /* the root's <Session>Start as written */
} Rfm;

/* The series found: a list as long as GamesDir has rFm files (the game's own list has no bound), grown with LIST_ROOM;
   its block is kept from one scan to the next and only grows (a series' address moves only when more are found). */
typedef struct RfmList {
    Rfm *items;
    int count, cap;
} RfmList;

/* Every *.RFM under GamesDir, at any depth, ordered by file name without case. The current rFm (rfm_set_current) of the
   list is found again by its file after the scan (0 when it has gone). */
int rfm_scan(const char *install_root, RfmList *list);
/* GamesDir (Config.ini, "RFM\" by default) as a folder on the card; 0 when it was not found (out is <root>/rFm then). */
int rfm_games_dir(const char *install_root, char *out, size_t cap);
/* Max Opponents and Min Championship Opponents as the game looks them up: the key of the season (0 = none) first, then
   the rFm's; 19 and 2 without either (spec_nombre_adversaires 2.2, 2.3). */
int rfm_max_opponents(const Rfm *rfm, const RfmSeason *season);
int rfm_min_champ_opponents(const Rfm *rfm, const RfmSeason *season);
/* A rule as the game looks it up after the track's GDB (spec_seances 2): the Season block named season ("" or 0: none),
   then DefaultScoring (unless no_default: the lookup's three levels), then the file's root; fallback without any. A
   value is a number, or true / yes (1) and false / no (0). */
float rfm_rule(const Rfm *rfm, const char *season, const char *key, float fallback, int no_default);
/* A session's <Session>Start text (kind 0 test day .. 7 race) by the same levels after the GDB: 1 when found. */
int rfm_session_start(const Rfm *rfm, const char *season, int kind, char *out, size_t cap);
/* The rFm in use: its ConfigOverrides replace Config.ini's values while it is active (0 = Config.ini alone). */
void rfm_set_current(const Rfm *rfm);
const Rfm *rfm_current(void);
/* A Config.ini value as the game sees it now (root = game folder): the current rFm's ConfigOverrides, else
   Config.ini, else fallback. Returns 1 when a file gave it. */
int rfm_config_value(const char *root, const char *key, const char *fallback, char *out, size_t cap);
/* Config.ini's own value, whatever the current rFm overrides (else fallback). Returns 1 when Config.ini gave it. */
int rfm_config_ini_value(const char *root, const char *key, const char *fallback, char *out, size_t cap);
/* A folder key (OptionsDir, MovieDir, OptionsSounds...) as the game sees it now, relative to the game folder: the
   current rFm's ConfigOverrides, else Config.ini, else fallback (an empty value too), with the '\' the game adds at its
   end (spec_reglages E.4). */
void rfm_config_folder(const char *root, const char *key, const char *fallback, char *out, size_t cap);
/* That folder as a folder of the machine, found without case under root: 1 when it is there. Else 0, and out is the
   fallback's folder when that one is there, else root/fallback as written. */
int rfm_config_dir(const char *root, const char *key, const char *fallback, char *out, size_t cap);
int rfm_find(const RfmList *list, const char *file);
/* The traces of the last rfm_scan (the additional seasons *.aos taken or refused, the network's name limits of 19
   characters), lines separated by '\n', "" without. */
const char *rfm_scan_notes(void);
/* Same grammar as the game: OR:/AND:/NOT: keywords or |&! prefixes, '*' wildcard, case-insensitive. */
int rfm_filter_match(const char *filter, const char *properties);
