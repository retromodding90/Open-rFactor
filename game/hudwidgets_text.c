/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The HUD widgets' texts read from files: a line of the layout, a widget.ini (hudwidgets_text.h). */
#include "hudwidgets_text.h"

#include "common.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A fraction written by the layout: a number from 0 to 1 (above 0 when above_zero), nothing after it but the space. */
static int fraction(const char **p, const char *end, float *out, int above_zero) {
    char tmp[24];
    const char *space = *p < end ? (const char *)memchr(*p, ' ', (size_t)(end - *p)) : 0;
    size_t n = space ? (size_t)(space - *p) : 0;
    char *stop;
    double v;
    if (n == 0 || n + 1 >= sizeof(tmp)) return 0;
    memcpy(tmp, *p, n);
    tmp[n] = 0;
    v = strtod(tmp, &stop);
    if (*stop || !(v >= 0.0 && v <= 1.0) || (above_zero && v <= 0.0)) return 0;
    *out = (float)v;
    *p += n + 1;
    return 1;
}

int hudw_layout_value(const char *text, size_t len, int *placed, float *x, float *y, float *h, int *on) {
    const char *p = text, *end = text + len;
    if (!text || len < 7 || len > 64) return 0;
    if (len == 7 && memcmp(text, "- - - ", 6) == 0) {
        *placed = 0;
        *x = *y = *h = 0;
    } else {
        if (!fraction(&p, end, x, 0) || !fraction(&p, end, y, 0) || !fraction(&p, end, h, 1)) return 0;
        if (end - p != 1) return 0;
        *placed = 1;
    }
    if (end[-1] != '0' && end[-1] != '1') return 0;
    *on = end[-1] == '1';
    return 1;
}

/* Two numbers "a,b" of a value, both within lo..hi: 1 and them. */
static int value_pair(const char *v, float lo, float hi, float *a, float *b) {
    char *end;
    float x = strtof(v, &end), y;
    if (end == v || *end != ',') return 0;
    v = end + 1;
    y = strtof(v, &end);
    if (end == v || *str_trim(end) || !(x >= lo && x <= hi && y >= lo && y <= hi)) return 0;
    *a = x;
    *b = y;
    return 1;
}

int hudw_desc_read(const char *text, const char *lang, HudwDesc *d) {
    char key[24], v[160];
    size_t at = 0;
    memset(d, 0, sizeof(*d));
    if (ini_section_value(text, "Widget", "Api", v, sizeof(v))) d->api = atoi(v);
    snprintf(key, sizeof(key), "Name.%s", lang);
    if (!ini_section_value(text, "Widget", key, d->title, sizeof(d->title)) &&
        !(strncmp(lang, "pt", 2) == 0 && ini_section_value(text, "Widget", "Name.pt", d->title, sizeof(d->title))))
        ini_section_value(text, "Widget", "Name", d->title, sizeof(d->title));
    if (!ini_section_value(text, "Widget", "Main", d->main, sizeof(d->main)) || !d->main[0])
        str_copy(d->main, sizeof(d->main), "main.lua");
    ini_section_value(text, "Widget", "Icon", d->icon, sizeof(d->icon));
    d->unit_w = 300.0f;
    d->unit_h = 200.0f;
    if (ini_section_value(text, "Widget", "Size", v, sizeof(v)) &&
        !value_pair(v, 16.0f, 3840.0f, &d->unit_w, &d->unit_h))
        at = text_appendf(d->fault, sizeof(d->fault), at, "Size \"%.40s\" is not two sizes of 16 to 3840 units "
                          "(300,200 taken)", v);
    if (d->unit_h > 1080.0f) d->unit_h = 1080.0f;
    d->place_x = 0.02f;
    d->place_y = 0.3f;
    if (ini_section_value(text, "Widget", "Place", v, sizeof(v)) &&
        !value_pair(v, 0.0f, 1.0f, &d->place_x, &d->place_y))
        at = text_appendf(d->fault, sizeof(d->fault), at, "%sPlace \"%.40s\" is not two fractions of the screen "
                          "(0.02,0.3 taken)", at ? "; " : "", v);
    return d->api >= 1 && d->api <= HUDW_API;
}
