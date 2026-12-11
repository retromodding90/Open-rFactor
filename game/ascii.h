/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
#pragma once

/* ASCII's letters and blanks, the same in the game, the launcher and the build's tools, whatever the C library's
   locale: only 'A'..'Z' and 'a'..'z' change case, every other byte stays as it is. And the UTF-8 byte order mark a
   text file may start with. */

#include <stddef.h>
#include <string.h>

static inline int ascii_lower(int c) {
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

/* 1 when a and b are the same text, the case of their letters aside */
static inline int ascii_ieq(const char *a, const char *b) {
    while (*a && ascii_lower((unsigned char)*a) == ascii_lower((unsigned char)*b)) a++, b++;
    return !*a && !*b;
}

/* s's letters in upper case, in place */
static inline void ascii_upper_text(char *s) {
    for (; *s; s++) {
        if (*s >= 'a' && *s <= 'z') *s = (char)(*s - 'a' + 'A');
    }
}

/* s without its leading spaces and tabs (the result) and its trailing spaces, tabs and line ends (cut in place) */
static inline char *trim_blanks(char *s) {
    char *e;
    while (*s == ' ' || *s == '\t') s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
    return s;
}

/* the length of the UTF-8 byte order mark at the start of p (n bytes): 3, else 0 */
static inline size_t utf8_bom_len(const void *p, size_t n) {
    const unsigned char *b = (const unsigned char *)p;
    return n >= 3 && b[0] == 0xef && b[1] == 0xbb && b[2] == 0xbf ? 3 : 0;
}
