/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* A page's widgets drawn: their frames, captions and values, the track's picture, the pictures of the files, and
   apps_draw. */

#include "apps.h"

#include "ai.h"
#include "apps_internal.h"
#include "career.h"
#include "common.h"
#include "content.h"
#include "controls.h"
#include "credits.h"
#include "fsutil.h"
#include "garage.h"
#include "glview.h"
#include "lang.h"
#include "net.h"
#include "porttext.h"
#include "race.h"
#include "replay.h"
#include "rfm.h"
#include "settings.h"
#include "ui.h"
#include "weather_fx.h"

#include <ctype.h>
#include <math.h>
#include <string.h>
#include <strings.h>

/* ---- drawing entry ---- */

static void draw_frame_basic(const Gizmo *g, int hover) {
    const Attribute *a = attr_of(g);
    if (a && a->frame_count) {
        int frame = hover && a->frame_count > 1 ? 1 : 0;
        if (pressed_frame(g) >= 0 && a->frame_count > 2) frame = 2;
        ui_attr_frame(a, frame, g->x, g->y);
    }
}

/* align 'b': a button's caption (the toggles and the APP_Button_* classes: centred, or at the first Offset_Pair); 'l',
   'c', 'r': a text widget's (the APP_TextValue_* classes are built on Generic_Text_Align_Left). */
static void draw_caption(const Gizmo *g, int w, int h, int hover, const char *text, int align) {
    const Attribute *a = attr_of(g);
    const char *font = ui_attr_font(a, hover ? 1 : 0);
    char label[128];
    str_copy(label, sizeof(label), text);
    if (align == 'b') ui_caption_button(a, font, g->x, g->y, w, h, 0, str_trim(label));
    else ui_caption_text(a, font, g->x, g->y, w, h, align, 0, str_trim(label));
}

/* The text of a text value (APP_TextValue_*, APP_Text_RF_*, and the server list's APP_TextValues_MPInfo_*) is looked
   up again, whole, in the dictionary at each draw: the mark its class's constructor sets (+0x12C; spec_langue 5), all
   classes but the garage's telemetry, the statistics lists and RF_Status (spec_multijoueur 3.9 for the list's). */
static int value_relooked(const char *k) {
    static const char *const plain[] = {"CAREERSTATS", "LASTYEARGRIDPOS", "LASTYEARRESULTS", "DRIVERSTATS", "PLAYERTRACKSTATS",
                                        "TEAMSTATS", "TRACKSTATS"};
    static const char *const tele[] = {"TIRETEMPS", "TIREPRESSURE", "BRAKETEMP", "BRAKEWEAR"};
    const char *s, *g;
    size_t i;
    if (strncmp(k, "APP_TEXT_RF_", 12) == 0) return !str_eq(k + 12, "STATUS");
    if (strncmp(k, "APP_TEXTVALUES_MPINFO_", 22) == 0) return 1;
    if (strncmp(k, "APP_TEXTVALUE_", 14) != 0) return 0;
    s = k + 14;
    for (i = 0; i < sizeof(plain) / sizeof(plain[0]); i++) {
        if (str_eq(s, plain[i])) return 0;
    }
    if (strncmp(s, "GARAGE", 6) == 0) {
        g = s + 6;
        if (str_eq(g, "WATERTEMP") || str_eq(g, "OILTEMP")) return 0;
        if ((g[0] == 'F' || g[0] == 'R') && (g[1] == 'L' || g[1] == 'R')) {
            for (i = 0; i < sizeof(tele) / sizeof(tele[0]); i++) {
                if (str_eq(g + 2, tele[i])) return 0;
            }
        }
    }
    return 1;
}

static void draw_value(const Gizmo *g, int w, int h, const char *text, int align) {
    draw_caption(g, w, h, 0, value_relooked(g->kind) ? lang_tr(text) : text, align);
}

/* Live input gauges of the controller pages: steering fills sideways from the centre, pedals fill upwards. */
static void draw_input_test(const Gizmo *g, const char *what) {
    const Attribute *a = attr_of(g);
    const ControlState *cs = controls_last();
    int fw = 24, fh = 40;
    unsigned fill = RGBA8(255, 170, 40, 220);
    if (a && a->frame_count) {
        fw = a->frames[0].w;
        fh = a->frames[0].h;
        ui_attr_frame(a, 0, g->x, g->y);
    }
    if (str_eq(what, "STEERING")) {
        float s = cs->value[CTL_STEER_RIGHT] - cs->value[CTL_STEER_LEFT];
        int half = fw / 2;
        int len = (int)(half * (s < 0 ? -s : s));
        ui_rect(s < 0 ? g->x + half - len : g->x + half, g->y + fh / 2 - 3, len, 6, fill);
    } else {
        float v = str_eq(what, "THROTTLE") ? cs->value[CTL_ACCELERATE] : str_eq(what, "BRAKE") ? cs->value[CTL_BRAKE] : cs->value[CTL_CLUTCH];
        int len = (int)(fh * v);
        ui_rect(g->x + 2, g->y + fh - len, fw - 4, len, fill);
    }
}

/* Caption1 is a suffix to the track's .gdb stem in the .gdb's own folder ("thmb.tga" -> <stem>Thmb.tga); missing files draw nothing. */
/* A track's picture of the menus (APP_PICTURE_TRACKDEPENDENT's Caption1: "thmb.tga", "mini.tga"...): the file <the GDB's
   name><caption> beside its GDB, found without case; 0 when there is none. */
static int track_picture_path(const CatalogItem *track, const char *caption, char *out, size_t cap) {
    char dir[PATH_CAP];
    char name[160];
    out[0] = 0;
    if (!track || !caption || !caption[0]) return 0;
    parent_of(track->path, dir, sizeof(dir));
    snprintf(name, sizeof(name), "%s%s", track->stem, caption);
    return find_ci(dir, name, out, cap);
}

int apps_track_picture(const char *caption, char *out, size_t cap) {
    return track_picture_path(content_selected_track(g_cat), caption, out, cap);
}

static void draw_track_picture(const Gizmo *g, int w, int h) {
    static struct {
        char key[320];
        char path[PATH_CAP];
    } cache[4];
    static int next;
    static unsigned gen;
    const CatalogItem *track = content_selected_track(g_cat);
    char key[320];
    int i;
    if (!track || !g->caption[0] || w <= 0 || h <= 0) {
        return;
    }
    if (gen != g_series_gen) {
        /* another series: its archive may give or take a track's picture */
        memset(cache, 0, sizeof(cache));
        gen = g_series_gen;
    }
    snprintf(key, sizeof(key), "%s|%s", track->path, g->caption);
    for (i = 0; i < 4 && strcmp(cache[i].key, key) != 0; i++) {
    }
    if (i == 4) {
        i = next;
        next = (next + 1) % 4;
        str_copy(cache[i].key, sizeof(cache[i].key), key);
        if (!track_picture_path(track, g->caption, cache[i].path, sizeof(cache[i].path))) cache[i].path[0] = 0;
    }
    if (cache[i].path[0]) {
        ui_picture_file(cache[i].path, g->x, g->y, w, h);
    }
}

/* The file of a picture gizmo, found once per subject (the car, the rFm, the nationality) and kept (16 last asked):
   - APP_PICTURE_GAMEICONDISPLAY: GamesDir\<rFm>.tga; APP_PICTURE_GAMEEXAMPLEDISPLAY: GamesDir\<rFm>_logo.tga
     (without the file the game shows DFCarIcon.bmp, a picture this installation does not have);
   - APP_PICTURE_TEAMPARENTDIRECTORYDEPENDENT: <folder above the VEH's>\<that folder's name><Caption1> (logo.tga);
   - APP_PICTURE_TEAMTHEMEDDISPLAY: <VEH folder>\<VEH name><Caption1> (team.tga, number.tga, drvr.tga, helmet.tga);
   - APP_PICTURE_FLAGICONDISPLAY: OptionsFlags\<Nationality>.jpg;
   - APP_PICTURE_TEAMTHEMEMAINBACKGROUND: <VEH folder>\<its Manufacturer>MainBK.jpg (the VEH's folder, then the
     record's Manufacturer, +632, then "MainBK.jpg"; none installed).
   The rules of the vehicles' pictures come from the files installed (M). "" when there is no file. */
static const char *picture_file(const Gizmo *g) {
    static struct {
        char key[400];
        char path[PATH_CAP];
        unsigned stamp;
    } cache[16];
    static unsigned stamp, gen;
    const char *k = g->kind;
    const CatalogItem *car = content_selected_vehicle(g_cat);
    const Rfm *rfm = current_rfm();
    char key[400], dir[PATH_CAP], name[160];
    int i, slot = 0;
    if (gen != g_series_gen) {
        /* another series: the flags of its OptionsFlags, the files its archive gives or takes */
        memset(cache, 0, sizeof(cache));
        gen = g_series_gen;
    }
    if (str_eq(k, "APP_PICTURE_GAMEICONDISPLAY") || str_eq(k, "APP_PICTURE_GAMEEXAMPLEDISPLAY")) {
        if (!rfm) return "";
        snprintf(key, sizeof(key), "%s|%s", k, rfm->stem);
    } else if (str_eq(k, "APP_PICTURE_FLAGICONDISPLAY")) {
        snprintf(key, sizeof(key), "%s|%s", k, settings_string("Nationality", ""));
    } else if (str_eq(k, "APP_PICTURE_TEAMTHEMEMAINBACKGROUND")) {
        if (!car) return "";
        snprintf(key, sizeof(key), "%s|%s", k, car->path);
    } else {
        if (!car || !g->caption[0]) return "";
        snprintf(key, sizeof(key), "%s|%s|%s", k, g->caption, car->path);
    }
    for (i = 0; i < 16; i++) {
        if (str_eq(cache[i].key, key)) {
            cache[i].stamp = ++stamp;
            return cache[i].path;
        }
        if (cache[i].stamp < cache[slot].stamp) slot = i;
    }
    str_copy(cache[slot].key, sizeof(cache[slot].key), key);
    cache[slot].stamp = ++stamp;
    cache[slot].path[0] = 0;
    dir[0] = name[0] = 0;
    if (str_eq(k, "APP_PICTURE_GAMEICONDISPLAY") || str_eq(k, "APP_PICTURE_GAMEEXAMPLEDISPLAY")) {
        rfm_games_dir(g_game_root, dir, sizeof(dir));
        snprintf(name, sizeof(name), "%s%s.tga", rfm->stem, str_eq(k, "APP_PICTURE_GAMEEXAMPLEDISPLAY") ? "_logo" : "");
    } else if (str_eq(k, "APP_PICTURE_FLAGICONDISPLAY")) {
        char rel[128], *p;
        const char *nat = settings_string("Nationality", "");
        size_t n;
        rfm_config_value(g_game_root, "OptionsFlags", "GameData\\Nations\\", rel, sizeof(rel));
        for (p = rel; *p; p++) {
            if (*p == '\\') *p = '/';
        }
        n = strlen(rel);
        while (n > 0 && rel[n - 1] == '/') rel[--n] = 0;
        if (!nat[0] || !resolve_from(g_game_root, rel, dir, sizeof(dir))) dir[0] = 0;
        snprintf(name, sizeof(name), "%s.jpg", nat);
    } else if (str_eq(k, "APP_PICTURE_TEAMTHEMEMAINBACKGROUND")) {
        parent_of(car->path, dir, sizeof(dir));
        snprintf(name, sizeof(name), "%sMainBK.jpg", content_field(car, "Manufacturer"));
    } else if (str_eq(k, "APP_PICTURE_TEAMPARENTDIRECTORYDEPENDENT")) {
        char vdir[PATH_CAP];
        const char *base;
        parent_of(car->path, vdir, sizeof(vdir));
        parent_of(vdir, dir, sizeof(dir));
        base = strrchr(dir, '/');
        snprintf(name, sizeof(name), "%s%s", base ? base + 1 : dir, g->caption);
    } else {
        parent_of(car->path, dir, sizeof(dir));
        snprintf(name, sizeof(name), "%s%s", car->stem, g->caption);
    }
    if (dir[0] && name[0] && !find_ci(dir, name, cache[slot].path, sizeof(cache[slot].path))) cache[slot].path[0] = 0;
    return cache[slot].path;
}

/* The widgets drawn alone, without the frame of the others: the pictures of the cars, the teams and the flags, the
   credits, the text box, the version, the spinners, the sliders, the checks and the track's picture. 1 when g is
   one of them. */
static int draw_own_widget(const Gizmo *g, int w, int h, int hover, int align) {
    const char *k = g->kind;
    if (strncmp(k, "APP_PICTURE_", 12) == 0 && (str_eq(k + 12, "GAMEICONDISPLAY") || str_eq(k + 12, "GAMEEXAMPLEDISPLAY") ||
                                                str_eq(k + 12, "TEAMPARENTDIRECTORYDEPENDENT") || str_eq(k + 12, "TEAMTHEMEDDISPLAY") ||
                                                str_eq(k + 12, "FLAGICONDISPLAY"))) {
        const char *file = picture_file(g);
        if (file[0]) ui_picture_file_own(file, g->x, g->y, w, h);
        else if (str_eq(k + 12, "GAMEICONDISPLAY") || str_eq(k + 12, "GAMEEXAMPLEDISPLAY")) ui_surface("DFCarIcon.bmp", g->x, g->y, w, h);
        return 1;
    }
    if (str_eq(k, "APP_PICTURE_TEAMTHEMEMAINBACKGROUND")) {
        /* The team's background (class 265; its loader, entry +0xA0): <VEH folder>\ <Manufacturer>MainBK.jpg, else
           DFMainBk.jpg of the menus' pictures, at its own size. The class draws only that picture, never its
           AttributeSet's: with neither file it fills its rectangle with 0x00010101 (alpha 0), which shows nothing. Real
           game: no car outline (static_car_side, carside0000.tga) over the profile page's statistics. */
        const char *file = picture_file(g);
        int pw, ph;
        if (file[0]) ui_picture_file_own(file, g->x, g->y, w, h);
        else if (ui_surface_size("DFMainBk.jpg", &pw, &ph)) ui_surface("DFMainBk.jpg", g->x, g->y, pw, ph);
        return 1;
    }
    if (str_eq(k, "APP_ANIMATION_CREDITS")) {
        credits_draw(g, attr_of(g), w, h);
        return 1;
    }
    if (strcasecmp(k, "GENERIC_TEXT_BOX") == 0) {
        draw_text_box_widget(g);
        return 1;
    }
    if (str_eq(k, "APP_SELBOX_HELMETDESCRIPTION")) {
        /* vehtemp.ini: the content is not established (M); the box only. */
        draw_frame_basic(g, 0);
        return 1;
    }
    if (str_eq(k, "APP_TEXTVALUE_GAMEVERSION")) {
        /* The executable's version (the OSC's "1.185" is an example text, M on the form). */
        draw_value(g, w, h, "1.255", align);
        return 1;
    }
    if (is_spinner(k)) {
        draw_spinner(g, w, h, hover >= 0);
        if (garage_is_spinner(k)) gear_bar_draw(g);
        return 1;
    }
    if (is_slider(k)) {
        draw_slider(g, w, h, hover >= 0);
        return 1;
    }
    if (is_check(k)) {
        draw_check(g, w, h, hover >= 0);
        return 1;
    }
    {
        /* The list's allowed aids of the server picked (read only). */
        int on;
        if (apps_mp_lobby_aid(k, &on)) {
            draw_check_lit(g, w, h, on);
            return 1;
        }
    }
    if (str_eq(k, "APP_PICTURE_TRACKDEPENDENT")) {
        draw_track_picture(g, w, h);
        return 1;
    }
    return 0;
}

/* The toggles (their common method, entry +0xA4 of four classes): Caption2 while the bound value is on,
   Caption3 while it is off, through the dictionary when drawn (the real game in French shows "Achetées" and
   "(toutes les équipes)" for the Caption3 "Show Owned" and "(All Teams Displayed)", which the OSC's reading
   does not translate; a capture of the real game), centred on the widget's rectangle in both directions, even
   the 4 x 4 one of "(All Teams Displayed)". Bound values: the chat box's Autoscroll, Relevant Setups Only, the
   owned teams only. */
static void draw_toggle(const Gizmo *g, int w, int h, int hover, const char *k) {
    int on = str_eq(k, "APP_TOGGLEAUTOSCROLLCHATBOX") ? g_chat_auto
             : str_eq(k, "APP_TOGGLERELEVANTSETUPS") ? garage_relevant_only()
                                                      : g_cat->only_owned;
    draw_caption(g, w, h, hover >= 0, lang_tr(on ? g->caption2 : (g->caption3[0] ? g->caption3 : g->caption)), 'b');
}

/* The multiplayer's texts (spec_multijoueur 3.2, 3.5): the list's status, the join's failure, the server picked (the
   game's texts: its session, "Practice" for the first practice; its flag rules by name; the time left "h:mm:ss" and the
   laps left, "N/A" without (the port's server does not tell them: none); its series by the installed rFm's name, else
   the file's), each in English: draw_value looks the whole text up in the player's language, as the game's draw. */
static void draw_mp_text(const Gizmo *g, int w, int h, const char *k, int align) {
    char text[128];
    NetServerInfo si;
    static const char *const sessions[8] = {"Test Day",   "Practice", "Practice 2", "Practice 3",
                                            "Practice 4", "Qualifying", "Warmup",   "Race"};
    static const char *const flags[3] = {"None", "Black Only", "Full"};
    int have = g_mp_pick >= 0 && net_list_entry(g_mp_pick, &si, 0, 0, 0);
    text[0] = 0;
    if (str_eq(k, "APP_TEXTVALUE_MP_ENUM_STATUS")) {
        int st = net_join_state(text, sizeof(text));
        /* the update under way: "Searching..."; over without any: "No Games Available" (the game's texts) */
        if (st == NET_JOIN_TRYING) snprintf(text, sizeof(text), "%s", lang_tr("Joining..."));
        else if (st != NET_JOIN_FAILED && net_list_busy() && !net_list_count()) snprintf(text, sizeof(text), "%s", lang_tr("Searching..."));
        else if (st != NET_JOIN_FAILED && !net_list_count()) snprintf(text, sizeof(text), "%s", lang_tr("No Games Available"));
        else if (st != NET_JOIN_FAILED) snprintf(text, sizeof(text), "%d %s", net_list_count(), lang_tr("servers"));
    } else if (str_eq(k, "APP_TEXTVALUE_MP_JOIN_FAILURE_MESSAGE")) {
        /* the game's refusals through its dictionary, the port's through its own (porttext.h) */
        net_join_state(text, sizeof(text));
        {
            const char *t = port_ui_tr(text);
            if (t != text) str_copy(text, sizeof(text), t);
        }
    } else if (have && str_eq(k, "APP_TEXTVALUES_MPINFO_DAMAGEMUL")) {
        snprintf(text, sizeof(text), "%d%%", si.damage);
    } else if (have && str_eq(k, "APP_TEXTVALUES_MPINFO_FLAGRULES")) {
        str_copy(text, sizeof(text), flags[si.flag_rules > 2 ? 2 : si.flag_rules]);
    } else if (have && str_eq(k, "APP_TEXTVALUES_MPINFO_TIME")) {
        unsigned sec = si.time_left_ms / 1000u;
        if (si.time_left_ms == 0) str_copy(text, sizeof(text), "N/A");
        else snprintf(text, sizeof(text), "%u:%02u:%02u", sec / 3600u, sec % 3600u / 60u, sec % 60u);
    } else if (have && str_eq(k, "APP_TEXTVALUES_MPINFO_LAPS")) {
        if (si.laps_left == 0) str_copy(text, sizeof(text), "N/A");
        else snprintf(text, sizeof(text), "%u", si.laps_left);
    } else if (have && str_eq(k, "APP_TEXTVALUES_MPINFO_SESSION")) {
        str_copy(text, sizeof(text), sessions[si.session & 7]);
    } else if (have && str_eq(k, "APP_TEXTVALUES_MPINFO_MODNAME")) {
        apps_mp_series_name(si.rfm, text, sizeof(text));
    }
    draw_value(g, w, h, text, align);
}

/* The client's RACE SETTINGS rows (APP_TextValue_MPSetting_*, the attribute "spinner blank gizmo client MP"), drawn
   as a spinner without arrows: the caption in the attribute's second font, right against Offset_Pair 2 from
   Offset_Pair 1; the value (the server's rule, apps_mp_setting_text), looked up whole in the dictionary, in its first
   font from Offset_Pair 0. */
static void draw_mp_setting(const Gizmo *g, int w, int h, const char *k) {
    const Attribute *a = attr_of(g);
    char text[128], label[128];
    int tw, th, x, y;
    if (!a || a->offset_count < 3) return;
    if (g->caption[0]) {
        const char *font = ui_attr_font(a, 1);
        str_copy(label, sizeof(label), g->caption);
        ui_text_measure(font, str_trim(label), &tw, &th);
        x = g->x + a->offsets[1][0];
        y = g->y + a->offsets[1][1];
        ui_text_place(font, x, y, g->x + a->offsets[2][0], y + th, 'r', 0, label);
    }
    if (apps_mp_setting_text(k, text, sizeof(text)) && text[0]) {
        const char *font = ui_attr_font(a, 0);
        const char *shown = lang_tr(text);
        ui_text_measure(font, shown, &tw, &th);
        x = g->x + a->offsets[0][0];
        y = g->y + a->offsets[0][1];
        ui_text_place(font, x, y, x + (w - a->offsets[0][0] > tw ? w - a->offsets[0][0] : tw), y + th, 'l', 0, shown);
    }
    (void)h;
}

/* The class of the owned vehicle as its installed upgrades make it, "Vehicle not owned" otherwise. */
static void draw_car_class(const Gizmo *g, int w, int h, const CatalogItem *car, int align) {
    char text[128];
    if (car) {
        const OwnedVehicle *owned = career_owned(&g_career, car->path);
        if (owned) {
            refresh_upgrades();
            snprintf(text, sizeof(text), "%s%s", lang_tr("Class as configured: "), upgrades_class(&g_upgrades, owned, car->category));
        } else {
            str_copy(text, sizeof(text), lang_tr("Vehicle not owned"));
        }
        draw_value(g, w, h, text, align);
    }
}

/* The car the camera follows (REPLAYCHANGEVEHICLE): "(P) Name" with its place in the session (spec_pages_osc 5
   T2), the name alone without a place. */
static void draw_replay_driver(const Gizmo *g, int w, int h, int align) {
    char text[128];
    char name[48], team[32], cls[16];
    int ai = race_watched_ai(), place = 0, r, n;
    RaceStanding st[race_field_n()];
    if (replay_driver(ai, name, sizeof(name))) {
    } else if (ai >= 0) ai_driver(ai, name, sizeof(name), team, sizeof(team), cls, sizeof(cls));
    else apps_driver(name, sizeof(name), team, sizeof(team), cls, sizeof(cls));
    n = race_active() && !race_replay_mode_on() ? race_standings(st, race_field_n()) : 0;
    for (r = 0; r < n && !place; r++) {
        if (st[r].ai == ai) place = r + 1;
    }
    /* In a file, the place of the recorded standings (class 3, 5). */
    if (race_replay_mode_on()) place = replay_place(race_replay_slot());
    if (place > 0) snprintf(text, sizeof(text), "(%d) %s", place, name);
    else str_copy(text, sizeof(text), name);
    draw_value(g, w, h, text, align);
}

/* The followed car's speed, engine speed or gear in a replay. */
static void draw_replay_car(const Gizmo *g, int w, int h, const char *k, int align) {
    char text[128];
    float speed, rpm;
    int gear;
    if (race_replay_car(0, 0, &speed, &rpm, &gear)) {
        /* The game's texts (spec_pages_osc 5 T2): the speed truncated, "%d kph" with Speed Units KPH, else "%d mph"
           (x 2.236936); "%d RPM"; "Gear: %c" (R, N, 1..9). The unit, "RPM" and "Gear:" through the dictionary, each
           on its own ("%d %s", "%s %c"). */
        /* Rounded to the nearest (the FPU's fistp), not truncated. */
        if (k[20] == 'S') {
            if (settings_value("Speed Units", 1) > 0.5f) snprintf(text, sizeof(text), "%d %s", (int)lrint(fabs((double)speed) * 3.6), lang_tr("kph"));
            else snprintf(text, sizeof(text), "%d %s", (int)lrint(fabs((double)speed) * 2.236936292054402), lang_tr("mph"));
        } else if (k[20] == 'R') {
            snprintf(text, sizeof(text), "%d %s", (int)lrint((double)rpm), lang_tr("RPM"));
        } else if (gear >= 10) {
            /* A gear past the ninth (the engine's extension, manual "More than seven forward gears (an extension of
               the engine)"): its number in full. */
            snprintf(text, sizeof(text), "%s %d", lang_tr("Gear:"), gear);
        } else {
            snprintf(text, sizeof(text), "%s %c", lang_tr("Gear:"), gear < 0 ? 'R' : gear == 0 ? 'N' : (char)('0' + gear));
        }
        draw_value(g, w, h, text, align);
    }
}

/* The followed car's timing at the replay time (from the timing lines of the file): "Sector n" (the line driven
   to; the lap's line shows 3), "Lap n", "Sector N/A" / "Lap N/A" without one; the times "m:ss / m:ss.mmm" (into
   it / its time), nothing when one is unknown. */
static void draw_replay_timing(const Gizmo *g, int w, int h, const char *k, int align) {
    char text[128];
    int slot = race_replay_slot(), sector, lap;
    float sec_t, sec_ref, lap_t, lap_ref;
    if (slot >= 0) {
        replay_lap_info(slot, &sector, &lap, &sec_t, &sec_ref, &lap_t, &lap_ref);
        text[0] = 0;
        if (str_eq(k, "APP_TEXTVALUE_REPLAYSECTORNUMBER")) {
            if (sector < 0) snprintf(text, sizeof(text), "%s %s", lang_tr("Sector"), lang_tr("N/A"));
            else snprintf(text, sizeof(text), "%s %d", lang_tr("Sector"), sector == 0 ? 3 : sector);
        } else if (str_eq(k, "APP_TEXTVALUE_REPLAYLAPNUMBER")) {
            if (lap < 0) snprintf(text, sizeof(text), "%s %s", lang_tr("Lap"), lang_tr("N/A"));
            else snprintf(text, sizeof(text), "%s %d", lang_tr("Lap"), lap);
        } else {
            int sec = str_eq(k, "APP_TEXTVALUE_REPLAYSECTORTIME");
            float a = sec ? sec_t : lap_t, b = sec ? sec_ref : lap_ref;
            if (a >= 0 && b >= 0)
                snprintf(text, sizeof(text), "%d:%02d / %d:%02d.%03d", (int)(a * 0.016666668f), (int)fmod(a, 60.0), (int)(b * 0.016666668f),
                         (int)fmod(b, 60.0), (int)(fmod(b, 1.0) * 1000.0));
        }
        draw_value(g, w, h, text, align);
    }
}

/* A value of the garage: a list of lines (the vertical tyre temperatures) one under the other at the font's height,
   else the value. */
static void draw_value_lines(const Gizmo *g, int w, int h, char *text, int align) {
    if (strchr(text, '\n')) {
        /* A list of lines (the vertical tyre temperatures): one under the other at the font's height. */
        Gizmo line = *g;
        float lh = ui_font_height(ui_attr_font(attr_of(g), 0));
        char *s = text, *e;
        for (;;) {
            e = strchr(s, '\n');
            if (e) *e = 0;
            draw_value(&line, w, (int)lh, s, align);
            if (!e) break;
            line.y += (int)lh;
            s = e + 1;
        }
    } else {
        draw_value(g, w, h, text, align);
    }
}

void apps_draw(const Gizmo *g, int w, int h, int hover) {
    ListKind kind = list_kind(g->kind);
    const char *k = g->kind;
    const CatalogItem *car = content_selected_vehicle(g_cat);
    char text[128];
    int align = g->align == 'c' || g->align == 'r' || g->align == 'l' ? g->align : 'l';
    if (kind != LIST_NONE) {
        if (kind == LIST_UPGRADES) {
            /* The page coming back shows the car with its installed levels again. */
            if (g_up_preview == 0) up_prev_sync(car, 1);
            g_up_preview = 2;
        }
        draw_list(kind, g, w, h, hover);
        return;
    }
    if (draw_own_widget(g, w, h, hover, align)) return;
    draw_frame_basic(g, hover >= 0);
    if (str_eq(k, "APP_TOGGLEAUTOSCROLLCHATBOX") || str_eq(k, "APP_TOGGLERELEVANTSETUPS") || str_eq(k, "APP_TOGGLESHOWONLYOWNED")) {
        draw_toggle(g, w, h, hover, k);
    } else if (str_eq(k, "APP_TEXTVALUE_CAREERCREDITS")) {
        money_text(g_career.money, text, sizeof(text));
        draw_value(g, w, h, text, align);
    } else if (str_eq(k, "APP_TEXTVALUE_MP_ENUM_STATUS") || str_eq(k, "APP_TEXTVALUE_MP_JOIN_FAILURE_MESSAGE") ||
               strncmp(k, "APP_TEXTVALUES_MPINFO_", 22) == 0) {
        draw_mp_text(g, w, h, k, align);
    } else if (strncmp(k, "APP_TEXTVALUE_MPSETTING_", 24) == 0) {
        draw_mp_setting(g, w, h, k);
    } else if (str_eq(k, "APP_TEXTVALUE_CARCLASS")) {
        draw_car_class(g, w, h, car, align);
    } else if (str_eq(k, "APP_TEXTVALUE_CURRENTTRACK")) {
        const CatalogItem *track = content_selected_track(g_cat);
        if (track) {
            str_copy(text, sizeof(text), track->label);
            /* In capitals under the dictionary's locale, then through the dictionary. */
            lang_upper(text);
            draw_value(g, w, h, lang_tr(text), align);
        }
    } else if (str_eq(k, "APP_TEXTVALUE_PROFILENAME")) {
        /* Its first drawing (+0xA0) sets Display Driver Stats back to 0, whatever the player file says: the menus'
           object is made once a run. */
        static int first = 1;
        if (first) {
            first = 0;
            settings_store("Display Driver Stats", 0.0f);
        }
        draw_value(g, w, h, g_player_name, align);
    } else if (str_eq(k, "APP_TEXTVALUE_REPLAYCURRENTDRIVER")) {
        draw_replay_driver(g, w, h, align);
    } else if (str_eq(k, "APP_TEXTVALUE_INSTANTREPLAYSTATUS")) {
        /* The monitor: "*LIVE*", or during an instant replay "Tape Delay: n s", n its delay behind the session rounded,
           each word through the dictionary. */
        if (race_active()) {
            int d = race_instant_active() ? race_tape_delay() : 0;
            if (d) snprintf(text, sizeof(text), "%s %d %s", lang_tr("Tape Delay:"), d, lang_tr("s"));
            else str_copy(text, sizeof(text), lang_tr("*LIVE*"));
            draw_value(g, w, h, text, align);
        }
    } else if (str_eq(k, "APP_TEXT_RF_REPLAYTIME")) {
        if (replay_file_active()) {
            double a, b;
            int t;
            replay_range(&a, &b);
            t = (int)(replay_time() - a);
            if (t < 0) t = 0;
            snprintf(text, sizeof(text), "%s%2d:%02d", lang_tr("Current Time: "), t / 60, t % 60);
            draw_value(g, w, h, text, align);
        }
    } else if (str_eq(k, "APP_TEXTVALUE_REPLAYSPEED") || str_eq(k, "APP_TEXTVALUE_REPLAYRPM") || str_eq(k, "APP_TEXTVALUE_REPLAYGEAR")) {
        draw_replay_car(g, w, h, k, align);
    } else if (str_eq(k, "APP_TEXTVALUE_REPLAYLAPNUMBER") || str_eq(k, "APP_TEXTVALUE_REPLAYLAPTIME") ||
               str_eq(k, "APP_TEXTVALUE_REPLAYSECTORNUMBER") || str_eq(k, "APP_TEXTVALUE_REPLAYSECTORTIME")) {
        draw_replay_timing(g, w, h, k, align);
    } else if (str_eq(k, "APP_TEXTVALUE_REPLAYUPGRADECODE")) {
        /* The followed car's upgrade code: its eight bytes in hex, the file's entry of its slot. */
        unsigned char code[8];
        if (replay_upgrade_code(race_replay_slot(), code)) {
            snprintf(text, sizeof(text), "%02x%02x%02x%02x %02x%02x%02x%02x", code[0], code[1], code[2], code[3], code[4], code[5], code[6], code[7]);
            draw_value(g, w, h, text, align);
        }
    } else if (str_eq(k, "APP_BUTTON_RF_TIMELINE")) {
        studio_draw_timeline(g, w, h);
    } else if (str_eq(k, "APP_BUTTON_RF_TIMELINE_POINTER")) {
        studio_draw_pointer(g, w, h);
    } else if (str_eq(k, "APP_TEXTVALUE_CURRENTSESSION")) {
        if (race_active()) {
            char *c;
            /* The session's name in capitals through the dictionary, then a private qualifying's " (PRIVATE)", each
               part translated. */
            str_copy(text, sizeof(text), race_session_name());
            for (c = text; *c; c++) *c = (char)toupper((unsigned char)*c);
            str_copy(text, sizeof(text), lang_tr(text));
            if (race_session_private()) snprintf(text + strlen(text), sizeof(text) - strlen(text), " %s", lang_tr("(PRIVATE)"));
            draw_value(g, w, h, text, align);
        }
    } else if (str_eq(k, "APP_TEXTVALUE_GRIDHEADINGTEAM")) {
        /* "SECTORS" while the list shows a driver's laps. */
        draw_value(g, w, h, g_lap_slot >= 0 ? lang_tr("SECTORS") : g->caption, align);
    } else if (str_eq(k, "APP_TEXTVALUE_CURRENTSESSIONTIME")) {
        if (race_active()) {
            race_session_clock(text, sizeof(text));
            draw_value(g, w, h, text, align);
        }
    } else if (strncmp(k, "APP_TEXTVALUE_WEATHER", 21) == 0 && race_active() &&
               wfx_monitor_text(k, settings_value("Measurement Units", 0) > 0.5f, text, sizeof(text))) {
        /* The monitor's conditions (spec_meteo 7.3). */
        draw_value(g, w, h, text, align);
    } else if (str_eq(k, "APP_TEXTVALUE_CONTROLCONFIGQUERY") || str_eq(k, "APP_TEXTVALUE_CONTROLCONFIGQUERYTWO")) {
        /* POPUP_CONTROL_SET: the command waiting for its input, then the reserved key or the command already using it. */
        controls_query_text(str_eq(k, "APP_TEXTVALUE_CONTROLCONFIGQUERYTWO"), text, sizeof(text));
        draw_value(g, w, h, text, align);
    } else if (str_eq(k, "APP_TEXTVALUE_SEASONSTATUS")) {
        season_status_text(text, sizeof(text));
        if (text[0]) draw_value(g, w, h, text, align);
    } else if (str_eq(k, "APP_TEXTVALUE_GAMEMESSAGE")) {
        if (g_msg[0]) {
            const Attribute *a = attr_of(g);
            if (a && a->frame_count > 1) {
                ui_attr_frame(a, 1, g->x, g->y);
            }
            ui_text_box(ui_attr_font(a, 0), g->x + 8, g->y, 780, h > 0 ? h : 25, 'l', 0, port_ui_tr(g_msg));
        }
    } else if (garage_text(k, text, sizeof(text))) {
        draw_value_lines(g, w, h, text, align);
    } else if (strncmp(k, "APP_TEXTVALUE_GARAGE", 20) == 0) {
        draw_value(g, w, h, g->caption, align);
    } else if (str_eq(k, "APP_PICTURE_GEARRATIOS")) {
        /* Over the frame: the chart between the attribute's first two Offset_Pairs, cut at the frame's right edge (its
           picture's width, else the widget's); without two pairs, the frame only (the widget's own pairs first, which
           the port does not keep: none in UI.OSC). */
        const Attribute *a = attr_of(g);
        if (a && a->offset_count >= 2) {
            int fw = a->frame_count > 0 && a->frames[0].w > 0 ? a->frames[0].w : w;
            garage_draw_gears(g->x + a->offsets[0][0], g->y + a->offsets[0][1], g->x + a->offsets[1][0], g->y + a->offsets[1][1],
                              g->x + fw);
        }
    } else if (strncmp(k, "APP_PICTURE_TEST", 16) == 0) {
        draw_input_test(g, k + 16);
    } else if (strncmp(k, "APP_BUTTON_", 11) == 0) {
        draw_caption(g, w, h, hover >= 0, g->caption, 'b');
    }
}
