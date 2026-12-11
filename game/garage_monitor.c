/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The monitor's garage screen: the arrival and the frame, the gizmos, the basic setup (spec 4), the read-outs, the
   buttons and the save name, the gear chart (spec 5.7). */
#include "garage.h"

#include "common.h"
#include "fsutil.h"
#include "glview.h"
#include "lang.h"
#include "physics.h"
#include "plat.h"
#include "settings.h"
#include "ui.h"
#include "upfile.h"
#include "weather.h"
#ifndef PHYS_HARNESS
#include "nav.h" /* the save dialog's overwrite question: the PC harness has no menus */
#endif

#include <math.h>
#include <stdarg.h>
#include <strings.h>

#include "garage_internal.h"

/* ---------- arrival, frame ---------- */

void garage_set_player(const char *root, const char *player, const char *header) {
    str_copy(g_garage_root, sizeof(g_garage_root), root ? root : "");
    if (root && player && player[0]) snprintf(g_userdir, sizeof(g_userdir), "%s/UserData/%s", user_root(root), player);
    else g_userdir[0] = 0;
    str_copy(g_player, sizeof(g_player), player ? player : "");
    str_copy(g_header, sizeof(g_header), header ? header : "");
    /* Another player: his .gal is read at its first use. */
    g_gal_read = 0;
    g_gal_n = 0;
    g_fav[0] = 0;
}

void garage_set_sources(const char *(*vehicle_classes)(void), int (*tracks)(GarageTrack *out, int cap)) {
    g_class_fn = vehicle_classes;
    g_tracks_fn = tracks;
}

const char *garage_take_log(void) {
    static char out[240];
    int i;
    out[0] = 0;
    if (g_log_n <= 0) return out;
    str_copy(out, sizeof(out), g_log[0]);
    for (i = 1; i < g_log_n; i++) str_copy(g_log[i - 1], sizeof(g_log[0]), g_log[i]);
    g_log_n--;
    return out;
}

void garage_set_vehicle(const char *veh_path, const char *veh_class, const char *const *types, const int *level_counts, int n) {
    int i;
    str_copy(g_garage_veh_path, sizeof(g_garage_veh_path), veh_path ? veh_path : "");
    str_copy(g_veh_class, sizeof(g_veh_class), veh_class ? veh_class : "");
    g_up_n = 0;
    for (i = 0; i < n && i < 32; i++) {
        str_copy(g_up_type[g_up_n], sizeof(g_up_type[0]), types[i] ? types[i] : "");
        g_up_levels[g_up_n++] = level_counts ? level_counts[i] : 1;
    }
}

static void read_context(int race_session) {
    double parc = settings_value("ParcFerme", 3), fr = settings_value("FreeSettings", -1);
    /* The fixed setup holds the garage only on the network (a server with Fixed Setups, or a client given the server's
       fixed setup); off line Fixed Setups gives the AI their setups (Fixed AI Setups) and holds nothing. */
    int fixed = g_net_fixed_rule || g_fixed_text != 0, p;
    /* ParcFerme 3 is the series' value (not read by the port: the GDB's, else off); 1 and 2 hold from the
       qualifying to the race, the port takes the race session. 2 ("same unless rain") is lifted for good once the
       track has been wet at a weather update of the qualifying or later (spec_meteo 7.2). */
    if (parc >= 3) parc = g_trk.have_parc ? g_trk.parc_ferme : 0;
    p = race_session && (dint(parc) == 1 || (dint(parc) == 2 && !weather_parc_lifted()));
    if (fr < 0) fr = g_trk.have_free ? g_trk.free_settings : 11;
    if (fixed != g_fixed || p != g_parc || dint(fr) != g_free_mask) g_dirty = 1;
    g_fixed = fixed;
    g_parc = p;
    g_free_mask = dint(fr);
}

void garage_arrive(void) {
    if (phys_setting_count() <= 0) {
        g_ready = 0;
        return;
    }
    read_units();
    build(&g_gar, &g_garage_veh);
    g_gear_top = 0;
    g_drive = phys_ai_drive();
    read_laps();
    g_cur_name[0] = 0;
    g_ready = 1;
    g_dirty = 1;
    {
        int w;
        for (w = 0; w < 4; w++) {
            /* The garage's starting record: tyres at 86.7 C, 155 kPa (spec 5.8). */
            g_tyre_t[w][0] = g_tyre_t[w][1] = g_tyre_t[w][2] = 86.7;
            g_tyre_p[w] = 155.0;
        }
        /* water and oil at 20 C */
        g_water_t = g_oil_t = 20.0;
    }
    {
        /* The player's vehicle takes its favourite (the .gal's entry for the track and its classes, copied over
           tempGarage.svm and read), else the factory setup; "Default:" shows it. Then the Settings folders (after the
           vehicles). */
        char fav[PATH_CAP], path[PATH_CAP];
        int loaded = 0;
        trk_sync();
        if (gal_find(fav, sizeof(fav))) {
            gal_port_path(fav, path, sizeof(path));
            loaded = garage_load_file(path);
        }
        str_copy(g_fav, sizeof(g_fav), fav);
        if (g_userdir[0])
            garage_log("garage: favourite of track \"%s\", classes \"%s\", session type %d: \"%s\"%s", g_trk.key, gal_classes(),
                       gal_type(), fav, fav[0] && !loaded ? " (refused)" : "");
        if (g_fixed_text) {
            /* the server's fixed setup over it (its received message) */
            loaded = load_text(g_fixed_text, "") || loaded;
            garage_log("garage: the server's fixed setup %s", loaded ? "loaded" : "refused");
        }
        if (g_userdir[0]) settings_folders();
        else g_folder_n = 0;
        g_folder_pick = folder_find(g_trk.folder);
        files_scan();
        if (loaded) return;
    }
    changed_now();
    g_gar.modified = 0;
}

void garage_frame(int session_active, int driving, int race_session, int session_kind) {
    static int was;
    g_session_kind = session_kind;
    g_garage_driving = session_active && driving;
    if (session_active && !was) garage_arrive();
    was = session_active;
    if (!session_active || !g_ready) return;
    read_units();
    read_context(race_session);
    if (driving) {
        /* The recorded tyre temperatures and pressures, written by the player's car while it runs (spec 5.8): the
           three tread zones in their stored order. */
        PhysProbe pr;
        int w;
        phys_probe(&pr);
        for (w = 0; w < 4; w++) {
            g_tyre_t[w][0] = pr.tread_zone[w][0];
            g_tyre_t[w][1] = pr.tread_zone[w][1];
            g_tyre_t[w][2] = pr.tread_zone[w][2];
            g_tyre_p[w] = pr.pressure[w];
        }
        g_water_t = pr.water_temp;
        g_oil_t = pr.oil_temp;
    }
}

void ensure(void) {
    if (!g_ready) garage_arrive();
    refresh();
}

/* ---------- gizmos ---------- */

const char *suffix(const char *kind, const char *prefix) {
    size_t n = strlen(prefix);
    return strncmp(kind, prefix, n) == 0 ? kind + n : 0;
}

/* The gear window (the engine's extension, manual "More than seven forward gears (an extension of the engine)"): the
   page's seven gear spinners (GEARONE to GEARSEVEN) show gears g_gear_top + 1 to g_gear_top + 7; 0 with seven gears or
   fewer, where each spinner is its own gear as in the game (g_gear_top, kept with the object). */
static int gear_top(void) {
    int most = g_garage_veh.forward - 7;
    if (most < 0) most = 0;
    if (g_gear_top > most) g_gear_top = most;
    if (g_gear_top < 0) g_gear_top = 0;
    return g_gear_top;
}

/* Spinner kind to the object's index, -1 when not a setting. */
static int resolve(const char *kind) {
    const char *s = suffix(kind, "APP_SPINBOX_GARAGE_");
    int i, c;
    if (!s) return -1;
    for (c = 0; c < 4; c++) {
        if (strncmp(s, k_corner_gizmo[c], 2) != 0) continue;
        for (i = 0; i < WHEEL_K; i++) {
            if (k_wheel_gizmo[i] && str_eq(s + 2, k_wheel_gizmo[i])) return WIDX(c, i);
        }
    }
    for (i = 0; i < GEN_N; i++) {
        if (str_eq(s, k_gen[i].gizmo)) return is_gear(i) ? gear_idx(gear_no(i) + gear_top()) : i;
    }
    return -1;
}

int garage_gear_row(const char *kind) {
    const char *s = suffix(kind, "APP_SPINBOX_GARAGE_");
    int i;
    if (!s) return 0;
    for (i = G_GEAR1; i < G_GEAR1 + 7; i++) {
        if (str_eq(s, k_gen[i].gizmo)) return i - G_GEAR1 + 1;
    }
    return 0;
}

/* These read the object as the page's spinners left it (they built it, ensure): an input or a picture never builds it. */
int garage_gear_shown(const char *kind) {
    int row = garage_gear_row(kind);
    return row && g_ready ? row + gear_top() : row;
}

int garage_gear_window(int *top, int *count) {
    if (top) *top = g_ready ? gear_top() : 0;
    if (count) *count = g_ready ? g_garage_veh.forward : 0;
    return g_ready && g_garage_veh.forward > 7;
}

int garage_gear_scroll(int delta) {
    int before;
    if (!g_ready || g_garage_veh.forward <= 7) return 0;
    before = gear_top();
    g_gear_top = before + delta;
    return gear_top() != before;
}

static int item_is(const char *kind, const char *name) {
    const char *s = suffix(kind, "APP_SPINBOX_GARAGE_");
    return s && str_eq(s, name);
}

int garage_is_spinner(const char *kind) {
    return suffix(kind, "APP_SPINBOX_GARAGE_") != 0;
}

int garage_is_slider(const char *kind) {
    return suffix(kind, "APP_SLIDER_GARAGE_") != 0;
}

int garage_owns(const char *kind) {
    return garage_is_spinner(kind) || garage_is_slider(kind) || suffix(kind, "APP_TEXTVALUE_GARAGE") != 0 ||
           str_eq(kind, "APP_PICTURE_GEARRATIOS") || str_eq(kind, "APP_BUTTON_GARAGE_LOADFACTORYDEFAULTS") ||
           str_eq(kind, "APP_BUTTON_GARAGE_LOADSETUP") || str_eq(kind, "APP_BUTTON_GARAGE_SETSETUPASDEFAULT") ||
           str_eq(kind, "APP_TEXTVALUE_CURRENTVEHICLESETUP") || str_eq(kind, "APP_TEXTVALUE_FAVORITEGARAGESETUP");
}

int garage_visible(const char *kind) {
    /* Accept of the save dialog is hidden while the name is empty (spec_menus_seance_options 4.2); Delete of the setups
       page without a setup picked in the list (spec 4.2, M). */
    if (str_eq(kind, "APP_BUTTON_GARAGE_SAVESETUP")) return save_name()[0] != 0;
    if (str_eq(kind, "APP_BUTTON_GARAGE_TODELETESETUP")) return g_file_pick >= 0 && g_file_pick < g_garage_file_n;
    return 1;
}

void garage_spin_text(const char *kind, char *out, size_t cap) {
    int idx;
    if (str_eq(kind, "APP_SPINBOX_GARAGE_SYMMETRIC")) {
        ensure();
        /* The button's text is not made by the settings' formatter: Yes / No supposed (spec 12.8). */
        str_copy(out, cap, g_gar.symmetric ? "Yes" : "No");
        return;
    }
    idx = resolve(kind);
    ensure();
    if (idx < 0 || !g_ready) {
        str_copy(out, cap, "");
        return;
    }
    str_copy(out, cap, g_txt[idx]);
}

/* Test word "tyrelist" (port tool): the garage's text of the front compound for each step of its spinner, as the
   GENERAL page shows it (~Rain Tyre Name's word for the rain compound); 0 when the garage has no such setting. */
int garage_test_compounds(char *out, size_t cap) {
    static Garage t;
    size_t at = 0;
    int c;
    out[0] = 0;
    ensure();
    if (!g_ready || !g_gar.s[G_FCOMP].present) return 0;
    t = g_gar;
    for (c = 0; c < t.s[G_FCOMP].count && at < cap; c++) {
        char txt[64];
        t.s[G_FCOMP].cur = c;
        gtext(&t, &g_garage_veh, G_FCOMP, txt, sizeof(txt));
        at += (size_t)snprintf(out + at, cap - at, "%s%d %s", c ? ", " : "", c, txt);
    }
    return 1;
}

int garage_spin_live(const char *kind) {
    int idx;
    ensure();
    if (!g_ready) return 0;
    if (str_eq(kind, "APP_SPINBOX_GARAGE_SYMMETRIC")) return 1;
    idx = resolve(kind);
    return idx >= 0 && g_live[idx];
}

void garage_spin_step(const char *kind, int dir) {
    int idx;
    ensure();
    if (!g_ready) return;
    if (str_eq(kind, "APP_SPINBOX_GARAGE_SYMMETRIC")) {
        /* The flag only: nothing is copied (spec 3.2). */
        g_gar.symmetric = !g_gar.symmetric;
        g_dirty = 1;
        return;
    }
    idx = resolve(kind);
    if (idx < 0 || !g_live[idx]) return;
    {
        int before = g_gar.s[idx].cur;
        change(&g_gar, &g_garage_veh, idx, g_gar.s[idx].cur + dir);
        if (g_gar.s[idx].cur == before && (idx == G_FCOMP || idx == G_RCOMP)) {
            /* A compound skips the steps the rules refuse (the arrows try them all). */
            int c;
            for (c = before + dir; c >= 0 && c < g_gar.s[idx].count; c += dir) {
                change(&g_gar, &g_garage_veh, idx, c);
                if (g_gar.s[idx].cur != before) break;
            }
        }
    }
    changed_now();
}

int garage_caption(const char *kind, char *out, size_t cap) {
    /* Each title through the dictionary. */
    int f;
    ensure();
    f = g_garage_veh.flags;
    if (item_is(kind, "FRONTWING")) {
        switch (f & 0x18) {
        case 8: str_copy(out, cap, lang_tr("FRONT WING")); break;
        case 16: str_copy(out, cap, lang_tr("FRONT SPLITTER")); break;
        case 24: str_copy(out, cap, lang_tr("FRONT AIR DAM")); break;
        default: str_copy(out, cap, lang_tr("FRONT DOWNFORCE")); break;
        }
        return 1;
    }
    if (item_is(kind, "REARWING")) {
        switch (f & 0x60) {
        case 0x20: str_copy(out, cap, lang_tr("REAR WING")); break;
        case 0x40: str_copy(out, cap, lang_tr("REAR SPOILER")); break;
        default: str_copy(out, cap, lang_tr("REAR DOWNFORCE")); break;
        }
        return 1;
    }
    if (item_is(kind, "RADIATOR")) {
        str_copy(out, cap, lang_tr((f & 2) ? "RADIATOR SIZE" : "GRILLE TAPE"));
        return 1;
    }
    if (item_is(kind, "LEFTFENDERFLARE") || item_is(kind, "RIGHTFENDERFLARE")) {
        str_copy(out, cap, lang_tr((f & 128) ? "FLIP UPS" : "FENDER FLARE"));
        return 1;
    }
    return 0;
}

/* ---------- basic setup (spec 4) ---------- */

static int slider_index(const char *kind) {
    const char *s = suffix(kind, "APP_SLIDER_GARAGE_");
    if (!s) return -1;
    if (str_eq(s, "BASICDOWNFORCE")) return 0;
    if (str_eq(s, "BASICBALANCE")) return 1;
    if (str_eq(s, "BASICRIDE")) return 2;
    if (str_eq(s, "BASICGEARING")) return 3;
    return -1;
}

/* A slider's step: below 0.5 from step 0 to the factory one, above it from the factory one to the last. */
static void slide(GSet *s, double t) {
    int u = s->factory, n = s->count, c;
    if (t < 0.5) c = dint((double)u * 2.0 * t);
    else c = u + dint((double)(n - u - 1) * (2.0 * t - 1.0));
    s->cur = clampc(s, c);
}

/* The step whose value is nearest the target, the smaller one on a tie. */
static void nearest(GSet *s, double target) {
    double best = 1e300;
    int c, pick = s->cur;
    for (c = 0; c < s->count; c++) {
        double d = fabs(gval_at(s, c) - target);
        if (d < best) {
            best = d;
            pick = c;
        }
    }
    s->cur = pick;
}

/* Gearing (spec 4): targets from the factory overall ratios scaled by s, the middle gears halfway to an even spread
   in speed, the final drive that best keeps the first and last gears reachable, then each gear nearest its target
   plus 0.2 of the previous gear's miss, each strictly above the previous step. */
static void basic_gearing(Garage *g, double G) {
    GSet *fin = &g->s[G_FINAL];
    int idx[PHYS_GEARS_MAX], n = 0, k, f, c;
    double target[PHYS_GEARS_MAX], s, r1, rn;
    for (k = 0; k < PHYS_GEARS_MAX; k++) {
        GSet *gs = &g->s[gear_idx(k + 1)];
        gs->cur = gs->factory;
        if (gs->present) idx[n++] = gear_idx(k + 1);
    }
    fin->cur = fin->factory;
    if (n < 1) return;
    r1 = overall_ratio(g->s[idx[0]].factory, fin->factory);
    rn = overall_ratio(g->s[idx[n - 1]].factory, fin->factory);
    if (!(r1 > 0) || !(rn > 0)) return;
    if (G < 0.5) s = 2.0 * G + (1.0 - 2.0 * G) * overall_ratio(0, 0) / r1;
    else s = 1.0 - (2.0 * G - 1.0) + (2.0 * G - 1.0) * overall_ratio(g->s[idx[n - 1]].count - 1, fin->count - 1) / rn;
    for (k = 0; k < n; k++) target[k] = overall_ratio(g->s[idx[k]].factory, fin->factory) * s;
    for (k = 1; k < n - 1; k++) {
        double t = (double)k / (double)(n - 1);
        double even = 1.0 / (1.0 / target[0] + (1.0 / target[n - 1] - 1.0 / target[0]) * t);
        target[k] = 0.5 * (target[k] + even);
    }
    {
        double best = 1e300;
        int pick = fin->factory;
        for (f = 0; f < fin->count; f++) {
            double d1 = fmax(0.0, target[0] - overall_ratio(0, f));
            double d2 = fmax(0.0, overall_ratio(g->s[idx[n - 1]].count - 1, f) - target[n - 1]);
            double worst = fmax(d1, d2);
            if (worst < best || (worst == best && abs(f - fin->factory) < abs(pick - fin->factory))) {
                best = worst;
                pick = f;
            }
        }
        fin->cur = pick;
    }
    {
        double carry = 0;
        int prev = -1;
        for (k = 0; k < n; k++) {
            GSet *gs = &g->s[idx[k]];
            double want = target[k] + carry, best = 1e300, got;
            int pick = -1;
            for (c = prev + 1; c < gs->count; c++) {
                double d = fabs(overall_ratio(c, fin->cur) - want);
                if (d < best) {
                    best = d;
                    pick = c;
                }
            }
            if (pick < 0) pick = gs->count - 1;
            gs->cur = pick;
            got = overall_ratio(pick, fin->cur);
            carry = 0.2 * (got - target[k]);
            prev = pick;
        }
    }
}

/* Every setting of the basic page again from its factory step, whichever slider moved; the rules are not applied
   (spec 4, 12.9). */
static void basic_apply(Garage *g) {
    double D = g->basic[0], B = g->basic[1], R = g->basic[2];
    int w;
    slide(&g->s[G_FW], D + (B - 0.5) / 2.0);
    slide(&g->s[G_LFLARE], D + (B - 0.5) / 2.0);
    slide(&g->s[G_RFLARE], D + (B - 0.5) / 2.0);
    slide(&g->s[G_RW], D - (B - 0.5) / 2.0);
    slide(&g->s[G_FARB], (1.0 - B + R) / 2.0);
    slide(&g->s[G_RARB], (B + R) / 2.0);
    for (w = 0; w < 4; w++) {
        slide(&g->s[WIDX(w, W_SPRING)], R);
        slide(&g->s[WIDX(w, W_SBUMP)], R);
        slide(&g->s[WIDX(w, W_FBUMP)], R);
        slide(&g->s[WIDX(w, W_SREB)], R);
        slide(&g->s[WIDX(w, W_FREB)], R);
    }
    nearest(&g->s[G_BIAS], gval_at(&g->s[G_BIAS], g->s[G_BIAS].factory) + 0.14 * (B - 0.5));
    nearest(&g->s[G_SPLIT], gval_at(&g->s[G_SPLIT], g->s[G_SPLIT].factory) + 0.14 * (B - 0.5));
    basic_gearing(g, g->basic[3]);
}

float garage_slider_get(const char *kind) {
    int i = slider_index(kind);
    ensure();
    return i >= 0 ? (float)g_gar.basic[i] : 0.5f;
}

void garage_slider_set(const char *kind, float t) {
    int i = slider_index(kind);
    ensure();
    if (i < 0 || !g_ready || restricted()) return;
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    g_gar.custom = 0;
    g_gar.modified = 1;
    g_gar.basic[i] = t;
    basic_apply(&g_gar);
    changed_now();
}

int garage_slider_live(void) {
    ensure();
    return g_ready && !restricted();
}

int garage_slider_text(const char *kind, char *out, size_t cap) {
    /* No number next to the sliders in the theme (spec 4). The Custom flag (the garage object's byte +7120): the
       class's caption 0, the "Custom" the page's display adds, drawn through the dictionary ("Perso" in French: the
       real game's BASIC page, each row "Perso" and no thumb until one is dragged). */
    (void)kind;
    ensure();
    if (cap) out[0] = 0;
    if (!g_gar.custom) return 0;
    str_copy(out, cap, lang_tr("Custom"));
    return 1;
}

/* ---------- read-outs ---------- */

static void temps_text(int w, char *out, size_t cap) {
    double t[3];
    int z;
    for (z = 0; z < 3; z++) t[z] = g_units ? g_tyre_t[w][z] * 1.8 + 32.0 : g_tyre_t[w][z];
    if (g_horiz) {
        /* The unit as written, "C." or "F." (not through the dictionary). */
        snprintf(out, cap, "%3d %3d %3d %s", dint(t[0]), dint(t[1]), dint(t[2]), g_units ? "F." : "C.");
    } else {
        /* A line per zone, zone 2 to 0 (added to the gizmo's list), the front right wheel's list first with the unit's
           line " C." / " F.". */
        snprintf(out, cap, "%s%s%3d\n%3d\n%3d", w == 1 ? (g_units ? " F." : " C.") : "", w == 1 ? "\n" : "", dint(t[2]), dint(t[1]), dint(t[0]));
    }
}

/* One recorded temperature: "%d" of it rounded and the unit as written, "C." or "F." (spec 5.8). */
static void engine_temp_text(double celsius, char *out, size_t cap) {
    snprintf(out, cap, "%d %s", dint(g_units ? celsius * 1.8 + 32.0 : celsius), g_units ? "F." : "C.");
}

int garage_text(const char *kind, char *out, size_t cap) {
    const char *s;
    int c;
    if (str_eq(kind, "APP_TEXTVALUE_CURRENTVEHICLESETUP")) {
        ensure();
        /* "Current:" and the names in angle brackets through the dictionary. */
        if (g_fixed) snprintf(out, cap, "%s %s", lang_tr("Current:"), lang_tr("<Fixed Setup>"));
        else if (g_parc) snprintf(out, cap, "%s %s", lang_tr("Current:"), lang_tr("<Parc Ferme>"));
        else snprintf(out, cap, "%s %s%s", lang_tr("Current:"), g_cur_name[0] ? g_cur_name : lang_tr("<Factory Defaults>"), g_gar.modified ? "*" : "");
        return 1;
    }
    if (str_eq(kind, "APP_TEXTVALUE_FAVORITEGARAGESETUP")) {
        /* The favourite's name without its folder and extension, else <Factory Defaults>. */
        char name[160];
        ensure();
        name_of(g_fav, name, sizeof(name));
        snprintf(out, cap, "%s %s", lang_tr("Default:"), name[0] ? name : lang_tr("<Factory Defaults>"));
        return 1;
    }
    s = suffix(kind, "APP_TEXTVALUE_GARAGE");
    if (!s) return 0;
    ensure();
    /* The headings, ":" and the units through the dictionary. */
    if (str_eq(s, "TOPSPEEDHEADER")) {
        snprintf(out, cap, "%s%s", lang_tr("EST. TOP SPEED"), lang_tr(":"));
        return 1;
    }
    if (str_eq(s, "CORNERINGHEADER")) {
        snprintf(out, cap, "%s%s", lang_tr("EST. CORNERING"), lang_tr(":"));
        return 1;
    }
    if (str_eq(s, "ACCELHEADER")) {
        snprintf(out, cap, "%s (0-%d %s)%s", lang_tr("EST. ACCEL."), g_speed ? 150 : 100, lang_tr(g_speed ? "kph" : "mph"), lang_tr(":"));
        return 1;
    }
    /* The gizmos no installed UI.OSC holds (a mod's menus): water, oil, the speed unit's word (spec 5.8). */
    if (str_eq(s, "WATERTEMP") || str_eq(s, "OILTEMP")) {
        engine_temp_text(str_eq(s, "WATERTEMP") ? g_water_t : g_oil_t, out, cap);
        return 1;
    }
    if (str_eq(s, "KPHORMPH")) {
        snprintf(out, cap, "%s", lang_tr(g_speed ? "kph" : "mph"));
        return 1;
    }
    if (str_eq(s, "TOPSPEED") || str_eq(s, "CORNERING") || str_eq(s, "ACCELERATION")) {
        float top = 0, corner = 0, accel = 0;
        /* The values come from the port's estimate on the prepared car; the game's garage model (spec 5.5) is not
           ported (its coefficients and the cornering formula are uncertain, spec 12.10). */
        phys_estimate(&top, &corner, &accel);
        if (str_eq(s, "TOPSPEED")) snprintf(out, cap, "%d %s", dint(top * (g_speed ? 3.6 : 2.236936)), lang_tr(g_speed ? "kph" : "mph"));
        else if (str_eq(s, "CORNERING")) ffix_unit(out, cap, corner, 2, 0, "g");
        else ffix_unit(out, cap, accel, 2, 0, "s");
        return 1;
    }
    for (c = 0; c < 4; c++) {
        if (strncmp(s, k_corner_gizmo[c], 2) != 0) continue;
        if (str_eq(s + 2, "TIRETEMPS")) {
            temps_text(c, out, cap);
            return 1;
        }
        if (str_eq(s + 2, "TIREPRESSURE")) {
            if (g_units) ffix_unit(out, cap, g_tyre_p[c] * 0.1450377377, 1, 0, "psi");
            else snprintf(out, cap, "%d %s", dint(g_tyre_p[c]), lang_tr("kPa"));
            return 1;
        }
    }
    return 0;
}

void garage_factory_defaults(void) {
    int i;
    ensure();
    if (!g_ready || restricted()) return;
    /* Every step back to the factory, the sliders at 0.5, not modified; the symmetric flag stays (spec 6.6). */
    for (i = 0; i < SET_ALL; i++) g_gar.s[i].cur = g_gar.s[i].factory;
    for (i = 0; i < 4; i++) g_gar.basic[i] = 0.5;
    g_gar.modified = 0;
    g_cur_name[0] = 0;
    str_copy(g_garage_message, sizeof(g_garage_message), lang_tr("Factory Defaults Loaded"));
    changed_now();
}

const char *garage_take_message(void) {
    static char out[64];
    str_copy(out, sizeof(out), g_garage_message);
    g_garage_message[0] = 0;
    return out;
}

/* ---------- buttons, save name ---------- */

/* The chosen folder + name + ".svm"; 0 without a folder or a name. */
static int save_path(const char *name, char *path, size_t cap) {
    char dir[PATH_CAP];
    if (!g_ready || g_folder_pick < 0 || g_folder_pick >= g_folder_n || !name[0]) return 0;
    settings_dir(dir, sizeof(dir));
    snprintf(path, cap, "%s/%s/%s.svm", dir, g_folders[g_folder_pick], name);
    return 1;
}

static void save_to(const char *name) {
    char path[PATH_CAP], *text;
    if (!save_path(name, path, sizeof(path))) return;
    text = svm_text(&g_gar, &g_garage_veh);
    if (write_text(path, text)) {
        g_gar.modified = 0;
        str_copy(g_cur_name, sizeof(g_cur_name), name);
    }
    free(text);
    files_scan();
}

int garage_click(const char *kind) {
    if (str_eq(kind, "APP_BUTTON_GARAGE_LOADFACTORYDEFAULTS")) {
        garage_factory_defaults();
        return 1;
    }
    if (str_eq(kind, "APP_BUTTON_GARAGE_LOADSETUP")) {
        char path[PATH_CAP];
        if (picked_path(path, sizeof(path))) garage_load_file(path);
        return 1;
    }
    if (str_eq(kind, "APP_BUTTON_GARAGE_SETSETUPASDEFAULT")) {
        /* Assign: the picked setup becomes the favourite of the current track and the player's classes, replacing the
           one there. */
        char file[PATH_CAP];
        if (g_folder_pick >= 0 && g_folder_pick < g_folder_n && g_file_pick >= 0 && g_file_pick < g_garage_file_n) {
            trk_sync();
            gal_file(g_folders[g_folder_pick], g_garage_files[g_file_pick], file, sizeof(file));
            gal_set(file, g_trk.key, 1);
        }
        return 1;
    }
    return 0;
}

int garage_button(const char *kind) {
    if (str_eq(kind, "APP_BUTTON_GARAGE_SAVESETUP")) {
        /* Accept of the save dialog: an existing file asks first, the dialog stays under the question
           (spec_menus_seance_options 4.3). */
        char path[PATH_CAP];
        if (save_path(save_name(), path, sizeof(path)) && file_exists(path)) {
#ifndef PHYS_HARNESS
            nav_open("GARAGE_SAVE_FILE_OVERWRITE_CONFIRMATION");
#endif
            return -1;
        }
        save_to(save_name());
    } else if (str_eq(kind, "APP_BUTTON_GARAGE_SAVESETUPCONFIRMATION")) {
        save_to(save_name());
    } else if (str_eq(kind, "APP_BUTTON_GARAGE_DELETESETUP")) {
        /* Accept of DELETE GARAGE SETUP: the picked .svm is removed and the list read again, nothing picked. */
        char path[PATH_CAP], file[PATH_CAP];
        if (picked_path(path, sizeof(path))) {
            /* Its .gal entries go with it. */
            gal_file(g_folders[g_folder_pick], g_garage_files[g_file_pick], file, sizeof(file));
            remove(path);
            gal_load();
            gal_forget(file);
            g_file_pick = -1;
            files_scan();
        }
    }
    return 0;
}

/* The save dialog's name: the box proposes the current setup's name, else "Setup1"; a press on it opens the keyboard
   (textinput.c), left / right change its number. */
void garage_page_shown(const char *page_name) {
    if (!page_name) return;
    if (str_eq(page_name, "GARAGE_SAVE_FILE_TEXT_INPUT")) {
        set_save_name(g_cur_name[0] ? g_cur_name : "Setup1");
    } else if (str_eq(page_name, "BASIC GARAGE SETUPS")) {
        folders_scan();
        if (g_folder_pick < 0) g_folder_pick = folder_find(g_trk.folder);
        files_scan();
    }
}

void garage_name_step(int dir) {
    char name[128], base[128];
    size_t n;
    int num;
    str_copy(name, sizeof(name), save_name());
    n = strlen(name);
    while (n > 0 && name[n - 1] >= '0' && name[n - 1] <= '9') n--;
    num = atoi(name + n) + dir;
    if (num < 1) num = 1;
    str_copy(base, sizeof(base), name);
    base[n] = 0;
    snprintf(name, sizeof(name), "%s%d", base[0] ? base : "Setup", num);
    set_save_name(name);
}

/* ---------- gear chart (spec 5.7) ---------- */

/* The speed of gear k (0 = first) at its upshift point, m/s: the driven tyre's radius from the TBC block of the
   compound set in the garage (the rear block of the rear compound x 0.98 x 0.98 on rear-wheel drive, the mean of the
   front block of the front compound and that rear block x 0.98 on four-wheel drive, the front block x 0.98 on
   front-wheel drive) times the engine's speed at the auto upshift (UpshiftAlgorithm: its fraction, 0.975 without the
   key, of the rev limit set here; with a second value above 0, that speed in rpm plus the limit's steps above its
   first) over the overall ratio. 0 when the tyres are missing. */
static double gear_shift_speed(int k) {
    const GSet *rev = &g_gar.s[G_REV];
    double ratio = overall_ratio(g_gar.s[gear_idx(k + 1)].cur, g_gar.s[G_FINAL].cur), front, rear, radius, w;
    float alg_rpm;
    if (phys_compound_count() <= 0) return 0;
    front = phys_compound_radius(g_gar.s[G_FCOMP].cur, 1);
    rear = phys_compound_radius(g_gar.s[G_RCOMP].cur, 3);
    if (g_drive == 2) radius = 0.98 * front;
    else if (g_drive == 1) radius = 0.98 * ((rear + front) * 0.5);
    else radius = 0.98 * (rear * 0.98);
    if (!(radius > 0) || !(ratio > 0)) return 0;
    alg_rpm = phys_hdv("CONTROLS", "UpshiftAlgorithm", 1, 0);
    if (alg_rpm > 0) w = (double)alg_rpm * (GAR_PI / 30.0) + gval(rev) - rev->min;
    else w = (double)phys_hdv("CONTROLS", "UpshiftAlgorithm", 0, 0.975f) * gval(rev);
    return radius * (w / ratio);
}

/* The chart, drawn over the widget's frame in screen pixels: (ox, oy) and (tx, ty), the widget's first two Offset_Pairs
   in menu units ("static gears": 43, 102 and 91, 23), are the origin and the point of 100 units of speed at the
   upshift's revs; right is the frame's right edge. Speed across (km/h or mph by Speed Units), revs up; each gear a red
   line, one pixel thick, from the revs it takes over at (0 for first, on the line from the origin to its own top) up to
   (its speed, the top). The scale is 1, or 1/2 while the last gear passes 300 units; when it changes it slides by half
   the frame's time a frame (0.0001 to 0.1), with a grey line at three times 100 units while it slides. A gear past the
   right edge is cut there and ends the chart; the first gear never is. The game counts seven gears at most; the chart
   counts every gear of the engine's (manual, "More than seven forward gears (an extension of the engine)"), by the same
   rule. */
void garage_draw_gears(int ox, int oy, int tx, int ty, int right) {
    static float scale = 1.0f;
    static uint64_t last_us;
    const unsigned red = RGBA8(255, 0, 0, 255), grey = RGBA8(128, 128, 128, 255);
    double speed[PHYS_GEARS_MAX], unit, target;
    int x0, y0, x1, y1, xr, n, k, x, prev_x, drop_y, dummy;
    uint64_t now = thread_now_us();
    float dt = last_us ? (float)((double)(now - last_us) * 1e-6) : 0.0f;
    last_us = now;
    ensure();
    if (!g_ready) return;
    ui_menu_to_px(ox, oy, &x0, &y0);
    ui_menu_to_px(tx, ty, &x1, &y1);
    ui_menu_to_px(right, 0, &xr, &dummy);
    /* The gears present from the first, up to the first missing one. */
    for (n = 0; n < PHYS_GEARS_MAX && g_gar.s[gear_idx(n + 1)].present; n++) {}
    unit = (double)(g_speed ? 3.6f : 2.2369363f);
    for (k = 0; k < n; k++) speed[k] = gear_shift_speed(k) * unit;
    target = n > 0 && speed[n - 1] > 300.0 ? 0.5 : 1.0;
    if ((double)scale != target) {
        float step = dt * 0.5f;
        if (step < 0.0001f) step = 0.0001f;
        if (step > 0.1f) step = 0.1f;
        if ((double)scale >= target) scale = (double)(scale - step) < target ? (float)target : scale - step;
        else scale = (double)(scale + step) > target ? (float)target : scale + step;
        x = (int)((double)scale * (double)(x1 - x0) * 3.0 + (double)x0);
        ui_line_px(x, y0, x, y1, grey);
    }
    if (scale != 1.0f) {
        for (k = 0; k < n; k++) speed[k] *= scale;
    }
    if (n <= 0) return;
    x = (int)((double)(x1 - x0) * (speed[0] * 0.01) + (double)x0);
    ui_line_px(x0, y0, x, y1, red);
    for (k = 1; k < n; k++) {
        prev_x = x;
        x = (int)(speed[k] * 0.01 * (double)(x1 - x0) + (double)x0);
        /* The revs it takes over at: its own line from the origin, at the shift's speed. */
        drop_y = x == x0 ? y1 : y1 - (int)((double)(y1 - y0) / (double)(x - x0) * (double)(x - prev_x));
        ui_line_px(prev_x, y1, x == x0 ? x : prev_x, drop_y, red);
        if (x > xr) {
            int y = (int)((double)(xr - prev_x) / (double)(x - prev_x) * (double)(y1 - drop_y) + (double)drop_y);
            ui_line_px(prev_x, drop_y, xr, y, red);
            return;
        }
        ui_line_px(x == x0 ? x : prev_x, drop_y, x, y1, red);
    }
}
