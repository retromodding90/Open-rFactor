/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The menus' lists: the .uit templates, the rows, the trees of vehicles and tracks, the upgrades' list, the
   monitor's and the grid's rows, the lists' rows (build_rows), their geometry, their drawing and their input. */

#include "apps.h"

#include "ai.h"
#include "apps_internal.h"
#include "career.h"
#include "common.h"
#include "content.h"
#include "controls.h"
#include "fsutil.h"
#include "garage.h"
#include "glview.h"
#include "lang.h"
#include "net.h"
#include "physics.h"
#include "plat.h"
#include "port.h"
#include "race.h"
#include "replay.h"
#include "results.h"
#include "rfm.h"
#include "settings.h"
#include "studio.h"
#include "ui.h"

#include <math.h>
#include <string.h>
#include <strings.h>

#define TREE_INDENT 12

typedef struct Template {
    char name[32];
    char *text;
} Template;

#define UP_ROW_PKG (UPG_TYPES * UPG_LEVELS)

static Template g_templates[TEMPLATES];
static int g_template_count;

static size_t g_row_used, g_row_chars_cap;

static int g_control_pick = -1;

/* 1 while the d-pad moves a list's selection (apps_move): the controls list then only selects its row. */
static int g_list_moving;

static long long g_qual_click_t;

/* ---- .uit templates ---- */

const char *template_text(const char *name) {
    int i;
    char path[PATH_CAP];
    uint8_t *data = 0;
    size_t size = 0;
    for (i = 0; i < g_template_count; i++) {
        if (strcasecmp(g_templates[i].name, name) == 0) {
            return g_templates[i].text;
        }
    }
    if (g_template_count >= TEMPLATES || !find_ci(g_ui_dir, name, path, sizeof(path)) || !read_file(path, &data, &size)) {
        return 0;
    }
    str_copy(g_templates[g_template_count].name, sizeof(g_templates[0].name), name);
    g_templates[g_template_count].text = (char *)data;
    return g_templates[g_template_count++].text;
}

/* The vehicle sheet's odometer: with Speed Units KPH, km and tenths of the metres; else the metres x 0.6213711922373339
   rounded (thousandths of a mile), miles and tenths; "%s.%d %s", the whole part with the game's separators, the unit
   through the dictionary. */
static void odometer_text(int meters, char *out, size_t cap) {
    char whole[24];
    unsigned m = (unsigned)meters, v;
    const char *unit;
    if (settings_value("Speed Units", 1) > 0.5f) {
        v = m;
        unit = lang_tr("km");
    } else {
        v = (unsigned)lrint((double)m * 0.6213711922373339);
        unit = lang_tr("miles");
    }
    money_text((int)(v / 1000), whole, sizeof(whole));
    snprintf(out, cap, "%s.%u %s", whole, v % 1000 / 100, unit);
}

/* <power>, <torque> and <mass> of the vehicle sheet when the VEH gives no such key: the figures of the car with its
   installed upgrades when owned, else without (phys_sheet; kept until the car or its upgrades change), in the player
   file's Measurement Units (0 metric: kW, Nm, kg; 1 imperial: hp = kW x 1.3405, ft-lbs = Nm x 0.737562149, lbs = kg x
   2.205375732), each value and the engine speed (rpm) cut to an integer with the thousands' commas: "<power> <unit> @
   <rpm> RPM", "<torque> <unit> @ <rpm> RPM", "<mass> <unit>"; "N/A" when the HDV cannot be read. */
/* The sheet's figures of a car: with its installed upgrades when owned, else without (phys_sheet), kept until the car or
   its upgrades change. */
const PhysSheet *car_sheet(const CatalogItem *car) {
    static char key[PATH_CAP + 128];
    static PhysSheet sheet;
    char now[PATH_CAP + 128];
    const OwnedVehicle *owned = career_owned(&g_career, car->path);
    const char *types[UPG_TYPES];
    int levels[UPG_TYPES], n = 0, i;
    size_t len;
    len = (size_t)snprintf(now, sizeof(now), "%s|", car->path);
    for (i = 0; owned && i < owned->upgrade_count && n < UPG_TYPES; i++) {
        types[n] = owned->upgrades[i].type;
        levels[n++] = owned->upgrades[i].installed;
        if (len < sizeof(now)) len += (size_t)snprintf(now + len, sizeof(now) - len, "%d,", owned->upgrades[i].installed);
    }
    if (strcmp(now, key) != 0) {
        str_copy(key, sizeof(key), now);
        phys_sheet(car->path, types, levels, n, &sheet);
    }
    return &sheet;
}

static void sheet_value(const char *token, const CatalogItem *car, char *out, size_t cap) {
    const PhysSheet *ps = car_sheet(car);
    PhysSheet sheet = *ps;
    char v[32], at[32];
    int imperial = settings_value("Measurement Units", 0.0f) == 1.0f;
    if (!sheet.ok) {
        str_copy(out, cap, lang_tr("N/A"));
    } else if (strcasecmp(token, "mass") == 0) {
        money_text((int)(imperial ? (double)sheet.mass * 2.205375731937313 : (double)sheet.mass), v, sizeof(v));
        snprintf(out, cap, "%s %s", v, lang_tr(imperial ? "lbs" : "kg"));
    } else {
        int power = strcasecmp(token, "power") == 0;
        double x = power ? sheet.power * 0.001 * (imperial ? 1.3405 : 1.0) : sheet.torque * (imperial ? 0.737562149320459 : 1.0);
        money_text((int)x, v, sizeof(v));
        money_text((int)((power ? sheet.power_at : sheet.torque_at) * 9.549296585513721), at, sizeof(at));
        snprintf(out, cap, "%s %s @ %s %s", v, lang_tr(power ? (imperial ? "hp" : "kW") : (imperial ? "ft-lbs" : "Nm")), at, lang_tr("RPM"));
    }
}

static void template_value(const char *token, const CatalogItem *item, int is_track, char *out, size_t cap) {
    const Rfm *rfm = current_rfm();
    out[0] = 0;
    if (strcasecmp(token, "Mod Name") == 0) {
        str_copy(out, cap, rfm ? rfm->name : "");
    } else if (strcasecmp(token, "Max Opponents") == 0) {
        snprintf(out, cap, "%d", rfm ? rfm->max_opponents : 0);
    } else if (strcasecmp(token, "StartingMoney") == 0) {
        money_text(rfm ? rfm->starting_money : 0, out, cap);
    } else if (!is_track && item && (strcasecmp(token, "odometer") == 0 || strcasecmp(token, "moneyspent") == 0 || strcasecmp(token, "sellingprice") == 0)) {
        const OwnedVehicle *owned = career_owned(&g_career, item->path);
        if (!owned) {
            str_copy(out, cap, lang_tr("N/A"));
        } else if (strcasecmp(token, "odometer") == 0) {
            odometer_text(owned->meters_driven, out, cap);
        } else if (strcasecmp(token, "moneyspent") == 0) {
            money_text(owned->money_spent, out, cap);
        } else {
            refresh_upgrades();
            money_text(career_selling_price(owned, item->base_price, &g_upgrades), out, cap);
        }
    } else if (item) {
        str_copy(out, cap, content_field(item, token));
        if (!out[0] && !is_track && (strcasecmp(token, "power") == 0 || strcasecmp(token, "torque") == 0 || strcasecmp(token, "mass") == 0)) {
            sheet_value(token, item, out, cap);
        }
    }
}

static void expand_template(const char *name, const CatalogItem *item, int is_track, char *out, size_t cap) {
    const char *tpl = template_text(name);
    size_t n = 0;
    const char *p;
    out[0] = 0;
    if (!tpl) {
        return;
    }
    for (p = tpl; *p && n + 1 < cap; p++) {
        if (*p == '<') {
            const char *end = strchr(p, '>');
            if (end && end - p < 40) {
                char token[48];
                char value[96];
                size_t len = (size_t)(end - p - 1);
                memcpy(token, p + 1, len);
                token[len] = 0;
                template_value(str_trim(token), item, is_track, value, sizeof(value));
                str_copy(out + n, cap - n, value);
                n += strlen(out + n);
                p = end;
                continue;
            }
        }
        if (*p != '\r') {
            out[n++] = *p;
        }
    }
    out[n] = 0;
}

/* ---- row models ---- */

static void rows_reset(void) {
    g_row_count = 0;
    g_row_used = 0;
}

/* Rows and their texts grow with the list (a series lists all its cars); the arrays are kept for the next build. */
Row *push_row(const char *text, int type, int depth, int id) {
    Row *row;
    size_t n = strlen(text ? text : "") + 1;
    if (g_row_count >= g_row_cap) {
        g_row_cap = g_row_cap ? g_row_cap * 2 : 256;
        g_rows = xrealloc(g_rows, (size_t)g_row_cap * sizeof(Row));
    }
    if (g_row_used + n > g_row_chars_cap) {
        g_row_chars_cap = g_row_chars_cap ? g_row_chars_cap * 2 : 8192;
        while (g_row_chars_cap < g_row_used + n) g_row_chars_cap *= 2;
        g_row_chars = xrealloc(g_row_chars, g_row_chars_cap);
    }
    row = &g_rows[g_row_count++];
    memset(row, 0, sizeof(*row));
    memcpy(g_row_chars + g_row_used, text ? text : "", n);
    row->text_at = (int)g_row_used;
    g_row_used += n;
    row->type = (char)type;
    row->depth = (short)depth;
    row->id = id;
    return row;
}

static void push_wrapped(const char *font, const char *text, int width) {
    const char *p = text;
    while (*p) {
        char line[160];
        const char *eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        if (len >= sizeof(line)) len = sizeof(line) - 1;
        memcpy(line, p, len);
        line[len] = 0;
        {
            char *s = line;
            if (!s[0]) {
                push_row("", ROW_PLAIN, 0, -1);
            }
            while (*s) {
                int fit = ui_text_fit(font, s, (float)width);
                char piece[160];
                if (fit <= 0) fit = 1;
                if (s[fit]) {
                    int cut = fit;
                    while (cut > 0 && s[cut] != ' ') cut--;
                    if (cut > fit / 3) fit = cut;
                }
                memcpy(piece, s, (size_t)fit);
                piece[fit] = 0;
                push_row(str_trim(piece), ROW_PLAIN, 0, -1);
                s += fit;
                while (*s == ' ') s++;
            }
        }
        p += len;
        if (*p == '\n') p++;
    }
}

/* The vehicle list's colour of a car in use (a line not chosen nor under the pointer: those keep their fonts' colours). */
#define MP_USED_COLOR RGBA8(200, 40, 40, 255)

static void build_vehicle_tree(int all) {
    int hide_depth = -1;
    int i;
    for (i = 0; i < g_cat->row_count; i++) {
        const TreeRow *tr = &g_cat->rows[i];
        Row *row;
        if (!all && hide_depth >= 0 && tr->depth > hide_depth) {
            continue;
        }
        hide_depth = -1;
        row = push_row(tr->text, tr->team_first >= 0 ? ROW_LEAF : ROW_FOLDER, tr->depth, i);
        if (!row) {
            break;
        }
        if (row->type == ROW_FOLDER) {
            row->open = (char)tree_open()[i];
            if (!row->open) {
                hide_depth = tr->depth;
            }
        } else {
            row->owned = (char)team_owned(i);
            row->selected = (char)(i == g_cat->row_pick);
            if (mp_used_free(i) < 0) row->color = MP_USED_COLOR;
        }
    }
}

static void build_track_tree(int all) {
    int hide_depth = -1;
    int i;
    for (i = 0; i < g_cat->track_row_count; i++) {
        const TreeRow *tr = &g_cat->track_rows[i];
        Row *row;
        if (!all && hide_depth >= 0 && tr->depth > hide_depth) {
            continue;
        }
        hide_depth = -1;
        row = push_row(tr->text, tr->team_first >= 0 ? ROW_LEAF : ROW_FOLDER, tr->depth, i);
        if (!row) {
            break;
        }
        if (row->type == ROW_FOLDER) {
            row->open = (char)track_open()[i];
            if (!row->open) {
                hide_depth = tr->depth;
            }
        } else {
            row->selected = (char)(tr->team_first == g_cat->track_pick);
        }
    }
}

/* The showroom's levels set again from the car's installed ones (the owned car's list, else every type at 0), when the
   car changes or force. */
void up_prev_sync(const CatalogItem *car, int force) {
    const OwnedVehicle *owned;
    int t;
    refresh_upgrades();
    if (!car || (!force && str_eq(g_up_prev_car, car->path))) return;
    str_copy(g_up_prev_car, sizeof(g_up_prev_car), car->path);
    owned = career_owned(&g_career, car->path);
    for (t = 0; t < UPG_TYPES; t++) g_up_prev[t] = t < g_upgrades.type_count ? career_level_installed(owned, g_upgrades.types[t].name) : 0;
}

/* A tree line's state: 2 installed, 1 owned, 0 none (none for a car not owned); star: shown with it. */
static void up_row_text(char *out, size_t cap, const char *name, int state, int star) {
    static const char *const sfx[3] = {"", " (owned)", " (installed)"};
    snprintf(out, cap, "%s%s%s", name, sfx[state], star ? " *" : "");
}

static void build_upgrades(int all) {
    const OwnedVehicle *owned;
    const CatalogItem *car = content_selected_vehicle(g_cat);
    int t, l;
    refresh_upgrades();
    up_prev_sync(car, 0);
    owned = car ? career_owned(&g_career, car->path) : 0;
    if (g_upgrades.packages) {
        /* "CLASS PACKAGES" first, a class a line: installed when every type has its class level installed, owned when
           every type owns it, starred when the showroom shows each type at it. */
        Row *row = push_row(lang_tr("CLASS PACKAGES"), ROW_FOLDER, 0, UP_ROW_PKG);
        if (!row) return;
        row->open = (char)g_up_pkg_open;
        for (l = 0; (g_up_pkg_open || all) && l < g_upgrades.class_count; l++) {
            char text[96];
            int state = owned ? 2 : 0, star = 1;
            for (t = 0; t < g_upgrades.type_count; t++) {
                const char *name = g_upgrades.types[t].name;
                int lv = upgrades_class_level(&g_upgrades, l, name);
                if (g_up_prev[t] != lv) star = 0;
                if (!owned || !career_level_owned(owned, name, lv)) state = 0;
                else if (career_level_installed(owned, name) != lv && state > 1) state = 1;
            }
            up_row_text(text, sizeof(text), g_upgrades.classes[l].name, state, star);
            row = push_row(text, ROW_LEAF, 1, UP_ROW_PKG + 1 + l);
            if (!row) return;
            row->owned = (char)(state > 0);
            row->selected = (char)(g_upgrade_type == UP_PKG && l == g_upgrade_level);
        }
    }
    for (t = 0; t < g_upgrades.type_count; t++) {
        const UpgradeType *type = &g_upgrades.types[t];
        Row *row = push_row(type->name, ROW_FOLDER, 0, t * UPG_LEVELS);
        if (!row) {
            return;
        }
        row->open = (char)g_up_open[t];
        if (!row->open && !all) {
            continue;
        }
        for (l = 0; l < type->level_count; l++) {
            char text[96];
            /* Suffixes for an owned vehicle only; " *" for the level the showroom shows the car with. */
            int installed = owned && career_level_installed(owned, type->name) == l;
            int have = owned && career_level_owned(owned, type->name, l);
            up_row_text(text, sizeof(text), type->levels[l].name, installed ? 2 : have ? 1 : 0, g_up_prev[t] == l);
            row = push_row(text, ROW_LEAF, 1, t * UPG_LEVELS + l);
            if (!row) {
                return;
            }
            row->owned = (char)(installed || have);
            row->selected = (char)(t == g_upgrade_type && l == g_upgrade_level);
        }
    }
}

/* The monitor's row r, as rFactor writes it (spec_commissaire 2): place, driver, team, place in the class, class, laps
   (race: done/total), TIME, GAP, tab separated. TIME is the race time at the flag in a race ("--:--.---" before), the
   best lap otherwise; a disqualified car shows "DQ" there, a retired one its retirement reason. GAP is to the leader:
   "+mm:ss.sss" or "+n Lap(s)", "--:--.---" for the leader on the road and for retired or disqualified cars. */
/* The monitor's grid: the row chosen (Boot reads it; -2 none, -1 the player's, else the AI car) and the car whose lap
   times the list shows (its vehicle slot, -1 none: the standings), the game's "right click" on a driver: on the Vita a
   second press on the row already chosen; a press in the lap list goes back to the standings. */
int g_grid_pick = -2, g_lap_slot = -1;

static void lap_text(float t, char *out, size_t cap) {
    if (t > 0 && t < 36000.0f) {
        int m = (int)(t / 60.0f);
        snprintf(out, cap, "%d:%06.3f", m, t - (float)m * 60.0f);
    } else {
        str_copy(out, cap, "--:--.---");
    }
}

/* The pinned driver's lap table, in the standings' columns: its place at that lap ("-" past 104), its name, the three
   sector times ("m:ss.sss" two spaces apart, " " without them), its place in the class at that lap (the cars of its
   class that ran the lap ahead of it), the class, the lap's number, the lap's time ("--:--.---" without one) and the
   gap to its best lap ("+m:ss.sss"; "--:--.---" without a time or a best). The game also works out the lap's average
   speed (OfficialMeters of the GDB, over the time) but leaves it out of the row. The rows: its laps recorded, at most
   its laps done; none: the standings again. Sets *best when this lap is its best (the list's chosen row). */
static int lap_row(const RaceStanding *stand, int n, int me, int k, char *line, size_t cap, int *best) {
    const RaceStanding *s = &stand[me];
    const ResultsLap *laps, *l;
    char t[24], gap[24], sec[80], place[8], cplace[8];
    int nl = results_laps(g_lap_slot, &laps), j, cp = 1;
    if (nl > s->laps) nl = s->laps;
    if (k < 0 || k >= nl) return 0;
    l = &laps[k];
    for (j = 0; j < n; j++) {
        const ResultsLap *o;
        if (strcasecmp(stand[j].cls, s->cls) != 0) continue;
        if (results_laps(stand[j].ai < 0 ? 0 : ai_slot(stand[j].ai), &o) > k && o[k].place < l->place) cp++;
    }
    snprintf(place, sizeof(place), "%d", l->place);
    snprintf(cplace, sizeof(cplace), "%d", cp);
    if (l->place > 104) {
        str_copy(place, sizeof(place), "-");
        str_copy(cplace, sizeof(cplace), "-");
    }
    if (l->s1 > 0 && l->s2 > 0 && l->time > 0) {
        char a[24], b[24], c[24];
        lap_text(l->s1, a, sizeof(a));
        lap_text(l->s2 - l->s1, b, sizeof(b));
        lap_text(l->time - l->s2, c, sizeof(c));
        snprintf(sec, sizeof(sec), "%s  %s  %s", a, b, c);
    } else {
        str_copy(sec, sizeof(sec), " ");
    }
    lap_text(l->time, t, sizeof(t));
    str_copy(gap, sizeof(gap), "--:--.---");
    *best = 0;
    if (l->time > 0 && s->best > 0) {
        float d = l->time - s->best;
        int m;
        if (d < 0) d = 0;
        m = (int)(d / 60.0f);
        snprintf(gap, sizeof(gap), "+%d:%06.3f", m, d - (float)m * 60.0f);
        *best = d == 0;
    }
    snprintf(line, cap, "%s\t%s\t%s\t%s\t%s\t%d\t%s\t%s", place, s->name, sec, cplace, s->cls, k + 1, t, gap);
    return 1;
}

/* The standings' entry of the pinned driver, -1 when its car is gone or has no lap done (the pin then drops). */
static int lap_driver(const RaceStanding *stand, int n) {
    int i;
    for (i = 0; i < n; i++) {
        if ((stand[i].ai < 0 ? 0 : ai_slot(stand[i].ai)) == g_lap_slot) return stand[i].laps >= 1 ? i : -1;
    }
    return -1;
}

static void monitor_row(const RaceStanding *stand, int r, char *line, size_t cap) {
    static const char *const why[10] = {"DNF", "Engine", "Gearbox", "Clutch", "Suspension", "Brakes", "Accident", "Clutch",
                                        "Electronics", "Fuel"};
    const RaceStanding *s = &stand[r];
    int race = race_session_is_race(), total = race_laps_total(), green = race_green();
    char tim[24], gap[24], laps[24], name[40], team[24], cls[12];
    int k, cplace = 1, done = s->laps > 0 ? s->laps : 0, show = 0;
    str_copy(name, sizeof(name), s->name);
    str_copy(team, sizeof(team), s->team);
    str_copy(cls, sizeof(cls), s->cls);
    for (k = 0; k < r; k++) {
        if (strcasecmp(stand[k].cls, s->cls) == 0) cplace++;
    }
    /* The laps column: in a qualifying and a race "laps/limit" ("--" without one), the laps held to the limit only
       without No AI Control (spec_controle_ia 2.6); elsewhere the laps. */
    {
        int kind = race_session_kind(), limit = race_lap_limit();
        if (kind == 5 || kind == 7) {
            if (limit > 0 && done > limit && settings_value("No AI Control", 1.0f) < 0.5f) done = limit;
            if (limit > 0) snprintf(laps, sizeof(laps), "%d/%d", done, limit);
            else snprintf(laps, sizeof(laps), "%d/--", done);
        } else {
            snprintf(laps, sizeof(laps), "%d", done);
        }
    }
    (void)total;
    str_copy(tim, sizeof(tim), "--:--.---");
    if (race) {
        if (s->status == 1 && s->laps > 0 && s->finish_t > 0) {
            int h = (int)(s->finish_t / 3600.0f), m = (int)((s->finish_t - (float)h * 3600.0f) / 60.0f);
            float sec = s->finish_t - (float)h * 3600.0f - (float)m * 60.0f;
            snprintf(tim, sizeof(tim), "%d:%02d:%06.3f", h, m, sec < 0 ? 0 : sec);
        }
    } else if (s->best > 0 && s->best < 36000.0f) {
        int m = (int)(s->best / 60.0f);
        snprintf(tim, sizeof(tim), "%d:%06.3f", m, s->best - (float)m * 60.0f);
    }
    /* "DQ" and the reasons through the dictionary. */
    if (s->status == 3) str_copy(tim, sizeof(tim), lang_tr("DQ"));
    else if (race && s->status == 2) str_copy(tim, sizeof(tim), lang_tr(why[s->dnf_why > 0 && s->dnf_why < 10 ? s->dnf_why : 0]));
    str_copy(gap, sizeof(gap), "--:--.---");
    if (!race) {
        /* Best laps against the leader's. */
        if (s->status != 3 && s->best > 0 && stand[0].best > 0) {
            float d = s->best - stand[0].best;
            if (d < 0) d = -d;
            if (d == 0) {
                str_copy(gap, sizeof(gap), " 00:00.000");
            } else {
                int m = (int)(d / 60.0f);
                snprintf(gap, sizeof(gap), "+%02d:%06.3f", m, d - (float)m * 60.0f);
            }
        }
    } else if (s->status == 1) {
        show = 2;
    } else if (s->status == 0 && green && (s->laps_down > 0 || s->gap > 0)) {
        show = 1;
    }
    if (show && s->laps_down > 0) {
        snprintf(gap, sizeof(gap), "+%d %s", s->laps_down, s->laps_down == 1 ? "Lap" : "Laps");
    } else if (show && s->gap == 0) {
        str_copy(gap, sizeof(gap), " 00:00.000");
    } else if (show) {
        int m = (int)(s->gap / 60.0f);
        snprintf(gap, sizeof(gap), "+%02d:%06.3f", m, s->gap - (float)m * 60.0f);
    }
    snprintf(line, cap, "%d\t%s\t%s\t%d\t%s\t%s\t%s\t%s", r + 1, name, team, cplace, cls, laps, tim, gap);
}

int apps_monitor_line(int r, char *line, size_t cap) {
    RaceStanding stand[race_field_n()];
    int n = race_standings(stand, race_field_n());
    if (!line || cap < 1 || r < 0 || r >= n) return 0;
    monitor_row(stand, r, line, cap);
    return 1;
}

/* Emulator test only ("sessiontest"): a press on row r of the monitor's grid, and its row r as the list shows it (the
   standings, or the lap list of a driver). */
void apps_grid_press(int r) {
    Row row;
    memset(&row, 0, sizeof(row));
    row.id = g_lap_slot >= 0 ? 1000 + r : r;
    activate_row(LIST_RACEGRID, &row);
}

int apps_grid_line(int r, char *line, size_t cap) {
    if (g_lap_slot >= 0) {
        RaceStanding stand[race_field_n()];
        int n = race_standings(stand, race_field_n()), me = lap_driver(stand, n), best;
        if (me >= 0) return lap_row(stand, n, me, r, line, cap, &best);
        g_lap_slot = -1;
    }
    return apps_monitor_line(r, line, cap);
}

/* The rows of the vehicles' files: each car's line, its description and its price. */
static void rows_vehicle_files(char *text, size_t cap) {
    int i;
    for (i = 0; i < content_row_car_count(g_cat); i++) {
        const CatalogItem *c = content_row_car(g_cat, i);
        char price[24];
        Row *row;
        /* The game's line (class 55): the VEH's Description, a tab, the vehicle's price with a comma every three
           digits; the columns are Caption2's ("1 170"). */
        char desc[200], who[NET_NAME_MAX + 1];
        int used = mp_used(c, who, sizeof(who));
        money_text(c->base_price, price, sizeof(price));
        veh_description(c, desc, sizeof(desc));
        /* ~MP Used Cars: a car another driver has on the server, its driver's name in the price's place */
        snprintf(text, cap, "%s\t%s", desc, used ? who : price);
        row = push_row(text, ROW_LEAF, 0, i);
        if (row) {
            row->selected = (char)(i == g_cat->vehicle_pick);
            if (used) row->color = MP_USED_COLOR;
        }
    }
}

/* The rows of the vehicles shown, the selected one marked, the career's own ones too. */
static void rows_vehicles(const CatalogItem *car) {
    int i;
    for (i = 0; i < g_cat->visible_count; i++) {
        const CatalogItem *c = &g_cat->vehicles[g_cat->visible[i]];
        Row *row = push_row(c->label, ROW_LEAF, 0, i);
        if (row) {
            row->selected = (char)(c == car);
            row->owned = (char)(career_owned(&g_career, c->path) != 0);
        }
    }
}

/* One row per skin entry, its label; the current skin's row marked; no row without entries. */
static void rows_skins(const CatalogItem *car) {
    if (car) {
        const SkinEntry *e;
        int n, k;
        skin_follow(car);
        n = content_skins(car, &e);
        for (k = 0; k < n; k++) {
            Row *row = push_row(e[k].label, ROW_LEAF, 0, k);
            if (row) row->selected = (char)(strcasecmp(e[k].path, g_skin_entry) == 0);
        }
    }
}

/* The rows of the opponents' classes, each on or off, the picked one marked. */
static void rows_opponent_filter(void) {
    int i;
    ensure_classes();
    for (i = 0; i < g_opp_count; i++) {
        Row *row = push_row(g_opp_name[i], ROW_LEAF, 0, i);
        if (row) {
            row->owned = (char)g_opp_on[i];
            row->selected = (char)(i == g_opp_filter_pick);
        }
    }
}

/* The rows of the race's monitor: a car's laps when one is picked (g_lap_slot), else the standings. */
static void rows_race_grid(void) {
    RaceStanding stand[race_field_n()];
    int n = race_standings(stand, race_field_n()), r, race = race_session_is_race();
    if (g_lap_slot >= 0) {
        int me = lap_driver(stand, n), k, best;
        char line[192];
        for (k = 0; me >= 0 && lap_row(stand, n, me, k, line, sizeof(line), &best); k++) {
            Row *row = push_row(line, ROW_LEAF, 0, 1000 + k);
            if (row) row->selected = (char)best;
        }
        if (me >= 0) return;
        /* The car gone or without a lap done: the standings again. */
        g_lap_slot = -1;
    }
    for (r = 0; r < n; r++) {
        char line[192];
        Row *row;
        monitor_row(stand, r, line, sizeof(line));
        row = push_row(line, ROW_LEAF, 0, r);
        if (row) {
            row->selected = (char)(stand[r].ai == race_watched_ai());
            /* The grey icon: disqualified, or retired in a race. */
            row->icon = (char)(stand[r].status == 3 || (race && stand[r].status == 2));
        }
    }
}

/* The rows of the opponents' cars of the pool, the picked one marked. */
static void rows_opponent_cars(void) {
    int n;
    pool_fill();
    for (n = 0; g_cat && n < g_pool_count; n++) {
        const CatalogItem *c = &g_cat->vehicles[g_pool[n]];
        Row *row = push_row(c->label[0] ? c->label : c->stem, ROW_LEAF, 0, n);
        if (row) row->selected = (char)(n == g_opp_list_pick);
    }
}

/* Three columns (Caption2 "0 200 350"): FullSeasonName (else the name), the state, the entry fee. */
static void rows_seasons(char *text, size_t cap) {
    int i;
    static const char *const state[] = {"In Progress", "Available", "Locked", "Insufficient Funds", "Need A Vehicle: "};
    const Rfm *rfm = current_rfm();
    season_states_update();
    for (i = 0; rfm && i < rfm->season_count; i++) {
        const RfmSeason *s = &rfm->seasons[i];
        int st = g_season_state[i];
        char fee[48] = "";
        Row *row;
        if (s->entry_fee > 0 && (st == SEASON_FUNDS || st == SEASON_AVAILABLE)) {
            char money[24];
            money_text(s->entry_fee, money, sizeof(money));
            snprintf(fee, sizeof(fee), "%s %s", lang_tr("Entry Fee:"), money);
        }
        /* The state and "Entry Fee:" through the dictionary. */
        snprintf(text, cap, "%s\t%s%s\t%s", s->full_name[0] ? s->full_name : s->name, lang_tr(state[st]), st == SEASON_NEED ? s->vehicle_filter : "",
                 fee);
        row = push_row(text, season_pickable(i) ? ROW_LEAF : ROW_PLAIN, 0, i);
        if (row) {
            row->selected = (char)(i == g_season);
        }
    }
}

/* The rows of the cars the player owns for the season, the season's pick marked. */
static void rows_season_vehicles(void) {
    int k, pick = season_vehicle_pick();
    for (k = 0; k < g_season_car_count; k++) {
        const CatalogItem *c = g_owned_item[g_season_car_index[k]];
        Row *row = push_row(c->label, ROW_LEAF, 0, k);
        if (row) {
            row->selected = (char)(k == pick);
            row->owned = 1;
        }
    }
}

/* The helmets of HelmetsDir and the nationalities (the flags of OptionsFlags): the profile's is marked. */
static void rows_names(ListKind kind) {
    int which = kind == LIST_NATIONS, k, n = names_count(which);
    const char *now = settings_string(names_key(which), "");
    for (k = 0; k < n; k++) {
        Row *row = push_row(names_at(which, k), ROW_LEAF, 0, k);
        if (row) row->selected = (char)(strcasecmp(names_at(which, k), now) == 0);
    }
}

/* The rows of the track's statistics, one a line of their text. */
static void rows_track_stats(char *text, size_t cap) {
    const char *p = stats_text();
    while (p && *p) {
        const char *nl = strchr(p, '\n');
        size_t n = nl ? (size_t)(nl - p) : strlen(p);
        if (n >= cap) n = cap - 1;
        memcpy(text, p, n);
        text[n] = 0;
        push_row(text, ROW_PLAIN, 0, -1);
        p = nl ? nl + 1 : 0;
    }
}

/* APP_UNIQUE_DISPLAY_CAREERSTATS (no gizmo of the installed UI.OSC: for a mod's): the career's totals, a row each, its
   label, a tab and its value, then a row of a tab alone (spec_pages_osc 1.6). */
static void rows_career_stats(char *text, size_t cap) {
    char points[32];
    career_number(g_career.total_points, 0, points, sizeof(points));
    snprintf(text, cap, "%s\t%d", lang_tr("Experience (Laps):"), g_career.total_laps);
    push_row(text, ROW_PLAIN, 0, -1);
    snprintf(text, cap, "%s\t%d", lang_tr("Starts:"), g_career.total_races);
    push_row(text, ROW_PLAIN, 0, -1);
    snprintf(text, cap, "%s\t%.1f", lang_tr("Avg. Starting Position:"), g_career.avg_start);
    push_row(text, ROW_PLAIN, 0, -1);
    snprintf(text, cap, "%s\t%.1f", lang_tr("Avg. Finish Position:"), g_career.avg_finish);
    push_row(text, ROW_PLAIN, 0, -1);
    snprintf(text, cap, "%s\t%.1f", lang_tr("Avg. Race Length:"), g_career.avg_dist);
    push_row(text, ROW_PLAIN, 0, -1);
    snprintf(text, cap, "%s\t%.1f", lang_tr("Avg. Opponent Strength (%):"), g_career.avg_opp);
    push_row(text, ROW_PLAIN, 0, -1);
    snprintf(text, cap, "%s\t%d", lang_tr("Pole Positions:"), g_career.total_poles);
    push_row(text, ROW_PLAIN, 0, -1);
    snprintf(text, cap, "%s\t%s", lang_tr("Points:"), points);
    push_row(text, ROW_PLAIN, 0, -1);
    snprintf(text, cap, "%s\t%d", lang_tr("Wins:"), g_career.total_wins);
    push_row(text, ROW_PLAIN, 0, -1);
    snprintf(text, cap, "%s\t%d", lang_tr("World Championships:"), g_career.total_champ);
    push_row(text, ROW_PLAIN, 0, -1);
    push_row("\t", ROW_PLAIN, 0, -1);
}

/* APP_TEXTVALUE_DRIVERSTATS (no gizmo of the installed UI.OSC: for a mod's): a first row of a tab alone, then,
   when the talent block of the selected vehicle's Driver is found, "Driver:" and its name, then each key the
   block has, its label, a tab and its value as written. */
static void rows_driver_stats(char *text, size_t cap) {
    static const char *const labels[TALENT_INFO] = {"Nationality:", "Date Of Birth:", "Starts:", "Pole Positions:", "Wins:",
                                                    "Drivers Championships:"};
    const CatalogItem *car = content_selected_vehicle(g_cat);
    const char *driver = car ? content_field(car, "Driver") : "";
    const TalentQ *tb = talent_block(driver);
    int k;
    push_row("\t", ROW_PLAIN, 0, -1);
    if (tb) {
        snprintf(text, cap, "%s\t%s", lang_tr("Driver:"), driver);
        push_row(text, ROW_PLAIN, 0, -1);
        for (k = 0; k < TALENT_INFO; k++) {
            if (!(tb->has_info & (1u << k))) continue;
            snprintf(text, cap, "%s\t%s", lang_tr(labels[k]), tb->info[k]);
            push_row(text, ROW_PLAIN, 0, -1);
        }
    }
}

/* The description of the upgrade picked: a class package's, or a level's. */
static void rows_upgrade_description(const CatalogItem *car, const char *font, int width, char *text, size_t cap) {
    refresh_upgrades();
    if (g_upgrade_type == UP_PKG && g_upgrade_level >= 0 && g_upgrade_level < g_upgrades.class_count) {
        /* A class package: its price, the levels the car does not own yet (career_package_price), and the game's
           own description. */
        char price[24];
        size_t n = 0;
        int p = career_package_price(&g_career, deal_for(car), &g_upgrades, g_upgrade_level);
        text[0] = 0;
        money_text(p, price, sizeof(price));
        if (p != 0) n += (size_t)snprintf(text + n, cap - n, "Price: %s\n\n", price);
        if (n < cap)
            snprintf(text + n, cap - n, "Description: %s\n\n",
                     lang_tr("This is a standard class package which is used by AIs.  It is also used in multiplayer if the server has set fixed upgrades."));
        push_wrapped(font, text, width);
    } else if (g_upgrade_type >= 0 && g_upgrade_type < g_upgrades.type_count && g_upgrade_level >= 0 && g_upgrade_level < g_upgrades.types[g_upgrade_type].level_count) {
        /* "Price: <price>", an empty line, "Description: <text>", an empty line, "Prerequisite: ...", "Minimum
           Class: ...", each part only when the level has it; the prerequisite of an Incremental type's level above
           1 is the level below it. */
        const UpgradeType *ty = &g_upgrades.types[g_upgrade_type];
        const UpgradeLevel *lv = &ty->levels[g_upgrade_level];
        const char *pre = ty->incremental && g_upgrade_level > 1 ? ty->levels[g_upgrade_level - 1].name : "";
        char price[24];
        size_t n = 0;
        text[0] = 0;
        money_text(lv->price, price, sizeof(price));
        /* "Price:" whenever the level has one (a price not 0: Shift Street's -1 too). */
        if (lv->price != 0) n += (size_t)snprintf(text + n, cap - n, "Price: %s\n\n", price);
        if (lv->description[0]) n += (size_t)snprintf(text + n, cap - n, "Description: %s\n\n", lv->description);
        if (pre[0] && n < cap) n += (size_t)snprintf(text + n, cap - n, "Prerequisite: %s\n\n", pre);
        if (lv->min_class[0] && n < cap) snprintf(text + n, cap - n, "Minimum Class: %s\n\n", lv->min_class);
        push_wrapped(font, text, width);
    }
}

/* The current entry: "Painted by: " and its painter, then each free line of its .txt; the description is not
   repeated. */
static void rows_skin_description(const CatalogItem *car, const char *font, int width, char *text, size_t cap) {
    if (car) {
        const SkinEntry *e;
        int n, k;
        skin_follow(car);
        n = content_skins(car, &e);
        for (k = 0; k < n; k++) {
            if (strcasecmp(e[k].path, g_skin_entry) != 0) continue;
            snprintf(text, cap, "%s%s\n%s", lang_tr("Painted by: "), e[k].painter, e[k].lines);
            push_wrapped(font, text, width);
            break;
        }
    }
}

/* The game's 133 commands under the names its page shows (spec_menus_seance_options 6.3, spec_commandes 1.1):
   name, tab, binding. */
static void rows_controls(char *text, size_t cap) {
    int i;
    for (i = 0; i < controls_rows(); i++) {
        Row *row;
        controls_row_text(i, text, cap);
        row = push_row(text, ROW_LEAF, 0, i);
        if (row) row->selected = (char)(i == g_control_pick);
    }
}

/* The rows of the replay files, without their extension, the picked one marked. */
static void rows_replay_files(void) {
    int i;
    if (!g_rp_listed) replay_files_refresh();
    for (i = 0; i < g_rp_count; i++) {
        char name[192], *dot;
        Row *row;
        str_copy(name, sizeof(name), replay_file_name(i));
        dot = strrchr(name, '.');
        if (dot) *dot = 0;
        row = push_row(name, ROW_LEAF, 0, i);
        if (row) row->selected = (char)(i == g_rp_pick);
    }
}

/* The server list (spec_multijoueur 3.2): the LAN search's answers, the Internet list's and the servers added by
   address, as they come, sorted again when the update is over: game name, circuit, players, ping. A row picked
   before a new sort is let go (its place is another server's). */
static void rows_mp_games(char *text, size_t cap) {
    int i;
    static int gen;
    if (gen != net_list_generation()) gen = net_list_generation(), g_mp_pick = -1;
    for (i = 0; i < net_list_count(); i++) {
        NetServerInfo si;
        char addr[64], series[96];
        int ping = 0;
        Row *row;
        if (!net_list_entry(i, &si, addr, sizeof(addr), &ping)) continue;
        /* The list's columns: the name, then (from the second stop) the series, the circuit, the players, the ping.
           The name alone, as the game's (docs/MULTIPLAYER.md, "The server list: the name alone"): how a row is
           reached and a server of another version (its join refused, "Incompatible game versions.") go to the log
           only; this machine's own server is not listed. The series by its name as the game's list draws it. */
        apps_mp_series_name(si.rfm, series, sizeof(series));
        snprintf(text, cap, "%s\t\t%s\t%s\t%d/%d\t%d", si.name, series, si.track, si.players, si.max_players, ping);
        row = push_row(text, ROW_LEAF, 0, i);
        if (row) row->selected = (char)(i == g_mp_pick);
    }
}

/* Edit Grid's panes: each car's current driver's name; a car gone from the field leaves its pane. */
static void rows_qualifying_pane(ListKind kind, char *text, size_t cap) {
    int i;
    int pane = kind == LIST_QUAL_RIGHT, k;
    for (i = 0, k = 0; i < QUAL_N && g_qual[pane][i] != -2; i++) {
        int c = g_qual[pane][i];
        char team[8], cls[8];
        if (c >= 0 && !ai_present(c)) continue;
        g_qual[pane][k++] = c;
        if (c < 0) apps_driver(text, cap, team, sizeof(team), cls, sizeof(cls));
        else ai_driver(c, text, cap, team, sizeof(team), cls, sizeof(cls));
        push_row(text, ROW_LEAF, 0, k - 1);
    }
    if (k < QUAL_N) g_qual[pane][k] = -2;
}

static void build_rows(ListKind kind, int all, const char *font, int width) {
    char text[1536];
    const CatalogItem *car = content_selected_vehicle(g_cat);
    int i;
    rows_reset();
    switch (kind) {
    case LIST_SERIES:
        for (i = 0; i < g_rfms.count; i++) {
            Row *row = push_row(g_rfms.items[i].name, ROW_LEAF, 0, i);
            if (row) row->selected = (char)(i == g_rfm);
        }
        break;
    case LIST_VEHICLE_TREE:
        build_vehicle_tree(all);
        break;
    case LIST_VEHICLE_FILES:
        rows_vehicle_files(text, sizeof(text));
        break;
    case LIST_VEHICLES:
        rows_vehicles(car);
        break;
    case LIST_TEAMS:
        for (i = 0; i < g_cat->row_count; i++) {
            if (g_cat->rows[i].team_first >= 0) {
                Row *row = push_row(g_cat->rows[i].text, ROW_LEAF, 0, i);
                if (row) row->selected = (char)(i == g_cat->row_pick);
            }
        }
        break;
    case LIST_UPGRADES:
        build_upgrades(all);
        break;
    case LIST_TRACKS:
        for (i = 0; i < g_cat->visible_track_count; i++) {
            Row *row = push_row(g_cat->tracks[g_cat->visible_tracks[i]].label, ROW_LEAF, 0, i);
            if (row) row->selected = (char)(i == g_cat->track_pick);
        }
        break;
    case LIST_TRACK_TREE:
        build_track_tree(all);
        break;
    case LIST_SKINS:
        rows_skins(car);
        break;
    case LIST_OPP_FILTER:
        rows_opponent_filter();
        break;
    case LIST_RACEGRID:
        rows_race_grid();
        break;
    case LIST_STANDINGS: {
        /* "Name\tTeam\tPoints", not a list to pick from (row id -3); the row icons' fonts are not installed. */
        int n;
        for (n = 0; n < g_stand_n; n++) push_row(g_stand_rows[n], ROW_PLAIN, 0, -3);
        break;
    }
    case LIST_OPP_CARS:
        rows_opponent_cars();
        break;
    case LIST_SEASONS:
        rows_seasons(text, sizeof(text));
        break;
    case LIST_SEASON_VEHICLES:
        rows_season_vehicles();
        break;
    case LIST_HELMETS:
    case LIST_NATIONS:
        rows_names(kind);
        break;
    case LIST_TRACKSTATS:
        rows_track_stats(text, sizeof(text));
        break;
    case LIST_CAREER_STATS:
        rows_career_stats(text, sizeof(text));
        break;
    case LIST_DRIVER_STATS:
        rows_driver_stats(text, sizeof(text));
        break;
    case LIST_DESC_RFM:
        expand_template("rfm.uit", 0, 0, text, sizeof(text));
        push_wrapped(font, text, width);
        break;
    case LIST_DESC_VEHICLE:
        break;
    case LIST_DESC_TRACK:
        expand_template("track.uit", content_selected_track(g_cat), 1, text, sizeof(text));
        push_wrapped(font, text, width);
        break;
    case LIST_DESC_UPGRADE:
        rows_upgrade_description(car, font, width, text, sizeof(text));
        break;
    case LIST_DESC_SKIN:
        rows_skin_description(car, font, width, text, sizeof(text));
        break;
    case LIST_CONTROLS:
        rows_controls(text, sizeof(text));
        break;
    case LIST_REPLAY_FILES:
        rows_replay_files();
        break;
    case LIST_DESC_REPLAY:
        if (replay_describe(text, sizeof(text))) push_wrapped(font, text, width);
        break;
    case LIST_MP_GAMES:
        rows_mp_games(text, sizeof(text));
        break;
    case LIST_QUAL_LEFT:
    case LIST_QUAL_RIGHT:
        rows_qualifying_pane(kind, text, sizeof(text));
        break;
    case LIST_MP_BOOKMARKS:
        /* The favourites: their names; one picked is asked for its information and comes into the server list. */
        for (i = 0; i < net_bookmark_count(); i++) {
            Row *row = push_row(net_bookmark_name(i), ROW_LEAF, 0, i);
            if (row) row->selected = (char)(i == g_mp_book);
        }
        break;
    case LIST_CHAT:
        for (i = 0; i < g_chat_count; i++) chat_wrap(font, width, g_chat[i].text, g_chat[i].color);
        for (i = 0; i < g_row_count; i++) g_rows[i].selected = (char)(g_chat_pick < 0 ? i == g_row_count - 1 : i == g_chat_pick);
        break;
    case LIST_SETUP_FOLDERS:
        /* UserData/<player>/Settings/<folder> (spec_garage_moniteur 5.2, 6.1). */
        for (i = 0; i < garage_folder_count(); i++) {
            Row *row = push_row(garage_folder_text(i), ROW_LEAF, 0, i);
            if (row) row->selected = (char)(i == garage_folder_picked());
        }
        break;
    case LIST_SETUP_FILES:
        for (i = 0; i < garage_file_count(); i++) {
            Row *row = push_row(garage_file_row(i), ROW_LEAF, 0, i);
            if (row) row->selected = (char)(i == garage_file_picked());
        }
        break;
    default:
        break;
    }
}

static void build_vehicle_desc(const char *tpl, const char *font, int width) {
    char text[1536];
    const CatalogItem *car = content_selected_vehicle(g_cat);
    rows_reset();
    expand_template(tpl, car, 0, text, sizeof(text));
    if (car && g_career.experience < car->unlock_experience && !career_owned(&g_career, car->path)) {
        size_t n = strlen(text);
        snprintf(text + n, sizeof(text) - n, "\nAdditional experience points needed: %d", car->unlock_experience - g_career.experience);
    }
    push_wrapped(font, text, width);
}

/* ---- list geometry ---- */

static void corner_rect(const Attribute *a, int i, int gx, int gy, int gh, int *x, int *y, int *w, int *h) {
    *x = gx + a->offsets[i][0];
    *y = gy + a->offsets[i][1];
    *w = a->offsets[i + 1][0] - a->offsets[i][0];
    *h = a->offsets[i + 1][1] - a->offsets[i][1];
    if (*y + *h > gy + gh) {
        *h = gy + gh - *y;
    }
}

/* The class draws as a scroll box (Generic_ScrollBox and its classes: the thumb is frame 5 between Offset_Pair 6 and 7,
   the items' frames 6 and up) rather than as a select box (Generic_SelectBox and its classes, the thumb is frame 3
   under Offset_Pair 0, frame 4 under the chosen and hovered lines). Read from the factories' tables
   (spec_interface_restante 6, which counted the track tree among the select boxes: its table draws as a scroll box, as
   the vehicle and upgrade trees and the opponents' filter). */
static int scroll_family(const char *kind) {
    static const char *const names[] = {"APP_SELBOX_VEHICLETREELIST", "APP_SELBOX_VEHICLETREELIST_MP", "APP_SELBOX_UPGRADETREELIST",
                                        "APP_SELBOX_UPGRADETREELIST_MP", "APP_SELBOX_TRACKTREELIST", "APP_SELBOX_OPPONENTFILTER",
                                        "AGN_UNIQUE_SELBOX_FILTER_SCROLL_BOX"};
    size_t i;
    if (strncasecmp(kind, "APP_UNIQUE_SCROLLBOX_", 21) == 0) return 1;
    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (strcasecmp(kind, names[i]) == 0) return 1;
    }
    return 0;
}

void list_geom(const Gizmo *g, const Attribute *a, int w, int h, ListGeom *o) {
    int scroll = scroll_family(g->kind);
    memset(o, 0, sizeof(*o));
    o->tx = g->x + 4;
    o->ty = g->y + 4;
    o->tw = w - 8;
    o->th = h - 8;
    o->row_h = 16;
    if (a && scroll && a->offset_count >= 8) {
        corner_rect(a, 0, g->x, g->y, h, &o->ux, &o->uy, &o->uw, &o->uh);
        corner_rect(a, 2, g->x, g->y, h, &o->dx, &o->dy, &o->dw, &o->dh);
        corner_rect(a, 4, g->x, g->y, h, &o->tx, &o->ty, &o->tw, &o->th);
        corner_rect(a, 6, g->x, g->y, h, &o->bx, &o->by, &o->bw, &o->bh);
        o->tree = a->frame_count >= 14;
        o->thumb = 5;
        o->has_bar = 1;
        o->row_h = o->tree ? 19 : 16;
    } else if (a && !scroll && a->offset_count >= 4) {
        corner_rect(a, 0, g->x, g->y, h, &o->bx, &o->by, &o->bw, &o->bh);
        corner_rect(a, 2, g->x, g->y, h, &o->tx, &o->ty, &o->tw, &o->th);
        o->ux = o->bx;
        o->uy = g->y + 3;
        o->uw = o->bw;
        o->uh = o->by - o->uy;
        o->dx = o->bx;
        o->dy = o->by + o->bh;
        o->dw = o->bw;
        o->dh = g->y + h - 3 - o->dy;
        o->thumb = 3;
        o->has_bar = 1;
        o->g_y = g->y;
        o->g_h = h;
    }
    /* APP_Unique_Display_TrackStats is a select box too: its lines are added by the select box's own method; the real
       game's statistics show lines 14 units apart (a capture of the real game). */
    if (!scroll && (strncasecmp(g->kind, "APP_SELBOX_", 11) == 0 || strncasecmp(g->kind, "APP_UNIQUE_SELBOX_", 18) == 0 ||
                    strcasecmp(g->kind, "APP_UNIQUE_DISPLAY_TRACKSTATS") == 0)) {
        /* A select box's line: the height of "Ttgjz" measured in its first font at the font's Scale (the cell less 2,
           truncated) plus the line spacing, the first number of Caption3 (read when a line is added; 0 by the
           constructor). 14 for 12fonttest: the real game's vehicle list shows 9 lines where 16 gave 8 (a capture of the
           real game). */
        int lh = (int)ui_text_height(ui_attr_font(a, 0)) + atoi(g->caption3);
        o->row_h = lh > 0 ? lh : 1;
    }
}

const Attribute *attr_of(const Gizmo *g) {
    return g_apps_menu ? menu_gizmo_attribute(g_apps_menu, g) : 0;
}

int visible_rows(const ListGeom *geom) {
    int n = geom->th / geom->row_h;
    return n < 1 ? 1 : n;
}

void prepare_rows(ListKind kind, const Gizmo *g, const ListGeom *geom, int all) {
    const char *font = ui_attr_font(attr_of(g), 0);
    int width = geom->tw - 4;
    if (kind == LIST_DESC_VEHICLE) {
        build_vehicle_desc(g->caption[0] ? g->caption : "vehicle.uit", font, width);
    } else {
        build_rows(kind, all, font, width);
    }
}

/* The vehicle and upgrade trees are no select boxes in the game but scroll boxes (their own classes on a scroll box,
   spec_pc_video 9.8.11): their place is in units of the menus' space, from 0 to the rows' height less the box's. The
   game's mouse moves them so (box_pointer); the finger (port choice ~Touch Gestures, the Vita) keeps whole lines. */
int scroll_box(ListKind kind) {
    return (kind == LIST_VEHICLE_TREE || kind == LIST_UPGRADES) && !port_on(PORT_TOUCH_GESTURES);
}

int box_most(const ListGeom *geom) {
    int most = g_row_count * geom->row_h - geom->th;
    return most > 0 ? most : 0;
}

int box_pos(ListKind kind, const ListGeom *geom) {
    return g_scroll[kind] * geom->row_h + g_scroll_u[kind];
}

void box_set(ListKind kind, const ListGeom *geom, int pos) {
    int most = box_most(geom);
    if (pos > most) pos = most;
    if (pos < 0) pos = 0;
    g_scroll[kind] = pos / geom->row_h;
    g_scroll_u[kind] = pos % geom->row_h;
}

void clamp_scroll(ListKind kind, const ListGeom *geom) {
    int max = g_row_count - visible_rows(geom);
    if (scroll_box(kind)) {
        box_set(kind, geom, box_pos(kind, geom));
        return;
    }
    g_scroll_u[kind] = 0;
    if (g_scroll[kind] > max) g_scroll[kind] = max;
    if (g_scroll[kind] < 0) g_scroll[kind] = 0;
}

static void ensure_selected_visible(ListKind kind, const ListGeom *geom) {
    int i;
    int visible = visible_rows(geom);
    for (i = 0; i < g_row_count; i++) {
        if (g_rows[i].selected) {
            if (i < g_scroll[kind]) g_scroll[kind] = i;
            if (i >= g_scroll[kind] + visible) g_scroll[kind] = i - visible + 1;
            break;
        }
    }
    clamp_scroll(kind, geom);
}

/* The thumb of a list's bar as drawn: its top (ty) and height (th), and its travel (returned): the bar's height less the
   thumb's, the thumb at travel x first line shown / most lines scrolled. */
int list_thumb(ListKind kind, const ListGeom *geom, const Attribute *a, int visible, int *ty, int *th) {
    const FrameInfo *thumb = a && geom->thumb < a->frame_count ? &a->frames[geom->thumb] : 0;
    int range;
    *th = thumb ? thumb->h : 20;
    range = geom->bh - *th;
    if (scroll_box(kind)) {
        /* A scroll box: its place over its most, times the travel (drawn at the nearest unit). */
        int most = box_most(geom);
        *ty = geom->by + (range > 0 && most > 0 ? (int)((float)box_pos(kind, geom) / (float)most * (float)range + 0.5f) : 0);
        return range;
    }
    /* A select box (spec_pc_video 9.8.3, spec_interface_restante 6): first line / most x travel, + 0.5 truncated, the
       thumb kept within the widget's rectangle [top; bottom - its height]. */
    *ty = geom->by + (range > 0 && g_row_count > visible ? (int)((float)g_scroll[kind] / (float)(g_row_count - visible) * (float)range + 0.5f) : 0);
    if (geom->g_h > 0) {
        if (*ty > geom->g_y + geom->g_h - *th) *ty = geom->g_y + geom->g_h - *th;
        if (*ty < geom->g_y) *ty = geom->g_y;
    }
    return range;
}

void draw_list(ListKind kind, const Gizmo *g, int w, int h, int hover_y) {
    const Attribute *a = attr_of(g);
    ListGeom geom;
    int visible, i;
    const char *f_normal = ui_attr_font(a, 0);
    const char *f_hover;
    const char *f_selected;
    int columns;
    list_geom(g, a, w, h, &geom);
    /* A select box's line: the chosen one in Font2, the one under the pointer in Font3, the others in their own font
       when their filler gave one, else Font1, in their own colour when it gave one (none of the single-player lists
       does: every line their fillers add has no colour). The trees keep the port's fonts. */
    f_selected = ui_attr_font(a, geom.tree ? 0 : 1);
    f_hover = ui_attr_font(a, geom.tree ? 1 : 2);
    if (a && a->frame_count) {
        ui_attr_frame(a, 0, g->x, g->y);
    }
    prepare_rows(kind, g, &geom, 0);
    if (g_refill[kind]) {
        g_refill[kind] = 0;
        ensure_selected_visible(kind, &geom);
    }
    clamp_scroll(kind, &geom);
    visible = visible_rows(&geom);
    {
        int first;
        columns = !geom.tree && sscanf(g->caption2, "%d", &first) == 1;
    }
    ui_clip(geom.tx, geom.ty, geom.tw, geom.th);
    for (i = 0; i < visible + (g_scroll_u[kind] ? 1 : 0) && g_scroll[kind] + i < g_row_count; i++) {
        const Row *row = &g_rows[g_scroll[kind] + i];
        int y = geom.ty + i * geom.row_h - g_scroll_u[kind];
        int indent = row->depth * TREE_INDENT;
        int text_x = geom.tx + 2 + indent;
        int hover = hover_y >= y && hover_y < y + geom.row_h && row->type != ROW_PLAIN;
        const char *font = row->type == ROW_PLAIN ? f_normal : row->selected ? f_selected : hover ? f_hover : f_normal;
        unsigned color = 0;
        if (geom.tree && a) {
            int frame;
            if (row->type == ROW_FOLDER) {
                frame = row->open ? (hover ? 13 : 12) : (hover ? 11 : 10);
            } else if (kind == LIST_OPP_FILTER) {
                /* scroll_small_filters: 6 / 7 a green tick (class ticked), 12 / 13 a cross (not ticked), the second of
                   each for the row picked (read from the images, M). */
                frame = row->owned ? (row->selected ? 7 : 6) : (row->selected ? 13 : 12);
            } else {
                frame = row->owned ? (row->selected ? 9 : 8) : (row->selected ? 7 : 6);
            }
            ui_attr_frame(a, frame, geom.tx - 2 + indent, y);
            text_x = geom.tx + 22 + indent;
        } else {
            /* A select box's frame 4, when its set has one, under the chosen line and under the line under the pointer,
               at the text's left (Offset_Pair 2.x), centred on the line; without it only the fonts tell them apart
               (Font3 chosen, Font2 under the pointer). */
            if ((row->selected || hover) && row->type != ROW_PLAIN && a && a->frame_count > 4 && !scroll_family(g->kind)) {
                ui_attr_frame(a, 4, geom.tx, y + (geom.row_h - a->frames[4].h) / 2);
            }
        }
        if (row->color && !row->selected && !hover) color = row->color;
        if (row->icon) {
            /* Drawn when the image is installed (it is not in the player's copy of the game). */
            ui_surface("FTIM14GreyOutlined.bmp", geom.tx, y, geom.row_h, geom.row_h);
        }
        /* A line of a select box whose Caption2 gives columns goes to them even without a tab: its text is the first
           column's ("Circuit: Brianza_JR" at the first offset, 10, in the real game's statistics). */
        if (strchr(ROW_TEXT(row), '\t') || columns) {
            /* Caption2 is the column offsets from the list's left edge. Two offsets or eight, same path. */
            char col[8][48];
            int offs[8] = {4, 80, 0, 0, 0, 0, 0, 0};
            int nc, k, ntxt = 0;
            const char *p = ROW_TEXT(row);
            while (ntxt < 8) {
                const char *tab = strchr(p, '\t');
                size_t len = tab ? (size_t)(tab - p) : strlen(p);
                if (len > 47) len = 47;
                memcpy(col[ntxt], p, len);
                col[ntxt][len] = 0;
                ntxt++;
                if (!tab) break;
                p = tab + 1;
            }
            nc = sscanf(g->caption2, "%d %d %d %d %d %d %d %d", &offs[0], &offs[1], &offs[2], &offs[3], &offs[4], &offs[5],
                        &offs[6], &offs[7]);
            if (nc < 1) {
                offs[0] = 4;
                nc = 1;
            }
            /* Each column from the lines' left edge (Offset_Pair 2.x) plus its offset plus one unit: where the real
               game puts "Academy Racer #04" and "18,500" of the vehicle list ("1 170"; a capture of the real game, M on
               the unit). */
            for (k = 0; k < ntxt; k++) {
                float x = (float)(geom.tx + (k < nc ? offs[k] : offs[nc - 1]) + 1);
                ui_text(font, x, (float)y + ((float)geom.row_h - ui_font_height(font)) * 0.5f, color, col[k]);
            }
            continue;
        }
        ui_text_box(font, text_x, y, geom.tx + geom.tw - text_x, geom.row_h, 'l', color, ROW_TEXT(row));
    }
    ui_unclip();
    if (geom.has_bar && a && (scroll_box(kind) ? box_most(&geom) > 0 : g_row_count > visible)) {
        const FrameInfo *thumb = geom.thumb < a->frame_count ? &a->frames[geom.thumb] : 0;
        int th, ty;
        list_thumb(kind, &geom, a, visible, &ty, &th);
        if (thumb) {
            ui_surface(thumb->surface, geom.bx, ty, thumb->w, thumb->h);
        }
    }
}

/* A row of the vehicles' tree: a folder opened or closed, or a team picked (~MP Used Cars: its first car free). */
static void pick_vehicle_tree_row(const Row *row) {
    if (row->type == ROW_FOLDER) {
        tree_open()[row->id] = (unsigned char)!tree_open()[row->id];
    } else {
        /* ~MP Used Cars: a team's first car another driver's, its first free one; all of them, refused */
        int pick = mp_used_free(row->id);
        if (pick < 0) {
            char who[NET_NAME_MAX + 1] = "";
            int first, end;
            if (content_team_range(g_cat, row->id, &first, &end) && first < end) mp_used(&g_cat->vehicles[g_cat->visible[first]], who, sizeof(who));
            mp_used_message(who);
            apps_log("mpused: a team whose every car is in use: refused");
            return;
        }
        g_cat->row_pick = row->id;
        g_cat->vehicle_pick = pick;
        g_scroll[LIST_VEHICLE_FILES] = 0;
        open_ancestors(row->id);
        remember_vehicle();
        auto_opponents();
    }
}

/* A row of the vehicles' files: the car picked, unless another driver has it on the server (~MP Used Cars). */
static void pick_vehicle_file_row(const Row *row) {
    char who[NET_NAME_MAX + 1];
    if (mp_used(content_row_car(g_cat, row->id), who, sizeof(who))) {
        /* ~MP Used Cars: another driver's on the server, refused before the track loads */
        char line[160];
        mp_used_message(who);
        snprintf(line, sizeof(line), "mpused: the car of row %d refused (in use by %s)", row->id, who);
        apps_log(line);
        return;
    }
    g_cat->vehicle_pick = row->id;
    remember_vehicle();
    auto_opponents();
}

/* A row of the upgrades: the class packages opened or one picked, a type opened or closed, or a level picked. */
static void pick_upgrade_row(const Row *row) {
    if (row->id == UP_ROW_PKG) {
        g_up_pkg_open = (unsigned char)!g_up_pkg_open;
    } else if (row->id > UP_ROW_PKG) {
        /* A class package: the showroom shows each type at the class's level. */
        int t;
        g_upgrade_type = UP_PKG;
        g_upgrade_level = row->id - UP_ROW_PKG - 1;
        for (t = 0; t < g_upgrades.type_count && t < UPG_TYPES; t++) g_up_prev[t] = upgrades_class_level(&g_upgrades, g_upgrade_level, g_upgrades.types[t].name);
        g_scroll[LIST_DESC_UPGRADE] = 0;
    } else if (row->type == ROW_FOLDER) {
        int t = row->id / UPG_LEVELS;
        g_up_open[t] = (unsigned char)!g_up_open[t];
    } else {
        g_upgrade_type = row->id / UPG_LEVELS;
        g_upgrade_level = row->id % UPG_LEVELS;
        g_up_open[g_upgrade_type] = 1;
        /* The showroom shows the type at the level picked, the other types as they were. */
        g_up_prev[g_upgrade_type] = g_upgrade_level;
        g_scroll[LIST_DESC_UPGRADE] = 0;
    }
}

/* A row of the season's cars: the car selected. */
static void pick_season_vehicle_row(const Row *row) {
    season_vehicles_update();
    if (row->id >= 0 && row->id < g_season_car_count) {
        const CatalogItem *c = g_owned_item[g_season_car_index[row->id]];
        if (content_select_vehicle(g_cat, c->path)) {
            open_ancestors(g_cat->row_pick);
            remember_vehicle();
        }
    }
}

/* A click ticks or unticks the class; the filter is written with the career. */
static void pick_opponent_filter_row(const Row *row) {
    ensure_classes();
    if (row->id >= 0 && row->id < g_opp_count) {
        g_opp_on[row->id] = (unsigned char)!g_opp_on[row->id];
        g_opp_filter_pick = row->id;
        classes_to_filter();
    }
}

/* A row of the race's monitor: back to the standings from a car's laps; a car watched, its laps shown when picked
   again. */
static void pick_race_grid_row(const Row *row) {
    if (g_lap_slot >= 0 || row->id >= 1000) {
        g_lap_slot = -1;
    } else {
        RaceStanding stand[race_field_n()];
        int n = race_standings(stand, race_field_n()), who = row->id < n ? stand[row->id].ai : -2;
        if (who == g_grid_pick && who != -2) {
            g_lap_slot = who < 0 ? 0 : ai_slot(who);
        } else {
            g_grid_pick = who;
            race_watch_row(row->id);
        }
    }
}

/* A double click (the system's 500 ms) moves the driver to the end of the other pane. */
static void pick_qualifying_row(ListKind kind, const Row *row) {
    int pane = kind == LIST_QUAL_RIGHT;
    long long now = (long long)thread_now_us();
    if (g_qual_click_pane == pane && g_qual_click_row == row->id && now - g_qual_click_t <= 500000) {
        qual_move(pane, row->id);
        g_qual_click_row = -1;
    } else {
        g_qual_click_pane = pane;
        g_qual_click_row = row->id;
        g_qual_click_t = now;
    }
}

void activate_row(ListKind kind, const Row *row) {
    /* The message line is cleared before the row's action, which may write its own. */
    g_msg[0] = 0;
    switch (kind) {
    case LIST_SERIES:
        if (row->id != g_rfm) {
            open_mod(row->id);
            save_choice();
        }
        break;
    case LIST_VEHICLE_TREE:
        pick_vehicle_tree_row(row);
        break;
    case LIST_VEHICLE_FILES:
        pick_vehicle_file_row(row);
        break;
    case LIST_VEHICLES:
        content_select_vehicle(g_cat, g_cat->vehicles[g_cat->visible[row->id]].path);
        open_ancestors(g_cat->row_pick);
        remember_vehicle();
        break;
    case LIST_TEAMS:
        g_cat->row_pick = row->id;
        g_cat->vehicle_pick = 0;
        remember_vehicle();
        break;
    case LIST_UPGRADES:
        pick_upgrade_row(row);
        break;
    case LIST_TRACKS:
        g_cat->track_pick = row->id;
        g_scroll[LIST_DESC_TRACK] = 0;
        open_track_ancestors();
        break;
    case LIST_TRACK_TREE:
        if (row->type == ROW_FOLDER) {
            track_open()[row->id] = (unsigned char)!track_open()[row->id];
        } else {
            g_cat->track_pick = g_cat->track_rows[row->id].team_first;
            g_scroll[LIST_DESC_TRACK] = 0;
            open_track_ancestors();
        }
        break;
    case LIST_SEASONS:
        if (season_pickable(row->id)) {
            g_season = row->id;
            champ_opponents_bounds();
        }
        break;
    case LIST_SEASON_VEHICLES:
        pick_season_vehicle_row(row);
        break;
    case LIST_HELMETS:
    case LIST_NATIONS: {
        int which = kind == LIST_NATIONS;
        if (row->id >= 0 && row->id < names_count(which)) settings_set_string(names_key(which), names_at(which, row->id));
        break;
    }
    case LIST_SKINS:
        skin_pick(row->id);
        break;
    case LIST_OPP_FILTER:
        pick_opponent_filter_row(row);
        break;
    case LIST_OPP_CARS:
        g_opp_list_pick = row->id;
        break;
    case LIST_RACEGRID:
        pick_race_grid_row(row);
        break;
    case LIST_CONTROLS:
        /* A press on a row waits for the input in POPUP_CONTROL_SET; the d-pad only selects. */
        g_control_pick = row->id;
        if (!g_list_moving) {
            controls_capture_row(row->id);
            g_control_popup = nav_open("POPUP_CONTROL_SET");
        }
        break;
    case LIST_REPLAY_FILES:
        g_rp_pick = row->id;
        g_rp_info_ok = -1;
        g_scroll[LIST_DESC_REPLAY] = 0;
        break;
    case LIST_SETUP_FOLDERS:
        garage_pick_folder(row->id);
        g_scroll[LIST_SETUP_FILES] = 0;
        break;
    case LIST_SETUP_FILES:
        garage_pick_file(row->id);
        break;
    case LIST_CHAT:
        g_chat_pick = row->id;
        break;
    case LIST_MP_GAMES:
        g_mp_pick = row->id;
        /* protocol 19: its cars in use asked (a server with Unique Vehicle Check) */
        net_used_ask(row->id);
        break;
    case LIST_MP_BOOKMARKS:
        g_mp_book = row->id;
        net_bookmark_query(row->id);
        break;
    case LIST_QUAL_LEFT:
    case LIST_QUAL_RIGHT:
        pick_qualifying_row(kind, row);
        break;
    default:
        return;
    }
}

int list_click(ListKind kind, const Gizmo *g, int w, int h, int x, int y) {
    ListGeom geom;
    int visible;
    list_geom(g, attr_of(g), w, h, &geom);
    prepare_rows(kind, g, &geom, 0);
    visible = visible_rows(&geom);
    if (geom.has_bar && point_in_rect(x, y, geom.ux, geom.uy, geom.uw, geom.uh)) {
        g_scroll[kind]--;
    } else if (geom.has_bar && point_in_rect(x, y, geom.dx, geom.dy, geom.dw, geom.dh)) {
        g_scroll[kind]++;
    } else if (geom.has_bar && point_in_rect(x, y, geom.bx - 2, geom.by, geom.bw + 4, geom.bh)) {
        g_scroll[kind] = (g_row_count - visible) * (y - geom.by) / (geom.bh > 1 ? geom.bh : 1);
    } else if (point_in_rect(x, y, geom.tx, geom.ty, geom.tw, geom.th)) {
        int index = (g_scroll[kind] * geom.row_h + g_scroll_u[kind] + y - geom.ty) / geom.row_h;
        if (index >= 0 && index < g_row_count && g_rows[index].type != ROW_PLAIN) {
            activate_row(kind, &g_rows[index]);
        }
    }
    clamp_scroll(kind, &geom);
    return 1;
}

/* The right button on a widget (spec_interface_restante 2): the session's grid (APP_UNIQUE_SELBOX_RACEGRID and its
   kinds) shows the lap by lap table of the driver of the row under the pointer, a second right press goes back to the
   standings; the profile's name at the top of the MAIN layer (APP_TEXTVALUE_PROFILENAME) turns the player file's
   Display Driver Stats over (the menus' showrooms hide their car while it is 1); any other widget: nothing. 1 when the
   class answers it (the game then plays the widget's click sound). */
int apps_right_press(const Gizmo *g, int w, int h, int x, int y) {
    ListKind kind = list_kind(g->kind);
    ListGeom geom;
    if (str_eq(g->kind, "APP_BUTTON_RF_TIMELINE") || str_eq(g->kind, "APP_BUTTON_RF_TIMELINE_POINTER")) {
        /* The time placed as by a release, then Split; the class answers without a sound. */
        StudioCamera cam;
        if (!replay_file_active()) return 0;
        studio_place(g, w, x);
        race_studio_camera_now(&cam);
        studio_split(&cam);
        return 2;
    }
    if (str_eq(g->kind, "APP_TEXTVALUE_PROFILENAME")) {
        settings_store("Display Driver Stats", settings_value("Display Driver Stats", 0) != 0.0f ? 0.0f : 1.0f);
        return 1;
    }
    if (kind != LIST_RACEGRID) return 0;
    if (g_lap_slot >= 0) {
        g_lap_slot = -1;
        return 1;
    }
    list_geom(g, attr_of(g), w, h, &geom);
    prepare_rows(kind, g, &geom, 0);
    if (point_in_rect(x, y, geom.tx, geom.ty, geom.tw, geom.th)) {
        int index = (g_scroll[kind] * geom.row_h + g_scroll_u[kind] + y - geom.ty) / geom.row_h;
        if (index >= 0 && index < g_row_count && g_rows[index].id >= 0 && g_rows[index].id < 1000) {
            RaceStanding stand[race_field_n()];
            int n = race_standings(stand, race_field_n()), who = g_rows[index].id < n ? stand[g_rows[index].id].ai : -2;
            if (who != -2) g_lap_slot = who < 0 ? 0 : ai_slot(who);
        }
    }
    return 1;
}

/* The wheel on a list: one line (apps_scroll), a scroll box 32 units. */
void apps_wheel(const Gizmo *g, int h, int dir) {
    ListKind kind = list_kind(g->kind);
    ListGeom geom;
    int w = g->w;
    const Attribute *a = attr_of(g);
    if (!scroll_box(kind)) {
        apps_scroll(g, h, dir);
        return;
    }
    if (w <= 0 && a) w = a->w;
    list_geom(g, a, w, h, &geom);
    prepare_rows(kind, g, &geom, 0);
    box_set(kind, &geom, box_pos(kind, &geom) + 32 * dir);
}

void apps_scroll(const Gizmo *g, int h, int rows) {
    ListKind kind = list_kind(g->kind);
    ListGeom geom;
    int w = g->w;
    const Attribute *a = attr_of(g);
    if (kind == LIST_NONE) {
        return;
    }
    if (w <= 0 && a) w = a->w;
    list_geom(g, a, w, h, &geom);
    prepare_rows(kind, g, &geom, 0);
    g_scroll[kind] += rows;
    clamp_scroll(kind, &geom);
}

/* The pad's up / down on one list: its selection to the next item row that way (activated as a press on it), kept in
   view; 1 when a row was picked. */
static int move_in_list(const Gizmo *target, int delta) {
    ListKind kind = list_kind(target->kind);
    ListGeom geom;
    int i, at = -1, w, h, moved = 0;
    const Attribute *a = attr_of(target);
    w = target->w > 0 ? target->w : (a ? a->w : 0);
    h = target->h > 0 ? target->h : (a ? a->h : 0);
    list_geom(target, a, w, h, &geom);
    prepare_rows(kind, target, &geom, 1);
    for (i = 0; i < g_row_count; i++) {
        if (g_rows[i].selected) {
            at = i;
            break;
        }
    }
    for (i = at + delta; i >= 0 && i < g_row_count; i += delta) {
        if (g_rows[i].type == ROW_LEAF) {
            Row pick = g_rows[i];
            g_list_moving = 1;
            activate_row(kind, &pick);
            g_list_moving = 0;
            moved = 1;
            break;
        }
    }
    prepare_rows(kind, target, &geom, 0);
    ensure_selected_visible(kind, &geom);
    return moved;
}

int apps_list_move(const Gizmo *g, int delta) {
    ListKind k = g ? list_kind(g->kind) : LIST_NONE;
    if (k == LIST_NONE || k >= LIST_DESC_RFM) return 0;
    return move_in_list(g, delta);
}

void apps_move(const Page *page, int x, int y, int delta) {
    const Gizmo *target = 0;
    int i, w, h;
    const Attribute *a;
    if (!page) {
        return;
    }
    for (i = 0; i < page->gizmo_count; i++) {
        const Gizmo *g = &page->gizmos[i];
        ListKind k = list_kind(g->kind);
        if (k == LIST_NONE || k >= LIST_DESC_RFM) {
            continue;
        }
        a = attr_of(g);
        w = g->w > 0 ? g->w : (a ? a->w : 0);
        h = g->h > 0 ? g->h : (a ? a->h : 0);
        if (!target) {
            target = g;
        }
        if (point_in_rect(x, y, g->x, g->y, w, h)) {
            target = g;
            break;
        }
    }
    if (!target) {
        return;
    }
    move_in_list(target, delta);
}
