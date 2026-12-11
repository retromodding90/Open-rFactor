/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The widgets of the menus: the spinners and their lists (the profiles, the names), the gear list of a car of more
   than seven forward gears, the sliders, the checkboxes and the text boxes. */

#include "apps.h"

#include "apps_internal.h"
#include "common.h"
#include "content.h"
#include "controls.h"
#include "display.h"
#include "ffb.h"
#include "fsutil.h"
#include "garage.h"
#include "glview.h"
#include "lang.h"
#include "menumouse.h"
#include "movie.h"
#include "plat.h"
#include "port.h"
#include "profile.h"
#include "race.h"
#include "rfm.h"
#include "settings.h"
#include "shaders.h"
#include "sound.h"
#include "spin.h"
#include "ui.h"

#include <ctype.h>
#include <string.h>
#include <strings.h>

static char g_pressed_kind[MENU_NAME];
static int g_pressed_frame;

/* ---- spinners, sliders, checkboxes ---- */

/* Helmet and Nationality of the profile: the helmet list is the image files of HelmetsDir (Config.ini,
   GameData\Helmets by default), named without extension as in the PLR; the nationalities are the flags of
   GameData\Nations (the "_mini" / "_min" icons left out). The choice goes to the PLR keys Helmet= and
   Nationality= of rfvita_options.ini. */
#define PROFILE_NAMES 192

typedef struct NameList {
    int ready;
    int count;
    char names[PROFILE_NAMES][48];
} NameList;

static NameList g_helmets;

void helmets_invalidate(void) {
    g_helmets.ready = 0;
}
static NameList g_nations;

/* Changed at each change of series: the pictures' files found per subject are looked for again (picture_file,
   draw_track_picture): a flag of the new OptionsFlags, a file the series' archive gives or takes away. */
unsigned g_series_gen;

/* A change of series (open_mod, once the new rFm's ConfigOverrides are current and its archive chosen; PORTING "Change
   of series (port choice)"). Nothing when the rFm is the one open (the game, the same rFm reloads nothing). The game's
   rule, whatever the port's choice: the lists the game reads again at a change of rFm, the talents (*.rcd under
   DriversDir), and the flags' folder, read at each picture (OptionsFlags), are forgotten. Port choice ~Series Refresh:
   what the game read once at its start, or keeps from the series left, is let go of and read again from the new one as
   a start on it would (the game keeps it: spec_reglages E.4): the car models (the showroom's loaded again with its new
   VehiclesDir's vview.scn), the shaders of ShadersDir and every program, the menus' sounds of OptionsSounds, the
   pictures read from the game's folders. In the menus only: no session is loaded (race.c leaves the track and its
   models before the menus). */
void series_refresh(const Rfm *rfm) {
    static char last[PATH_CAP];
    const char *path = rfm ? rfm->path : "";
    char line[1400], shaders[400], sounds[400];
    int showroom;
    if (str_eq(last, path)) return;
    str_copy(last, sizeof(last), path);
    g_talent_read = 0;
    g_talent_n = 0;
    g_nations.ready = 0;
    g_series_gen++;
    if (!port_on(PORT_SERIES_REFRESH)) return;
    if (race_active() || race_replay_mode_on()) {
        /* never met: the series is chosen in the menus, no session or replay loaded (their models hold programs) */
        apps_log("series: ~Series Refresh: a session is loaded, nothing let go of");
        return;
    }
    showroom = spin_series_refresh();
    shaders_series_reset(shaders, sizeof(shaders));
    sound_series_refresh(sounds, sizeof(sounds));
    ui_pictures_forget();
    movie_widgets_forget();
    snprintf(line, sizeof(line),
             "series: ~Series Refresh, %s: %s; %s; %s; the menus' pictures and animations read again",
             rfm ? rfm->file : "-", showroom ? "the car models let go of, the showroom's loaded again" : "no car model loaded", shaders,
             sounds[0] ? sounds : "the sounds not started yet");
    apps_log(line);
}

static void scan_names(NameList *list, const char *config_key, const char *fallback, const char *ext, int skip_icons) {
    char rel[128];
    char dir[PATH_CAP];
    char *p;
    uint8_t *data = 0;
    size_t size = 0;
    int fd;
    PlatDirEntry ent;
    list->ready = 1;
    list->count = 0;
    str_copy(rel, sizeof(rel), fallback);
    if (config_key) {
        /* The rFm's ConfigOverrides first (AE86CLUB sets HelmetsDir), then Config.ini (spec_reglages E.4). */
        char value[128];
        (void)data;
        (void)size;
        if (rfm_config_value(g_game_root, config_key, "", value, sizeof(value)) && value[0]) str_copy(rel, sizeof(rel), value);
    }
    for (p = rel; *p; p++) {
        if (*p == '\\') *p = '/';
    }
    while (p > rel && p[-1] == '/') *--p = 0;
    if (!resolve_from(g_game_root, rel, dir, sizeof(dir))) {
        return;
    }
    fd = plat_dir_open(dir);
    if (fd < 0) {
        return;
    }
    memset(&ent, 0, sizeof(ent));
    while (plat_dir_read(fd, &ent) > 0 && list->count < PROFILE_NAMES) {
        if (!ent.st.is_dir && str_ends_ci(ent.name, ext)) {
            char name[48];
            str_copy(name, sizeof(name), ent.name);
            name[strlen(name) - strlen(ext)] = 0;
            if (!skip_icons || (!str_ends_ci(name, "_mini") && !str_ends_ci(name, "_min"))) {
                str_copy(list->names[list->count++], sizeof(list->names[0]), name);
            }
        }
        memset(&ent, 0, sizeof(ent));
    }
    plat_dir_close(fd);
    qsort(list->names, (size_t)list->count, sizeof(list->names[0]), cmp_text_ci);
}

static NameList *profile_list(const char *kind, const char **key) {
    if (str_eq(kind, "APP_SPINBOX_PROFILE_HELMET")) {
        if (!g_helmets.ready) scan_names(&g_helmets, "HelmetsDir", "GameData/Helmets", ".dds", 0);
        *key = "Helmet";
        return &g_helmets;
    }
    if (str_eq(kind, "APP_SPINBOX_PROFILE_NATIONALITY")) {
        if (!g_nations.ready) scan_names(&g_nations, "OptionsFlags", "GameData/Nations", ".jpg", 1);
        *key = "Nationality";
        return &g_nations;
    }
    return 0;
}

static NameList *names_list(int which) {
    const char *key;
    return profile_list(which ? "APP_SPINBOX_PROFILE_NATIONALITY" : "APP_SPINBOX_PROFILE_HELMET", &key);
}

int names_count(int which) {
    NameList *list = names_list(which);
    return list ? list->count : 0;
}

const char *names_at(int which, int index) {
    NameList *list = names_list(which);
    return list && index >= 0 && index < list->count ? list->names[index] : "";
}

const char *names_key(int which) {
    return which ? "Nationality" : "Helmet";
}

int apps_nation_index(void) {
    const char *now = settings_string("Nationality", "");
    int i, n = names_count(1);
    for (i = 0; i < n; i++) {
        if (strcasecmp(names_at(1, i), now) == 0) return i;
    }
    return 0;
}

static void profile_list_step(NameList *list, const char *key, int dir) {
    const char *now = settings_string(key, "");
    int i, at = -1;
    if (list->count <= 0) {
        return;
    }
    for (i = 0; i < list->count; i++) {
        if (strcasecmp(list->names[i], now) == 0) {
            at = i;
            break;
        }
    }
    at = at < 0 ? (dir > 0 ? 0 : list->count - 1) : (at + dir + list->count) % list->count;
    settings_set_string(key, list->names[at]);
}

static int profile_spin_text(const char *kind, char *out, size_t cap) {
    const CatalogItem *car = content_selected_vehicle(g_cat);
    const Rfm *rfm = current_rfm();
    out[0] = 0;
    if (str_eq(kind, "APP_SPINBOX_PROFILE_SERIES")) {
        str_copy(out, cap, rfm ? rfm->name : "-");
    } else if (str_eq(kind, "APP_SPINBOX_PROFILE_VEHICLE")) {
        /* The vehicle record's description (the record's +504, the field the vehicle list shows): the real game shows
           "Academy Racer #12", not "#Number Driver" (a capture of the real game). */
        if (car) veh_description(car, out, cap);
        else str_copy(out, cap, "-");
    } else if (str_eq(kind, "APP_SPINBOX_PROFILE_TEAM")) {
        str_copy(out, cap, g_cat->row_pick >= 0 && g_cat->row_pick < g_cat->row_count ? g_cat->rows[g_cat->row_pick].text : "-");
    } else if (str_eq(kind, "APP_DROPDOWNSPINBOX_PLAYERPROFILE")) {
        /* The current profile's name as it is stored, its case kept (through +0xC4: "xfg" in the real game capture);
           only the entries of the list the box drops are in capitals. */
        str_copy(out, cap, g_player_name);
    } else if (str_eq(kind, "APP_DROPDOWNSPINBOX_CONTROLLERFILE")) {
        str_copy(out, cap, controls_preset_name());
    } else if (str_eq(kind, "APP_SPINBOX_PROFILE_HELMET")) {
        str_copy(out, cap, settings_string("Helmet", "-"));
    } else if (str_eq(kind, "APP_SPINBOX_PROFILE_NATIONALITY")) {
        str_copy(out, cap, settings_string("Nationality", "-"));
    } else {
        str_copy(out, cap, "Default");
    }
    return 1;
}

static void profile_spin_step(const char *kind, int dir) {
    int i, n;
    if (str_eq(kind, "APP_DROPDOWNSPINBOX_PLAYERPROFILE")) {
        /* The next or previous PLR of the list, in a loop; it is loaded at once. */
        n = profile_scan(g_game_root);
        if (n > 0) {
            int at = profile_find(g_player_name);
            at = at < 0 ? 0 : ((at + dir) % n + n) % n;
            if (strcasecmp(profile_name(at), g_player_name) != 0) load_profile(profile_name(at));
        }
        return;
    }
    if (str_eq(kind, "APP_SPINBOX_PROFILE_SERIES") && g_rfms.count > 0) {
        open_mod((g_rfm + dir + g_rfms.count) % g_rfms.count);
        save_choice();
    } else if (str_eq(kind, "APP_SPINBOX_PROFILE_VEHICLE") && g_cat->visible_count > 0) {
        const CatalogItem *car = content_selected_vehicle(g_cat);
        int at = 0;
        for (i = 0; i < g_cat->visible_count; i++) {
            if (&g_cat->vehicles[g_cat->visible[i]] == car) {
                at = i;
                break;
            }
        }
        at = (at + dir + g_cat->visible_count) % g_cat->visible_count;
        content_select_vehicle(g_cat, g_cat->vehicles[g_cat->visible[at]].path);
        open_ancestors(g_cat->row_pick);
        remember_vehicle();
    } else if (str_eq(kind, "APP_SPINBOX_PROFILE_TEAM") && g_cat->row_count > 0) {
        n = g_cat->row_count;
        for (i = 1; i <= n; i++) {
            int r = ((g_cat->row_pick + dir * i) % n + n) % n;
            if (g_cat->rows[r].team_first >= 0) {
                g_cat->row_pick = r;
                g_cat->vehicle_pick = 0;
                open_ancestors(r);
                remember_vehicle();
                break;
            }
        }
    } else if (str_eq(kind, "APP_DROPDOWNSPINBOX_CONTROLLERFILE")) {
        controls_preset_step(dir);
    } else {
        const char *key = 0;
        NameList *list = profile_list(kind, &key);
        if (list) {
            profile_list_step(list, key, dir);
        }
    }
}

void spin_texts(const Gizmo *g, char *value, size_t cap) {
    const SettingDef *def;
    if (is_profile_spin(g->kind)) {
        profile_spin_text(g->kind, value, cap);
        return;
    }
    if (garage_is_spinner(g->kind)) {
        garage_spin_text(g->kind, value, cap);
        return;
    }
    def = settings_find(g->kind);
    /* DISPLAY's spinner drawn: the game writes its kept preset again at every such frame (Auto by its rule from
       Config.ini). */
    if (str_eq(g->kind, "APP_SPINBOX_GAMEOPT_BASICDISPLAY")) settings_display_preset_frame(display_keys()->obj_detail, display_keys()->tex_detail);
    if (def) {
        settings_text(def, value, cap);
    } else {
        value[0] = 0;
    }
}

/* What moved the menus' widgets this frame (main.c, apps_input_source): for the log of the spinners whose change acts at
   once on many settings (the BASIC PAGE presets: Basic Controls, Difficulty, Basic Rules, Basic Display, Basic Audio). */
static const char *g_input_source = "?";

void apps_input_source(const char *source) {
    g_input_source = source ? source : "?";
}

static int heavy_key(const char *key) {
    return str_eq(key, "Basic Controls") || str_eq(key, "Difficulty") || str_eq(key, "Basic Rules") || str_eq(key, "Basic Display") ||
           str_eq(key, "Basic Audio");
}

int apps_spinner_heavy(const Gizmo *g) {
    const SettingDef *def;
    if (!g || !is_spinner(g->kind)) return 0;
    def = settings_find(g->kind);
    return def && heavy_key(def->key);
}

void spin_step(const Gizmo *g, int dir) {
    const SettingDef *def;
    if (is_profile_spin(g->kind)) {
        profile_spin_step(g->kind, dir);
        return;
    }
    if (garage_is_spinner(g->kind)) {
        garage_spin_step(g->kind, dir);
        return;
    }
    def = settings_find(g->kind);
    if (def) {
        float before = settings_get(def);
        settings_step(def, dir);
        if (heavy_key(def->key)) {
            char line[200];
            const Page *pg = nav_page();
            snprintf(line, sizeof(line), "settings: %s %g -> %g on page %s (%s)", def->key, (double)before, (double)settings_get(def),
                     pg ? pg->name : "-", g_input_source);
            glview_log(line);
        }
        /* A force feedback option changed with a session loaded: the devices are made again at the next drive. */
        if (strncmp(def->key, "FFB ", 4) == 0 && race_active()) ffb_settings_touched();
        /* CONTROLS: on the Vita "PS Vita", the port's default bindings (spec 6.1); the game's path loads the device's
           file or its preset (controls_basic). */
        if (str_eq(def->key, "Basic Controls") && settings_get(def) > 0.5f) controls_basic((int)(settings_get(def) + 0.5f));
    }
}

void press(const Gizmo *g, int frame) {
    str_copy(g_pressed_kind, sizeof(g_pressed_kind), g->kind);
    g_pressed_frame = frame;
    g_pressed_timer = 10;
}

int pressed_frame(const Gizmo *g) {
    return g_pressed_timer > 0 && str_eq(g_pressed_kind, g->kind) ? g_pressed_frame : -1;
}

/* Garage bars put the value in the white box between the arrows (pair 0..1). Other spinners
   keep the value to the right of the arrows. */
int value_box(const Attribute *a, int *x0, int *y0, int *x1, int *y1) {
    if (!a || a->offset_count < 4) return 0;
    if (a->offsets[1][1] <= a->offsets[0][1] + 4 || a->offsets[1][0] <= a->offsets[0][0] + 16) return 0;
    *x0 = a->offsets[0][0];
    *y0 = a->offsets[0][1];
    *x1 = a->offsets[1][0];
    *y1 = a->offsets[1][1];
    return 1;
}

/* A spinner's value is translated, whole, before it is measured and drawn (its byte +0x34D, set by the spinners' base),
   except the garage's spinners (all but the corners' FL/FR/RL/RR and SYMMETRIC) and the seat's two, which clear it. */
int spin_relooked(const char *k) {
    const char *s = strncmp(k, "APP_SPINBOX_GARAGE_", 19) == 0 ? k + 19 : 0;
    if (str_eq(k, "APP_SPINBOX_SEATPOSITION") || str_eq(k, "APP_SPINBOX_SEATHEIGHT")) return 0;
    if (!s) return 1;
    return str_eq(s, "SYMMETRIC") || ((s[0] == 'F' || s[0] == 'R') && (s[1] == 'L' || s[1] == 'R') && strncmp(s, "FRONT", 5) != 0);
}

/* ---- the gear list of a car of more than seven forward gears (the engine's extension; manual "More than seven forward
   gears (an extension of the engine)") ---- The game's GENERAL page has seven gear spinners (GEARONE to GEARSEVEN) and
   its object seven gears. A car of more gears shows them seven at a time: the spinners are a list of the gears
   (garage_gear_window), scrolled like the game's select boxes. Beside the spinners the theme's own select box bar
   ("select box small": the column of its picture between its arrows, Offset_Pairs 0 and 1 its track, frame 3 its
   thumb), under the game's mouse as a select box's (list_pointer): an arrow a gear at the press and, held more than
   0.25 s, one more every frame; the bar above or under the thumb seven gears; the thumb taken follows the cursor. The
   wheel over the gears or the bar a gear; the pad's d-pad up / down, its right stick and L / R, and the keyboard's
   arrows, Page Up / Page Down, Home and End with the pointer over them (main.c). Each spinner's caption is the gear it
   shows: a gear of the first seven its own spinner's caption, a later one the fourth gear's caption with its number put
   in. A car of seven gears or fewer has no list: the page is the game's. */
typedef struct GearCol {
    int x0, y0, x1, y1;  /* the gear spinners' box, menu units */
    const Attribute *box; /* the theme's select box, 0 without one (the list still scrolls) */
    int rx, ry, rw, rh;  /* the bar: the box picture's column (u, v), drawn at (rx, ry) */
    int u, v;
    int ty, th;          /* its track */
    int top, count;      /* the first gear shown less one, the car's gears */
} GearCol;

static const Gizmo *gear_spinner(const Page *page, int row) {
    int i;
    for (i = 0; page && i < page->gizmo_count; i++) {
        if (garage_gear_row(page->gizmos[i].kind) == row) return &page->gizmos[i];
    }
    return 0;
}

/* The page's gear list when the car's gears scroll, else 0. */
static int gear_col(const Page *page, GearCol *c) {
    int i, any = 0;
    memset(c, 0, sizeof(*c));
    if (!page || !garage_gear_window(&c->top, &c->count)) return 0;
    for (i = 0; i < page->gizmo_count; i++) {
        const Gizmo *g = &page->gizmos[i];
        const Attribute *a;
        int w, h;
        if (!garage_gear_row(g->kind)) continue;
        a = attr_of(g);
        w = g->w > 0 ? g->w : (a ? a->w : 0);
        h = g->h > 0 ? g->h : (a ? a->h : 0);
        if (!any || g->x < c->x0) c->x0 = g->x;
        if (!any || g->y < c->y0) c->y0 = g->y;
        if (!any || g->x + w > c->x1) c->x1 = g->x + w;
        if (!any || g->y + h > c->y1) c->y1 = g->y + h;
        any = 1;
    }
    if (!any) return 0;
    c->box = g_apps_menu ? menu_attribute(g_apps_menu, "select box small") : 0;
    if (c->box && (c->box->frame_count < 4 || c->box->offset_count < 2)) c->box = 0;
    if (c->box) {
        const Attribute *b = c->box;
        int bx = b->offsets[0][0], by = b->offsets[0][1], bw = b->offsets[1][0] - bx, bh = b->offsets[1][1] - by;
        /* The column of the box's picture from 2 units left of its track to 2 right, from 3 units under its top to 3
           over its bottom (the arrows' reach in list_geom), centred on the spinners' height. */
        c->u = bx - 2;
        c->v = 3;
        c->rw = bw + 4;
        c->rh = b->frames[0].h - 6;
        if (c->rw <= 0 || c->rh <= 0 || bh <= 0) {
            c->box = 0;
        } else {
            c->rx = c->x1 + 3;
            c->ry = (c->y0 + c->y1) / 2 - c->rh / 2;
            c->ty = c->ry + by - c->v;
            c->th = bh;
        }
    }
    return 1;
}

/* The thumb's top and height, and its travel. */
static int gear_thumb(const GearCol *c, int *ty, int *th) {
    const FrameInfo *t = &c->box->frames[3];
    int range = c->th - t->h, most = c->count - 7;
    *th = t->h;
    *ty = c->ty + (range > 0 && most > 0 ? (int)((double)c->top / (double)most * (double)range + 0.5) : 0);
    return range;
}

void gear_bar_draw(const Gizmo *g) {
    const Page *page = nav_page();
    GearCol c;
    int ty, th;
    if (!page || g < page->gizmos || g >= page->gizmos + page->gizmo_count || garage_gear_row(g->kind) != 7) return;
    if (!gear_col(page, &c) || !c.box) return;
    ui_surface_part(c.box->frames[0].surface, c.rx, c.ry, c.rw, c.rh, c.u, c.v);
    gear_thumb(&c, &ty, &th);
    ui_surface(c.box->frames[3].surface, c.rx + 2, ty, c.box->frames[3].w, th);
}

int apps_gear_list_at(const Page *page, int x, int y) {
    GearCol c;
    if (!gear_col(page, &c)) return 0;
    if (point_in_rect(x, y, c.x0, c.y0, c.x1 - c.x0, c.y1 - c.y0)) return 1;
    return c.box && point_in_rect(x, y, c.rx, c.ry, c.rw, c.rh);
}

static struct {
    int arrow, thumb, grab;
} g_gear_ptr;

int apps_gear_bar_pointer(const Page *page, int x, int y, int phase, float held) {
    GearCol c;
    int ty, th, range, most;
    if (!gear_col(page, &c) || !c.box) return 0;
    most = c.count - 7;
    range = gear_thumb(&c, &ty, &th);
    if (phase == APPS_POINTER_PRESS) {
        memset(&g_gear_ptr, 0, sizeof(g_gear_ptr));
        if (!point_in_rect(x, y, c.rx, c.ry, c.rw, c.rh)) return 0;
        if (y < c.ty) {
            garage_gear_scroll(-1);
            g_gear_ptr.arrow = -1;
        } else if (y >= c.ty + c.th) {
            garage_gear_scroll(1);
            g_gear_ptr.arrow = 1;
        } else if (y < ty) {
            garage_gear_scroll(-7);
        } else if (y > ty + th) {
            garage_gear_scroll(7);
        } else {
            g_gear_ptr.thumb = 1;
            g_gear_ptr.grab = y - ty;
        }
        return 1;
    }
    if (phase == APPS_POINTER_HELD) {
        if (g_gear_ptr.thumb && most > 0) {
            int pos = y - g_gear_ptr.grab - c.ty, want;
            if (pos > range) pos = range;
            if (pos < 0) pos = 0;
            want = range > 0 ? (int)((double)pos / (double)range * (double)most + 0.5) : 0;
            garage_gear_scroll(want - c.top);
        } else if (g_gear_ptr.arrow && menumouse_list_repeat(held)) {
            garage_gear_scroll(g_gear_ptr.arrow);
        }
        return 1;
    }
    memset(&g_gear_ptr, 0, sizeof(g_gear_ptr));
    return 1;
}

/* The ordinal's ending after the first digits of a caption ("st" of "1st GEAR", "er" of "1er rapport"), to the next
   space. */
static void caption_ending(const char *caption, char *out, size_t cap) {
    const char *p = caption;
    size_t n = 0;
    while (*p && !isdigit((unsigned char)*p)) p++;
    while (isdigit((unsigned char)*p)) p++;
    while (*p && *p != ' ' && n + 1 < cap) out[n++] = *p++;
    out[n] = 0;
}

/* The caption of the gear a gear spinner shows, when it is not the spinner's own (the gear list scrolled); 0 to keep
   the spinner's. */
static int gear_caption(const Gizmo *g, char *out, size_t cap) {
    const Page *page = nav_page();
    int row = garage_gear_row(g->kind), shown, base = 4, k;
    const Gizmo *src;
    const char *p, *digits;
    char num[16];
    if (!row || !page) return 0;
    shown = garage_gear_shown(g->kind);
    if (shown == row || shown <= 0) return 0;
    if (shown <= 7) {
        src = gear_spinner(page, shown);
        if (!src) return 0;
        str_copy(out, cap, src->caption);
        return 1;
    }
    {
        /* English endings (1st, 2nd, 3rd apart from 4th): 21st, 22nd, 23rd... (not 11th to 13th); the others (1er, 2e;
           1., 2.; 1a, 2a) the fourth's. */
        char e[4][16];
        int english = 1;
        for (k = 0; k < 4; k++) {
            src = gear_spinner(page, k + 1);
            caption_ending(src ? src->caption : "", e[k], sizeof(e[k]));
        }
        for (k = 0; k < 4 && english; k++) {
            int j;
            if (!e[k][0]) english = 0;
            for (j = 0; j < k && english; j++) english = strcasecmp(e[j], e[k]) != 0;
        }
        if (english && (shown % 100 < 11 || shown % 100 > 13) && shown % 10 >= 1 && shown % 10 <= 3) base = shown % 10;
    }
    src = gear_spinner(page, base);
    if (!src) return 0;
    p = src->caption;
    digits = p;
    while (*digits && !isdigit((unsigned char)*digits)) digits++;
    snprintf(num, sizeof(num), "%d", shown);
    if (!*digits) {
        snprintf(out, cap, "%s %s", p, num);
    } else {
        const char *after = digits;
        while (isdigit((unsigned char)*after)) after++;
        snprintf(out, cap, "%.*s%s%s", (int)(digits - p), p, num, after);
    }
    return 1;
}

/* A spinner's caption (the spinners' draw, shared by every spin box and drop-down spin box), in its
   attribute's second font, between Offset_Pairs 2 and 3: justified as Caption2 says when it is exactly "l", "r" or "c"
   (without case), right otherwise (the constructor's 1; every spinner of UI.OSC). A spinner
   whose value sits in the box of pairs 0 and 1 (the garage's, its mode 0) cuts the caption at the end to
   the width from pair 2 to pair 3 (nothing left: no caption; the large garage spinners, whose pair 3 lies left of pair
   2) and centres it vertically in pairs 2 to 3; the others (mode 2: the profile's, the options') put its top at pair 2
   and draw it whole, "l" meaning right as well while there is a pair 3. Real game: CATÉGORIES ...
   NATIONALITÉ, "CHOISIR UN PROFIL", "1er rapport", "Angle de braquage" end against the arrows. */
static void spin_caption(const Gizmo *g, const Attribute *a, int boxed, char *label) {
    const char *font = ui_attr_font(a, 1);
    int x0 = g->x + a->offsets[2][0], y0 = g->y + a->offsets[2][1];
    int x1 = g->x + a->offsets[3][0], y1 = g->y + a->offsets[3][1];
    int just = strcasecmp(g->caption2, "l") == 0 ? 'l' : strcasecmp(g->caption2, "c") == 0 ? 'c' : 'r';
    int tw, th;
    if (boxed) {
        size_t n = strlen(label);
        while (n > 0 && (int)ui_text_width(font, label) > x1 - x0) label[--n] = 0;
        if (!label[0]) return;
        ui_text_place(font, x0, y0, x1, y1, just, 0, label);
        return;
    }
    ui_text_measure(font, label, &tw, &th);
    if (just == 'l') just = 'r';
    ui_text_place(font, x0, y0, x1, y0 + th, just, 0, label);
}

void draw_spinner(const Gizmo *g, int w, int h, int hover) {
    const Attribute *a = attr_of(g);
    char value[96];
    int frame = pressed_frame(g);
    int label_x = 4, value_x = w / 2;
    int bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;
    int boxed = value_box(a, &bx0, &by0, &bx1, &by1);
    int live = !garage_is_spinner(g->kind) || garage_spin_live(g->kind);
    if (!live && a && a->frame_count > 5) frame = 5;
    else if (frame < 0) frame = hover && a && a->frame_count > 1 ? 1 : 0;
    if (a && frame >= a->frame_count) frame = 0;
    ui_attr_frame(a, frame, g->x, g->y);
    if (!boxed && a && a->offset_count >= 4) {
        value_x = a->offsets[1][0];
        label_x = a->offsets[2][0];
    }
    spin_texts(g, value, sizeof(value));
    if (spin_relooked(g->kind)) {
        const char *t = lang_tr(value);
        if (t != value) str_copy(value, sizeof(value), t);
    }
    if (g->caption[0] || garage_is_spinner(g->kind)) {
        char label[96];
        if (!(garage_is_spinner(g->kind) && (gear_caption(g, label, sizeof(label)) || garage_caption(g->kind, label, sizeof(label))))) {
            str_copy(label, sizeof(label), g->caption);
        }
        str_trim(label);
        if (label[0] && a && a->offset_count >= 4) {
            spin_caption(g, a, boxed, label);
        } else if (label[0]) {
            ui_text_box(ui_attr_font(a, 1), g->x + label_x, g->y, w - label_x, h, 'l', 0, label);
        }
    }
    if (boxed) {
        int bw = bx1 - bx0;
        int bh = by1 - by0;
        int align = 'c';
        if (bh < 8) bh = h;
        if (ui_text_width(ui_attr_font(a, 0), value) > (float)bw - 2.0f) align = 'l';
        ui_clip(g->x + bx0, g->y + by0, bw, bh);
        ui_text_box(ui_attr_font(a, 0), g->x + bx0, g->y + by0, bw, bh, align, 0, value);
        ui_unclip();
    } else {
        ui_clip(g->x + value_x, g->y, w - value_x - 2, h);
        ui_text_box(ui_attr_font(a, 0), g->x + value_x, g->y, w - value_x - 4, h, 'l', 0, value);
        ui_unclip();
    }
}

int spinner_click(const Gizmo *g, int w, int h, int x, int y) {
    const Attribute *a = attr_of(g);
    int rx = x - g->x;
    int bx0, by0, bx1, by1;
    int start = w / 2 - 30, split = w / 2 - 15, end = w / 2;
    (void)h;
    (void)y;
    if (garage_is_spinner(g->kind) && !garage_spin_live(g->kind)) return 0;
    if (value_box(a, &bx0, &by0, &bx1, &by1)) {
        int ax = a->offsets[3][0];
        if (rx >= ax && rx < bx0) {
            spin_step(g, -1);
            press(g, 3);
            return 1;
        }
        if (rx >= bx1 && rx < w) {
            spin_step(g, 1);
            press(g, 4);
            return 1;
        }
        return 0;
    }
    if (a && a->offset_count >= 4) {
        start = a->offsets[3][0];
        split = a->offsets[0][0];
        end = a->offsets[1][0];
    }
    if (rx >= start && rx < split) {
        spin_step(g, -1);
        press(g, 3);
        return 1;
    }
    if (rx >= split && rx < end) {
        spin_step(g, 1);
        press(g, 4);
        return 1;
    }
    return 0;
}

#define SLIDER_STATES 96
static SliderState g_sliders[SLIDER_STATES];
static int g_slider_n;

SliderState *slider_state(const Gizmo *g) {
    int i;
    for (i = 0; i < g_slider_n; i++) {
        if (g_sliders[i].g == g) return &g_sliders[i];
    }
    if (g_slider_n == SLIDER_STATES) g_slider_n = 0; /* the oldest go first: a page holds 8 sliders at most */
    memset(&g_sliders[g_slider_n], 0, sizeof(g_sliders[0]));
    g_sliders[g_slider_n].g = g;
    if (garage_is_slider(g->kind)) g_sliders[g_slider_n].value = garage_slider_get(g->kind);
    return &g_sliders[g_slider_n++];
}

/* A pair's x and y in the menus' space (the widget's position plus the pair), -1 without it. */
static int pair_x(const Gizmo *g, const Attribute *a, int k) {
    return a && k < a->offset_count ? g->x + a->offsets[k][0] : -1;
}
static int pair_y(const Gizmo *g, const Attribute *a, int k) {
    return a && k < a->offset_count ? g->y + a->offsets[k][1] : -1;
}

/* The track: left, top, right, bottom (pairs 0 and 1). */
void slider_track(const Gizmo *g, const Attribute *a, int *l, int *t, int *r, int *b) {
    *l = pair_x(g, a, 0);
    *t = pair_y(g, a, 0);
    *r = pair_x(g, a, 1);
    *b = pair_y(g, a, 1);
}

/* The class's range and whether its value is an integer. */
void slider_range(const Gizmo *g, float *lo, float *hi, int *integer) {
    const SettingDef *def = garage_is_slider(g->kind) ? 0 : settings_find(g->kind);
    *lo = 0.0f;
    *hi = 1.0f;
    *integer = 0;
    if (def) {
        settings_slider_range(def, lo, hi);
        *integer = (def->slider & SLIDER_INT) != 0;
    }
}

float slider_get(const Gizmo *g, const SliderState *st) {
    const SettingDef *def;
    if (garage_is_slider(g->kind)) return st->value;
    def = settings_find(g->kind);
    return def ? settings_get(def) : 0.0f;
}

/* The value written from the pixel (the Exaggerate Yaw class's conversion, then its notch): by_hand a change of the
   player's (the rules of a change by hand), else the widget's own refresh. */
static void slider_write(const Gizmo *g, SliderState *st, int by_hand) {
    const Attribute *a = attr_of(g);
    const SettingDef *def = garage_is_slider(g->kind) ? 0 : settings_find(g->kind);
    int l, t, r, b, w;
    float lo, hi, v;
    int integer;
    slider_track(g, a, &l, &t, &r, &b);
    w = r - l;
    if (st->p < 0) st->p = 0;
    else if (l + st->p > r) st->p = r - l;
    slider_range(g, &lo, &hi, &integer);
    if (def && (def->slider & SLIDER_NOTCH)) {
        if (w <= 0) return;
        v = (float)st->p / (float)w * (hi - lo) + lo;
        v = (float)((int)((v - lo) * 40.0f / (hi - lo)) - 20 + 20) * 0.025f * (hi - lo) + lo;
    } else {
        if (w <= 5) return;
        v = (float)st->p / (float)w * (hi - lo) + lo;
        if (integer) v = (float)(int)(v + 0.5f);
    }
    if (garage_is_slider(g->kind)) {
        st->value = v;
    } else if (def && by_hand) {
        settings_set(def, v);
        if (strncmp(def->key, "FFB ", 4) == 0 && race_active()) ffb_settings_touched();
    } else if (def) {
        settings_slider_snap(def, v);
    }
}

/* The frame's refresh (+0xA4): the value's pixel, the value written again when the pixel changed. */
static void slider_refresh(const Gizmo *g, SliderState *st) {
    const Attribute *a = attr_of(g);
    int l, t, r, b, p, integer;
    float lo, hi, share;
    slider_track(g, a, &l, &t, &r, &b);
    slider_range(g, &lo, &hi, &integer);
    if (!(hi - lo > 0.0f)) {
        st->p = 0;
        return;
    }
    share = (slider_get(g, st) - lo) / (hi - lo);
    /* In the x87 unit's single precision, as the game's display runs it (0.7 on 145 pixels: 101.5 + 0.5, pixel 102). */
    p = (int)((float)(r - l) * share + 0.5f);
    if (p != st->p) {
        st->p = p;
        slider_write(g, st, 0);
    }
}

/* The cursor's x taken by a held thumb. */
void slider_follow(const Gizmo *g, SliderState *st, int x, int by_hand) {
    int l, t, r, b;
    slider_track(g, attr_of(g), &l, &t, &r, &b);
    if (!st->held || st->p == x - l) return;
    st->p = x - l;
    slider_write(g, st, by_hand);
}

/* The garage's basic slider gives its value to the garage (every basic setting computed again). */
void slider_garage_apply(const Gizmo *g, const SliderState *st) {
    garage_slider_set(g->kind, st->value);
}

/* A press inside the widget (as in the garage): the thumb taken when the press's y lies within the track's rows, then
   at the cursor's x. */
int slider_press(const Gizmo *g, int x, int y) {
    SliderState *st = slider_state(g);
    int l, t, r, b;
    slider_track(g, attr_of(g), &l, &t, &r, &b);
    if (garage_is_slider(g->kind)) {
        if (!garage_slider_live()) return 1;
        slider_garage_apply(g, st);
        st->gheld = 1;
    }
    st->held = (char)(y >= t && y <= b);
    slider_follow(g, st, x, 1);
    return 1;
}

/* The release (its value given to the garage). */
void slider_release(const Gizmo *g) {
    SliderState *st = slider_state(g);
    st->held = 0;
    if (garage_is_slider(g->kind) && st->gheld && garage_slider_live()) {
        slider_garage_apply(g, st);
        st->gheld = 0;
    }
}

/* An arrow pressed, as in the garage. The game gives the keys only to the widget holding the keyboard (a text box), so
   its sliders never see them; the port's pad moves the slider under its cursor this way, by one pixel for a class
   without arrow keys. */
static void slider_arrow(const Gizmo *g, int dir) {
    SliderState *st = slider_state(g);
    const SettingDef *def = garage_is_slider(g->kind) ? 0 : settings_find(g->kind);
    float lo, hi;
    int integer;
    slider_range(g, &lo, &hi, &integer);
    if (garage_is_slider(g->kind)) {
        if (!garage_slider_live()) return;
        st->p += dir;
        slider_write(g, st, 1);
        slider_garage_apply(g, st);
        return;
    }
    if (!def) return;
    if (integer) {
        settings_set(def, settings_get(def) + (float)dir);
        slider_refresh(g, st);
        return;
    }
    st->p += dir;
    slider_write(g, st, 1);
}

/* The page shown (+0xA0): the pixel back to 0 unless the class keeps it; the garage's value read again. */
void slider_page_shown(const Gizmo *g) {
    SliderState *st = slider_state(g);
    const SettingDef *def = garage_is_slider(g->kind) ? 0 : settings_find(g->kind);
    st->held = 0;
    if (garage_is_slider(g->kind)) {
        st->value = garage_slider_get(g->kind);
        st->gheld = 0;
    } else if (!def || !(def->slider & SLIDER_KEEP)) {
        st->p = 0;
    }
}

void draw_slider(const Gizmo *g, int w, int h, int hover) {
    const Attribute *a = attr_of(g);
    const SettingDef *def = settings_find(g->kind);
    SliderState *st = slider_state(g);
    char value[32];
    int garage = garage_is_slider(g->kind), thumb = 1;
    int l, t, r, b;
    if (str_eq(g->kind, "APP_SLIDER_FORCEFEEDBACKSTRENGTH")) {
        /* The strength slider's refresh, each frame it is shown: its value written to FFB Gain and the signs of input
           max and pull factor, the force feedback's options marked as changed in a session (cleared in the main
           menus). */
        settings_ffb_strength_apply();
        ffb_settings_mark(race_active());
    }
    /* The frame's refresh, then the class's text (+0xB0): the garage's value the garage's while not held. */
    slider_refresh(g, st);
    if (garage) {
        /* While the setup is custom, "Custom", the thumb hidden (+0x130) and the widget's value 0.5, held or not: the
           first press gives the garage that 0.5, so the other three rows show their thumbs at the garage's values (0.5
           unless the setup's [BASIC] said otherwise) once the flag is cleared. */
        if (garage_slider_text(g->kind, value, sizeof(value))) {
            thumb = 0;
            st->value = 0.5f;
        } else if (!st->gheld) {
            st->value = garage_slider_get(g->kind);
        }
    } else if (def) {
        if (def->slider & SLIDER_NOTCH) {
            float lo, hi, v = settings_get(def);
            settings_slider_range(def, &lo, &hi);
            if (hi > lo) {
                float n = (float)((int)((v - lo) * 40.0f / (hi - lo)) - 20 + 20) * 0.025f * (hi - lo) + lo;
                if (n != v) settings_slider_snap(def, n);
            }
        }
        settings_text(def, value, sizeof(value));
    } else {
        value[0] = 0;
    }
    ui_attr_frame(a, hover && a && a->frame_count > 2 ? 1 : 0, g->x, g->y);
    slider_track(g, a, &l, &t, &r, &b);
    {
        /* The bar: frame 2's picture from its left, from the widget's left edge to the thumb's middle (the pixel plus the
           track's start), the frame's height; then the thumb, frame 3, centred on its pixel and on the track's rows. */
        int fill = st->p + (l > g->x ? l - g->x : 0);
        if (fill > 0 && !thumb) {
            /* Without its thumb the bar spans the value's share of the whole widget, less 2. */
            float share = fill > 1 && r > l ? (float)st->p / (float)(r - l) : 0.0f;
            fill = (int)(share * (float)w + 0.5f) - 2;
        }
        if (fill > 0 && a && a->frame_count > 2) {
            const FrameInfo *f = &a->frames[2];
            ui_surface_part(f->surface, g->x, g->y, fill, f->h, f->x, f->y);
        }
        if (thumb && a && a->frame_count > 3) {
            const FrameInfo *k = &a->frames[3];
            int kx = st->p - k->w / 2 + l;
            int ky = t - (k->h - b + t) / 2;
            ui_surface(k->surface, kx, ky, k->w, k->h);
        }
    }
    if (g->caption[0]) {
        /* Caption1 in Font1: right-justified ending at pair 5 when the widget has it, else left at pair 2, its top at the
           pair's y. */
        const char *font = ui_attr_font(a, 0);
        int tw, th, x5 = pair_x(g, a, 5);
        ui_text_measure(font, g->caption, &tw, &th);
        if (x5 >= 0) {
            ui_text_place(font, x5 - tw, pair_y(g, a, 5), x5, pair_y(g, a, 5), 'r', 0, g->caption);
        } else {
            int x2 = pair_x(g, a, 2), y2 = pair_y(g, a, 2);
            ui_text_place(font, x2, y2, x2 + tw, y2, 'l', 0, g->caption);
        }
    }
    if (value[0]) {
        /* The value in Font2: centred between pairs 3 and 4, at pair 3's left within the widget's bottom right without
           pair 4, at the widget's right edge without pair 3. */
        const char *font = ui_attr_font(a, 1);
        int x3 = pair_x(g, a, 3);
        if (x3 >= 0 && pair_x(g, a, 4) >= 0) {
            ui_text_place(font, x3, pair_y(g, a, 3), pair_x(g, a, 4), pair_y(g, a, 4), 'c', 0, value);
        } else if (x3 >= 0) {
            ui_text_place(font, x3, pair_y(g, a, 3), g->x + w, g->y + h, 'l', 0, value);
        } else {
            int tw, th;
            ui_text_measure(font, value, &tw, &th);
            ui_text_place(font, g->x + w, g->y, g->x + w + tw, g->y + th, 'l', 0, value);
        }
    }
}

/* The session switches only follow their setting in a race weekend; any other mode shows them locked and empty. */
int check_locked(const char *kind) {
    return strncmp(kind, "APP_CHECKBOX_RUN", 16) == 0 && g_game_mode != GAME_MODE_GRANDPRIX;
}

/* A check box's picture (frame 0 ticked, 1 not, 2 hovered or locked) and its caption at its left. */
static void draw_check_frame(const Gizmo *g, int w, int h, int frame) {
    const Attribute *a = attr_of(g);
    ui_attr_frame(a, frame, g->x, g->y);
    if (g->caption[0]) {
        const char *font = ui_attr_font(a, 0);
        char label[96];
        str_copy(label, sizeof(label), g->caption);
        ui_text_box(font, g->x - (int)ui_text_width(font, str_trim(label)) - 6, g->y, w, h, 'l', 0, label);
    }
}

void draw_check(const Gizmo *g, int w, int h, int hover) {
    const Attribute *a = attr_of(g);
    const SettingDef *def = settings_find(g->kind);
    int on = def && settings_get(def) > 0.5f;
    int frame = on ? 0 : (hover && a && a->frame_count > 2 ? 2 : 1);
    if (check_locked(g->kind)) {
        frame = a && a->frame_count > 2 ? 2 : 1;
    }
    draw_check_frame(g, w, h, frame);
}

void draw_check_lit(const Gizmo *g, int w, int h, int lit) {
    draw_check_frame(g, w, h, lit ? 1 : 0);
}

int apps_adjust(const Gizmo *g, int dir) {
    if (is_spinner(g->kind)) {
        spin_step(g, dir);
        press(g, dir < 0 ? 3 : 4);
        return 1;
    }
    if (is_slider(g->kind)) {
        slider_arrow(g, dir);
        return 1;
    }
    if (str_eq(g->kind, "TEXTINPUT_GARAGE_SAVEFILE")) {
        garage_name_step(dir);
        return 1;
    }
    return 0;
}

/* ---- Generic_Text_Box (its lines, its drawing, its drag; spec_pages_osc 1.4) ---- Caption1 names a text file of the
   menus' folder; its text is cut into lines that fit the width from pair 0's x to pair 1's in Font1: the text since the
   line's start is measured at each space or line feed (that character included) and, wider than the box, the line ends
   before the word, which starts the next one; a line feed ends the line after it. Each line goes in its row from pair
   0's y, one measured line height apart, between pair 0's x and pair 1's: centred when Caption2 is exactly "c",
   right-justified when it is exactly "r", else on the left; a row past pair 1's y is not drawn. Held by the mouse, the
   box scrolls a line for each 10 units the cursor moves up or down. None of the installed OSC files has one. */
#define TEXTBOX_LINES 256
typedef struct TextBoxState {
    const Gizmo *g;
    int first;   /* the first line shown (+0x144) */
    int last_y;  /* the cursor's y when it last scrolled (+0x14C) */
    char held;   /* pressed (+0x154) */
} TextBoxState;
static TextBoxState g_textbox[8];

static TextBoxState *textbox_state(const Gizmo *g) {
    int i, free_slot = -1;
    for (i = 0; i < 8; i++) {
        if (g_textbox[i].g == g) return &g_textbox[i];
        if (!g_textbox[i].g && free_slot < 0) free_slot = i;
    }
    if (free_slot < 0) free_slot = 0;
    memset(&g_textbox[free_slot], 0, sizeof(g_textbox[0]));
    g_textbox[free_slot].g = g;
    return &g_textbox[free_slot];
}

void apps_widgets_forget(void) {
    memset(g_sliders, 0, sizeof(g_sliders));
    g_slider_n = 0;
    memset(g_textbox, 0, sizeof(g_textbox));
    movie_widgets_forget();
    ui_pictures_forget();
}

/* The lines' starts and lengths in the text; their count. */
static int textbox_lines(const char *font, const char *text, int width, int *start, int *len) {
    int n = 0, line = 0, word = 0, i, size = (int)strlen(text);
    char probe[1024];
    for (i = 0; i < size && n < TEXTBOX_LINES; i++) {
        char c = text[i];
        if (c == ' ' || c == '\n') {
            int m = i + 1 - line, tw, th;
            if (m > (int)sizeof(probe) - 1) m = (int)sizeof(probe) - 1;
            memcpy(probe, text + line, (size_t)m);
            probe[m] = 0;
            ui_text_measure(font, probe, &tw, &th);
            if (tw > width) {
                start[n] = line;
                len[n++] = word - line;
                line = word;
            }
            if (c == '\n' && n < TEXTBOX_LINES) {
                start[n] = line;
                len[n++] = i + 1 - line;
                line = i + 1;
            }
            word = i + 1;
        }
        if (i == size - 1 && n < TEXTBOX_LINES) {
            /* The last character: the rest of the text ends the last line, whatever its width. */
            start[n] = line;
            len[n++] = size - line;
        }
    }
    return n;
}

void draw_text_box_widget(const Gizmo *g) {
    const Attribute *a = attr_of(g);
    const char *font = ui_attr_font(a, 0);
    const char *text = g->caption[0] ? template_text(g->caption) : 0;
    TextBoxState *st = textbox_state(g);
    static int start[TEXTBOX_LINES], len[TEXTBOX_LINES];
    int x0 = pair_x(g, a, 0), y0 = pair_y(g, a, 0), x1 = pair_x(g, a, 1), y1 = pair_y(g, a, 1), n, k, lh, tw;
    int just = strcmp(g->caption2, "c") == 0 ? 'c' : strcmp(g->caption2, "r") == 0 ? 'r' : 'l';
    if (a && a->frame_count) ui_attr_frame(a, 0, g->x, g->y);
    if (!text) return;
    n = textbox_lines(font, text, x1 - x0, start, len);
    ui_text_measure(font, "A", &tw, &lh);
    if (st->first > n - (lh > 0 ? (y1 - y0) / lh : 0) / 2) st->first = n - (lh > 0 ? (y1 - y0) / lh : 0) / 2;
    if (st->first < 0) st->first = 0;
    for (k = st->first; k < n; k++) {
        char line[1024];
        int m = len[k] < (int)sizeof(line) - 1 ? len[k] : (int)sizeof(line) - 1, y = (k - st->first) * lh + y0;
        if (y + lh > y1 || y < y0) break;
        memcpy(line, text + start[k], (size_t)m);
        line[m] = 0;
        while (m > 0 && (line[m - 1] == '\n' || line[m - 1] == '\r')) line[--m] = 0;
        ui_text_place(font, x0, y, x1, y + lh, just, 0, line);
    }
}

/* The game's mouse on a text box (each frame while held): a line up or down for each 10 units. */
void text_box_pointer(const Gizmo *g, int y, int phase) {
    TextBoxState *st = textbox_state(g);
    if (phase == APPS_POINTER_PRESS) {
        st->held = 1;
        st->last_y = y;
    } else if (phase == APPS_POINTER_HELD && st->held) {
        if (st->last_y - y > 10) st->first++;
        else if (st->last_y - y < -10) st->first--;
        st->last_y = y;
    } else if (phase == APPS_POINTER_RELEASE) {
        st->held = 0;
    }
}
