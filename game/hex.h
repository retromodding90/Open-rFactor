/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* Bytes as hexadecimal digits, two a byte: the keys, their signatures, the fingerprints of the port's text files. */
#pragma once

#include <stdint.h>

/* n bytes in small letters: out holds 2 n + 1 characters. */
static inline void hex_text(const uint8_t *in, int n, char *out) {
    static const char digits[] = "0123456789abcdef";
    int k;
    for (k = 0; k < n; k++) {
        out[2 * k] = digits[in[k] >> 4];
        out[2 * k + 1] = digits[in[k] & 15];
    }
    out[2 * n] = 0;
}

static inline int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* n bytes from the 2 n digits at the start of the text: 1, or 0 (a character that is none). */
static inline int hex_bytes(const char *text, uint8_t *out, int n) {
    int k;
    for (k = 0; k < n; k++) {
        int high = hex_digit(text[2 * k]), low = high < 0 ? -1 : hex_digit(text[2 * k + 1]);
        if (low < 0) return 0;
        out[k] = (uint8_t)(high << 4 | low);
    }
    return 1;
}

/* The same in small letters only: the one way the signed files write them. */
static inline int hex_bytes_small(const char *text, uint8_t *out, int n) {
    int k;
    if (!hex_bytes(text, out, n)) return 0;
    for (k = 0; k < 2 * n; k++) {
        if (text[k] >= 'A' && text[k] <= 'F') return 0;
    }
    return 1;
}
