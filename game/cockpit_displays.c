/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* What the displays draw (spec_lcd_tableau 1.3 and 4): the texts and the readouts, the LCD's pages (the standings,
   the pit, the status, the aids), the gauges' update and the needles' angles and maps. */
#include "cockpit.h"
#include "rearview.h"
#include "display.h"
#include "plat.h"
#include "port.h"
#include "prof.h"
#include "scalar.h"

#include "image.h"
#include "lang.h"
#include "settings.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#endif

#include "cockpit_internal.h"

/* ---------- what the displays draw (spec_lcd_tableau 1.3 and 4) ---------- */

#define TX_RIGHT 1 /* right-aligned on x */
#define TX_RAW 2   /* x, y in pixels of the face (the standings' mode), else pen units */

/* A layout constant in pixels of the face, as a pen position: rounded to the nearest, ties to even, each constant on
   its own. */
static float pen_of(float px, float scale) {
    return (float)lrintf(px / scale);
}

/* The width of a text in the font's own pixels (the sum of its glyph widths). */
static float text_sum(const Font *f, const char *s) {
    int w = 0;
    for (; *s; s++) {
        int g = hud_glyph((unsigned char)*s, f->count);
        if (g >= 0) w += f->advance[g];
    }
    return (float)w;
}

unsigned digital_argb(const Digital *d) {
    unsigned c[4];
    int k;
    for (k = 0; k < 4; k++) c[k] = (unsigned)(fminf(fmaxf(d->color[k], 0.0f), 1.0f) * 255.0f + 0.5f);
    return c[3] << 24 | c[0] << 16 | c[1] << 8 | c[2];
}

static void add_item(Digital *d, int kind, int layer, unsigned color, float x0, float y0, float x1, float y1, float u0, float v0,
                     float u1, float v1) {
    FaceItem *it;
    if (!d->items || d->n_items >= d->cap) return;
    it = &d->items[d->n_items++];
    memset(it, 0, sizeof(*it)); /* the list is compared byte for byte */
    it->kind = (unsigned char)kind;
    it->layer = (unsigned char)layer;
    it->color = color;
    it->x0 = x0;
    it->y0 = y0;
    it->x1 = x1;
    it->y1 = y1;
    it->u0 = u0;
    it->v0 = v0;
    it->u1 = u1;
    it->v1 = v1;
}

/* A text in the display's font, scale and colour. Pen mode: each glyph is its whole cell times Scale with its corner at
   (pen + 0.5) x Scale, and the pen moves by the glyph's own width; right-aligned, the pen starts at x - trunc(Scale x
   width), a scaled width taken from an unscaled position (exact at Scale 1, the game's text moves left otherwise). Raw
   mode: pixels, the corner at x + 0.5, the pen moves by trunc(0.5 + width x Scale). The quad shows the cell from its
   pixel 1 (the grid line left out); a space only moves the pen. */
static void put_text(Digital *d, float x, float y, int flags, const char *s) {
    const Font *f = &d->font;
    float sx = d->scale[0], sy = d->scale[1], cw = (float)f->cell_w * sx, ch = (float)f->cell_h * sy;
    float start, gy;
    unsigned color = digital_argb(d);
    const char *text = s;
    if (!s || !s[0] || !f->px || f->w < 1 || f->h < 1) return;
    if (flags & TX_RIGHT) x -= truncf(sx * text_sum(f, s));
    start = flags & TX_RAW ? x + 0.5f : (x + 0.5f) * sx;
    gy = flags & TX_RAW ? y + 0.5f : (y + 0.5f) * sy;
    for (; *s; s++) {
        int g = hud_glyph((unsigned char)*s, f->count);
        float x0;
        if (g < 0) continue;
        x0 = flags & TX_RAW ? x + 0.5f : (x + 0.5f) * sx;
        if (*s != ' ') {
            int cx = (g % f->cols) * f->cell_w, cy = (g / f->cols) * f->cell_h;
            add_item(d, FI_GLYPH, 0, color, x0, gy, x0 + cw, gy + ch, (float)(cx + 1) / (float)f->w, (float)(cy + 1) / (float)f->h,
                     (float)(cx + f->cell_w) / (float)f->w, (float)(cy + f->cell_h) / (float)f->h);
        }
        x += flags & TX_RAW ? (float)(int)(0.5f + (float)f->advance[g] * sx) : (float)f->advance[g];
    }
    if (g_lcd_trace_on && d == &g_digital[D_LCD]) {
        size_t n = strlen(g_lcd_trace);
        if (n + 80 < sizeof(g_lcd_trace)) {
            snprintf(g_lcd_trace + n, sizeof(g_lcd_trace) - n, " [%.30s] x %.2f-%.2f y %.2f;", text, start,
                     flags & TX_RAW ? x + 0.5f : (x + 0.5f) * sx, gy);
        }
    }
}

/* The readouts at the pen origin, only while powered (spec_aiguilles 4.2): gear, speed, then place and laps except in a
   replay. Unpowered, they stay on their background. */
/* The gear's text on a readout. The game writes '0' + gear, one glyph (a tenth gear would be ':'). A gear past the
   ninth (the engine's extension, manual "More than seven forward gears (an extension of the engine)") is its number in
   full, in the font's digits, narrowed across when it would pass the display's right edge (the last glyph's cell ends
   at Scale x (the pen before it + 0.5 + the cell's width)). */
static void gear_items(Digital *d, int gear, const char *s) {
    const Font *f = &d->font;
    float keep = d->scale[0], span;
    int g;
    if (gear < 10) {
        put_text(d, 0, 0, 0, s);
        return;
    }
    g = hud_glyph((unsigned char)s[strlen(s) - 1], f->count);
    span = text_sum(f, s) - (g >= 0 ? (float)f->advance[g] : 0.0f) + 0.5f + (float)f->cell_w;
    if (d->bg_w > 0 && span > 0 && keep * span > (float)d->bg_w) d->scale[0] = (float)d->bg_w / span;
    put_text(d, 0, 0, 0, s);
    d->scale[0] = keep;
}

/* The gear, the speed, the place and the laps; the second readings of the gear and the speed (~Full Cockpit Displays,
   bound only with the choice) write the same texts. */
static void readout_items(const CockpitValues *v, int kph) {
    char s[32];
    int i;
    for (i = 0; i < D_LCD; i++) g_digital[i].n_items = 0;
    g_digital[D_GEARS2].n_items = g_digital[D_SPEED2].n_items = 0;
    if (!v->powered) return;
    /* "R" and "N" through the dictionary, three characters at most. */
    if (v->gear < 0) snprintf(s, sizeof(s), "%.3s", lang_tr("R"));
    else if (v->gear == 0) snprintf(s, sizeof(s), "%.3s", lang_tr("N"));
    else if (v->gear <= 9) snprintf(s, sizeof(s), "%c", '0' + v->gear);
    else snprintf(s, sizeof(s), "%d", v->gear);
    gear_items(&g_digital[D_GEARS], v->gear, s);
    gear_items(&g_digital[D_GEARS2], v->gear, s);
    snprintf(s, sizeof(s), "%.3d", (int)floorf(fabsf(v->speed) * (kph ? 3.6f : 2.2369363f) + 0.5f));
    put_text(&g_digital[D_SPEED], 0, 0, 0, s);
    put_text(&g_digital[D_SPEED2], 0, 0, 0, s);
    if (!v->place_laps) return;
    snprintf(s, sizeof(s), " %d/%d", v->place, v->vehicles);
    put_text(&g_digital[D_PLACE], 0, 0, 0, s);
    if (v->laps > 0) snprintf(s, sizeof(s), " %d/%d", v->lap + 1 < v->laps ? v->lap + 1 : v->laps, v->laps);
    else snprintf(s, sizeof(s), " %d/--", v->lap);
    put_text(&g_digital[D_LAPS], 0, 0, 0, s);
}

/* Page 1 on the LCD: raw mode, fractions of the face plus the HUD zone's origin (the game adds it in the texture too);
   five rows from 0.03 of the height, 0.172 apart; the place right-aligned on 0.136, "name:" right-aligned on 0.572 with
   the name cut while its scaled width passes 0.42 of the face (the first cut takes two characters off, the next ones
   one), the value on 0.592. One colour: the watched car is not green. */
static void lcd_standings(Digital *d, const HudPageText *t) {
    float zx = 0, zy = 0, W = (float)d->bg_w, H = (float)d->bg_h, sx = d->scale[0];
    float cut = (float)(int)(0.42f * W);
    int k;
    hud_zone_origin(&zx, &zy);
    for (k = 0; k < t->rows && k < 5; k++) {
        const HudStandRow *r = &t->row[k];
        char name[52];
        size_t len;
        int first = 1;
        float y = zy + (float)(int)((0.03f + 0.172f * (float)k) * H);
        put_text(d, zx + (float)(int)(0.136f * W), y, TX_RIGHT | TX_RAW, r->place);
        str_copy(name, sizeof(name), r->name);
        len = strlen(name);
        while (len > 0 && truncf(sx * text_sum(&d->font, name)) > cut) {
            size_t take = first ? 2 : 1;
            len = len > take ? len - take : 0;
            name[len] = 0;
            first = 0;
        }
        strncat(name, ":", sizeof(name) - strlen(name) - 1);
        put_text(d, zx + (float)(int)(0.572f * W), y, TX_RIGHT | TX_RAW, name);
        put_text(d, zx + (float)(int)(0.592f * W), y, TX_RAW, r->value);
    }
}

/* One segment of the pit menu's frame, its end pixels included, in colour 0: lines drawn under the state word 0x100
   (neither blending nor alpha test), so its pixels become (0, 0, 0, 0). The game's face is A8R8G8B8 (the 32-bit render
   target format when the card accepts it): that alpha 0 stays, and the cockpit material reads it like any texel of the
   face (black where it ignores the alpha). */
static void frame_line(Digital *d, int xa, int ya, int xb, int yb) {
    add_item(d, FI_FRAME, 0, 0x00000000u, (float)xa - 0.5f, (float)ya - 0.5f, (float)xb + 0.5f, (float)yb + 0.5f, 0, 0, 0, 0);
}

/* Page 2 on the LCD (pen origin (2, 2)): c = round(trunc(Scale x width("WIJS")) / Scale) / 4, line step lh =
   round(trunc(sy (cell - 2)) / sy); the label right-aligned on 2 + 11c - c/2, the value on 2 + 11c + c/2; int(H / sy -
   2) / lh lines shown, scrolled by the LCD's own start, which follows the selected line; the selected line framed by
   six segments in black. */
static void lcd_pit(Digital *d, const CockpitLcd *l) {
    const Font *f = &d->font;
    float sx = d->scale[0], sy = d->scale[1];
    int c = (int)lrintf(truncf(sx * text_sum(f, "WIJS")) / sx) / 4;
    int lh = (int)lrintf(truncf(sy * (float)(f->cell_h - 2)) / sy), fit, j;
    if (lh < 1) return;
    fit = (int)((float)d->bg_h / sy - 2.0f) / lh;
    if (fit < 1) return;
    if (l->pit_sel >= 0 && l->pit_sel < g_lcd_top) g_lcd_top = l->pit_sel;
    if (l->pit_sel >= g_lcd_top + fit) g_lcd_top = l->pit_sel - fit + 1;
    if (g_lcd_top > l->pit_n - 1) g_lcd_top = l->pit_n - 1;
    if (g_lcd_top < 0) g_lcd_top = 0;
    for (j = 0; j < fit && g_lcd_top + j < l->pit_n; j++) {
        const RacePitLine *p = &l->pit[g_lcd_top + j];
        float y = 2.0f + (float)(j * lh);
        put_text(d, (float)(2 + 11 * c - c / 2), y, TX_RIGHT, p->label);
        put_text(d, (float)(2 + 11 * c + c / 2), y, 0, p->value);
    }
    j = l->pit_sel - g_lcd_top;
    if (l->pit_sel >= 0 && l->pit_sel < l->pit_n && j >= 0 && j < fit) {
        int x0 = (int)(2.0f * sx), x1 = d->bg_w >= 300 ? d->bg_w - 15 : x0 + 250, h = (int)((float)lh * sy);
        int top = (int)(2.0f * sy) + j * h, bot = top + h;
        frame_line(d, x0, top - 1, x1, top - 1);
        frame_line(d, x0, top, x1, top);
        frame_line(d, x0, bot, x1, bot);
        frame_line(d, x0, bot + 1, x1, bot + 1);
        frame_line(d, x0, top - 1, x0, bot + 1);
        frame_line(d, x1, top - 1, x1, bot + 1);
    }
}

/* Page 3 on the LCD: the damage picture HUDDAMAGEBKGD, composed as on the HUD (hud_damage_picture), drawn once in white
   over (0.065, 0.035, 0.52, 0.90) of the face, those four values taken once per process from the first LCD met (a
   static of the game's function); then FUEL / PIT right-aligned on 178 with their values on 186 at y 91 and 137, the
   tyres right of 55 / from 110 at y 15 and 210, all in the LCD's colour. */
static float g_dmg_rect[4];
static int g_dmg_rect_set;

static void lcd_status(Digital *d, const CockpitLcd *l) {
    const HudPageText *t = &l->text;
    float sx = d->scale[0], sy = d->scale[1];
    if (!g_dmg_rect_set) {
        g_dmg_rect[0] = 0.065f * (float)d->bg_w;
        g_dmg_rect[1] = 0.035f * (float)d->bg_h;
        g_dmg_rect[2] = 0.52f * (float)d->bg_w;
        g_dmg_rect[3] = 0.90f * (float)d->bg_h;
        g_dmg_rect_set = 1;
    }
    if (l->dmg_serial) {
        add_item(d, FI_DAMAGE, DMG_PICTURE_LAYER, 0xFFFFFFFFu, g_dmg_rect[0], g_dmg_rect[1], g_dmg_rect[0] + g_dmg_rect[2],
                 g_dmg_rect[1] + g_dmg_rect[3], 0, 0, 1, 1);
        if (d->n_items > 0) d->items[d->n_items - 1].serial = l->dmg_serial;
    }
    put_text(d, pen_of(178, sx), pen_of(91, sy), TX_RIGHT, t->line[0].label);
    put_text(d, pen_of(186, sx), pen_of(91, sy), 0, t->line[0].value);
    put_text(d, pen_of(178, sx), pen_of(137, sy), TX_RIGHT, t->line[1].label);
    put_text(d, pen_of(186, sx), pen_of(137, sy), 0, t->line[1].value);
    put_text(d, pen_of(55, sx), pen_of(15, sy), TX_RIGHT, t->tyre[0]);
    put_text(d, pen_of(110, sx), pen_of(15, sy), 0, t->tyre[1]);
    put_text(d, pen_of(55, sx), pen_of(210, sy), TX_RIGHT, t->tyre[2]);
    put_text(d, pen_of(110, sx), pen_of(210, sy), 0, t->tyre[3]);
}

/* Page 4 on the LCD (the LCD's polygon): the twelve icons of the HUD's atlas without labels, two columns at 0.346 and
   0.346 + 0.154 of the width, six rows from 0.055 of the height, 0.15 apart, 0.11 x 0.145 each; u 0.902-0.945 and
   0.951-0.994, v 0.707 + 0.049 k to 0.750 + 0.049 k; tinted as on the HUD. */
static void lcd_aids(Digital *d, const HudPageText *t) {
    float W = (float)d->bg_w, H = (float)d->bg_h;
    int k;
    for (k = 0; k < 12; k++) {
        int row = k / 2, right = k & 1;
        float x = 0.346f * W + (right ? 0.154f * W : 0.0f), y = 0.055f * H + (float)row * 0.15f * H;
        add_item(d, FI_ATLAS, 0, t->aid_tint[k], x, y, x + 0.11f * W, y + 0.145f * H, right ? 0.951f : 0.902f,
                 0.707f + 0.049f * (float)row, right ? 0.994f : 0.945f, 0.750f + 0.049f * (float)row);
    }
}

static int readout_wanted(int index, int inside) {
    const Digital *d = &g_digital[index];
    unsigned now = glview_frame_number() + 1u, seen = g_seen[H_DIGITAL + index];
    return d->bound && d->face.tex && (!d->posted || inside || (seen && now - seen <= 1u));
}

int cockpit_lcd_wanted(int inside) {
    return readout_wanted(D_LCD, inside);
}

int cockpit_lap_time_wanted(int inside) {
    return readout_wanted(D_LAPTIME2, inside);
}

/* The second reading of the lap time (~Full Cockpit Displays; bound only with the choice): the LCD's first line's time,
   at the readout's pen origin as the gear's, whatever page the LCD shows. */
void cockpit_lap_time(const char *time) {
    Digital *d = &g_digital[D_LAPTIME2];
    d->n_items = 0;
    if (d->bound && time) put_text(d, 0, 0, 0, time);
}

/* The page on the LCD: labels right-aligned on round(140 / sx), values from round(150 / sx), rows from round(5 / sy),
   round(45 / sy) apart (page 5: round(45 x 0.84 / sy)); the pages 1 to 4 their own way; "... N/A" for a watched AI car
   at round(20 / sx), round(5 / sy). */
void cockpit_lcd(const CockpitLcd *l) {
    static const char *const na[4] = {"Pit Menu N/A", "Vehicle Status N/A", "Driving Aids N/A", "Extra Info N/A"};
    Digital *d = &g_digital[D_LCD];
    const HudPageText *t = &l->text;
    float sx, sy, xl, xv, y0, step;
    int k;
    if (!d->bound) return;
    d->n_items = 0;
    if (g_lcd_trace_on) snprintf(g_lcd_trace, sizeof(g_lcd_trace), "lcd page %d mode %d:", l->page, l->mode);
    sx = d->scale[0];
    sy = d->scale[1];
    if (l->mode == LCD_NA) {
        if (l->page >= 2 && l->page <= 5) put_text(d, pen_of(20, sx), pen_of(5, sy), 0, lang_tr(na[l->page - 2]));
        return;
    }
    if (l->mode != LCD_PAGE) return;
    xl = pen_of(140, sx);
    xv = pen_of(150, sx);
    y0 = pen_of(5, sy);
    step = pen_of(45, sy);
    switch (l->page) {
    case 0:
        /* Lines 1 to 4, then the name of line 5 right-aligned on 240. */
        for (k = 0; k < 4; k++) {
            put_text(d, xl, y0 + (float)k * step, TX_RIGHT, t->line[k].label);
            put_text(d, xv, y0 + (float)k * step, 0, t->line[k].value);
        }
        put_text(d, pen_of(240, sx), y0 + 4.0f * step, TX_RIGHT, t->name);
        break;
    case 1: lcd_standings(d, t); break;
    case 2: lcd_pit(d, l); break;
    case 3: lcd_status(d, l); break;
    case 4: lcd_aids(d, t); break;
    case 5:
        step = pen_of(45.0f * 0.84f, sy);
        for (k = 0; k < t->lines && k < 6; k++) {
            put_text(d, xl, y0 + (float)k * step, TX_RIGHT, t->line[k].label);
            put_text(d, xv, y0 + (float)k * step, 0, t->line[k].value);
        }
        break;
    case 6:
        for (k = 0; k < t->lines && k < 4; k++) {
            put_text(d, xl, y0 + (float)k * step, TX_RIGHT, t->line[k].label);
            put_text(d, xv, y0 + (float)k * step, 0, t->line[k].value);
        }
        break;
    default: break;
    }
}

/* The fuel readout (~Full Cockpit Displays; bound only with the choice): the fuel as the port's HUD writes it
   (hud_fuel_amount), where FuelAlign puts it in the readout's picture, in its pixels. The player's car only, with the
   electrics on, as the other readouts. */
static void fuel_items(const CockpitValues *v) {
    Digital *d = &g_digital[D_FUEL];
    char s[16];
    float wide, x = 0;
    d->n_items = 0;
    if (!d->bound || !v->powered || !v->fuel_shown) return;
    hud_fuel_amount(s, sizeof(s), v->fuel_l);
    wide = truncf(d->scale[0] * text_sum(&d->font, s));
    if (g_full.fuel_align == 1) x = truncf(((float)d->bg_w - wide) * 0.5f);
    else if (g_full.fuel_align == 2) x = (float)d->bg_w - wide;
    put_text(d, x, 0, TX_RAW, s);
}

void cockpit_update(const CockpitValues *v) {
    int i, n = 0;
    float span;
    int kph = settings_value("Speed Units", 1) >= 0.5f;
    g_val = *v;
    g_rev_limit = v->rev_limit;
    /* The analog speedometer is always in km/h; Speed Units only changes the digital readout (spec_aiguilles). */
    g_gauge[G_SPEED].value = fabsf(v->speed) * 3.6f;
    g_gauge[G_TACH].value = v->rpm;
    g_gauge[G_WATER].value = v->water_c * 1.8f + 32.0f;
    g_gauge[G_OIL].value = v->oil_c * 1.8f + 32.0f;
    g_gauge[G_OILPRESS].value = v->oil_kpa * 0.14503774f;
    g_gauge[G_FUELPRESS].value = v->fuel_kpa * 0.14503774f;
    g_gauge[G_FUEL].value = v->fuel_frac;
    /* The peak: first the previous frame's value (from min) into the peak, then this frame's kept; only for a gauge
       whose top is above 0. */
    for (i = 0; i < G_COUNT; i++) {
        Gauge *g = &g_gauge[i];
        if (!g->bound || !(gauge_max(g) > 0)) continue;
        if (g->peak < g->prev) g->peak = g->prev;
        g->prev = g->value - g->range[0];
    }
    readout_items(v, kph);
    fuel_items(v);
    memset(g_led_on, 0, sizeof(g_led_on));
    if (v->chaser && v->powered) {
        /* One LED in four, a step every third of a second (round(3 t) mod 4, rounded to the nearest, ties to even). */
        int step = ((int)lrintf(v->clock * 3.0f) % 4 + 4) % 4;
        for (i = 0; i < 32; i++) g_led_on[i] = (unsigned char)((i & 3) == step);
    } else if (v->powered) {
        /* RPM LEDs: the mask is 0xFFFFFFFF shifted by 32 - n and the x86 keeps the shift's 5 low bits, so n = 0 (engine
           stopped, ignition on) or n outside 1..32 lights all 32 (spec_aiguilles 5.2). */
        span = v->rev_limit - fmaxf(0.01f, 0.5f * v->rev_logic);
        if (span > 0) n = (int)lrintf(v->rpm / span * 32.0f);
        for (i = 0; i < 32; i++) g_led_on[i] = (unsigned char)(n <= 0 || n > 32 || i < n);
    }
    /* The full displays' limit light keeps the last RPM LED; their own lamps hold the 32 off (~Full Cockpit Displays). */
    full_leds();
    /* Status LEDs: the player's car, or an AI car on page 0, 1 or 6; otherwise at frame 0. A blinking LED shows its
       frame 0 the first half of each second, its frame 1 the second. */
    if (!v->powered || !v->status_leds) return;
    {
        int second_half = fmodf(v->clock, 1.0f) >= 0.5f;
        g_led_on[LED_SL] = (unsigned char)(v->overheat && second_half);
        g_led_on[LED_LF] = (unsigned char)(v->fuel_low && second_half);
        g_led_on[LED_PSY] = (unsigned char)(v->pit_lights != 0);
        g_led_on[LED_PSR] = 0;
        g_led_on[LED_FR] = (unsigned char)(v->led_fr == 2 ? second_half : v->led_fr != 0);
        g_led_on[LED_FY] = (unsigned char)(v->led_fy != 0);
        g_led_on[LED_FB] = (unsigned char)(v->flag_blue != 0);
    }
}

/* Needle angle: the fraction of the range (unclamped) swept from the begin angle towards the end angle. */
static float needle_angle(const Gauge *g, float value) {
    /* RelativeTachometer: the tach's top is the rev limit (gauge_max). */
    float maxv = gauge_max(g);
    float f;
    f = maxv != g->range[0] ? (value - g->range[0]) / (maxv - g->range[0]) : 0.0f;
    float b = g->range[2], e = g->range[3], span;
    if (g->clockwise) {
        span = e >= b ? 360.0f - (e - b) : b - e;
        return b - f * span;
    }
    span = e >= b ? e - b : 360.0f - (b - e);
    return b + f * span;
}

/* Same placement as the game's textured quad: size is the needle bitmap times Needle,
   pivot is Center on the face. 0 deg puts the bitmap's v=0 edge to the right, y grows down. */
void needle_uvs(const Gauge *g, int nw, int nh, float value, float uv[4][2]) {
    float a = needle_angle(g, value) * 3.14159265f / 180.0f;
    float d0 = cosf(a), d1 = -sinf(a), r0 = -d1, r1 = d0;
    float px = (float)g->bg_w * g->center[0];
    float py = (float)g->bg_h * g->center[1];
    float hw = (float)nw * g->needle[0] * 0.5f * g->fit;
    float hh = (float)nh * g->needle[1] * 0.5f * g->fit;
    static const float corner[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    int i;
    for (i = 0; i < 4; i++) {
        float fu = corner[i][0], fv = corner[i][1];
        float fx = px + r0 * ((fu * 2.0f - 1.0f) * hw) + d0 * ((1.0f - 2.0f * fv) * hh);
        float fy = py + r1 * ((fu * 2.0f - 1.0f) * hw) + d1 * ((1.0f - 2.0f * fv) * hh);
        uv[i][0] = g->bg_w > 0 ? fx / (float)g->bg_w : 0;
        uv[i][1] = g->bg_h > 0 ? fy / (float)g->bg_h : 0;
    }
}

static int is_gauge_local(int handle) {
    int r, gi = gauge_of(handle, &r);
    return gi >= 0 && g_gauge[gi].bound && g_gauge[gi].rank == r;
}

int cockpit_is_face(int handle) {
    int h = handle > 0 ? handle % H_SET : 0;
    return (h >= H_GAUGE(0, 0) && h < H_LED) || (h >= H_DIGITAL && h < H_DIGITAL + D_COUNT);
}

int cockpit_names(const char *material, const char *texture) {
    int i;
    for (i = 0; i < D_COUNT && material && material[0]; i++) {
        if (strcasecmp(g_digital[i].background, material) == 0) return 1;
    }
    for (i = 0; i < G_COUNT && texture && texture[0]; i++) {
        if (gauge_rank(&g_gauge[i], i, texture) >= 0) return 1;
    }
    return 0;
}

int cockpit_needles(int handle, CockpitNeedle *out, int cap) {
    CockpitSet *was = g_cockpit_set;
    const Gauge *g;
    int n = 0, r;
    handle = handle_set(handle);
    if (!out || cap < 1 || handle <= 0 || !is_gauge_local(handle)) {
        g_cockpit_set = was;
        return 0;
    }
    g = &g_gauge[gauge_of(handle, &r)];
    g_cockpit_set = was;
    /* No needle picture: no quad at all, the peak's neither; the peak's quad has the needle's size. */
    if (!g->nd.tex) return 0;
    if (g->pk.tex && n < cap && g->peak >= 0) {
        out[n].tex = g->pk.tex;
        needle_uvs(g, g->nd_w, g->nd_h, g->range[0] + g->peak, out[n].uv);
        n++;
    }
    if (g->nd.tex && n < cap) {
        out[n].tex = g->nd.tex;
        needle_uvs(g, g->nd_w, g->nd_h, g->value, out[n].uv);
        n++;
    }
    return n;
}
