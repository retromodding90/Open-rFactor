/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The menu themes' host (theme.h; port choice ~Menu Theme, docs/MODDING_THEMES.md): what a theme may ask of the
   menus. */

#include "apps.h"
#include "common.h"
#include "main_internal.h"
#include "menu.h"
#include "nav.h"
#include "netdl.h"
#include "plat.h"
#include "race.h"
#include "settings.h"
#include "sound.h"
#include "spin.h"
#include "textinput.h"
#include "theme.h"
#include "ui.h"

/* ---- the menu themes' host (theme.h; port choice ~Menu Theme, docs/MODDING_THEMES.md) ----
   A theme draws the page its own way; what it reads of a widget and what it does with one go through this loop's own
   functions (the drawing of a widget, captured; a press as the pad's cross gives it), never a copy of them. */
Nav *g_th_nav;

int th_widget(const Gizmo *g, int *type, int *w, int *h, int *state) {
    if (g->port_hidden || skip_gizmo(g)) return 0;
    gizmo_box(g, w, h);
    *state = nav_widget_state(g);
    if (text_box(g)) {
        *type = THEME_W_TEXTBOX;
    } else if (spinner_gizmo(g->kind)) {
        *type = THEME_W_SHOWROOM;
    } else if (str_eq(g->kind, "APP_PICTURE_REPLAYDISPLAY") || str_eq(g->kind, "APP_PICTURE_RF_REPLAYDISPLAY_LOWQUALITY") ||
               str_eq(g->kind, "APP_RF_FULLDISPLAY")) {
        *type = THEME_W_VIEW;
    } else if (strstr(g->kind, "BINK") && !apps_owns(g->kind)) {
        *type = THEME_W_VIDEO;
    } else if (apps_owns(g->kind)) {
        switch (apps_widget_class(g->kind)) {
        case APPS_W_LIST: *type = THEME_W_LIST; break;
        case APPS_W_SPINNER: *type = THEME_W_SPINNER; break;
        case APPS_W_SLIDER: *type = THEME_W_SLIDER; break;
        case APPS_W_CHECK: *type = THEME_W_CHECK; break;
        case APPS_W_TIMELINE: *type = THEME_W_TIMELINE; break;
        default:
            *type = strncmp(g->kind, "APP_TOGGLE", 10) == 0 ? THEME_W_TOGGLE
                    : strstr(g->kind, "BUTTON")               ? THEME_W_BUTTON
                    : strncmp(g->kind, "APP_PICTURE_", 12) == 0 ? THEME_W_PICTURE
                                                                : THEME_W_TEXT;
        }
    } else if (g->branch || (pressable(g) && !str_eq(g->kind, "GENERIC_STATIC_PICTURE") && !static_picture(g->kind))) {
        *type = THEME_W_BUTTON;
    } else if (str_eq(g->kind, "GENERIC_STATIC_PICTURE") || strstr(g->kind, "PICTURE")) {
        *type = THEME_W_PICTURE;
    } else {
        *type = THEME_W_TEXT;
    }
    return 1;
}

void th_capture(const Gizmo *g) {
    draw_gizmo(g, -1000, -1000, g->branch && g->branch == *g_th_nav->branch);
}

int th_press(const Gizmo *g, int x, int y) {
    Nav *nav = g_th_nav;
    int w, h, r;
    if (!g || nav_widget_state(g) != WIDGET_SHOWN) return 0;
    gizmo_box(g, &w, &h);
    if (x < 0) {
        x = g->x + w / 2;
        y = g->y + h / 2;
    }
    nav->status[0] = 0;
    if (textinput_keys_mode()) textinput_blur();
    sound_ui(g, SOUND_UI_CLICK);
    if (apps_owns(g->kind)) {
        apps_input_source("theme");
        r = apps_click(g, w, h, x, y);
        if (r > 0) run_actions(nav, g, 0);
        return r != 0;
    }
    if (g->branch) press_branch(g, nav->branch);
    else press_gizmo(nav, g, 0);
    return 1;
}

int th_list_select(const Gizmo *g, int row) {
    int w, h, r;
    if (!g || nav_widget_state(g) != WIDGET_SHOWN) return 0;
    gizmo_box(g, &w, &h);
    g_th_nav->status[0] = 0;
    sound_ui(g, SOUND_UI_CLICK);
    apps_input_source("theme");
    r = apps_list_activate(g, w, h, row);
    if (r > 0) run_actions(g_th_nav, g, 0);
    return r;
}

int th_branch(void) {
    return *g_th_nav->branch;
}

void th_tab(int b, int index) {
    Layer *layer = nav_layer();
    if (!layer || !layer->has_navbar) return;
    g_th_nav->status[0] = 0;
    press_tab(g_th_nav, layer, b, &layer->navbar.branches[b][index]);
}

void th_back(void) {
    g_th_nav->status[0] = 0;
    if (!nav_back(1) && *g_th_nav->branch) set_branch(g_th_nav->branch, 0);
}

void th_code(const char *code) {
    g_th_nav->status[0] = 0;
    run_code(g_th_nav, code);
}

int th_open(const char *page) {
    return nav_open(page);
}

void th_exit(void) {
    g_th_nav->status[0] = 0;
    if (nav_is(PAGE_EXIT)) *g_th_nav->running = 0;
    else run_code(g_th_nav, "Check, then exit game");
}

int th_key_target(int esc) {
    const Page *page = nav_page();
    const Gizmo *t = page ? menu_named_gizmo(page, esc ? page->esc_target : page->enter_target) : 0;
    if (!esc) enter_on_picture(page);
    if (!t || nav_widget_state(t) != WIDGET_SHOWN) return 0;
    press_target(g_th_nav, esc);
    return 1;
}

const char *th_status(void) {
    return g_th_nav->status;
}

void th_clear_status(void) {
    g_th_nav->status[0] = 0;
}

typedef struct ThCap {
    char *text;
    size_t cap, n;
} ThCap;

static void th_cap_line(void *ctx, int kind, const char *name, float x, float y, float w, float h, const char *text) {
    ThCap *c = (ThCap *)ctx;
    (void)name, (void)x, (void)y, (void)w, (void)h;
    if (kind != UI_CAP_TEXT || !text[0] || str_eq(text, "Download") || str_eq(text, "Refuse") || str_eq(text, "Close")) return;
    if (c->n + strlen(text) + 2 < c->cap) c->n += (size_t)snprintf(c->text + c->n, c->cap - c->n, "%s%s", c->n ? "\n" : "", text);
}

/* The download box's texts as dlbox_draw writes them (captured), its answers' captions. */
int th_download(char *text, size_t cap, char *yes, char *no, size_t bcap) {
    NetDlBox b;
    char file[96];
    float share = 0;
    ThCap c;
    /* (the download under way, or the wait before the box: its line, no answer) */
    int busy = netdl_client_progress(file, sizeof(file), &share) || netdl_client_wait(0, 0);
    if (!busy && !netdl_client_box(&b)) return 0;
    c.text = text;
    c.cap = cap;
    c.n = 0;
    text[0] = 0;
    ui_capture(th_cap_line, &c);
    dlbox_draw(-1000, -1000);
    ui_capture(0, 0);
    str_copy(yes, bcap, busy || b.not_own || b.no_room ? "" : "Download");
    str_copy(no, bcap, busy ? "" : b.not_own || b.no_room ? "Close" : "Refuse");
    return 1;
}

void th_download_answer(int yes) {
    NetDlBox b;
    if (!netdl_client_box(&b)) return;
    dlbox_answer(yes && !b.not_own && !b.no_room);
}

void th_camera(int group) {
    race_camera_press(group);
}

void th_car_turn(int held, int x, int y) {
    static uint64_t last;
    uint64_t now = thread_now_us();
    float dt = last && now > last ? (float)((double)(now - last) * 1e-6) : 0.0f;
    last = now;
    spin_showroom_turn(held, 0, settings_value("Miscellaneous", 0.0f) != 0.0f, x, y, dt);
}

void th_sound(const Gizmo *g, int click) {
    if (click) sound_ui(g, SOUND_UI_CLICK);
    else sound_ui_hover(g);
}

/* L1 / R1 the theme leaves: the page's tab before or after, as the menus' pad presses it. */
int th_page_tab(int dir) {
    const Gizmo *t = page_tab(nav_page(), dir);
    if (!t) return 0;
    sound_ui(t, SOUND_UI_CLICK);
    g_th_nav->status[0] = 0;
    press_gizmo(g_th_nav, t, 0);
    return 1;
}
