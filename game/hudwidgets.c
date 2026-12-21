/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The HUD's widgets (hudwidgets.h): the layout, each part's zone, the mouse. The panel and the hover's frame are drawn
   by hudwidgets_panel.c. */
#include "hudwidgets_int.h"

#include "addon.h"

#include "common.h"
#include "fsutil.h"
#include "glview.h"
#include "plat.h"
#include "port.h"
#include "profile.h"
#include "race.h"

#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

HudwState g_hudw = {.hover = -1, .drag = -1, .hot = HUDW_ROW_NONE};

/* The game's parts (hudwidgets.h's order): the layout's key, the panel's name and icon (the game's icon font
   FTINGAME01: 92 the yellow flag, 140 the pit request's wrench, 150 the network's computers, 33 the Automap's first
   dot; the others a letter of their name, hudwidgets_panel.c). */
static const struct {
    const char *key, *name;
    int icon, game_switch;
} k_parts[HUDW_GAME_PARTS] = {
    [HUDW_STATS] = {"game-stats", "Stats bar", 0, 0},     [HUDW_TACH] = {"game-tach", "Tachometer", 0, 0},
    [HUDW_MFD] = {"game-mfd", "MFD", 140, 0},             [HUDW_ICONS] = {"game-icons", "Icons", 92, 0},
    [HUDW_MESSAGES] = {"game-messages", "Message centre", 150, 0},
    [HUDW_AUTOMAP] = {"game-automap", "Automap", 33, 0},  [HUDW_SEATING] = {"game-seating", "Seating", 0, 0},
    [HUDW_MIRROR] = {"game-mirror", "Virtual mirror", 0, 1},
};

void hudw_say(const char *fmt, ...) {
    char line[PATH_CAP + 160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    glview_log(line);
}

/* The game's parts, once: on, at the game's place. */
static int widgets_made(void) {
    HudwState *s = &g_hudw;
    int i;
    if (s->n) return 1;
    if (!LIST_ROOM(s->w, s->room, HUDW_GAME_PARTS)) return 0;
    memset(s->w, 0, sizeof(*s->w) * HUDW_GAME_PARTS);
    for (i = 0; i < HUDW_GAME_PARTS; i++) {
        HudWidget *w = &s->w[i];
        str_copy(w->key, sizeof(w->key), k_parts[i].key);
        w->name = k_parts[i].name;
        w->icon = k_parts[i].icon;
        w->game_switch = k_parts[i].game_switch;
        w->on = 1;
    }
    s->n = HUDW_GAME_PARTS;
    return 1;
}

void hudw_default(HudWidget *w) {
    w->placed = 0;
    w->x = w->y = w->h = 0;
    w->on = !w->lua;
}

/* ---- the layout (hudwidgets.h) ---- */

/* The layout's file of the current profile: <port folder>/widgets_data/layout/<profile>.txt (the name made of
   A-Z a-z 0-9 _ - . only); dir_only: its folder; depth 1: widgets_data alone. */
static void layout_path(char *out, size_t cap, int dir_only, int depth) {
    char name[96];
    const char *p = profile_current();
    size_t i;
    str_copy(name, sizeof(name), p ? p : "");
    for (i = 0; name[i]; i++) {
        char c = name[i];
        int safe = isalnum((unsigned char)c) || c == '_' || c == '-' || (c == '.' && i > 0);
        if (!safe) name[i] = '_';
    }
    if (dir_only && depth == 1) snprintf(out, cap, "%s/widgets_data", plat_port_dir());
    else if (dir_only) snprintf(out, cap, "%s/widgets_data/layout", plat_port_dir());
    else snprintf(out, cap, "%s/widgets_data/layout/%s.txt", plat_port_dir(), name[0] ? name : "_");
}

static void layout_read(void) {
    HudwState *s = &g_hudw;
    ThemeStore *st = (ThemeStore *)calloc(1, sizeof(*st));
    char path[PATH_CAP];
    PlatStat ps;
    uint8_t *data = 0;
    size_t size = 0;
    int i;
    for (i = 0; i < s->n; i++) hudw_default(&s->w[i]);
    layout_path(path, sizeof(path), 0, 0);
    if (!st || plat_stat(path, &ps) != 0 || ps.size > 2u * THEMESTORE_BYTES || !read_file(path, &data, &size)) {
        free(st);
        return;
    }
    if (!themestore_parse(st, data, size))
        hudw_say("widgets: %s is damaged: %d widgets read before the fault", path, st->n);
    for (i = 0; i < s->n; i++) {
        HudWidget *w = &s->w[i];
        size_t len = 0;
        const char *v = themestore_get(st, w->key, &len);
        if (v && !hudw_layout_value(v, len, &w->placed, &w->x, &w->y, &w->h, &w->on)) hudw_default(w);
        if (w->game_switch) w->on = 1;
    }
    free(data);
    themestore_free(st);
    free(st);
}

void hudw_save(void) {
    HudwState *s = &g_hudw;
    ThemeStore *st = (ThemeStore *)calloc(1, sizeof(*st));
    char path[PATH_CAP], v[64];
    uint8_t *bytes;
    size_t n = 0;
    int i, ok;
    if (!st) return;
    for (i = 0; i < s->n; i++) {
        HudWidget *w = &s->w[i];
        if (!w->placed && w->on == !w->lua) continue;
        if (w->placed) snprintf(v, sizeof(v), "%.5f %.5f %.5f %d", (double)w->x, (double)w->y, (double)w->h, w->on);
        else snprintf(v, sizeof(v), "- - - %d", w->on);
        themestore_set(st, w->key, v, strlen(v));
        /* the widget kept as the next start reads it: the same screen now and after a restart, to the pixel */
        hudw_layout_value(v, strlen(v), &w->placed, &w->x, &w->y, &w->h, &w->on);
    }
    bytes = themestore_write(st, &n);
    layout_path(path, sizeof(path), 1, 1);
    plat_mkdir(path);
    layout_path(path, sizeof(path), 1, 2);
    plat_mkdir(path);
    layout_path(path, sizeof(path), 0, 0);
    ok = bytes && write_file(path, bytes, n);
    if (!ok) hudw_say("widgets: the layout could not be written (%s)", path);
    free(bytes);
    themestore_free(st);
    free(st);
}

void hudw_reset(void) {
    HudwState *s = &g_hudw;
    int i;
    for (i = 0; i < s->n; i++) {
        hudw_default(&s->w[i]);
        hudw_lua_switch(&s->w[i]);
    }
    hudw_save();
}

void hudw_session(void) {
    HudwState *s = &g_hudw;
    char path[PATH_CAP];
    int i, moved = 0, off = 0, lua_on = 0;
    if (!port_on(PORT_HUD_WIDGETS)) {
        hudw_say("widgets: ~HUD Widgets 0: the HUD as the game draws it, no panel");
        return;
    }
    if (!widgets_made()) return;
    hudw_lua_find();
    layout_read();
    s->read = 1;
    s->hover = s->drag = -1;
    for (i = 0; i < s->n; i++) {
        moved += s->w[i].placed;
        off += !s->w[i].on && !s->w[i].lua;
        lua_on += s->w[i].on && s->w[i].lua;
    }
    layout_path(path, sizeof(path), 0, 0);
    hudw_say("widgets: %d widgets (the game's %d, %d in Lua, %d of them on), %d moved, %d of the game's off (%s)", s->n,
             HUDW_GAME_PARTS, s->n - HUDW_GAME_PARTS, lua_on, moved, off, path);
    hudw_lua_load_on();
}

/* ---- the parts' zones ---- */

/* The box of a widget placed by the player, kept on the screen and its size within its limits: (x, y) its top left
   corner, k its size of the game's, from its layout and the game's box (dw, dh pixels). */
static void placed_box(const HudWidget *w, float dw, float dh, float *x, float *y, float *k) {
    float sw = g_hudw.sw, sh = g_hudw.sh, kk = w->h * sh / dh;
    if (kk < HUDW_SCALE_MIN) kk = HUDW_SCALE_MIN;
    if (kk > HUDW_SCALE_MAX) kk = HUDW_SCALE_MAX;
    if (kk * dw > sw) kk = sw / dw;
    if (kk * dh > sh) kk = sh / dh;
    *x = fminf(fmaxf(w->x * sw, 0.0f), sw - kk * dw);
    *y = fminf(fmaxf(w->y * sh, 0.0f), sh - kk * dh);
    *k = kk;
}

/* The virtual mirrors' box on the screen as last placed (hudw_mirror_box), with that frame's number. */
static float g_mirror_box[4];
static unsigned g_mirror_frame = ~0u;

static int part_place(HudWidgetPart part, const HudwZone *base, const float box[4], HudwZone *out) {
    HudwState *s = &g_hudw;
    HudWidget *w;
    float bx = base->x + box[0] * base->w, by = base->y + box[1] * base->h;
    float dw = box[2] * base->w, dh = box[3] * base->h;
    *out = *base;
    if (addon_hud_part_off((int)part)) return 0;
    if (!port_on(PORT_HUD_WIDGETS) || !s->read || (int)part >= s->n) return 1;
    w = &s->w[part];
    w->wanted = s->frame;
    if (!w->on && !w->game_switch) return 0;
    /* (the virtual mirrors are under the HUD whatever the order of their drawing in the frame) */
    if (w->drawn != s->frame) w->order = part == HUDW_MIRROR ? 0 : ++s->order;
    w->drawn = s->frame;
    w->dw = dw;
    w->dh = dh;
    if (w->placed && dw > 0 && dh > 0 && s->sw > 0 && s->sh > 0) {
        float x, y, k;
        placed_box(w, dw, dh, &x, &y, &k);
        out->x = x - k * (bx - base->x);
        out->y = y - k * (by - base->y);
        out->w = k * base->w;
        out->h = k * base->h;
        bx = x;
        by = y;
        dw *= k;
        dh *= k;
    }
    w->bx = bx;
    w->by = by;
    w->bw = dw;
    w->bh = dh;
    return 1;
}

int hudw_part(HudWidgetPart part, const HudwZone *base, const float box[4], HudwZone *out) {
    int shown = part_place(part, base, box, out);
    /* the mirrors are drawn in *out whatever the answer (their on/off stays the game's) */
    if (part == HUDW_MIRROR) {
        g_mirror_box[0] = out->x + box[0] * out->w;
        g_mirror_box[1] = out->y + box[1] * out->h;
        g_mirror_box[2] = box[2] * out->w;
        g_mirror_box[3] = box[3] * out->h;
        g_mirror_frame = glview_frame_number();
    }
    return shown;
}

int hudw_mirror_box(float box[4]) {
    if (g_mirror_frame != glview_frame_number()) return 0;
    memcpy(box, g_mirror_box, sizeof(g_mirror_box));
    return 1;
}

int hudw_mirror_eighths(void) {
    HudwState *s = &g_hudw;
    const HudWidget *w;
    if (!port_on(PORT_HUD_WIDGETS) || !s->read || s->n <= HUDW_MIRROR) return 8;
    w = &s->w[HUDW_MIRROR];
    if (s->drag == HUDW_MIRROR && s->dragging && s->mirror_eighths) return s->mirror_eighths;
    s->mirror_eighths = 8;
    /* (drawn this frame or the one before: the rear view is drawn before the virtual mirrors ask for their zone) */
    if (w->placed && w->wanted + 2 >= s->frame && w->dh > 0 && w->bh > w->dh) {
        int n = (int)ceilf(8.0f * w->bh / w->dh - 0.01f);
        s->mirror_eighths = n > 24 ? 24 : n;
    }
    return s->mirror_eighths;
}

/* ---- the mouse ---- */

/* The widget drawn last frame under the pointer, the one drawn last on top; -1 none. */
static int widget_at(int mx, int my) {
    HudwState *s = &g_hudw;
    int i, best = -1, order = -1;
    for (i = 0; i < s->n; i++) {
        const HudWidget *w = &s->w[i];
        if (w->drawn + 1 != s->frame || w->order <= order) continue;
        if (point_in_rect_float(mx, my, w->bx, w->by, w->bw, w->bh)) best = i, order = w->order;
    }
    return best;
}

/* 1 when (mx, my) is on the widget's resizing grip (its bottom right corner). */
static int on_grip(const HudWidget *w, int mx, int my) {
    float g = fmaxf(10.0f, HUDW_GRIP * g_hudw.sh);
    return point_in_rect_float(mx, my, w->bx + w->bw - g, w->by + w->bh - g, g, g);
}

/* Nothing taken: the panel shut at once, the hover and a drag dropped (a drag going on is kept where it was). */
static void idle(void) {
    HudwState *s = &g_hudw;
    if (s->drag >= 0 && s->dragging) hudw_save();
    s->active = 0;
    s->shown = 0;
    s->open = 0;
    s->opening = 0;
    s->hot = HUDW_ROW_NONE;
    s->hover = s->drag = -1;
    s->have = 0;
}

static void panel_step(float dt, int pointer) {
    HudwState *s = &g_hudw;
    int over;
    if (pointer && s->drag < 0 && s->mx >= (int)s->sw - HUDW_EDGE_PX) s->opening = 1;
    over = pointer && s->opening && (float)s->mx >= hudw_panel_left();
    s->hot = over ? hudw_panel_hit(s->mx, s->my) : HUDW_ROW_NONE;
    if (over || (pointer && s->mx >= (int)s->sw - HUDW_EDGE_PX)) s->away = 0;
    else if (s->opening && (s->away += dt) >= HUDW_LEAVE_SECONDS) s->opening = 0;
    if (!pointer) s->opening = 0;
    s->open += (s->opening ? dt : -dt) / HUDW_SLIDE_SECONDS;
    s->open = fminf(fmaxf(s->open, 0.0f), 1.0f);
}

static void panel_click(void) {
    HudwState *s = &g_hudw;
    if (s->hot == HUDW_ROW_RESET) {
        hudw_reset();
    } else if (s->hot >= 0 && s->hot < s->n && s->w[s->hot].game_switch) {
        race_mirror_switch();
    } else if (s->hot >= 0 && s->hot < s->n && s->w[s->hot].lua) {
        /* a Lua widget: off when it runs, else on (a stopped one tried again) */
        s->w[s->hot].on = s->w[s->hot].lua->state != HUDW_LUA_RUNNING;
        hudw_lua_switch(&s->w[s->hot]);
        hudw_save();
    } else if (s->hot >= 0 && s->hot < s->n) {
        s->w[s->hot].on = !s->w[s->hot].on;
        hudw_save();
    }
}

/* The pressed widget follows the pointer: moved by its corner kept under the pointer as it was grabbed, or resized
   from its top left corner by the pointer along its diagonal. */
static void drag_step(void) {
    HudwState *s = &g_hudw;
    HudWidget *w = &s->w[s->drag];
    float sw = s->sw, sh = s->sh;
    if (!s->dragging && abs(s->mx - s->press_x) + abs(s->my - s->press_y) < HUDW_DRAG_PX) return;
    s->dragging = 1;
    if (w->dw <= 0 || w->dh <= 0) return;
    if (s->resizing) {
        float px = (float)s->mx + s->grab_x - w->bx, py = (float)s->my + s->grab_y - w->by;
        float k = (px * w->dw + py * w->dh) / (w->dw * w->dw + w->dh * w->dh);
        k = fminf(fmaxf(k, HUDW_SCALE_MIN), HUDW_SCALE_MAX);
        k = fminf(k, fminf((sw - w->bx) / w->dw, (sh - w->by) / w->dh));
        w->x = w->bx / sw;
        w->y = w->by / sh;
        w->h = k * w->dh / sh;
    } else {
        w->x = fminf(fmaxf((float)s->mx - s->grab_x, 0.0f), sw - w->bw) / sw;
        w->y = fminf(fmaxf((float)s->my - s->grab_y, 0.0f), sh - w->bh) / sh;
        w->h = w->bh / sh;
    }
    w->placed = 1;
}

static void press(void) {
    HudwState *s = &g_hudw;
    HudWidget *w;
    if (s->hot != HUDW_ROW_NONE) {
        panel_click();
        return;
    }
    if (s->hover < 0) return;
    w = &s->w[s->hover];
    s->drag = s->hover;
    s->dragging = 0;
    s->press_x = s->mx;
    s->press_y = s->my;
    s->resizing = on_grip(w, s->mx, s->my);
    s->grab_x = s->resizing ? w->bx + w->bw - (float)s->mx : (float)s->mx - w->bx;
    s->grab_y = s->resizing ? w->by + w->bh - (float)s->my : (float)s->my - w->by;
}

void hudw_input(float dt, float screen_w, float screen_h) {
    HudwState *s = &g_hudw;
    const char *labels[4];
    PlatMouse m;
    int moved, pressed, held, pointer;
    s->frame++;
    s->order = 0;
    s->sw = screen_w;
    s->sh = screen_h;
    if (!port_on(PORT_HUD_WIDGETS) || !s->read) return;
    plat_mouse(&m);
    /* the free view's mouse is the camera's; the box of Escape and the instant replay have theirs */
    if (!m.present || race_free_view() || race_instant_active() || race_exit_menu(labels, 4, 0) > 0) {
        idle();
        return;
    }
    s->active = 1;
    moved = s->have && (m.x != s->mx || m.y != s->my);
    held = (m.buttons & PLAT_MOUSE_LEFT) != 0;
    pressed = held && !(s->buttons & PLAT_MOUSE_LEFT);
    s->have = 1;
    s->mx = m.x;
    s->my = m.y;
    s->buttons = m.buttons;
    if (moved || pressed || s->drag >= 0) s->shown = HUDW_POINTER_SECONDS;
    else if (s->shown > 0) s->shown -= dt;
    pointer = s->shown > 0 && m.inside;
    panel_step(dt, pointer);
    if (s->drag >= 0) {
        if (held) {
            drag_step();
            return;
        }
        if (s->dragging) hudw_save();
        else if (!s->resizing) hudw_lua_click(&s->w[s->drag], s->mx, s->my);
        s->drag = -1;
    }
    s->hover = pointer && s->hot == HUDW_ROW_NONE ? widget_at(s->mx, s->my) : -1;
    if (pressed && pointer) press();
}

int hudw_pointer(void) {
    const HudwState *s = &g_hudw;
    return s->active && (s->shown > 0 || s->drag >= 0 || s->open > 0);
}

void hudw_draw(void) {
    const HudwState *s = &g_hudw;
    if (!port_on(PORT_HUD_WIDGETS) || !s->read) return;
    hudw_lua_draw();
    if (!s->active) return;
    hudw_hover_draw();
    if (s->open > 0) hudw_panel_draw();
}
