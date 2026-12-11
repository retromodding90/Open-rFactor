/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
#pragma once

/* A piece of a text given by its start and its length (a key or a value inside a line, no end of its own): copied as a
   text, compared with a text. Header only: the launcher reads the cars' steering files (steerfile.c) without
   common.c. */

#include <ctype.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* the n bytes at s as a text in a block of its own (malloc); 0 when the heap has no room */
static inline char *str_dup_n(const char *s, size_t n) {
    char *copy = malloc(n + 1);
    if (!copy) return 0;
    memcpy(copy, s, n);
    copy[n] = 0;
    return copy;
}

/* the n bytes at s as a text in out, cut to cap */
static inline void str_copy_n(char *out, size_t cap, const char *s, size_t n) {
    if (!cap) return;
    if (n >= cap) n = cap - 1;
    memcpy(out, s, n);
    out[n] = 0;
}

/* 1 when the n bytes at a are the text b, case aside */
static inline int str_eq_n_ci(const char *a, size_t n, const char *b) {
    size_t i;
    if (strlen(b) != n) return 0;
    for (i = 0; i < n; i++) {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return 0;
    }
    return 1;
}
