/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
#pragma once

/* The lines of the game's "Key=value // comment" files (the player's PLR, read by profile.c and by the launcher's
   settings; the dedicated server's lists; the sections of the controller files, controls.c), written once: a key
   line's key, a section line's name. A line is the text from line to end. */

#include <stddef.h>
#include <string.h>

/* The key of a "Key=value // comment" line (blanks around it left out); 0 for comments, sections, other lines and a key
   of cap bytes or more. */
static inline int ini_line_key(const char *line, const char *end, char *key, size_t cap) {
    const char *p = line, *eq;
    size_t n;
    while (p < end && (*p == ' ' || *p == '\t')) p++;
    if (p >= end || *p == '[' || (p + 1 < end && p[0] == '/' && p[1] == '/')) return 0;
    eq = memchr(p, '=', (size_t)(end - p));
    if (!eq) return 0;
    n = (size_t)(eq - p);
    while (n > 0 && (p[n - 1] == ' ' || p[n - 1] == '\t')) n--;
    if (n == 0 || n >= cap) return 0;
    memcpy(key, p, n);
    key[n] = 0;
    return 1;
}

/* The section name of a "[ DRIVER ]" line (the spaces inside left out, cut to cap - 1 bytes), 0 otherwise. */
static inline int ini_line_section(const char *line, const char *end, char *out, size_t cap) {
    const char *p = line, *close;
    size_t n;
    while (p < end && (*p == ' ' || *p == '\t')) p++;
    if (p >= end || *p != '[') return 0;
    p++;
    close = memchr(p, ']', (size_t)(end - p));
    if (!close) return 0;
    while (*p == ' ') p++;
    n = (size_t)(close - p);
    while (n > 0 && p[n - 1] == ' ') n--;
    if (n >= cap) n = cap - 1;
    memcpy(out, p, n);
    out[n] = 0;
    return 1;
}
