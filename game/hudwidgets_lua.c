/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The HUD widgets written in Lua (hudwidgets.h; docs/MODDING_WIDGETS.md). They are found at each session's entry in
   the game's Mods/Widgets (modfs.h modfs_widget: the player's, and on the PC those Open-rFactor's installer puts
   there) and, on the PS Vita, first in the VPK's widgets folder (plat_widgets_dir), each described by its
   widget.ini. Every one is off until the player turns it on in the panel; one turned on runs in its own box
   (luabox.h: the sandbox of the menu themes, its own memory and time) with the widgets' interface (theme_widget.h:
   drawing, and the game's readers, nothing that acts), loaded with the session (the track's load) and drawn over the
   HUD in its box, in its own units scaled to the box. A widget in error, or slower than its share of the frame, stops
   alone: a line in log.txt, a mark in the panel; the game and the other widgets go on. */
#include "hudwidgets_int.h"

#include "apps.h"
#include "common.h"
#include "glview.h"
#include "hud.h"
#include "modfs.h"
#include "net.h"
#include "plat.h"
#include "port.h"
#include "porttext.h"
#include "rfm.h"
#include "theme_widget.h"

#include "lauxlib.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* The limits (docs/MODDING_WIDGETS.md, "The sandbox and the limits"). */
#define MEM_PC (16u << 20)           /* a widget's Lua state, bytes */
#define MEM_VITA (4u << 20)
#define LOAD_US 1000000u             /* its scripts' first run and on_load */
#define CALL_US 50000u               /* one on_draw or on_click: past it the call is stopped (a loop) */
#define SLOW_US_PC 1000u             /* a widget's time per frame drawn, on average over the window: at most */
#define SLOW_US_VITA 2000u
#define BUDGET_US_PC 3000u           /* every widget's together: past it the slowest stops */
#define BUDGET_US_VITA 5000u
#define WINDOW_US 2000000u           /* the window those averages are taken over */
#define REPORT_WINDOWS 15            /* a line of their times in log.txt every 15 windows (30 s) */
#define UNIT_LINES 1080.0f           /* a widget's unit at x 1: a pixel of a screen of 1080 lines */
#define INI_BYTES 65536              /* widget.ini: read when it is not larger */

static HudwLua *g_lua; /* this session's widgets (hudw_lua_find), HUDW_LUA_MAX of room */
static int g_lua_n;
static uint64_t g_window_start;
static unsigned g_window_frames, g_windows;

static int on_vita(void) {
    return plat_id() == PLAT_VITA;
}

/* ---- a widget's description: widget.ini ---- */

/* The pack's widget.ini read into l (its box's name and folder set): 1 a widget; 0 not one (quiet: a folder of the
   program's widgets without widget.ini) or refused (the log says why). */
static int describe(HudwLua *l, int quiet) {
    uint8_t *data = 0;
    size_t size = 0;
    char *text;
    int ok;
    if (!luabox_read(&l->box, "widget.ini", &data, &size)) {
        if (!quiet) luabox_say(&l->box, "no widget.ini in %s: not a widget", l->box.dir);
        return 0;
    }
    if (size > INI_BYTES || !(text = (char *)realloc(data, size + 1))) {
        free(data);
        luabox_say(&l->box, "its widget.ini is above %u KiB: not read", INI_BYTES / 1024u);
        return 0;
    }
    text[size] = 0;
    ok = hudw_desc_read(text, port_lang_code(), &l->desc);
    free(text);
    if (!ok) {
        luabox_say(&l->box, "asks for the widgets' interface %d, this program has 1 to %d (widget.ini's Api): not "
                   "listed", l->desc.api, HUDW_API);
        return 0;
    }
    if (l->desc.fault[0]) luabox_say(&l->box, "widget.ini: %s", l->desc.fault);
    if (!l->desc.title[0]) str_copy(l->desc.title, sizeof(l->desc.title), l->box.name);
    return 1;
}

/* ---- the list ---- */

/* The layout's key of a Lua widget: "w-" and its pack's name, A-Z a-z 0-9 _ - only (themestore.h keys). */
static void key_of(const HudwLua *l, char *out, size_t cap) {
    size_t i, n = 2;
    str_copy(out, cap, "w-");
    for (i = 0; l->box.name[i] && n + 1 < cap && n < THEMESTORE_KEY; i++) {
        char c = l->box.name[i];
        out[n++] = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ? c : '_';
    }
    out[n] = 0;
}

/* A pack found (name, its folder): listed when it is a widget, its name and key not already taken. */
static void add_pack(const char *name, const char *dir, int quiet) {
    HudwLua *l;
    char key[THEMESTORE_KEY + 1], other[THEMESTORE_KEY + 1];
    int i;
    if (g_lua_n == HUDW_LUA_MAX) {
        hudw_say("widgets: %s: not listed: %d widgets are already (the panel's room)", dir, HUDW_LUA_MAX);
        return;
    }
    l = &g_lua[g_lua_n];
    memset(l, 0, sizeof(*l));
    l->box.kind = "widget";
    l->box.log = glview_log;
    l->box.store_dir = "widgets_data/store";
    l->box.write_counts = 1;
    str_copy(l->box.name, sizeof(l->box.name), name);
    str_copy(l->box.dir, sizeof(l->box.dir), dir);
    key_of(l, key, sizeof(key));
    for (i = 0; i < g_lua_n; i++) {
        key_of(&g_lua[i], other, sizeof(other));
        if (name_fs_cmp(g_lua[i].box.name, name) == 0 || strcmp(key, other) == 0) {
            hudw_say("widgets: %s: not listed: the widget %s (%s) has its name", dir, g_lua[i].box.name,
                     g_lua[i].box.dir);
            return;
        }
    }
    if (describe(l, quiet)) g_lua_n++;
}

static int pack_order(const void *a, const void *b) {
    return strcasecmp(((const HudwLua *)a)->box.name, ((const HudwLua *)b)->box.name);
}

/* The widgets the program carries apart from Mods/Widgets (the PS Vita's VPK; none on the PC): each folder of the
   widgets' folder holding a widget.ini, by name. */
static void shipped_found(void) {
    PlatDirEntry ent;
    char dir[PATH_CAP];
    int d, first = g_lua_n;
    if (!plat_widgets_dir()[0] || (d = plat_dir_open(plat_widgets_dir())) < 0) return;
    while (plat_dir_read(d, &ent) > 0) {
        if (!ent.st.is_dir || ent.name[0] == '.') continue;
        snprintf(dir, sizeof(dir), "%s/%s", plat_widgets_dir(), ent.name);
        add_pack(ent.name, dir, 1);
    }
    plat_dir_close(d);
    if (g_lua_n - first > 1) qsort(g_lua + first, (size_t)(g_lua_n - first), sizeof(HudwLua), pack_order);
}

/* ---- a widget's life ---- */

/* game.trace's laps are recorded while a widget runs (theme_trace_keep). */
static void trace_keep(void) {
    int i, on = 0;
    for (i = 0; i < g_lua_n; i++) on |= g_lua[i].state == HUDW_LUA_RUNNING;
    theme_trace_keep(on);
}

static void close_box(HudwLua *l) {
    luabox_close(&l->box);
    theme_gfx_forget(l->box.dir);
}

/* The widget stops alone: why in log.txt line by line (its first line: the file, the line, the error), its state
   closed, its row marked in the panel. */
static void stop(HudwLua *l, const char *why) {
    const char *p = why, *nl;
    int k = 0;
    while (p && *p && k < 24) {
        int n;
        nl = strchr(p, '\n');
        n = (int)(nl ? (size_t)(nl - p) : strlen(p));
        if (k == 0) {
            luabox_say(&l->box, "stopped: %.*s; the game and the other widgets go on", n, p);
            snprintf(l->why, sizeof(l->why), "%.*s", n, p);
        } else {
            luabox_say(&l->box, "  %.*s", n, p);
        }
        k++;
        p = nl ? nl + 1 : 0;
    }
    close_box(l);
    l->state = HUDW_LUA_STOPPED;
    trace_keep();
}

/* A call that failed (rc, its message on the stack): the widget stops. */
static void stop_failed(HudwLua *l, int rc, const char *what) {
    char why[900];
    const char *msg = lua_tostring(l->box.L, -1);
    if (rc == LUA_ERRMEM)
        snprintf(why, sizeof(why), "%s: out of its memory (%u KiB at most)", what, (unsigned)(l->box.mem_limit >> 10));
    else snprintf(why, sizeof(why), "%s: %s", what, msg ? msg : "error");
    stop(l, why);
}

static void start_widget(HudwLua *l) {
    uint64_t t0 = thread_now_us(), us = 0;
    int rc;
    l->why[0] = 0;
    l->window_us = 0;
    if (!luabox_open(&l->box, on_vita() ? MEM_VITA : MEM_PC)) {
        stop(l, "no Lua state");
        return;
    }
    theme_api_open_widget(l->box.L);
    rc = luabox_run_file(&l->box, l->desc.main, LOAD_US, &us);
    if (rc != LUA_OK) {
        stop_failed(l, rc, l->desc.main);
        return;
    }
    if (luabox_fn(&l->box, "on_load") && (rc = luabox_call(&l->box, 0, 0, LOAD_US, 0, 0)) != LUA_OK) {
        stop_failed(l, rc, "on_load");
        return;
    }
    l->state = HUDW_LUA_RUNNING;
    trace_keep();
    luabox_say(&l->box, "\"%s\" runs (%s), its Lua state %u KiB of %u KiB, its start %.1f ms", l->desc.title,
               l->box.dir,
               (unsigned)(l->box.mem_used >> 10), (unsigned)(l->box.mem_limit >> 10),
               (double)(thread_now_us() - t0) / 1000.0);
}

void hudw_lua_find(void) {
    HudwState *s = &g_hudw;
    char name[256], base[PATH_CAP];
    int i;
    for (i = 0; i < g_lua_n; i++) close_box(&g_lua[i]);
    if (!g_lua) g_lua = (HudwLua *)calloc(HUDW_LUA_MAX, sizeof(HudwLua));
    g_lua_n = 0;
    theme_trace_keep(0);
    s->n = HUDW_GAME_PARTS;
    if (!g_lua) return;
    shipped_found();
    for (i = 0; modfs_widget(i, name, sizeof(name), base, sizeof(base)); i++) add_pack(name, base, 0);
    if (!LIST_ROOM(s->w, s->room, HUDW_GAME_PARTS + g_lua_n)) g_lua_n = 0;
    for (i = 0; i < g_lua_n; i++) {
        HudWidget *w = &s->w[HUDW_GAME_PARTS + i];
        memset(w, 0, sizeof(*w));
        key_of(&g_lua[i], w->key, sizeof(w->key));
        w->name = g_lua[i].desc.title;
        w->lua = &g_lua[i];
    }
    s->n = HUDW_GAME_PARTS + g_lua_n;
}

void hudw_lua_load_on(void) {
    HudwState *s = &g_hudw;
    int i;
    for (i = HUDW_GAME_PARTS; i < s->n; i++) {
        if (s->w[i].on) start_widget(s->w[i].lua);
    }
}

void hudw_lua_switch(HudWidget *w) {
    HudwLua *l = w->lua;
    if (!l) return;
    if (w->on && l->state != HUDW_LUA_RUNNING) {
        start_widget(l);
    } else if (!w->on && l->state != HUDW_LUA_OFF) {
        close_box(l);
        l->state = HUDW_LUA_OFF;
        trace_keep();
        luabox_say(&l->box, "turned off");
    }
}

const char *hudw_name(const HudWidget *w) {
    return w->lua ? w->lua->desc.title : port_tr_utf8(w->name);
}

/* ---- drawing ---- */

/* Its box at x 1 in fractions of the screen (x, y, w, h): its Size in units of 1080 lines at its Place, kept on it. */
static void unit_box(const HudwLua *l, float box[4]) {
    const HudwState *s = &g_hudw;
    float u = s->sh / UNIT_LINES;
    box[2] = s->sw > 0 ? l->desc.unit_w * u / s->sw : 0;
    box[3] = l->desc.unit_h / UNIT_LINES;
    box[0] = fminf(l->desc.place_x, fmaxf(0.0f, 1.0f - box[2]));
    box[1] = fminf(l->desc.place_y, fmaxf(0.0f, 1.0f - box[3]));
}

/* on_draw(w, h) in its units, onto its box (hudw_part recorded it), cut to it; its whole time counted but its store's
   first reading (LUABOX_HOST, luabox.h): the game's readers it calls, its drawing and its sys.save are its own. */
static void draw_one(const HudWidget *w, HudwLua *l) {
    float clip[4];
    uint64_t us = 0, host = 0;
    int rc;
    if (!luabox_fn(&l->box, "on_draw")) return;
    lua_pushnumber(l->box.L, l->desc.unit_w);
    lua_pushnumber(l->box.L, l->desc.unit_h);
    clip[0] = floorf(w->bx);
    clip[1] = floorf(w->by);
    clip[2] = ceilf(w->bw);
    clip[3] = ceilf(w->bh);
    theme_gfx_frame(w->bx, w->by, w->bh / l->desc.unit_h, clip);
    rc = luabox_call(&l->box, 2, 0, CALL_US, &us, &host);
    theme_gfx_frame_end();
    l->window_us += us > host ? us - host : 0;
    if (rc != LUA_OK) stop_failed(l, rc, "on_draw");
}

/* Each window of 2 s: a widget slower than its share stops, then the slowest while all of them together take more than
   the budget; every 30 s their times in log.txt. */
static void window_check(void) {
    uint64_t now = thread_now_us();
    unsigned slow = on_vita() ? SLOW_US_VITA : SLOW_US_PC, budget = on_vita() ? BUDGET_US_VITA : BUDGET_US_PC;
    char line[600];
    size_t n = 0;
    double total = 0, worst = 0;
    HudwLua *slowest = 0;
    int i;
    if (!g_window_start) g_window_start = now;
    g_window_frames++;
    if (now - g_window_start < WINDOW_US) return;
    line[0] = 0;
    for (i = 0; i < g_lua_n; i++) {
        HudwLua *l = &g_lua[i];
        double ms = (double)l->window_us / 1000.0 / (double)g_window_frames;
        l->window_us = 0;
        if (l->state != HUDW_LUA_RUNNING) continue;
        if (n < sizeof(line)) n = text_appendf(line, sizeof(line), n, "%s%s %.3f ms", n ? ", " : "", l->box.name, ms);
        if (ms * 1000.0 > slow) {
            char why[200];
            snprintf(why, sizeof(why), "too slow: %.2f ms a frame on average over the last 2 s (%.1f ms at most a "
                     "widget on this machine)", ms, (double)slow / 1000.0);
            stop(l, why);
            continue;
        }
        total += ms;
        if (ms > worst) worst = ms, slowest = l;
    }
    if (total * 1000.0 > budget && slowest) {
        char why[200];
        snprintf(why, sizeof(why), "the widgets together took %.2f ms a frame over the last 2 s (%.1f ms at most on "
                 "this machine): the slowest stops", total, (double)budget / 1000.0);
        stop(slowest, why);
    }
    if (++g_windows % REPORT_WINDOWS == 1 && line[0])
        hudw_say("widgets: their time a frame drawn over the last 2 s (%u frames): %s", g_window_frames, line);
    g_window_start = now;
    g_window_frames = 0;
}

void hudw_lua_draw(void) {
    HudwState *s = &g_hudw;
    HudwZone screen;
    int i, drawn = 0;
    if (!g_lua_n || !hud_shown()) return;
    screen.x = screen.y = 0;
    screen.w = s->sw;
    screen.h = s->sh;
    for (i = 0; i < g_lua_n; i++) {
        HudWidget *w = &s->w[HUDW_GAME_PARTS + i];
        HudwZone out;
        float box[4];
        if (w->lua->state != HUDW_LUA_RUNNING) continue;
        unit_box(w->lua, box);
        if (!hudw_part((HudWidgetPart)(HUDW_GAME_PARTS + i), &screen, box, &out)) continue;
        draw_one(w, w->lua);
        drawn = 1;
    }
    if (drawn) window_check();
}

void hudw_lua_click(HudWidget *w, int mx, int my) {
    HudwLua *l = w->lua;
    float k;
    int rc;
    if (!l || l->state != HUDW_LUA_RUNNING || w->bh <= 0 || !luabox_fn(&l->box, "on_click")) return;
    k = w->bh / l->desc.unit_h;
    lua_pushnumber(l->box.L, ((float)mx - w->bx) / k);
    lua_pushnumber(l->box.L, ((float)my - w->by) / k);
    rc = luabox_call(&l->box, 2, 0, CALL_US, 0, 0);
    if (rc != LUA_OK) stop_failed(l, rc, "on_click");
}

/* ---- Mods/Widgets read again ---- */

void hudw_mods_fresh(const char *root) {
    const Rfm *rfm;
    uint64_t t0 = thread_now_us();
    if (!port_on(PORT_HUD_WIDGETS)) return;
    if (!modfs_widgets_changed()) {
        hudw_say("widgets: Mods/Widgets read again: as the last mount read it (%.2f ms)",
                 (double)(thread_now_us() - t0) / 1000.0);
        return;
    }
    if (net_active()) {
        hudw_say("widgets: Mods/Widgets changed: read at the next start (online, nothing is mounted during a session)");
        return;
    }
    rfm = apps_rfm();
    modfs_remount(root, plat_mods_disabled(), rfm ? rfm->path : "", glview_log);
    hudw_say("widgets: Mods/Widgets changed (a pack added, changed or taken out): the archives of Mods mounted again, "
             "%.1f ms", (double)(thread_now_us() - t0) / 1000.0);
}
