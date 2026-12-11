/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The menus' input: the gizmos' codes and actions, the pages, the game's pointer and keys, the tooltips and a page
   drawn. */

#include "apps.h"
#include "cartool.h"
#include "common.h"
#include "display.h"
#include "drone.h"
#include "garage.h"
#include "hud.h"
#include "main_internal.h"
#include "menu.h"
#include "menumouse.h"
#include "nav.h"
#include "net.h"
#include "netdl.h"
#include "physics.h"
#include "plat.h"
#include "port.h"
#include "race.h"
#include "settings.h"
#include "sound.h"
#include "spin.h"
#include "studio.h"
#include "textinput.h"
#include "ui.h"
#include "uikeys.h"

#include <math.h>

static int g_room_right; /* the showroom took the right button's press, until a release */

#define PAGE_CIRCUITS "SELECTCIRCUITPAGE"

/* The showroom a left press goes to, else 0. The press goes to one widget, as any press: the layer's first (its
   buttons, the navbar: its tabs and its own rectangle), then the page's, the last that holds the point. The showroom (a
   widget of the page, its picture's rectangle: on MAIN MENU almost the whole screen, under the layer's navbar) takes it
   only when it is that widget: never over a tab, a button of the layer, nor a widget of the page placed after it. */
static const Tab *tab_under(const Layer *layer, int branch, int x, int y);

/* Run_Code (the exe's table, spec_menus_avant_piste 1.2). Codes the port does not run are logged once. */
int run_code(Nav *nav, const char *code) {
    if (!code || !code[0]) {
        return 0;
    }
    if (str_eq(code, "Reset Main Nav Menu")) {
        set_branch(nav->branch, 0);
    } else if (str_eq(code, "Check, then goto Main")) {
        /* The game's code 15: with a session loaded and the replay studio's edited flag up, the confirmation first;
           else the session is left. */
        if (race_active() && race_replay_mode_on() && studio_edited()) {
            str_copy(g_delayed, sizeof(g_delayed), code);
            nav_open(PAGE_CONFIRM);
            return 1;
        }
        if (race_active()) {
            leave_session();
        }
        nav_open(PAGE_MAIN);
    } else if (str_eq(code, "Check, then goto practice")) {
        goto_mode(code, GAME_MODE_PRACTICE, PAGE_CIRCUITS);
    } else if (str_eq(code, "Check, then goto quickrace")) {
        goto_mode(code, GAME_MODE_QUICKRACE, PAGE_CIRCUITS);
    } else if (str_eq(code, "Check, then goto grandprix")) {
        goto_mode(code, GAME_MODE_GRANDPRIX, PAGE_CIRCUITS);
    } else if (str_eq(code, "Check, then goto championship")) {
        /* The game's code 9: nothing while a session is loaded; else the current season's page when the career has
           one. */
        if (!race_active()) {
            nav_set_game_mode(GAME_MODE_CHAMPIONSHIP);
            nav_open(apps_season_current() ? "CAREER_PAGE_ONE" : "CAREER_SEASON_SELECT");
        }
    } else if (str_eq(code, "Check, then goto replay")) {
        /* The game's code 13: game mode 6 and the replay files, the studio once a replay is loaded; a session of
           another mode is left first (confirmation). */
        if (race_active() && race_replay_mode_on()) {
            nav_open("REPLAY STUDIO PAGE");
        } else if (race_active()) {
            str_copy(g_delayed, sizeof(g_delayed), code);
            nav_open(PAGE_CONFIRM);
        } else {
            nav_set_game_mode(GAME_MODE_REPLAY);
            nav_open("REPLAY MINIMIZED");
        }
    } else if (str_eq(code, "Check, then exit game")) {
        /* The game's code 14: the EXIT GAME page (credits), after a confirmation when a session is loaded. */
        if (race_active()) {
            str_copy(g_delayed, sizeof(g_delayed), code);
            nav_open(PAGE_CONFIRM);
        } else {
            nav_open(PAGE_EXIT);
        }
    } else if (str_eq(code, "Run delayed Action")) {
        char code_copy[MENU_NAME];
        str_copy(code_copy, sizeof(code_copy), g_delayed);
        g_delayed[0] = 0;
        if (race_active()) {
            leave_session();
        }
        if (code_copy[0]) {
            run_code(nav, code_copy);
        }
    } else if (str_eq(code, "Toggle Credits")) {
        nav_toggle_credits();
    } else if (str_eq(code, "Multi Filter add all")) {
        apps_ai_filter(1);
    } else if (str_eq(code, "Multi Filter remove all")) {
        apps_ai_filter(0);
    } else if (str_eq(code, "Multi Filter invert all")) {
        apps_ai_filter(2);
    } else if (strncmp(code, "Check, then goto multiplayer", 28) == 0 || str_eq(code, "Initiate multiplayer Join")) {
        /* The Connect tabs (spec_multijoueur 3.1): game mode 5 and the server list (JOIN, its LAN search at once with
           Gamelist AutoRefresh (LAN)), the creation page (CREATE), the network settings (SETTINGS); a loaded session of
           another mode is left first. Without the network (the Vita for now, plat_net_available) the message. */
        if (!plat_net_available()) {
            str_copy(nav->status, nav->cap, "Multiplayer is not available in this port");
        } else if (str_eq(code, "Initiate multiplayer Join")) {
            /* The password page's Enter: LOAD GAME with the password typed. */
            apps_button("APP_BUTTON_MULTIPLAYER_JOIN");
        } else {
            char dir[PATH_CAP];
            int join = strstr(code, "join") != 0, create = strstr(code, "create") != 0;
            net_profile_dir(dir, sizeof(dir));
            net_options_load(dir);
            if (create) {
                /* The creation page's three fields show Multiplayer.ini's values (spec_multijoueur 2, 3.4). */
                textinput_set("TEXTINPUT_MULTIGAMENAME", net_server_text(0));
                textinput_set("TEXTINPUT_MULTIGAMEPASSWORD", net_server_text(1));
                textinput_set("TEXTINPUT_SERVERMOTD", net_server_text(2));
                /* What opening a server means (docs/MULTIPLAYER.md, step 3): its players may download what it runs. */
                apps_set_message(net_downloads_served()
                                     ? "Opening a server lets its players download what it runs (series, track, cars)"
                                     : "Its players cannot download its files: Mod downloads is off (the launcher)");
            }
            goto_mode(code, GAME_MODE_MULTIPLAYER, join ? "MPLOBBY" : create ? "MULTIPLAYER_CREATEGAME" : "MPSETTINGS");
            /* The favourites (MPLOBBY_FR_AND_BK's list, bookmarks.xml), asked with the list. */
            if (join) net_bookmarks_load(dir);
            /* The list at the page's activation: the game refreshes it when its type is the LAN and Gamelist
               AutoRefresh (LAN) is on; the port's Internet list fills by itself (~Internet List, the author's wish). */
            if (join && !race_active() &&
                ((net_option("Multiplayer Enum Type", 1) > 0.5f && port_on(PORT_INTERNET_LIST)) || net_option("Gamelist AutoRefresh (LAN)", 1) > 0.5f))
                net_list_refresh();
        }
    } else {
        static char last[MENU_NAME];
        if (!str_eq(last, code)) {
            char line[160];
            str_copy(last, sizeof(last), code);
            snprintf(line, sizeof(line), "nav: code not run \"%s\"", code);
            log_line(line);
        }
        return 0;
    }
    return 1;
}

/* The PC's Enter on the session's pictures (spec_menus_seance_options 2.4, 5.4, 5.5), Select on the Vita: on a
   picture of caption "MIN" (CHAT_EXPANDED) it opens REPLAY_FULLSCREEN, on "MAX" (that page) it goes back; on the
   studio's maximized page ("Press Enter For Fullscreen") it hides the studio, the replay alone over the screen, and
   shows it again. */
const Page *g_bare_page; /* the studio page shown bare, 0 when none */

static const Gizmo *page_gizmo(const Page *page, const char *kind) {
    int i;
    for (i = 0; page && i < page->gizmo_count; i++) {
        if (str_eq(page->gizmos[i].kind, kind)) return &page->gizmos[i];
    }
    return 0;
}

void enter_on_picture(const Page *page) {
    const Gizmo *pic = page_gizmo(page, "APP_PICTURE_REPLAYDISPLAY");
    if (!race_active() || !page || page->modal) return;
    if (pic && str_eq(pic->caption, "MIN")) {
        nav_open("REPLAY_FULLSCREEN");
    } else if (pic && str_eq(pic->caption, "MAX")) {
        nav_back(1);
    } else if (page_gizmo(page, "APP_RF_FULLDISPLAY")) {
        g_bare_page = g_bare_page == page ? 0 : page;
    }
}

/* The full display of the bare studio page, else 0 (a page left is never bare again). */
const Gizmo *bare_display(const Page *page) {
    if (g_bare_page && g_bare_page != page) g_bare_page = 0;
    return g_bare_page ? page_gizmo(page, "APP_RF_FULLDISPLAY") : 0;
}

/* The drone camera's XInput pad (drone.h drone_pad_allow), once a frame after the pad is read: the drone's only where
   its picture is the whole screen and no menu is there to navigate: in the car (not under the box of Escape), on the
   monitor's picture over the screen (REPLAY_FULLSCREEN, its picture "MAX" alone: Enter, or Back on the pad) and on the
   studio shown bare; never under a dialog or the download's question. The monitor's window and the studio's page keep
   the whole pad for the menus' navigation (its cursor, lists, tabs and pages): the drone flies there with the keyboard
   and the mouse. While the pad is the drone's, its sticks, triggers, LB, RB and the cross pad's up and down are taken
   from the menus' pad too (the pad's pointer, the free look in the car), and one held then stays taken until it is let
   go, as on the menus' capture; Start, A, B, X, Y, Back and the cross pad's left and right stay the menus'. */
void drone_pad_frame(PlatPad *pad) {
    static unsigned held;
    static int sticks;
    const unsigned mine = PLAT_BTN_L1 | PLAT_BTN_R1 | PLAT_BTN_LTRIGGER | PLAT_BTN_RTRIGGER | PLAT_BTN_UP | PLAT_BTN_DOWN;
    const Page *page = nav_page();
    const Gizmo *pic;
    const char *labels[4];
    int sel = 0, place = 0, owned;
    if (race_driving()) {
        place = !race_exit_menu(labels, 4, &sel);
    } else if (race_active() && page && !page->modal && netdl_client_state() != NETDL_ASK) {
        pic = page_gizmo(page, "APP_PICTURE_REPLAYDISPLAY");
        place = bare_display(page) || (pic && str_eq(pic->caption, "MAX"));
    }
    drone_pad_allow(place);
    owned = drone_pad_owned();
    if (owned) {
        held |= pad->buttons & mine;
        sticks = 1;
    }
    held &= pad->buttons;
    pad->buttons &= ~held;
    if (sticks) {
        int rest = abs((int)pad->lx - 128) <= 40 && abs((int)pad->ly - 128) <= 40 && abs((int)pad->rx - 128) <= 40 && abs((int)pad->ry - 128) <= 40;
        if (rest && !owned) sticks = 0;
        else pad->lx = pad->ly = pad->rx = pad->ry = 128;
    }
}

/* The page handlers hear of a new current page once (apps_page_shown: lists refilled, proposed names...): at the end of
   the frame, or before a SimulateClick presses a gizmo of the page just opened. */
static const Page *g_shown_page;

void page_shown_check(void) {
    if (nav_page() != g_shown_page) {
        /* A box of the page left gives the game's keyboard back (its text kept). */
        if (g_shown_page) textinput_blur();
        g_shown_page = nav_page();
        apps_page_shown(g_shown_page);
    }
}

void main_menu_forget(void) {
    if (g_shown_page) textinput_blur();
    g_shown_page = 0;
    g_bare_page = 0;
    game_pointer_off();
    g_img.anim = 0;
}

/* The OSC's Actions in their order (spec_menus_seance_options 1.2, 1.6). SimulateClick presses the gizmo of that Name
   on the page just opened (a text box: the keyboard opens). on: only the blocks of that trigger (GIZMO_ON_CLICK at the
   game mouse's press, GIZMO_ON_RELEASE at its release, spec_pc_video 9.8.2), -1 the blocks of both (a press of the
   finger, the pad, a target of the keyboard, SimulateClick). The game keeps the Focus and LostFocus blocks and never
   runs them, nor a block of another name (spec_pc_video 9.8.12). */
static void run_actions_on(Nav *nav, const Gizmo *g, int depth, int on) {
    int i;
    for (i = 0; i < g->action_count; i++) {
        const GizmoAction *a = &g->actions[i];
        if (on >= 0 && a->trigger != on) continue;
        if (a->trigger != GIZMO_ON_CLICK && a->trigger != GIZMO_ON_RELEASE) continue;
        if (a->type == GIZMO_DO_PAGE) {
            nav_open(a->value);
        } else if (a->type == GIZMO_RUN_CODE) {
            run_code(nav, a->value);
        } else if (a->type == GIZMO_LAST_PAGE) {
            nav_back(1);
        } else if (a->type == GIZMO_SIMULATE_CLICK && depth < 2) {
            const Gizmo *target;
            page_shown_check();
            target = menu_named_gizmo(nav_page(), a->value);
            if (target && nav_widget_state(target) == WIDGET_SHOWN) press_gizmo(nav, target, depth + 1);
        }
    }
}

void run_actions(Nav *nav, const Gizmo *g, int depth) {
    run_actions_on(nav, g, depth, -1);
}

/* The class's own action, before the OSC's (spec_menus_seance_options 1.2): 0 lets them run, -1 skips them. */
static int class_click(Nav *nav, const Gizmo *g) {
    if (str_eq(g->kind, "APP_BUTTON_EXITGAME")) {
        /* EXIT (id 0x73): it opens its page, and on that page it quits the game. */
        const GizmoAction *to = gizmo_action(g, GIZMO_DO_PAGE);
        if (to && nav_is(to->value)) {
            *nav->running = 0;
            return -1;
        }
        return 0;
    }
    if (monitor_button(g->kind) && race_active()) {
        /* BasicControlNav: with a session, the monitor instead of the OSC page. */
        nav_open(PAGE_MONITOR);
        return -1;
    }
    if (str_eq(g->kind, "APP_BUTTON_BACKTOMAIN") && race_active()) {
        int champ = nav_game_mode() == GAME_MODE_CHAMPIONSHIP;
        leave_session();
        if (champ) {
            /* LEAVE TRACK in a championship: CAREER_PAGE_ONE and "Reset Main Nav Menu"; the button answers -1, the
               OSC's Do_Page MAIN MENU does not happen. */
            run_code(nav, "Reset Main Nav Menu");
            nav_open("CAREER_PAGE_ONE");
            return -1;
        }
    }
    if (text_box(g)) {
        textinput_box_font(ui_attr_font(menu_gizmo_attribute(g_menu, g), 0));
        textinput_open(g->kind);
        return 0;
    }
    return apps_button(g->kind);
}

/* A press on a gizmo outside of the cursor (SimulateClick, the page's EnterTarget): as a press at its centre. */
void press_gizmo(Nav *nav, const Gizmo *g, int depth) {
    if (apps_owns(g->kind)) {
        int w, h;
        gizmo_box(g, &w, &h);
        if (apps_click(g, w, h, g->x + w / 2, g->y + h / 2) <= 0) return;
    } else if (class_click(nav, g) < 0) {
        return;
    }
    run_actions(nav, g, depth);
}

/* The page's EnterTarget, pressed when the keyboard is closed with Enter (the PC's Enter key in a text box), or its
   EscTarget (the game's keys, below): a press and a release of the gizmo, all its actions (spec_pc_video 9.8.8). */
void press_target(Nav *nav, int esc) {
    const Page *page = nav_page();
    const Gizmo *target = page ? menu_named_gizmo(page, esc ? page->esc_target : page->enter_target) : 0;
    if (target && nav_widget_state(target) == WIDGET_SHOWN) press_gizmo(nav, target, 0);
}

void press_enter_target(Nav *nav) {
    press_target(nav, 0);
}

/* A navbar tab chosen: the panel stays open with it highlighted, then its page or its code. */
void press_tab(Nav *nav, const Layer *layer, int branch, const Tab *tab) {
    Tab picked = *tab;
    g_nav_child = (int)(tab - layer->navbar.branches[branch]);
    if (!(picked.do_page[0] && nav_open(picked.do_page)) && picked.run_code[0]) {
        run_code(nav, picked.run_code);
    }
}

/* A press of the navbar's opening buttons: open its branch on MAIN MENU, or fold it. */
void press_branch(const Gizmo *g, int *branch) {
    int opening = *branch != g->branch;
    set_branch(branch, opening ? g->branch : 0);
    if (opening) nav_open(PAGE_MAIN);
}

/* The game's mouse in the menus (port choice ~Touch Gestures off: the PC's mouse, and the touch screen as its left
   button; spec_pc_video 9.8, PORTING "Menu mouse (PC) and touch screen (Vita)"): one event a frame
   (menumouse.h), the widget pressed keeping the button until the release, wherever the cursor goes. A button runs its
   Click actions at the press, its class's action and its Release actions at a release over it (a navbar branch the
   same, by the block that names it); a text box takes the keyboard at the press; lists, spinners, sliders and check
   boxes act at the press and follow the button held (apps_pointer); the navbar's tabs and the monitor's camera buttons
   act at a release over them; the wheel moves the list under the cursor one line; a left drag on the showroom turns
   the car (spin_showroom_turn); the right and middle buttons do nothing (the showroom's right button only drags in a
   mode of the game the port has not: spec_pc_video 9.8.10). A left press first takes the keyboard back from the box
   that has it (textinput_blur, its text kept). Returns the gizmo the held button keeps (no other hover meanwhile). */
enum { PTR_NONE, PTR_BUTTON, PTR_CLASS_BUTTON, PTR_WIDGET, PTR_TAB, PTR_CAM, PTR_SHOWROOM, PTR_GEARBAR };

/* The keyboard on the gear list of a car of more than seven gears (apps.h): the queue gives the arrows at every frame
   they are held (their mode, uikeys.c); the list moves at the press, then after 0.3 s every 0.04 s (the queue's repeat
   at Key Repeat Rate 1): Up / Down a gear, Page Up / Down seven, Home / End the first and the last. bits: the keys
   queued this frame with the pointer over the list (1 up, 2 down, 4 page up, 8 page down, 16 home, 32 end). */
void gear_list_keys(unsigned bits) {
    static const int step[6] = {-1, 1, -7, 7, -PHYS_GEARS_MAX, PHYS_GEARS_MAX};
    static uint64_t next[6];
    static unsigned held;
    uint64_t now = thread_now_us();
    int k;
    for (k = 0; k < 6; k++) {
        unsigned b = 1u << k;
        if (!(bits & b)) {
            held &= ~b;
        } else if (!(held & b)) {
            held |= b;
            next[k] = now + 300000;
            garage_gear_scroll(step[k]);
        } else if (now >= next[k]) {
            next[k] += 40000;
            garage_gear_scroll(step[k]);
        }
    }
}
static struct {
    MenuMouse m;
    int on;          /* run at the frame before (else it starts again from the buttons as they are) */
    uint64_t t;      /* that frame's time */
    int what;        /* PTR_* of the press */
    const Gizmo *g;  /* the gizmo pressed, its box */
    int w, h;
    const Tab *tab;
    int cam;
} g_gm;

/* Not run this frame (the car, a text typed, a control captured, the finger's choice): no event is kept. */
void game_pointer_off(void) {
    g_gm.on = 0;
    g_gm.what = PTR_NONE;
    g_img.on = 0;
    g_img.hover = 0;
    g_img.pressed = 0;
}

static const Gizmo *showroom_pressed(const Layer *layer, const Page *page, int branch, int x, int y) {
    int i;
    if (tab_under(layer, branch, x, y) || navbar_at(layer, x, y) || layer_gizmo_at(layer, x, y)) return 0;
    for (i = page ? page->gizmo_count - 1 : -1; i >= 0; i--) {
        const Gizmo *g = &page->gizmos[i];
        int w, h;
        if (skip_gizmo(g)) continue;
        if (spinner_gizmo(g->kind)) {
            gizmo_box(g, &w, &h);
            if (point_in_rect(x, y, g->x, g->y, w, h)) return g;
        } else if (hit_box(g, x, y, &w, &h)) {
            return 0;
        }
    }
    return 0;
}

/* The gizmo g is among those under the point (its press would reach it). */
static int gizmo_under(const Layer *layer, const Page *page, const Gizmo *g, int x, int y) {
    int depth;
    for (depth = 0; depth < 4; depth++) {
        int w, h;
        const Gizmo *at = hit_gizmo(layer, page, x, y, &w, &h, depth);
        if (!at) return 0;
        if (at == g) return 1;
    }
    return 0;
}

/* The port's pad (L1 / R1: a PC's LB / RB; port tool, the game has no pad navigation): the page's tabs, the gizmos of a
   "tab" AttributeSet on the row of its tab buttons (those that open a page), left to right; the page's own tab is the
   picture among them without an action (or a button opening the page itself). The tab button before or after it. */
const Gizmo *page_tab(const Page *page, int dir) {
    const Gizmo *tabs[24];
    int n = 0, i, j, k, cur = -1, row = -1000;
    unsigned opens = 0; /* bit i: tabs[i] opens a page */
    if (!page || page->modal) return 0;
    for (k = 0; k < 2; k++) {
        /* The buttons first (their row), then the pictures on that row. */
        for (i = 0; i < page->gizmo_count && n < 24; i++) {
            const Gizmo *g = &page->gizmos[i];
            const char *a = g->attribute;
            int tab = 0, page_action = 0;
            for (; *a && !tab; a++) {
                tab = (a == g->attribute || a[-1] == '_' || a[-1] == ' ') && (a[0] | 32) == 't' && (a[1] | 32) == 'a' && (a[2] | 32) == 'b' &&
                      (a[3] == 0 || a[3] == '_' || a[3] == ' ');
            }
            for (j = 0; j < g->action_count; j++) page_action |= g->actions[j].type == GIZMO_DO_PAGE;
            if (!tab || nav_widget_state(g) != WIDGET_SHOWN || (k == 0) != page_action) continue;
            if (k == 0 && row == -1000) row = g->y;
            if (g->y < row - 8 || g->y > row + 8) continue;
            for (j = n; j > 0 && tabs[j - 1]->x > g->x; j--) tabs[j] = tabs[j - 1];
            opens = (opens & ((1u << j) - 1u)) | ((opens >> j) << (j + 1)) | ((unsigned)page_action << j);
            tabs[j] = g;
            n++;
        }
    }
    for (i = 0; i < n && cur < 0; i++) {
        if (!((opens >> i) & 1u)) cur = i;
        for (j = 0; j < tabs[i]->action_count; j++) {
            if (tabs[i]->actions[j].type == GIZMO_DO_PAGE && str_eq(tabs[i]->actions[j].value, page->name)) cur = i;
        }
    }
    if (n < 2 || cur < 0) return 0;
    for (i = 1; i < n; i++) {
        k = ((cur + dir * i) % n + n) % n;
        if ((opens >> k) & 1u) return tabs[k];
    }
    return 0;
}

static const Tab *tab_under(const Layer *layer, int branch, int x, int y) {
    return branch && layer->has_navbar && !navbar_sliding() ? hit_tab(layer, branch, x, y) : 0;
}

const Gizmo *game_pointer(Nav *nav, const Layer *layer, const Page *page, int *branch, int x, int y, unsigned buttons, int wheel) {
    MenuMouseEvent ev;
    uint64_t now = thread_now_us();
    float dt = g_gm.on ? (float)(now - g_gm.t) * 1e-6f : 0.0f;
    if (!g_gm.on) {
        menumouse_reset(&g_gm.m, buttons);
        g_gm.on = 1;
        g_gm.what = PTR_NONE;
    }
    g_gm.t = now;
    ev = menumouse_event(&g_gm.m, buttons, wheel, dt);
    /* A left press takes the keyboard back from a text box first (at the press, not at a double-click). */
    if (ev == MM_PRESS && textinput_keys_mode()) textinput_blur();
    if (ev == MM_PRESS || ev == MM_DOUBLE) {
        const Tab *tab = tab_under(layer, *branch, x, y);
        int cb = cam_button_at(x, y), depth;
        g_gm.what = PTR_NONE;
        g_gm.g = 0;
        nav->status[0] = 0;
        sound_ui(cb >= 0 ? &g_cam_gizmo[cb] : sounding_gizmo(layer, page, x, y, GIZMO_SOUND_CLICK), SOUND_UI_CLICK);
        if (cb >= 0) {
            g_gm.what = PTR_CAM;
            g_gm.cam = cb;
        } else if (tab || (navbar_at(layer, x, y) && !layer_gizmo_at(layer, x, y))) {
            /* The navbar, a widget of the layer: nothing at the press, the tab under the pointer at the release
               (spec_pc_video 9.8.7); it takes the press before the page's widgets (the showroom). */
            g_gm.what = PTR_TAB;
            g_gm.tab = tab;
        } else if (showroom_pressed(layer, page, *branch, x, y)) {
            /* The showroom's left press: the drag, until the release. */
            g_gm.what = PTR_SHOWROOM;
        } else if (apps_gear_bar_pointer(page, x, y, APPS_POINTER_PRESS, 0.0f)) {
            /* The bar of the GENERAL page's gear list (a car of more than seven gears, apps.h): a select box's bar until
               the release. */
            g_gm.what = PTR_GEARBAR;
        } else {
            for (depth = 0; depth < 4; depth++) {
                int w, h, r;
                const Gizmo *g = hit_gizmo(layer, page, x, y, &w, &h, depth);
                /* A greyed button takes the press and does nothing. */
                if (!g || nav_widget_state(g) == WIDGET_DISABLED) break;
                g_gm.g = g;
                g_gm.w = w;
                g_gm.h = h;
                if (apps_owns(g->kind)) {
                    r = apps_pointer(g, w, h, x, y, APPS_POINTER_PRESS, 0.0f, dt);
                    if (!r) continue;
                    g_gm.what = r == APPS_POINTER_BUTTON ? PTR_CLASS_BUTTON : PTR_WIDGET;
                    if (r > 0) run_actions_on(nav, g, 0, GIZMO_ON_CLICK);
                    break;
                }
                g_gm.what = PTR_BUTTON;
                if (g->branch) {
                    if (g->branch_trigger == GIZMO_ON_CLICK) press_branch(g, branch);
                    break;
                }
                if (text_box(g) && class_click(nav, g) < 0) break;
                run_actions_on(nav, g, 0, GIZMO_ON_CLICK);
                break;
            }
        }
    } else if (ev == MM_HELD) {
        if (g_gm.what == PTR_WIDGET) apps_pointer(g_gm.g, g_gm.w, g_gm.h, x, y, APPS_POINTER_HELD, g_gm.m.held, dt);
        else if (g_gm.what == PTR_GEARBAR) apps_gear_bar_pointer(page, x, y, APPS_POINTER_HELD, g_gm.m.held);
    } else if (ev == MM_RELEASE) {
        int what = g_gm.what;
        const Gizmo *g = g_gm.g;
        g_gm.what = PTR_NONE;
        if (what == PTR_GEARBAR) apps_gear_bar_pointer(page, x, y, APPS_POINTER_RELEASE, g_gm.m.held);
        if (apps_drag_active()) {
            /* A setup dragged: the widget under the pointer takes it (spec_pages_osc T8). */
            int dw, dh;
            const Gizmo *under = hit_gizmo(layer, page, x, y, &dw, &dh, 0);
            apps_drop(under, dw, dh, x, y);
        }
        if (what == PTR_WIDGET) {
            apps_pointer(g, g_gm.w, g_gm.h, x, y, APPS_POINTER_RELEASE, g_gm.m.held, dt);
            sound_ui(g, SOUND_UI_RELEASE);
            run_actions_on(nav, g, 0, GIZMO_ON_RELEASE);
        } else if (what == PTR_CAM) {
            if (cam_button_at(x, y) == g_gm.cam) {
                sound_ui(&g_cam_gizmo[g_gm.cam], SOUND_UI_RELEASE);
                race_camera_press(g_gm.cam);
            }
        } else if (what == PTR_TAB) {
            /* The tab under the pointer at the release (the navbar kept the button since the press). */
            const Tab *t = tab_under(layer, *branch, x, y);
            if (t) press_tab(nav, layer, *branch, t);
        } else if ((what == PTR_BUTTON || what == PTR_CLASS_BUTTON) && nav_widget_state(g) == WIDGET_SHOWN &&
                   gizmo_under(layer, page, g, x, y)) {
            /* Released over the button: its class's action, then its Release actions (9.8.2). */
            int r = 1;
            sound_ui(g, SOUND_UI_RELEASE);
            if (what == PTR_CLASS_BUTTON) r = apps_click(g, g_gm.w, g_gm.h, x, y);
            else if (g->branch) r = 0;
            else if (!text_box(g) && class_click(nav, g) < 0) r = -1;
            if (g->branch && g->branch_trigger == GIZMO_ON_RELEASE) press_branch(g, branch);
            if (r > 0) run_actions_on(nav, g, 0, GIZMO_ON_RELEASE);
        }
    } else if (ev == MM_RIGHT_PRESS) {
        /* The right button: the classes that answer it (the session's grid: a driver's laps, apps_right_press). */
        int w, h;
        const Gizmo *g = hit_gizmo(layer, page, x, y, &w, &h, 0);
        /* A class that answers it plays the widget's click sound (its method +0x4C returns 0). The showroom keeps its
           right button until a release (the camera's distance and the car's move with Miscellaneous,
           spin_showroom_turn). */
        int rp = g && apps_owns(g->kind) ? apps_right_press(g, w, h, x, y) : 0;
        /* 2: the class answered without its sound (the replay studio's timeline). */
        if (rp == 1) sound_ui(g, SOUND_UI_CLICK);
        else if (!rp && showroom_pressed(layer, page, *branch, x, y)) g_room_right = 1;
    } else if (ev == MM_RIGHT_RELEASE) {
        /* A release lets the showroom's two buttons go. */
        g_room_right = 0;
        if (g_gm.what == PTR_SHOWROOM) g_gm.what = PTR_NONE;
    } else if (ev == MM_WHEEL_UP || ev == MM_WHEEL_DOWN) {
        /* The widget under the cursor, when it is a list: one line, forward up (9.4); a tree of vehicles (a scroll box)
           32 units (apps_wheel). */
        int w, h;
        const Gizmo *g = hit_gizmo(layer, page, x, y, &w, &h, 0);
        /* Over the gear list of a car of more than seven gears (its spinners or its bar): a gear. */
        if (apps_gear_list_at(page, x, y)) garage_gear_scroll(ev == MM_WHEEL_UP ? -1 : 1);
        else if (g && apps_is_list(g->kind)) apps_wheel(g, h, ev == MM_WHEEL_UP ? -1 : 1);
    }
    /* The buttons' images (g_img, draw_gizmo): the widget under the pointer, kept while a button holds one; the button
       the left button holds. The showroom: its drag. */
    {
        int w, h, held = ev == MM_HELD || ev == MM_RIGHT_HELD || ev == MM_MIDDLE_HELD;
        g_img.on = 1;
        g_img.dt = dt;
        if (!(held || ev == MM_RELEASE || ev == MM_RIGHT_RELEASE || ev == MM_MIDDLE_RELEASE)) {
            g_img.hover = hit_gizmo(layer, page, x, y, &w, &h, 0);
        }
        g_img.pressed = (g_gm.what == PTR_BUTTON || g_gm.what == PTR_CLASS_BUTTON) && (ev == MM_HELD || ev == MM_PRESS || ev == MM_DOUBLE) ? g_gm.g : 0;
        g_img.x = x;
        g_img.y = y;
        /* The showroom's buttons: the left one from its press there to a release (the right button's events, which
           replace the left one's in a frame, do not let it go), the right one likewise (g_room_right). */
        g_img.drag = g_gm.what == PTR_SHOWROOM && ev != MM_RELEASE;
        if (ev == MM_RELEASE) {
            if (g_gm.what == PTR_SHOWROOM) g_gm.what = PTR_NONE;
            g_room_right = 0;
        }
        g_img.drag_right = g_room_right;
    }
    return ev == MM_HELD && g_gm.what != PTR_NONE ? g_gm.g : 0;
}

/* The game's keys (spec_pc_video 9.8.8, 9.3), from its keyboard (plat_keys, DIK position codes; none on the Vita): the
   interface's queue of the frame (uikeys.h), made once a frame. In the menus it goes to the box that has the game's
   keyboard (textinput_keys), else to the page: Enter presses its EnterTarget (and the session's pictures,
   spec_menus_seance_options 2.4), Escape its EscTarget, Ctrl+F shows or hides the menus' frame counter; nothing else
   moves in the menus. In the car Escape is the exit key (the Vita's Start), as queued (no modifier); in the port's box of
   Escape the arrows and Enter also choose (the box is the port's: their presses, GK_* bits). */
UiKeys g_ui_keys;
void ui_keys_frame(void) {
    static uint64_t t0;
    uint64_t now = thread_now_us();
    float dt = t0 ? (float)(now - t0) * 1e-6f : 0.0f;
    t0 = now;
    /* Car Tool's boxes type as the game's text boxes (cartool_typing), not with the menus' page modes, where a keypad
       digit held a moment types it every frame. */
    uikeys_frame(&g_ui_keys, dt, textinput_keys_mode() || cartool_typing());
}

unsigned game_keys(void) {
    static const unsigned char dik[4] = {1, 28, 200, 208};
    static unsigned char was[256];
    unsigned char down[256];
    unsigned keys = 0;
    int i;
    plat_keys(down);
    for (i = 1; i < 4; i++) {
        if (down[dik[i]] && !was[dik[i]]) keys |= 1u << i;
    }
    memcpy(was, down, sizeof(was));
    if (uikeys_has(&g_ui_keys, 1)) keys |= GK_ESCAPE;
    return keys;
}

/* The floating tooltip of the game's mouse (spec_pc_video 9.8.13). The game makes it only when the menus' UIfont.MAS
   holds the font FTIM14BLKOUTLINED (.TGA or .BMP): not in rFactor's files, so it never shows there; a mod giving that
   font has it. Over the same widget 0.75 s (the time counted again whenever the widget under the pointer changes, kept
   while a button is held), with the player file's HUD not 0: the widget's tooltip in a box under it (3 units below;
   above it, 3 units over, when it would not fit), centred on the pointer's x of that moment kept within the widget's
   sides, pushed back into the menus' space; the box grows over 0.25 s (its size times the square of the time past the
   delay over 0.25), its width the text's at scale 1 plus a quarter of the line's height on each side, its height the
   line's; ToolTip_bg_01.tga of uibttn.mas stretched over it (none there: the box black), the text white at 1.2 times
   the menus' scale, from the box's left plus that quarter. Test word "tooltipfont=NAME" takes another sheet (port tool:
   the base game has no FTIM14BLKOUTLINED). */
static struct {
    const Gizmo *g, *shown;
    float t, cx;
} g_tip;

/* A justification code's shift of a w x h box anchored at a point (0 left, 1 right, 2 centred; 3 to 5 the same at the
   bottom; 6 to 8 centred vertically). */
static void just_shift(int just, float w, float h, float *dx, float *dy) {
    int col = just >= 0 && just <= 8 ? just % 3 : 0, row = just >= 0 && just <= 8 ? just / 3 : 0;
    *dx = col == 1 ? -w : col == 2 ? -0.5f * w : 0.0f;
    *dy = row == 1 ? -h : row == 2 ? -0.5f * h : 0.0f;
}

void tooltip_draw(void) {
    const Gizmo *g = g_img.on ? g_img.hover : 0;
    const TipStyle *st;
    const char *lines[3];
    int w, h, n = 0, k;
    float s, t, W = 0, H = 0, bw, bh, cx, x0, y0, dx, dy, cell;
    if (g != g_tip.g) {
        g_tip.g = g;
        g_tip.t = 0.0f;
        g_tip.shown = 0;
    } else if (g_tip.t < 1.0f) {
        g_tip.t += g_img.dt;
    }
    if (!g) return;
    st = menu_tip(g_menu, g->tip);
    lines[0] = g->tooltip;
    lines[1] = st->line2;
    lines[2] = st->line3;
    /* The lines: as many as the last that is not empty (a TOOLTIP3 alone gives three, the first two empty). */
    for (k = 0; k < 3; k++) {
        if (lines[k][0]) n = k + 1;
    }
    /* Message Center Detail of the player file not 0 (not HUD, spec_interface_restante 4.2). */
    if (g_tip.t < 0.75f || !n || settings_value("Message Center Detail", 3.0f) == 0.0f || !ui_sheet_has(g_tip_font)) return;
    if (g_tip.shown != g) {
        g_tip.shown = g;
        g_tip.cx = (float)g_img.x;
    }
    /* Measured at the widget's ToolTipFontScale (the box holds its text): the widest line, truncated once; the tallest,
       the font's height less 2 at that scale, truncated; then as fractions of 800 and 600. */
    cell = ui_sheet_height(g_tip_font);
    for (k = 0; k < n; k++) {
        float lw, lh;
        if (!lines[k][0]) continue;
        lw = floorf(ui_sheet_width(g_tip_font, lines[k]) * st->scale[0]) / 800.0f;
        lh = floorf((cell - 2.0f) * st->scale[1]) / 600.0f;
        if (lw > W) W = lw;
        if (lh > H) H = lh;
    }
    t = g_tip.t - 0.75f;
    s = t < 0.25f ? (t / 0.25f) * (t / 0.25f) : 1.0f;
    /* The box, in fractions of the zone as the game computes it: its width the text's plus a quarter of the line's
       height on each side (a fraction of 600 added to one of 800, read literally), its height n lines; centred on the
       pointer's x of its first frame kept within the widget's sides; 3 units under the widget, or over it when n lines
       would pass the bottom; kept in the zone. */
    gizmo_box(g, &w, &h);
    bw = (0.25f * H + 0.25f * H + W) * s;
    bh = (float)n * H * s;
    cx = g_tip.cx / 800.0f;
    if (cx > (float)(g->x + w) / 800.0f) cx = (float)(g->x + w) / 800.0f;
    if (cx < (float)g->x / 800.0f) cx = (float)g->x / 800.0f;
    x0 = cx - 0.5f * bw;
    y0 = (float)(g->y + h + 3) / 600.0f;
    if (y0 > 1.0f - (float)n * H) y0 = (float)(g->y - 3) / 600.0f - bh;
    if (x0 < 0.0f) x0 = 0.0f;
    if (x0 > 1.0f - bw) x0 = 1.0f - bw;
    if (y0 < 0.0f) y0 = 0.0f;
    if (y0 > 1.0f - bh) y0 = 1.0f - bh;
    /* The background: ToolTipBGMap of uibttn.mas under ToolTipBGColorARGB (the colour alone without the picture),
       placed by ToolTipTextJustification as the text is (M). */
    just_shift(st->just, bw * 800.0f, bh * 600.0f, &dx, &dy);
    {
        float bx = x0 * 800.0f + dx, by = y0 * 600.0f + dy;
        if (!ui_surface_tint(st->bg_map, bx, by, bw * 800.0f, bh * 600.0f, st->bg)) ui_rectf(bx, by, bw * 800.0f, bh * 600.0f, st->bg);
        /* Line k at (a quarter of the line's height, k / n) of the box, in the key's colour and justification, at
           ToolTipFontScale times the growth. */
        for (k = 0; k < n; k++) {
            float ax = bx + 0.25f * H * s * 800.0f, ay = by + (float)k / (float)n * bh * 600.0f, tx, ty;
            if (!lines[k][0]) continue;
            just_shift(st->just, ui_sheet_width(g_tip_font, lines[k]) * st->scale[0] * s, cell * st->scale[1] * s, &tx, &ty);
            ui_sheet_text(g_tip_font, ax + tx, ay + ty, st->scale[0] * s, st->scale[1] * s, st->color, lines[k]);
        }
    }
}

void menu_fps_draw(void) {
    char text[16];
    const char *font = g_menu && g_menu->system_font[0] ? g_menu->system_font : "12fonttest";
    float w, h;
    if (!g_mfps.on || g_mfps.fps < 0) return;
    snprintf(text, sizeof(text), "%d", g_mfps.fps);
    /* The game's measure: the width once truncated, the height that of the font less 2 (spec_pc_video 9.1). */
    w = floorf(ui_text_width(font, text));
    h = floorf(ui_font_height(font) - 2.0f);
    if (w > 0.0f && h > 0.0f) ui_text(font, w, h, 0, text);
}

/* Tab in a box that has the game's keyboard: the keyboard goes to the next text box of the page after it, else the
   first from the page's start before it; none, it stays. The game asks only whether the box takes the keyboard; the
   port also passes over the boxes it hides (network). */
void next_text_box(const Page *page) {
    int i, at = -1, n = page ? page->gizmo_count : 0;
    for (i = 0; i < n && at < 0; i++) {
        if (text_box(&page->gizmos[i]) && str_eq(page->gizmos[i].kind, textinput_kind())) at = i;
    }
    for (i = 1; at >= 0 && i < n; i++) {
        const Gizmo *g = &page->gizmos[(at + i) % n];
        if (text_box(g) && nav_widget_state(g) != WIDGET_HIDDEN && !g->port_hidden) {
            textinput_blur();
            textinput_box_font(ui_attr_font(menu_gizmo_attribute(g_menu, g), 0));
        textinput_open(g->kind);
            return;
        }
    }
}

/* The box of Escape in the car under the game's mouse (spec_pc_video 9.3): the line under the pointer is the one lit;
   the left button let go (wherever it went down) picks the line under the pointer, and none leaves the box open. The
   box and its lines are the port's (hud_exit_menu). */
void exit_menu_mouse(const char **labels) {
    static unsigned was;
    PlatMouse m;
    int n, sel = 0, line;
    plat_mouse(&m);
    n = race_exit_menu(labels, 4, &sel);
    line = m.present && m.inside ? hud_exit_menu_line(labels, n, SCREEN_W, SCREEN_H, (float)m.x, (float)m.y) : -1;
    if (line >= 0) race_exit_select(line);
    if (!(m.buttons & PLAT_MOUSE_LEFT) && (was & PLAT_MOUSE_LEFT) && line >= 0) race_exit_key(0, 0, 1, 0);
    was = m.buttons;
}

/* The menus' right stick (the port's pad): pushed past a third, the rows it scrolls this frame, its push times the port's
   steps (display_menu_ticks) counted in a row every 600; + down. */
int stick_rows(int stick, int ticks, int *accum) {
    int ry = stick - 128, rows = 0;
    if (ry > 40 || ry < -40) {
        *accum += ry * ticks;
        while (*accum > 600) {
            rows++;
            *accum -= 600;
        }
        while (*accum < -600) {
            rows--;
            *accum += 600;
        }
    } else {
        *accum = 0;
    }
    return rows;
}

/* Draws a page as the main loop shows it: its Surface at its origin, its gizmos, its layer's gizmos and the navbar. */
void draw_page(Layer *layer, const Page *page, int cursor_x, int cursor_y, int branch) {
    int i;
    if (page && page->surface[0]) {
        ui_surface(page->surface, page->x, page->y, page->w, page->h);
    }
    for (i = 0; page && i < page->gizmo_count; i++) {
        draw_gizmo(&page->gizmos[i], cursor_x, cursor_y, 0);
    }
    for (i = 0; i < layer->gizmo_count; i++) {
        draw_gizmo(&layer->gizmos[i], cursor_x, cursor_y, layer->gizmos[i].branch && layer->gizmos[i].branch == branch);
    }
    if (branch && layer->has_navbar && !navbar_sliding()) {
        draw_tabs(layer, branch, cursor_x, cursor_y);
    }
}
