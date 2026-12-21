/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The full displays (port choice ~Full Cockpit Displays; PORTING "Full cockpit displays (port choice)"): what a cockpit
   info names beyond the game's instruments, for the screens of cars made for another game. The game has 32 RPM LEDs,
   a readout of the gear, the speed, the place and the laps, and the LCD's pages; a screen made elsewhere can show more:
   a row of 70 bars along the revs, a few shift lights, the light of the rev limit, the fuel, the words of the session.
   The cockpit info names them with keys the game does not read, so that in the game their materials keep their image
   0 (a picture of nothing for a converted car):
   - RPMBar=<prefix>, RPMBarCount=n, RPMBarRange=(low, high); the same with RPMLight: lamp k, the material <prefix>NN,
     shows its image 1 from low + k (high - low) / n revs while the electrics are on;
   - RPMLimitLight=<material>: image 1 while the game's last RPM LED would be lit;
   - DisplayWords=<prefix>: the headings <prefix>FUEL, <prefix>SPEED, <prefix>LAPTIME and <prefix>GEAR always show their
     image 1 (written on the screen at all times), and <prefix>PRACTICE, <prefix>QUALIFY, <prefix>WARMUP, <prefix>RACE
     during that session while the electrics are on;
   - the Fuel readout (FuelFont, FuelBackground, FuelScale, FuelAlphaColor, as the game's Gears readout, cockpit.c) and
     FuelAlign=LEFT, CENTER or RIGHT, where its text stands in its picture (cockpit_displays.c);
   - a second reading of the gear, the speed and the lap time for a second screen (Gears2..., Speed2..., LapTime2...,
     the same four keys each): the texts of the game's Gears and Speed readouts and of the LCD's first line.
   While a cockpit names lamps of its own, the game's 32 RPM LEDs stay at their image 0: the screen's own lamps show the
   revs. The choice off, nothing of it is drawn: the materials keep their image 0, the port's readouts are not bound. */
#include "cockpit.h"
#include "common.h"
#include "plat.h"
#include "port.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "cockpit_internal.h"

static const char *const k_full_row[LAMP_ROWS] = {"RPMBar", "RPMLight"};
static const char *const k_full_word[FW_COUNT] = {"FUEL", "SPEED", "LAPTIME", "GEAR",
                                                  "PRACTICE", "QUALIFY", "WARMUP", "RACE"};
static const char *const k_full_align[3] = {"LEFT", "CENTER", "RIGHT"};

int full_on(void) {
    return port_on(PORT_FULL_COCKPIT_DISPLAYS);
}

/* The keys of one row of lamps. */
static int full_row_key(const char *line, LampRow *row, const char *name) {
    char key[48], value[128];
    float v[2];
    if (key_value(line, name, value, sizeof(value))) {
        str_copy(row->prefix, sizeof(row->prefix), value);
        return 1;
    }
    snprintf(key, sizeof(key), "%sCount", name);
    if (key_value(line, key, value, sizeof(value))) {
        row->count = atoi(value);
        return 1;
    }
    snprintf(key, sizeof(key), "%sRange", name);
    if (key_value(line, key, value, sizeof(value))) {
        if (floats_of(value, v, 2) == 2) memcpy(row->range, v, sizeof(v));
        return 1;
    }
    return 0;
}

/* The lamps' and words' keys are read whatever the choice: their materials are then the cockpit's (full_bind), never
   a picture the headlights light (~Lit Cockpit Pictures); only what they show depends on the choice. */
int full_parse(const char *line) {
    char value[128];
    int r, k;
    for (r = 0; r < LAMP_ROWS; r++) {
        if (full_row_key(line, &g_full.row[r], k_full_row[r])) return 1;
    }
    if (key_value(line, "RPMLimitLight", value, sizeof(value))) {
        str_copy(g_full.limit, sizeof(g_full.limit), value);
        return 1;
    }
    if (key_value(line, "DisplayWords", value, sizeof(value))) {
        str_copy(g_full.words, sizeof(g_full.words), value);
        return 1;
    }
    if (key_value(line, "FuelAlign", value, sizeof(value))) {
        for (k = 0; k < 3; k++) {
            if (strcasecmp(value, k_full_align[k]) == 0) g_full.fuel_align = k;
        }
        return 1;
    }
    return 0;
}

/* The number a lamp's name ends with: the row's prefix then two digits, below the row's count; -1 otherwise. */
static int full_lamp_number(const LampRow *row, const char *material) {
    size_t n = strlen(row->prefix);
    int k;
    if (!n || strncasecmp(material, row->prefix, n) != 0) return -1;
    if (!isdigit((unsigned char)material[n]) || !isdigit((unsigned char)material[n + 1]) || material[n + 2]) return -1;
    k = (material[n] - '0') * 10 + (material[n + 1] - '0');
    return k <= row->count ? k : -1;
}

int full_bind(const char *material) {
    size_t n = strlen(g_full.words);
    int r, k;
    if (!material[0]) return 0;
    if (g_full.limit[0] && strcasecmp(material, g_full.limit) == 0) {
        g_full.limit_bound++;
        return H_LIMIT;
    }
    if (n && strncasecmp(material, g_full.words, n) == 0) {
        for (k = 0; k < FW_COUNT; k++) {
            if (strcasecmp(material + n, k_full_word[k]) != 0) continue;
            g_full.words_bound++;
            return H_WORD + k;
        }
    }
    for (r = 0; r < LAMP_ROWS; r++) {
        k = full_lamp_number(&g_full.row[r], material);
        if (k < 0) continue;
        g_full.lamps_bound++;
        return H_LAMP(r, k);
    }
    return 0;
}

/* A session's word: its kind (race_session_kind: 0 test day, 1-4 practice, 5 qualifying, 6 warm-up, 7 race); a test
   day is a practice. */
static int full_session_word(int kind) {
    if (kind <= 4) return FW_PRACTICE;
    if (kind == 5) return FW_QUALIFY;
    return kind == 6 ? FW_WARMUP : FW_RACE;
}

/* Whether lamp k of a row is lit at these revs. */
static int full_lamp_lit(const LampRow *row, int k, float rpm) {
    if (row->count < 1) return 0;
    return rpm >= row->range[0] + (float)k * (row->range[1] - row->range[0]) / (float)row->count;
}

int full_frame(int handle) {
    const CockpitValues *v = &g_val;
    int r;
    if (handle < H_WORD || handle >= H_FULL_END) return -1;
    if (!full_on()) return 0;
    if (handle < H_WORD + FW_HEADINGS) return 1;
    if (handle < H_LIMIT) return v->powered && handle - H_WORD == full_session_word(v->session);
    if (handle == H_LIMIT) return g_full.last_led;
    r = (handle - H_LAMP(0, 0)) / LAMP_NAMES;
    return v->powered && full_lamp_lit(&g_full.row[r], (handle - H_LAMP(0, 0)) % LAMP_NAMES, v->rpm);
}

void full_report(char *out, size_t cap) {
    size_t n = strlen(out);
    int r;
    if (!g_full.lamps_bound && !g_full.words_bound && !g_full.limit_bound) return;
    snprintf(out + n, cap - n, " full displays (~Full Cockpit Displays %s):", full_on() ? "on" : "off: images 0");
    for (r = 0; r < LAMP_ROWS; r++) {
        const LampRow *row = &g_full.row[r];
        n = strlen(out);
        if (row->prefix[0]) {
            snprintf(out + n, cap - n, " %s %s count %d from %g to %g rpm;", k_full_row[r], row->prefix, row->count,
                     row->range[0], row->range[1]);
        }
    }
    n = strlen(out);
    snprintf(out + n, cap - n, " %d lamp materials, limit light %s (%d), words %s (%d materials);", g_full.lamps_bound,
             g_full.limit[0] ? g_full.limit : "none", g_full.limit_bound, g_full.words[0] ? g_full.words : "none",
             g_full.words_bound);
}

void full_leds(void) {
    g_full.last_led = g_led_on[LED_RPM - 1];
    if (!full_on() || !(g_full.row[LAMP_BAR].prefix[0] || g_full.row[LAMP_LIGHT].prefix[0] || g_full.limit[0])) return;
    memset(g_led_on, 0, LED_RPM);
}
