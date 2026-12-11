/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The menu themes' model of the widgets (theme_api.c; port choice ~Menu Theme, docs/MODDING_THEMES.md): what a theme
   reads of the menus' widgets, lists and cars. */

#include "apps.h"

#include "apps_internal.h"
#include "career.h"
#include "common.h"
#include "content.h"
#include "garage.h"
#include "lang.h"
#include "physics.h"
#include "settings.h"
#include "spin.h"

#include <string.h>
#include <strings.h>

/* ---- the menu themes' model of the widgets (theme_api.c; port choice ~Menu Theme, docs/MODDING_THEMES.md) ----
   What the page's widgets show, as data, read through the functions their drawing and their presses already use
   (spin_texts, slider_get, settings_get, prepare_rows, activate_row, skin_pick): a theme draws them its own way and acts
   on them through the same paths as the OSC page. Nothing here runs while no theme is chosen. */

int apps_widget_class(const char *kind) {
    if (!kind) return APPS_W_OTHER;
    if (list_kind(kind) != LIST_NONE) return APPS_W_LIST;
    if (is_spinner(kind)) return APPS_W_SPINNER;
    if (is_slider(kind)) return APPS_W_SLIDER;
    if (is_check(kind) || apps_mp_lobby_aid(kind, 0)) return APPS_W_CHECK;
    if (str_eq(kind, "APP_BUTTON_RF_TIMELINE") || str_eq(kind, "APP_BUTTON_RF_TIMELINE_POINTER")) return APPS_W_TIMELINE;
    return APPS_W_OTHER;
}

int apps_widget_value(const Gizmo *g, AppsValue *v) {
    memset(v, 0, sizeof(*v));
    if (!g) return 0;
    v->klass = apps_widget_class(g->kind);
    if (v->klass == APPS_W_SPINNER) {
        spin_texts(g, v->text, sizeof(v->text));
        if (spin_relooked(g->kind)) str_copy(v->text, sizeof(v->text), lang_tr(v->text));
        v->locked = garage_is_spinner(g->kind) && !garage_spin_live(g->kind);
        return 1;
    }
    if (v->klass == APPS_W_SLIDER) {
        SliderState *st = slider_state(g);
        float lo, hi;
        int integer;
        slider_range(g, &lo, &hi, &integer);
        v->share = hi > lo ? (slider_get(g, st) - lo) / (hi - lo) : 0.0f;
        if (v->share < 0.0f) v->share = 0.0f;
        if (v->share > 1.0f) v->share = 1.0f;
        if (garage_is_slider(g->kind)) {
            if (garage_slider_text(g->kind, v->text, sizeof(v->text))) v->share = 0.5f;
        } else {
            const SettingDef *def = settings_find(g->kind);
            if (def) settings_text(def, v->text, sizeof(v->text));
        }
        return 1;
    }
    if (v->klass == APPS_W_CHECK) {
        const SettingDef *def;
        int lit;
        /* the server list's boxes: the server picked's allowed aids (read only) */
        if (apps_mp_lobby_aid(g->kind, &lit)) {
            v->on = lit;
            return 1;
        }
        def = settings_find(g->kind);
        v->on = def && settings_get(def) > 0.5f;
        v->locked = check_locked(g->kind);
        return 1;
    }
    if (str_eq(g->kind, "APP_TOGGLEAUTOSCROLLCHATBOX") || str_eq(g->kind, "APP_TOGGLERELEVANTSETUPS") || str_eq(g->kind, "APP_TOGGLESHOWONLYOWNED")) {
        v->on = str_eq(g->kind, "APP_TOGGLEAUTOSCROLLCHATBOX") ? g_chat_auto : str_eq(g->kind, "APP_TOGGLERELEVANTSETUPS") ? garage_relevant_only() : g_cat->only_owned;
        return 1;
    }
    return 0;
}

int apps_list_model(const Gizmo *g, int w, int h, void (*row)(void *ctx, const AppsRow *r), void *ctx, int *selected, int *first, int *visible) {
    ListKind kind = list_kind(g ? g->kind : "");
    ListGeom geom;
    int i, sel = -1;
    if (kind == LIST_NONE) return -1;
    list_geom(g, attr_of(g), w, h, &geom);
    prepare_rows(kind, g, &geom, 0);
    clamp_scroll(kind, &geom);
    for (i = 0; i < g_row_count; i++) {
        AppsRow r;
        const Row *src = &g_rows[i];
        r.text = ROW_TEXT(src);
        r.depth = src->depth;
        r.type = src->type == ROW_FOLDER ? APPS_ROW_FOLDER : src->type == ROW_LEAF ? APPS_ROW_ITEM : APPS_ROW_TEXT;
        r.open = src->open;
        r.owned = src->owned;
        r.selected = src->selected;
        r.icon = src->icon;
        r.color = src->color;
        if (src->selected && sel < 0) sel = i;
        if (row) row(ctx, &r);
    }
    if (selected) *selected = sel;
    if (first) *first = g_scroll[kind];
    if (visible) *visible = visible_rows(&geom);
    return g_row_count;
}

int apps_list_activate(const Gizmo *g, int w, int h, int index) {
    ListKind kind = list_kind(g ? g->kind : "");
    ListGeom geom;
    if (kind == LIST_NONE) return 0;
    list_geom(g, attr_of(g), w, h, &geom);
    prepare_rows(kind, g, &geom, 0);
    if (index < 0 || index >= g_row_count || g_rows[index].type == ROW_PLAIN) return 0;
    /* As list_click's press on that row (the line under the pointer): the row's action, then the scroll kept in range. */
    activate_row(kind, &g_rows[index]);
    clamp_scroll(kind, &geom);
    return 1;
}

int apps_car_model(AppsCar *c) {
    const CatalogItem *car = content_selected_vehicle(g_cat);
    const VehicleDeal *deal = deal_for(car);
    const SkinEntry *e = 0;
    int n, i;
    memset(c, 0, sizeof(*c));
    c->skin = -1;
    if (!car) return 0;
    c->label = car->label;
    c->team = car->team;
    c->classes = car->classes;
    c->category = car->category;
    c->path = car->path;
    c->number = content_field(car, "Number");
    c->owned = career_owned(&g_career, car->path) != 0;
    c->state = c->owned ? SHOWROOM_PURCHASED : g_career.experience >= car->unlock_experience ? SHOWROOM_NOT_PURCHASED : SHOWROOM_LOCKED;
    c->price = deal ? deal->base_price : car->base_price;
    c->unlock = car->unlock_experience;
    c->allowed = vehicle_allowed(car);
    n = content_skins(car, &e);
    c->skins = n;
    for (i = 0; i < n; i++) {
        if (strcasecmp(e[i].path, g_skin_entry) == 0) {
            c->skin = i;
            c->skin_label = e[i].label;
            break;
        }
    }
    return 1;
}

int apps_car_skin_step(int dir) {
    const CatalogItem *car = content_selected_vehicle(g_cat);
    const SkinEntry *e = 0;
    AppsCar c;
    int n = car ? content_skins(car, &e) : 0;
    if (n <= 0 || !apps_car_model(&c)) return 0;
    /* The skin list's line before or after the current one, picked as a press on it picks it (skin_pick). */
    skin_pick(((c.skin < 0 ? 0 : c.skin) + dir % n + n) % n);
    return 1;
}

int apps_car_sheet(PhysSheet *out, char *engine, size_t ecap, char *maker, size_t mcap) {
    const CatalogItem *car = content_selected_vehicle(g_cat);
    memset(out, 0, sizeof(*out));
    engine[0] = maker[0] = 0;
    if (!car) return 0;
    *out = *car_sheet(car);
    str_copy(engine, ecap, content_field(car, "Engine"));
    str_copy(maker, mcap, content_field(car, "Manufacturer"));
    return out->ok;
}

int apps_car_owned(int *meters, int *spent, int *sell) {
    const CatalogItem *car = content_selected_vehicle(g_cat);
    const OwnedVehicle *owned = car ? career_owned(&g_career, car->path) : 0;
    *meters = *spent = *sell = 0;
    if (!owned) return 0;
    *meters = owned->meters_driven;
    *spent = owned->money_spent;
    refresh_upgrades();
    *sell = career_selling_price(owned, car->base_price, &g_upgrades);
    return 1;
}

const char *apps_car_field(const char *key) {
    const CatalogItem *car = content_selected_vehicle(g_cat);
    return car ? content_field(car, key) : "";
}

void apps_track_records(void (*fn)(void *ctx, const char *track, const CareerClassRecord *rec), void *ctx) {
    career_track_stats(&g_career, fn, ctx);
}

int apps_car_upgrades(const char **types, int *levels, int *counts, int cap) {
    const CatalogItem *car = content_selected_vehicle(g_cat);
    const OwnedVehicle *owned = car ? career_owned(&g_career, car->path) : 0;
    int i, n = 0;
    if (!car) return 0;
    refresh_upgrades();
    for (i = 0; i < g_upgrades.type_count && n < cap; i++, n++) {
        types[n] = g_upgrades.types[i].name;
        levels[n] = career_level_installed(owned, g_upgrades.types[i].name);
        counts[n] = g_upgrades.types[i].level_count;
    }
    return n;
}

int apps_career_experience(void) {
    return g_career.experience;
}

const char *apps_player_name(void) {
    return g_player_name;
}
