/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The HUD widgets' panel and the hover's frame (hudwidgets_int.h), drawn over the HUD in its dark style: a dark
   translucent fill, a light frame, the HUD's colours. Its texts are the port's (porttext.h: the game's language) in a
   TrueType font the program ships (IBM Plex Sans, as the theme "desk": <widgets folder>/fonts, cmake/widgets.cmake);
   nothing of it comes from the game's HUDTEXTURE.TGA: its boxes are drawn rectangles, and a widget without a game icon
   (or without the game's icon font) shows a letter of its name that no row above it shows. */
#include "hudwidgets_int.h"

#include "common.h"
#include "glview.h"
#include "hud.h"
#include "plat.h"
#include "porttext.h"
#include "race.h"
#include "theme_widget.h"
#include "themefont.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* The look, in one place (sizes: fractions of the screen's height). */
#define PANEL_W 0.28f     /* the panel's width */
#define ROW_H 0.034f      /* a row */
#define PAD 0.008f        /* the margins */
#define TEXT 0.019f       /* a row's text */
#define HEAD 0.016f       /* a heading's text */
#define TAB_TEXT 0.016f   /* the hovered widget's name */
#define C_FILL RGBA8(32, 32, 32, 224) /* read over a red wall or a light sky */
#define C_FRAME RGBA8(255, 255, 255, 192)
#define C_HOT RGBA8(255, 255, 255, 40)
#define C_HEAD RGBA8(192, 192, 0, 255) /* the HUD's labels' yellow */
#define C_NAME RGBA8(255, 255, 255, 255)
#define C_GREY RGBA8(128, 128, 128, 255)
#define C_STOPPED RGBA8(255, 72, 72, 255) /* a Lua widget stopped (its error or its time: log.txt says which) */
#define C_ON RGBA8(0, 255, 0, 255) /* the HUD's green */
#define C_HOVER_FILL RGBA8(0, 0, 0, 48)
#define C_GRIP RGBA8(255, 255, 255, 255)
#define C_GRIP_EDGE RGBA8(0, 0, 0, 224) /* the grip's dark edge: seen over a light picture too */
#define FONT_FILE "IBMPlexSans-Medium.ttf"

/* (loaded at the panel's first drawing, kept for the run) */
static ThemeFont *g_font;
static int g_font_tried;

typedef struct Panel {
    float x, y, w, h;
    float row, pad, text, head;
    float game_y, mods_head_y, mods_y; /* the game's first row, the mods' heading, their first row */
    float reset_y, reset_h;
    int mods; /* the widgets of Mods/Widgets listed */
} Panel;

static ThemeFont *font(void) {
    if (!g_font_tried) {
        char path[PATH_CAP];
        g_font_tried = 1;
        snprintf(path, sizeof(path), "%s/%s", plat_fonts_dir(), FONT_FILE);
        g_font = themefont_load(path);
        if (!g_font) glview_log("widgets: the panel's font is missing (" FONT_FILE " of the port's fonts folder)");
    }
    return g_font;
}

static float ease(float t) {
    return t * t * (3.0f - 2.0f * t);
}

static void panel_place(Panel *p) {
    const HudwState *s = &g_hudw;
    float sh = s->sh;
    int mods = s->n - HUDW_GAME_PARTS, lines;
    p->w = floorf(PANEL_W * sh);
    p->row = floorf(ROW_H * sh);
    p->pad = floorf(PAD * sh);
    p->text = floorf(TEXT * sh);
    p->head = floorf(HEAD * sh);
    p->mods = mods > 0 ? mods : 0;
    lines = HUDW_GAME_PARTS + (mods > 0 ? mods : 1);
    p->reset_h = p->row;
    p->h = 4.0f * p->pad + 2.0f * p->row + (float)lines * p->row + p->reset_h;
    p->x = s->sw - p->w * ease(s->open);
    p->y = floorf(0.5f * (sh - p->h));
    p->game_y = p->y + p->pad + p->row;
    p->mods_head_y = p->game_y + (float)HUDW_GAME_PARTS * p->row + p->pad;
    p->mods_y = p->mods_head_y + p->row;
    p->reset_y = p->mods_y + (float)(mods > 0 ? mods : 1) * p->row + p->pad;
}

float hudw_panel_left(void) {
    Panel p;
    if (g_hudw.open <= 0) return g_hudw.sw;
    panel_place(&p);
    return p.x;
}

int hudw_panel_hit(int mx, int my) {
    Panel p;
    float y = (float)my;
    panel_place(&p);
    if (!point_in_rect_float(mx, my, p.x, p.y, p.w, p.h)) return HUDW_ROW_NONE;
    if (y >= p.game_y && y < p.game_y + (float)HUDW_GAME_PARTS * p.row) return (int)((y - p.game_y) / p.row);
    if (p.mods && y >= p.mods_y && y < p.mods_y + (float)p.mods * p.row)
        return HUDW_GAME_PARTS + (int)((y - p.mods_y) / p.row);
    if (y >= p.reset_y && y < p.reset_y + p.reset_h && mx >= p.x + p.pad && mx < p.x + p.w - p.pad)
        return HUDW_ROW_RESET;
    return HUDW_ROW_PANEL;
}

static void frame(float x, float y, float w, float h, unsigned color) {
    glview_rect(x, y, w, 1, color);
    glview_rect(x, y + h - 1, w, 1, color);
    glview_rect(x, y + 1, 1, h - 2, color);
    glview_rect(x + w - 1, y + 1, 1, h - 2, color);
}

/* A text vertically centred on a band (y, h) from x, cut with "..." to fit in room pixels. */
static void text_fit(float x, float y, float h, float size, float room, unsigned color, const char *t) {
    ThemeFont *f = font();
    char cut[160];
    float ascent, line_h;
    if (!f || !t) return;
    themefont_metrics(f, size, &ascent, &line_h);
    if (themefont_width(f, size, t, 0) > room) {
        size_t n = strlen(t) < sizeof(cut) - 4 ? strlen(t) : sizeof(cut) - 4;
        memcpy(cut, t, n);
        cut[n] = 0;
        while (n > 0) {
            /* back to the start of a UTF-8 character */
            n--;
            while (n > 0 && ((unsigned char)cut[n] & 0xC0) == 0x80) n--;
            memcpy(cut + n, "...", 4);
            if (themefont_width(f, size, cut, 0) <= room) break;
        }
        t = cut;
    }
    themefont_draw(f, size, floorf(x), floorf(y + 0.5f * (h - line_h)), color, t);
}

/* A letter in capitals (ASCII and Latin-1's): two rows' letters compared. */
static unsigned letter_upper(unsigned c) {
    if ((c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7)) return c - 32;
    return c;
}

static int is_letter(unsigned c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= 0xC0 && c != 0xD7 && c != 0xF7);
}

/* 1 when a row above shows the letter c. */
static int letter_taken(unsigned c, const unsigned *used, int n_used) {
    int i;
    for (i = 0; i < n_used; i++) {
        if (used[i] == c) return 1;
    }
    return 0;
}

/* The letter a row without an icon shows: its name's first that no row above it shows (the rows' marks told apart),
   tried in this order: the name's first letter, each next word's first, then its other letters; when every one is
   taken, the first of A to Z no row shows; the name's first letter when all are. used[] the letters of the rows above,
   *n_used their count (the one chosen added). */
static unsigned letter_of(const char *name, unsigned *used, int *n_used, int cap) {
    unsigned first = 0, pick = 0, c;
    int pass;
    for (pass = 0; pass < 2 && !pick; pass++) {
        const char *p = name;
        int word_start = 1;
        while (*p && !pick) {
            int start = word_start;
            c = utf8_next(&p);
            word_start = !is_letter(c) && c != '\'';
            if (!is_letter(c) || (pass == 0 && !start)) continue;
            c = letter_upper(c);
            if (!first) first = c;
            if (!letter_taken(c, used, *n_used)) pick = c;
        }
    }
    for (c = 'A'; c <= 'Z' && !pick; c++) {
        if (!letter_taken(c, used, *n_used)) pick = c;
    }
    if (!pick) pick = first ? first : '?';
    if (*n_used < cap) used[(*n_used)++] = pick;
    return pick;
}

/* A widget's mark: the game's icon, else a letter of its name in a frame (letter_of). */
static void mark(const HudWidget *w, const char *name, float x, float y, float side, unsigned color, unsigned *used,
                 int *n_used) {
    ThemeFont *f;
    char letter[8];
    int n;
    if (w->icon && hud_icon(w->icon, x, y, side, color)) return;
    if (w->lua && w->lua->desc.icon[0] &&
        theme_gfx_box_image(&w->lua->box, w->lua->desc.icon, x, y, side, side, color))
        return;
    n = utf8_put(letter_of(name, used, n_used, HUDW_MARKS), letter);
    letter[n] = 0;
    frame(x, y, side, side, color);
    f = font();
    if (!f) return;
    text_fit(x + 0.5f * (side - themefont_width(f, 0.7f * side, letter, 0)), y, side, 0.7f * side, side, color, letter);
}

/* The on/off switch at a row's right end: its knob at the right when on, green; grey on a greyed row (on or off). */
static void switch_draw(float x, float y, float h, int on, int greyed) {
    float w = floorf(1.8f * h), knob = h - 4.0f;
    unsigned color = on && !greyed ? C_ON : C_GREY;
    frame(x, y, w, h, color);
    glview_rect(on ? x + w - 2.0f - knob : x + 2.0f, y + 2.0f, knob, knob, color);
}

/* A row: its mark, its name, its switch. One rule for every row: greyed (name, mark and switch) while the game does
   not draw it (its option off, or the camera's HUD), its switch still shown and still acting. */
static void row_draw(const Panel *p, int i, float y, unsigned *used, int *n_used) {
    const HudwState *s = &g_hudw;
    const HudWidget *w = &s->w[i];
    const char *name = hudw_name(w);
    int greyed = w->lua ? !hud_shown() : w->wanted + 1 < s->frame;
    int on = w->game_switch ? race_mirror_on() : w->lua ? w->lua->state == HUDW_LUA_RUNNING : w->on;
    unsigned color = w->lua && w->lua->state == HUDW_LUA_STOPPED ? C_STOPPED : greyed ? C_GREY : C_NAME;
    float side = floorf(0.7f * p->row), sw_h = floorf(0.45f * p->row), sw_w = floorf(1.8f * sw_h), x = p->x + p->pad;
    if (s->hot == i) glview_rect(p->x + 1, y, p->w - 2, p->row, C_HOT);
    mark(w, name, x, y + 0.5f * (p->row - side), side, color, used, n_used);
    x += side + p->pad;
    text_fit(x, y, p->row, p->text, p->x + p->w - p->pad - sw_w - p->pad - x, color, name);
    switch_draw(p->x + p->w - p->pad - sw_w, y + 0.5f * (p->row - sw_h), sw_h, on, greyed);
}

void hudw_panel_draw(void) {
    const HudwState *s = &g_hudw;
    Panel p;
    unsigned used[HUDW_MARKS];
    float tw;
    int i, n_used = 0;
    panel_place(&p);
    glview_rect(p.x, p.y, p.w, p.h, C_FILL);
    frame(p.x, p.y, p.w, p.h, C_FRAME);
    text_fit(p.x + p.pad, p.y + p.pad, p.row, p.head, p.w - 2.0f * p.pad, C_HEAD, port_tr_utf8("Game"));
    for (i = 0; i < HUDW_GAME_PARTS && i < s->n; i++) row_draw(&p, i, p.game_y + (float)i * p.row, used, &n_used);
    text_fit(p.x + p.pad, p.mods_head_y, p.row, p.head, p.w - 2.0f * p.pad, C_HEAD, port_tr_utf8("Widgets"));
    for (i = 0; i < p.mods; i++) row_draw(&p, HUDW_GAME_PARTS + i, p.mods_y + (float)i * p.row, used, &n_used);
    if (!p.mods) {
        const char *none = port_tr_utf8("None in Mods/Widgets");
        text_fit(p.x + p.pad, p.mods_y, p.row, p.text, p.w - 2.0f * p.pad, C_GREY, none);
    }
    /* the button "Game layout": every widget back where the game puts it */
    if (s->hot == HUDW_ROW_RESET) glview_rect(p.x + p.pad, p.reset_y, p.w - 2.0f * p.pad, p.reset_h, C_HOT);
    frame(p.x + p.pad, p.reset_y, p.w - 2.0f * p.pad, p.reset_h, C_FRAME);
    tw = font() ? themefont_width(font(), p.text, port_tr_utf8("Game layout"), 0) : 0;
    text_fit(p.x + 0.5f * (p.w - tw), p.reset_y, p.reset_h, p.text, p.w - 4.0f * p.pad, C_NAME,
             port_tr_utf8("Game layout"));
}

/* A right triangle of side g in the corner (x, y) (a box's bottom right). */
static void grip(float x, float y, float g, unsigned color) {
    float xy[8] = {x, y - g, x, y, x - g, y, x - g, y};
    glview_draw_quad_flat(xy, color);
}

/* The widget under the pointer (or dragged): its frame, a dark veil, its name on a tab over its top left corner, the
   resizing grip at its bottom right corner. */
void hudw_hover_draw(void) {
    const HudwState *s = &g_hudw;
    const HudWidget *w;
    const char *name;
    float g, tab_h, tab_w, ty;
    int i = s->drag >= 0 ? s->drag : s->hover;
    if (i < 0 || i >= s->n) return;
    w = &s->w[i];
    name = hudw_name(w);
    glview_rect(w->bx, w->by, w->bw, w->bh, C_HOVER_FILL);
    frame(floorf(w->bx), floorf(w->by), ceilf(w->bw), ceilf(w->bh), C_FRAME);
    tab_h = floorf(1.6f * TAB_TEXT * s->sh);
    tab_w = (font() ? themefont_width(font(), floorf(TAB_TEXT * s->sh), name, 0) : 0) + tab_h;
    ty = w->by >= tab_h ? w->by - tab_h : w->by + w->bh;
    glview_rect(floorf(w->bx), floorf(ty), tab_w, tab_h, C_FILL);
    text_fit(floorf(w->bx) + 0.5f * tab_h, ty, tab_h, floorf(TAB_TEXT * s->sh), s->sw, C_NAME, name);
    /* the grip: an opaque white triangle with a dark band along its long side (a larger dark one under it) */
    g = fmaxf(10.0f, HUDW_GRIP * s->sh);
    grip(w->bx + w->bw, w->by + w->bh, g + fmaxf(2.0f, 0.2f * g), C_GRIP_EDGE);
    grip(w->bx + w->bw, w->by + w->bh, g, C_GRIP);
}
