/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The signed file that says where the list server is (listfile.h): its strict reading, its writing, both through the
   signed texts' rules (signedtext.h). */
#include "listfile.h"

#include "netaddr.h"
#include "signedtext.h"

#include <stdio.h>
#include <string.h>

/* What the signature is for, signed before the text: a signature made for anything else with a key of the project (a
   release's update, a server's announce, the launcher's content packs) never stands for this one, nor this one for
   another. */
static const char k_use[] = "Open-rFactor: the addresses of its list servers, 1";

/* ---- the reading ---- */

static const char *port_number(const char *s, char end, PlatAddr *a) {
    unsigned long long v;
    s = signed_whole_number(s, 65535, end, &v);
    if (!s || !v) return 0;
    a->port = (unsigned short)v;
    return s;
}

/* An address in figures, written as the port writes it (one way for each), and the space after it. */
static const char *address_at(const char *s, PlatAddr *a) {
    const char *space = strchr(s, ' ');
    char text[64], again[64];
    size_t n = space ? (size_t)(space - s) : sizeof(text);
    if (n >= sizeof(text)) return 0;
    memcpy(text, s, n);
    text[n] = 0;
    memset(a, 0, sizeof(*a));
    if (!na_host_parse(text, a) || na_zero(a)) return 0;
    na_host_text(a, again, sizeof(again));
    return strcmp(text, again) == 0 ? space + 1 : 0;
}

static int take_list(SignedLines *l, const char *rest, ListFile *f) {
    PlatAddr *a;
    if (f->lists == LISTFILE_LISTS) return signed_wrong(l, "too many list servers");
    a = f->list[f->lists];
    rest = address_at(rest, &a[0]);
    a[1] = a[0];
    if (rest) rest = port_number(rest, ' ', &a[0]);
    if (rest) rest = port_number(rest, 0, &a[1]);
    if (!rest) return signed_wrong(l, "a list server is \"list ADDRESS PORT PORT\"");
    f->lists++;
    return 1;
}

static int take_server(SignedLines *l, const char *rest, ListFile *f) {
    size_t n;
    if (f->servers == LISTFILE_SERVERS) return signed_wrong(l, "too many permanent servers");
    rest = address_at(rest, &f->server[f->servers].at);
    if (rest) rest = port_number(rest, ' ', &f->server[f->servers].at);
    n = rest ? strlen(rest) : 0;
    if (!n || n > LISTFILE_NAME_MAX || rest[0] == ' ' || rest[n - 1] == ' ')
        return signed_wrong(l, "a permanent server is \"server ADDRESS PORT NAME\"");
    memcpy(f->server[f->servers].name, rest, n + 1);
    f->servers++;
    return 1;
}

/* The lines between the date and the key. */
static int take_body(SignedLines *l, ListFile *f) {
    const char *rest;
    while ((rest = signed_line_is(l, "list")) != 0) {
        if (!take_list(l, rest, f) || !signed_next(l)) return 0;
    }
    while ((rest = signed_line_is(l, "server")) != 0) {
        if (!take_server(l, rest, f) || !signed_next(l)) return 0;
    }
    return 1;
}

int listfile_read(const char *text, size_t n, const uint8_t (*keys)[32], int nkeys, ListFile *f, char *why, size_t cap) {
    SignedLines l;
    memset(f, 0, sizeof(*f));
    signed_lines_start(&l, text, n, why, cap);
    if (n > LISTFILE_MAX) {
        snprintf(why, cap, "larger than %d bytes", LISTFILE_MAX);
        return 0;
    }
    return signed_head(&l, "Open-rFactor servers 1", &f->number, f->date) && take_body(&l, f) &&
           signed_tail(&l, k_use, keys, nkeys, f->key);
}

/* ---- the writing (the author's tool) ---- */

size_t listfile_write(const ListFile *f, const uint8_t secret_key[64], char *out, size_t cap) {
    char host[64], why[160];
    ListFile back;
    SignedOut t;
    size_t n;
    int k;
    signed_out_start(&t, out, cap);
    signed_put(&t, "Open-rFactor servers 1\nnumber %u\ndate %s\n", (unsigned)f->number, f->date);
    for (k = 0; k < f->lists; k++) {
        na_host_text(&f->list[k][0], host, sizeof(host));
        signed_put(&t, "list %s %u %u\n", host, f->list[k][0].port, f->list[k][1].port);
    }
    for (k = 0; k < f->servers; k++) {
        na_host_text(&f->server[k].at, host, sizeof(host));
        signed_put(&t, "server %s %u %s\n", host, f->server[k].at.port, f->server[k].name);
    }
    n = signed_seal(&t, k_use, f->key, secret_key);
    /* what was written is what the game reads, or nothing */
    if (!n || !listfile_read(out, n, (const uint8_t (*)[32])&f->key, 1, &back, why, sizeof(why))) return 0;
    return n;
}
