/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The replays' pages: REPLAY MINIMIZED (the .Vcr files of ReplayDir, the one picked, its description, its load), the
   Replay Studio's pages and the replay page's buttons (spec_replay 9). */

#include "apps.h"

#include "apps_internal.h"
#include "common.h"
#include "content.h"
#include "glview.h"
#include "physics.h"
#include "plat.h"
#include "race.h"
#include "replay.h"
#include "studio.h"
#include "textinput.h"
#include "ui.h"

#include <math.h>
#include <string.h>
#include <strings.h>

/* ---- REPLAY MINIMIZED: the .Vcr files of ReplayDir, the one picked, its description ---- */

static char *g_rp_names;
int g_rp_count;
int g_rp_pick;
int g_rp_listed;
static char g_rp_path[PATH_CAP];
static ReplayFileInfo g_rp_info;
int g_rp_info_ok = -1; /* -1 not read for the pick */
const CatalogItem *g_rf_item[RP_FIELD];
static int g_rf_slot[RP_FIELD];
static unsigned char g_rf_code[RP_FIELD][8]; /* each entry's upgrade code */
int g_rf_count;

void replay_files_refresh(void) {
    free(g_rp_names);
    g_rp_names = 0;
    g_rp_count = replay_list(g_game_root, &g_rp_names);
    if (g_rp_pick >= g_rp_count) g_rp_pick = g_rp_count - 1;
    if (g_rp_pick < 0) g_rp_pick = 0;
    g_rp_info_ok = -1;
    g_rp_listed = 1;
}

const char *replay_file_name(int i) {
    const char *p = g_rp_names;
    if (i < 0 || i >= g_rp_count || !p) return "";
    while (i-- > 0) p += strlen(p) + 1;
    return p;
}

static const ReplayFileInfo *replay_picked(void) {
    char dir[PATH_CAP];
    if (!g_rp_listed) replay_files_refresh();
    if (g_rp_count <= 0) return 0;
    replay_dir(g_game_root, dir, sizeof(dir));
    snprintf(g_rp_path, sizeof(g_rp_path), "%s%s", dir, replay_file_name(g_rp_pick));
    if (g_rp_info_ok < 0) g_rp_info_ok = replay_file_info(g_rp_path, &g_rp_info);
    return g_rp_info_ok > 0 ? &g_rp_info : 0;
}

const char *apps_replay_path(void) {
    return g_rp_path;
}

int apps_replay_pick(int index) {
    replay_files_refresh();
    if (index >= 0 && index < g_rp_count) g_rp_pick = index;
    g_rp_info_ok = -1;
    replay_picked();
    return g_rp_count;
}

/* The description of the picked file (the port's wording: the game's text is not established). */
int replay_describe(char *out, size_t cap) {
    static const char *const ses[8] = {"Test Day", "Practice 1", "Practice 2", "Practice 3", "Practice 4", "Qualifying", "Warmup", "Race"};
    const ReplayFileInfo *in = replay_picked();
    int k, n;
    float len;
    if (!in) {
        str_copy(out, cap, g_rp_count > 0 ? "Not a replay file of this version" : "");
        return g_rp_count > 0;
    }
    len = in->end - in->start;
    if (len < 0) len = 0;
    n = snprintf(out, cap, "Track: %s\nSeries: %s\nSession: %s\nVehicles: %d\nLength: %d:%02d\nSize: %ld KB", in->scn, in->rfm,
                 in->session < 8 ? ses[in->session] : "?", in->entries, (int)len / 60, (int)len % 60, in->bytes / 1024);
    for (k = 0; k < in->entries && n > 0 && (size_t)n < cap; k++) {
        if (in->slot[k] == in->player_slot) n += snprintf(out + n, cap - (size_t)n, "\nDriver: %s (%s)", in->entry[k].driver, in->entry[k].veh);
    }
    return 1;
}

int apps_replay_describe(char *out, size_t cap) {
    char text[512], *c;
    if (!replay_describe(text, sizeof(text))) return 0;
    for (c = text; *c; c++) {
        if (*c == '\n') *c = '|';
    }
    str_copy(out, cap, text);
    return 1;
}

const CatalogItem *vehicle_named(const char *file) {
    int i;
    for (i = 0; g_cat && file[0] && i < g_cat->vehicle_count; i++) {
        const char *p = g_cat->vehicles[i].path, *b = p, *c;
        for (c = p; *c; c++) {
            if (*c == '/' || *c == '\\') b = c + 1;
        }
        if (strcasecmp(b, file) == 0) return &g_cat->vehicles[i];
    }
    return 0;
}

/* PLAY REPLAY: the track of the file (a GDB named as its SCN), our car (its VEH by file name, else the selected car)
   and the other cars found among the installed vehicles, with their slots. */
int apps_replay_prepare(char *gdb, size_t gcap, char *veh, size_t vcap, int *player_slot, int *slots, int cap, int *n) {
    const ReplayFileInfo *in = replay_picked();
    int i, k;
    gdb[0] = veh[0] = 0;
    *n = 0;
    g_rf_count = 0;
    if (!in || !g_cat) return 0;
    {
        /* The header names the SCN file with its extension (spec_replay 8.2): the track whose GDB has its stem. */
        char stem[64], *dot;
        str_copy(stem, sizeof(stem), in->scn);
        if ((dot = strrchr(stem, '.')) != 0 && strcasecmp(dot, ".scn") == 0) *dot = 0;
        for (i = 0; i < g_cat->track_count && !gdb[0]; i++) {
            if (strcasecmp(g_cat->tracks[i].stem, stem) == 0) str_copy(gdb, gcap, g_cat->tracks[i].path);
        }
    }
    if (!gdb[0]) return 0;
    *player_slot = in->player_slot;
    str_copy(veh, vcap, apps_vehicle_path());
    for (k = 0; k < in->entries; k++) {
        const CatalogItem *car = vehicle_named(in->entry[k].veh);
        if (in->slot[k] == in->player_slot) {
            if (car) str_copy(veh, vcap, car->path);
        } else if (car && g_rf_count < RP_FIELD && *n < cap) {
            g_rf_slot[g_rf_count] = in->slot[k];
            memcpy(g_rf_code[g_rf_count], in->entry[k].upgrade, 8);
            g_rf_item[g_rf_count++] = car;
            slots[(*n)++] = in->slot[k];
        }
    }
    return veh[0] != 0;
}

int apps_ai_upgrade_code(int nth, unsigned char *code) {
    if (net_entry_code(nth, code)) return 1;
    if (!race_replay_mode_on() || nth < 0 || nth >= g_rf_count) return 0;
    memcpy(code, g_rf_code[nth], 8);
    return 1;
}

int apps_replay_upgrade_codes(void (*log)(const char *line)) {
    const ReplayFileInfo *in = replay_picked();
    int k, n = 0;
    phys_set_upgrade_code(0, 0, 0);
    if (!in || !g_cat) return 0;
    for (k = 0; k < in->entries; k++) {
        const CatalogItem *car = vehicle_named(in->entry[k].veh);
        const unsigned char *c = in->entry[k].upgrade;
        if (!car) continue;
        phys_set_upgrade_code(car->path, in->slot[k] != in->player_slot, c);
        n++;
        if (log) {
            char line[200];
            snprintf(line, sizeof(line), "replay: slot %d %s %s, upgrade code %02x%02x%02x%02x %02x%02x%02x%02x", in->slot[k], in->entry[k].veh,
                     in->slot[k] == in->player_slot ? "(the player's)" : "(an AI's)", c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7]);
            log(line);
        }
    }
    return n;
}

int replay_field_on(void) {
    return g_rf_count > 0 && race_replay_mode_on();
}

/* The recorded driver of car ai (-1 ours) of the replay being played; 0 outside one. */
int replay_driver(int ai, char *out, size_t cap) {
    int slot, k;
    if (!race_replay_mode_on() || g_rp_info_ok <= 0) return 0;
    slot = ai < 0 ? g_rp_info.player_slot : ai < g_rf_count ? g_rf_slot[ai] : -1;
    for (k = 0; k < g_rp_info.entries; k++) {
        if (g_rp_info.slot[k] == slot) {
            str_copy(out, cap, g_rp_info.entry[k].driver);
            return 1;
        }
    }
    return 0;
}

/* ---- the Replay Studio's pages (spec_replay 9) ---- */

/* The time of a point of the timeline or of its pointer: D x (x - left) / width, and D x (x - left - 5) / (width - 11),
   D the timeline's length; the time is not raised by the timeline's start (literal). */
void studio_place(const Gizmo *g, int w, int x) {
    double a, b, t;
    studio_range(&a, &b);
    if (str_eq(g->kind, "APP_BUTTON_RF_TIMELINE_POINTER")) t = (b - a) * ((double)(x - g->x - 5) / (double)(unsigned)(w - 11));
    else t = (b - a) * ((double)(x - g->x) / (double)(unsigned)w);
    replay_studio_seek(t);
}

/* The timeline: each clip a box from its start to its end over the widget's width (rounded), a unit apart from its
   neighbours; the current clip the whole height, the others 4 units in at the top and the bottom. Each box shows the
   clip's picture (a target the size of the box where the scene is drawn with the clip's camera, race_studio_thumb): a
   white quad, its texture's coordinates 0 to 1 (spec_replay 9.9); nothing until it is made. */
void studio_draw_timeline(const Gizmo *g, int w, int h) {
    int n = studio_clip_count(), cur = studio_current_clip(), i, full = h > 0 ? h + 1 : 0;
    double a, b, scale;
    studio_range(&a, &b);
    if (!replay_file_active() || n <= 0 || !(b - a > 0)) return;
    scale = 1.0 / (b - a) * (double)w;
    for (i = 0; i < n; i++) {
        float in, out;
        int x, cw, y, ch;
        studio_clip(i, &in, &out);
        x = g->x + (int)floor((double)in * scale + 0.5) + (i != 0);
        cw = (int)floor((double)(out - in) * scale + 0.5) - (i != 0) - (i < n - 1);
        y = g->y + (i == cur ? 0 : 4);
        ch = i == cur ? full : full - 8;
        if (cw > 0 && ch > 0) {
            float sx, sy, sw, sh;
            unsigned tex;
            ui_rect_to_screen(x, y, cw, ch, &sx, &sy, &sw, &sh);
            tex = race_studio_thumb(i, (int)(sw + 0.5f), (int)(sh + 0.5f));
            if (tex) glview_draw_sub(tex, sx, sy, sw, sh, 0.0f, 0.0f, 1.0f, 1.0f, 0xFFFFFFFFu);
        }
    }
}

/* The pointer: TIMELINE_SLIDER_KNOB.bmp 11 x 18 at the time's place over the width less 11, and
   TIMELINE_SLIDER_LINE.bmp 1 wide under it down to the widget's bottom. */
void studio_draw_pointer(const Gizmo *g, int w, int h) {
    double a, b;
    int x, full = h > 0 ? h + 1 : 0;
    if (!replay_file_active()) return;
    studio_range(&a, &b);
    if (!(b - a > 0)) return;
    x = (int)floor(studio_time() / (b - a) * (double)(unsigned)(w - 11) + 0.5) + g->x;
    ui_surface("TIMELINE_SLIDER_KNOB.bmp", x, g->y, 11, 18);
    if (full > 18) ui_surface("TIMELINE_SLIDER_LINE.bmp", x + 5, g->y + 18, 1, full - 18);
}

/* The studio's buttons on a file played: the speeds, the ends, the clips, the edits, the bookmarks, Save and Save As. 1
   done, -1 done without the OSC's actions, 0 not one of them. */
static int studio_button(const char *kind) {
    static const struct { const char *kind; int speed; } sp[] = {
        {"APP_BUTTON_RF_PLAY", STUDIO_PLAY},         {"APP_BUTTON_RF_PLAYBACKWARD", STUDIO_BACK}, {"APP_BUTTON_RF_PAUSE", STUDIO_PAUSE},
        {"APP_BUTTON_RF_FF", STUDIO_FF4},           {"APP_BUTTON_RF_RR", STUDIO_RR4},            {"APP_BUTTON_RF_SLOWFWD", STUDIO_SLOW_FWD},
        {"APP_BUTTON_RF_SLOWBACK", STUDIO_SLOW_BACK},
    };
    StudioCamera cam;
    size_t i;
    for (i = 0; i < sizeof(sp) / sizeof(sp[0]); i++) {
        if (str_eq(kind, sp[i].kind)) {
            studio_set_speed(sp[i].speed);
            return 1;
        }
    }
    if (str_eq(kind, "APP_BUTTON_RF_TOSTART") || str_eq(kind, "APP_BUTTON_RF_TOEND")) {
        double a, b;
        studio_set_speed(STUDIO_PAUSE);
        studio_range(&a, &b);
        replay_studio_seek(str_eq(kind, "APP_BUTTON_RF_TOSTART") ? a : b);
        return 1;
    }
    if (str_eq(kind, "APP_BUTTON_RF_NEXT") || str_eq(kind, "APP_BUTTON_RF_PREV")) {
        studio_next_clip(str_eq(kind, "APP_BUTTON_RF_NEXT"));
        return 1;
    }
    race_studio_camera_now(&cam);
    if (str_eq(kind, "APP_BUTTON_RF_CUT")) return studio_split(&cam), 1;
    if (str_eq(kind, "APP_BUTTON_RF_COPY")) return studio_copy(&cam), 1;
    if (str_eq(kind, "APP_BUTTON_RF_DELETE")) return studio_delete(), 1;
    if (str_eq(kind, "APP_BUTTON_RF_MOVEFORWARD")) return studio_move(1), 1;
    if (str_eq(kind, "APP_BUTTON_RF_MOVEBACKWARD")) return studio_move(0), 1;
    if (str_eq(kind, "APP_BUTTON_RF_ADDBOOKMARK")) return studio_bookmark_add(), 1;
    if (str_eq(kind, "APP_BUTTON_RF_REMOVEBOOKMARK")) return studio_bookmark_remove(), 1;
    if (str_eq(kind, "APP_BUTTON_RF_REMOVEALLBOOKMARKS")) return studio_bookmark_remove_all(), 1;
    if (str_eq(kind, "APP_BUTTON_RF_NEXTBOOKMARK")) return studio_bookmark_next(1), 1;
    if (str_eq(kind, "APP_BUTTON_RF_PREVBOOKMARK")) return studio_bookmark_next(0), 1;
    if (str_eq(kind, "APP_RF_SAVE_BUTTON")) {
        /* Save: the flag down, the file played written again. */
        replay_studio_save(g_game_root, 0, 0);
        return 1;
    }
    if (str_eq(kind, "APP_RF_SAVEAS_BUTTON")) {
        /* Save As: <ReplayDir><name>.Vcr written when it does not exist (then the studio page), else REPLAY OVERWRITE
           CONFIRM. */
        const char *name = textinput_text("APP_RF_SAVEAS_TEXT");
        int r = replay_studio_save(g_game_root, name, 0);
        if (r < 0) {
            nav_open("REPLAY OVERWRITE CONFIRM");
            return -1;
        }
        textinput_set("APP_RF_SAVEAS_TEXT", "");
        nav_open("REPLAY STUDIO PAGE");
        return -1;
    }
    return 0;
}

/* Championship buttons, before their page action (spec_reglages E.3). CREATE SEASON (championship options page) makes
   the selected rFm season the current one, running, with the championship options and the chosen vehicle, debits
   the season's EntryFee and saves the career file. Resume picks the running season of that name. */
/* RENAME REPLAY's Accept (spec_menus_seance_options 5.3): the picked file takes the typed name. A name already used
   asks first (REPLAY OVERWRITE CONFIRM, -1: the dialog stays under the question); the question's Yes is the same
   button, which then deletes the other file. Rename clears the flag. */
static int g_rp_overwrite;

static int replay_rename(void) {
    char dir[PATH_CAP], from[PATH_CAP], to[PATH_CAP], name[TEXTINPUT_LEN + 8];
    const char *typed = textinput_text("TEXTINPUT_RENAMEREPLAY");
    PlatStat st;
    int i;
    replay_picked();
    if (g_rp_count <= 0 || !typed[0]) return 0;
    replay_dir(g_game_root, dir, sizeof(dir));
    snprintf(from, sizeof(from), "%s%s", dir, replay_file_name(g_rp_pick));
    snprintf(name, sizeof(name), "%s.Vcr", typed);
    snprintf(to, sizeof(to), "%s%s", dir, name);
    if (strcasecmp(from, to) == 0) return 0;
    if (plat_stat(to, &st) >= 0) {
        if (!g_rp_overwrite) {
            g_rp_overwrite = 1;
            nav_open("REPLAY OVERWRITE CONFIRM");
            return -1;
        }
        plat_remove(to);
    }
    plat_rename(from, to);
    replay_files_refresh();
    for (i = 0; i < g_rp_count; i++) {
        if (strcasecmp(replay_file_name(i), name) == 0) g_rp_pick = i;
    }
    g_rp_info_ok = -1;
    return 1;
}

/* Replay buttons (spec_replay 6.3): the studio's APP_BUTTON_RF_* on the playback, the older APP_BUTTON_REPLAY*, PLAY
   REPLAY, Delete and Rename of the replay page. 1 when the button was one of them, -1 when its OSC actions are to be
   skipped. */
int replay_button(const char *kind) {
    static const struct { const char *kind; int cmd; } speeds[] = {
        {"APP_BUTTON_RF_PLAY", REPLAY_PLAY}, {"APP_BUTTON_RF_PLAYBACKWARD", REPLAY_REWIND}, {"APP_BUTTON_RF_PAUSE", REPLAY_PAUSE},
        {"APP_BUTTON_RF_FF", REPLAY_FAST_FORWARD}, {"APP_BUTTON_RF_RR", REPLAY_FAST_REWIND}, {"APP_BUTTON_RF_SLOWFWD", REPLAY_SLOW},
        {"APP_BUTTON_RF_SLOWBACK", REPLAY_SLOW_REWIND}, {"APP_BUTTON_REPLAYSTOP", REPLAY_PAUSE},
        {"APP_BUTTON_REPLAYREWIND", REPLAY_FAST_REWIND}, {"APP_BUTTON_REPLAYPLAY", REPLAY_PLAY},
        {"APP_BUTTON_REPLAYFASTFORWARD", REPLAY_FAST_FORWARD},
    };
    size_t i;
    if (str_eq(kind, "APP_BUTTON_PLAYREPLAY")) {
        if (replay_picked()) g_request = APPS_REQ_PLAY_REPLAY;
        else str_copy(g_msg, sizeof(g_msg), g_rp_count > 0 ? "Not a replay file of this version" : "No replay file");
        return 1;
    }
    if (str_eq(kind, "APP_BUTTON_DELETEREPLAY")) {
        /* Accept of DELETE REPLAY: the picked file is removed and the list read again; when it cannot be removed the
           dialog stays (-1). */
        PlatStat st;
        replay_picked();
        if (g_rp_count <= 0 || plat_stat(g_rp_path, &st) < 0 || plat_remove(g_rp_path) < 0) return -1;
        replay_files_refresh();
        return 1;
    }
    if (str_eq(kind, "APP_BUTTON_REPLAYCHANGEVEHICLE")) {
        /* The next car; in a file's studio its camera becomes the current clip's. */
        race_watch_next();
        race_studio_camera_to_clip();
        return 1;
    }
    if (replay_file_active()) {
        int r = studio_button(kind);
        if (r) return r;
    }
    if (str_eq(kind, "APP_BUTTON_REPLAYRENAMESELECT")) {
        g_rp_overwrite = 0;
        return 1;
    }
    if (str_eq(kind, "APP_BUTTON_REPLAYRENAMECONFIRM")) return replay_rename();
    for (i = 0; i < sizeof(speeds) / sizeof(speeds[0]); i++) {
        if (str_eq(kind, speeds[i].kind)) {
            replay_command(speeds[i].cmd);
            return 1;
        }
    }
    if (str_eq(kind, "APP_BUTTON_RF_TOSTART") || str_eq(kind, "APP_BUTTON_REPLAYTOBEGINNING") ||
        str_eq(kind, "APP_BUTTON_RF_TOEND") || str_eq(kind, "APP_BUTTON_REPLAYTOEND")) {
        /* Studio: pause and jump to an end; the older buttons only pause. */
        double a, b;
        replay_range(&a, &b);
        if (strstr(kind, "_RF_")) replay_seek(strstr(kind, "START") ? a : b);
        else replay_command(REPLAY_PAUSE);
        return 1;
    }
    return 0;
}
