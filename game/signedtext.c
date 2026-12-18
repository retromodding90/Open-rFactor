/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The signed texts of the project's site (signedtext.h): their lines read strictly, their key and signature checked,
   and their writing for the author's tool. */
#include "signedtext.h"

#include "hex.h"
#include "third_party/monocypher/monocypher-ed25519.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* ---- the reading ---- */

void signed_lines_start(SignedLines *l, const char *text, size_t n, char *why, size_t cap) {
    memset(l, 0, sizeof(*l));
    l->text = text;
    l->n = n;
    l->why = why;
    l->cap = cap;
    if (cap) why[0] = 0;
}

int signed_wrong(SignedLines *l, const char *what) {
    snprintf(l->why, l->cap, "line %d: %s", l->number, what);
    return 0;
}

int signed_next(SignedLines *l) {
    size_t from = l->at, k;
    l->number++;
    while (l->at < l->n && l->text[l->at] != '\n') {
        unsigned char c = (unsigned char)l->text[l->at++];
        if (c < 0x20 || c > 0x7e) return signed_wrong(l, "a character that is not plain text");
    }
    if (l->at >= l->n) return signed_wrong(l, from < l->n ? "not ended" : "missing");
    k = l->at++ - from;
    if (k >= sizeof(l->line)) return signed_wrong(l, "too long");
    memcpy(l->line, l->text + from, k);
    l->line[k] = 0;
    return 1;
}

const char *signed_line_is(const SignedLines *l, const char *word) {
    size_t n = strlen(word);
    return strncmp(l->line, word, n) == 0 && l->line[n] == ' ' ? l->line + n + 1 : 0;
}

const char *signed_whole_number(const char *s, unsigned long long max, char end, unsigned long long *out) {
    unsigned long long v = 0;
    if (*s < '0' || *s > '9' || (*s == '0' && s[1] >= '0' && s[1] <= '9')) return 0;
    for (; *s >= '0' && *s <= '9'; s++) {
        v = v * 10 + (unsigned)(*s - '0');
        if (v > max) return 0;
    }
    if (*s != end) return 0;
    *out = v;
    return end ? s + 1 : s;
}

static int date_ok(const char *s) {
    static const char form[] = "dddd-dd-dd";
    int k;
    for (k = 0; form[k]; k++) {
        if (form[k] == 'd' ? s[k] < '0' || s[k] > '9' : s[k] != '-') return 0;
    }
    return s[k] == 0;
}

int signed_head(SignedLines *l, const char *title, uint32_t *number, char date[11]) {
    const char *rest;
    unsigned long long v;
    char what[96];
    if (!signed_next(l)) return 0;
    if (strcmp(l->line, title) != 0) {
        snprintf(what, sizeof(what), "not a file \"%s\"", title);
        return signed_wrong(l, what);
    }
    if (!signed_next(l)) return 0;
    rest = signed_line_is(l, "number");
    if (!rest || !signed_whole_number(rest, 0xffffffffu, 0, &v) || !v) return signed_wrong(l, "its number is expected");
    *number = (uint32_t)v;
    if (!signed_next(l)) return 0;
    rest = signed_line_is(l, "date");
    if (!rest || !date_ok(rest)) return signed_wrong(l, "its date is expected");
    memcpy(date, rest, 11); /* (its 10 characters were checked) */
    return signed_next(l);
}

/* The words of its use (with their ending zero) and the n bytes before the signature's line, as signed. */
static size_t signature_input(const char *use, const char *text, size_t n, uint8_t *out) {
    size_t u = strlen(use) + 1;
    memcpy(out, use, u);
    memcpy(out + u, text, n);
    return u + n;
}

int signed_tail(SignedLines *l, const char *use, const uint8_t (*keys)[32], int nkeys, uint8_t key[32]) {
    uint8_t sig[64], bytes[SIGNEDTEXT_MAX + 128];
    const char *rest = signed_line_is(l, "key");
    size_t body;
    int k;
    if (!rest || strlen(rest) != 64 || !hex_bytes_small(rest, key, 32)) return signed_wrong(l, "its key is expected");
    body = l->at;
    if (!signed_next(l)) return 0;
    rest = signed_line_is(l, "signature");
    if (!rest || strlen(rest) != 128 || !hex_bytes_small(rest, sig, 64))
        return signed_wrong(l, "its signature is expected");
    if (l->at != l->n) return signed_wrong(l, "something after the signature");
    if (l->n > SIGNEDTEXT_MAX || strlen(use) >= 128) return signed_wrong(l, "larger than a signed text");
    for (k = 0; k < nkeys && memcmp(keys[k], key, 32) != 0; k++) {}
    if (k == nkeys) {
        snprintf(l->why, l->cap, "signed by a key that is not one of the keys it must be signed by");
        return 0;
    }
    if (crypto_ed25519_check(sig, key, bytes, signature_input(use, l->text, body, bytes)) != 0) {
        snprintf(l->why, l->cap, "its signature does not hold: the file was altered, or signed for something else");
        return 0;
    }
    return 1;
}

/* ---- the writing (the author's tool) ---- */

void signed_out_start(SignedOut *t, char *out, size_t cap) {
    t->out = out;
    t->cap = cap < SIGNEDTEXT_MAX + 1 ? cap : SIGNEDTEXT_MAX + 1;
    t->n = 0;
    t->full = 0;
}

void signed_put(SignedOut *t, const char *fmt, ...) {
    va_list ap;
    int k;
    if (t->full) return;
    va_start(ap, fmt);
    k = vsnprintf(t->out + t->n, t->cap - t->n, fmt, ap);
    va_end(ap);
    if (k < 0 || (size_t)k >= t->cap - t->n) t->full = 1;
    else t->n += (size_t)k;
}

size_t signed_seal(SignedOut *t, const char *use, const uint8_t public_key[32], const uint8_t secret_key[64]) {
    uint8_t sig[64], bytes[SIGNEDTEXT_MAX + 128];
    char hex[129];
    hex_text(public_key, 32, hex);
    signed_put(t, "key %s\n", hex);
    if (t->full || strlen(use) >= 128) return 0;
    crypto_ed25519_sign(sig, secret_key, bytes, signature_input(use, t->out, t->n, bytes));
    hex_text(sig, 64, hex);
    signed_put(t, "signature %s\n", hex);
    return t->full ? 0 : t->n;
}
