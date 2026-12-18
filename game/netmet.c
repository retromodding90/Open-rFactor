/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* This player's key, the servers seen, the players met: netmet.h. */
#include "netmet.h"

#include "byteorder.h"
#include "common.h"
#include "fsutil.h"
#include "hex.h"
#include "netaddr.h"
#include "third_party/monocypher/monocypher-ed25519.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define LINE_MAX 200
#define SEEN_MAX 128          /* the servers kept in servers_seen.txt */
#define SEEN_MISSES 10        /* a server that did not answer at so many list openings in a row is forgotten */
#define MET_MAX 16
#define MET_NAME 23           /* a driver's name (the game's 23 characters) */
#define MET_ADDRESSES 4
#define MET_DAYS 30           /* a player met longer ago is not asked any more */
#define MET_USED 8            /* the most recent ones asked */
#define MET_PUNCH_EVERY 15.0  /* a home router forgets a way after some 30 s */
#define SAVE_LEAST 5.0

typedef struct SeenServer {
    PlatAddr at;
    int misses, answered; /* the list's openings it did not answer in a row; it answered this one */
} SeenServer;

typedef struct MetPlayer {
    uint8_t key[32];
    char name[MET_NAME + 1];
    long long when;       /* seconds since 1970 */
    int host;             /* it hosted (its addresses are its query socket's), else it joined (its list socket's) */
    PlatAddr at[MET_ADDRESSES];
    int addresses;
} MetPlayer;

static struct {
    int on, loopback;
    void (*log)(const char *line);
    SeenServer seen[SEEN_MAX];
    int servers, seen_dirty;
    double seen_saved;
    MetPlayer met[MET_MAX];
    int players, met_dirty, met_read;
    int reading;          /* the player whose addresses follow in the file, -1 none */
    int hosting;
    double punched;
    int has_key;
    uint8_t key[32], secret[64];
} M;

static void say(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    log_vline(M.log, 320, fmt, ap);
    va_end(ap);
}

/* An address usable here: the loopback's in a test run, else the Internet's. */
static int usable(const PlatAddr *a) {
    return a->port && (M.loopback ? na_loopback(a) : na_public(a));
}

static int address_read(const char *text, PlatAddr *a) {
    memset(a, 0, sizeof(*a));
    return na_parse(text, a) && usable(a);
}

/* Each line of a small text file of the port's folder (64 KiB at most; a longer line, or one with a byte that is no
   text, is skipped). */
static void lines_read(const char *name, void (*line_in)(const char *line)) {
    char path[PATH_CAP], line[LINE_MAX + 1];
    uint8_t *text = 0;
    size_t n = 0, i, k = 0;
    int skip = 0;
    port_dir_path(path, sizeof(path), name);
    if (!read_file(path, &text, &n) || !text) return;
    if (n > 65536) n = 65536;
    for (i = 0; i <= n; i++) {
        int c = i < n ? text[i] : '\n';
        if (c == '\r') continue;
        if (c == '\n') {
            line[k] = 0;
            if (!skip && k) line_in(line);
            k = 0;
            skip = 0;
        } else if (k < LINE_MAX && c >= 32 && c < 127) {
            line[k++] = (char)c;
        } else {
            skip = 1;
        }
    }
    free(text);
}

/* ---- this player's key ---- */

static void key_load(void) {
    char path[PATH_CAP], line[LINE_MAX];
    uint8_t *text = 0, seed[32];
    size_t n = 0;
    int good = 0, m;
    if (M.has_key) return;
    port_dir_path(path, sizeof(path), "player_key.txt");
    if (read_file(path, &text, &n) && text && n >= 69) {
        memcpy(line, text, 69);
        line[69] = 0;
        good = !strncmp(line, "seed ", 5) && hex_bytes(line + 5, seed, 32);
    }
    free(text);
    if (!good) {
        char made[256], hex[65];
        if (!plat_random(seed, sizeof(seed))) return;
        hex_text(seed, 32, hex);
        m = snprintf(made, sizeof(made),
                     "seed %s\n# Open-rFactor: this player's key (it signs the servers he opens; the players he met know him by "
                     "its public half). Keep it private.\n", hex);
        write_file(path, made, (size_t)m);
    }
    crypto_ed25519_key_pair(M.secret, M.key, seed);
    M.has_key = 1;
}

const uint8_t *netmet_player_key(void) {
    key_load();
    return M.has_key ? M.key : 0;
}

int netmet_player_sign(const uint8_t *msg, size_t n, uint8_t sig[64]) {
    key_load();
    if (!M.has_key) return 0;
    crypto_ed25519_sign(sig, M.secret, msg, n);
    return 1;
}

void netmet_sign_announce(ListAnnounce *m) {
    key_load();
    if (M.has_key) listmsg_sign(m, M.secret);
}

/* ---- the servers seen ---- */

static void seen_line(const char *line) {
    char text[64];
    PlatAddr a;
    int misses = 0, k;
    if (strncmp(line, "server ", 7) != 0 || M.servers >= SEEN_MAX) return;
    if (sscanf(line + 7, "%63s %d", text, &misses) < 1 || !address_read(text, &a)) return;
    if (misses < 0 || misses > SEEN_MISSES) return;
    for (k = 0; k < M.servers; k++) {
        if (na_eq(&M.seen[k].at, &a)) return;
    }
    M.seen[M.servers++] = (SeenServer){a, misses, 0};
}

static void seen_save(void) {
    char path[PATH_CAP], *out, a[64];
    size_t cap = 256 + (size_t)SEEN_MAX * 80, n = 0;
    int k;
    if (!M.on || !M.seen_dirty) return;
    out = xmalloc(cap);
    n += (size_t)snprintf(out, cap, "# Open-rFactor: the servers already seen (their query ports), asked at once when "
                                    "the list opens.\n");
    for (k = 0; k < M.servers && n < cap; k++) {
        na_text(&M.seen[k].at, a, sizeof(a));
        n += (size_t)snprintf(out + n, cap - n, "server %s %d\n", a, M.seen[k].misses);
    }
    port_dir_path(path, sizeof(path), "servers_seen.txt");
    if (n < cap) write_file(path, out, n);
    free(out);
    M.seen_dirty = 0;
}

/* The one missed most often makes room. */
static int seen_room(void) {
    int worst = 0, k;
    if (M.servers < SEEN_MAX) return M.servers++;
    for (k = 1; k < M.servers; k++) {
        if (M.seen[k].misses > M.seen[worst].misses) worst = k;
    }
    return worst;
}

void netmet_seen(const PlatAddr *query, double now) {
    int k;
    if (!M.on || !usable(query)) return;
    for (k = 0; k < M.servers && !na_eq(&M.seen[k].at, query); k++) {}
    if (k == M.servers) {
        k = seen_room();
        M.seen_dirty = 1;
    }
    if (M.seen[k].misses) M.seen_dirty = 1;
    M.seen[k] = (SeenServer){*query, 0, 1};
    if (now - M.seen_saved > SAVE_LEAST) {
        M.seen_saved = now;
        seen_save();
    }
}

/* ---- the players met ---- */

static int met_find(const uint8_t key[32]) {
    int k;
    for (k = 0; k < M.players; k++) {
        if (memcmp(M.met[k].key, key, 32) == 0) return k;
    }
    return -1;
}

static void met_line(const char *line) {
    char hex[65], name[MET_NAME + 1] = "", text[64], *c;
    uint8_t key[32];
    MetPlayer *p;
    PlatAddr a;
    long long when;
    int host;
    if (!strncmp(line, "player ", 7)) {
        M.reading = -1;
        if (M.players >= MET_MAX || sscanf(line + 7, "%64s %lld %d %23s", hex, &when, &host, name) < 3) return;
        if (strlen(hex) != 64 || !hex_bytes(hex, key, 32) || bytes_all_zero(key, 32) || met_find(key) >= 0) return;
        M.reading = M.players++;
        p = &M.met[M.reading];
        memset(p, 0, sizeof(*p));
        memcpy(p->key, key, 32);
        for (c = name; *c; c++) {
            if (*c == '_') *c = ' ';
        }
        str_copy(p->name, sizeof(p->name), name);
        p->when = when;
        p->host = host != 0;
    } else if (!strncmp(line, "at ", 3) && M.reading >= 0) {
        p = &M.met[M.reading];
        if (p->addresses >= MET_ADDRESSES || sscanf(line + 3, "%63s", text) != 1 || !address_read(text, &a)) return;
        p->at[p->addresses++] = a;
    }
}

static void met_load(void) {
    if (M.met_read) return;
    M.met_read = 1;
    M.players = 0;
    M.reading = -1;
    lines_read("players_met.txt", met_line);
}

static size_t met_text(const MetPlayer *p, char *out, size_t cap) {
    char name[MET_NAME + 1], a[64], hex[65], *c;
    size_t n;
    int k;
    str_copy(name, sizeof(name), p->name[0] ? p->name : "-");
    for (c = name; *c; c++) {
        if (*c <= ' ' || *c >= 127) *c = '_';
    }
    hex_text(p->key, 32, hex);
    n = (size_t)snprintf(out, cap, "player %s %lld %d %s\n", hex, p->when, p->host, name);
    for (k = 0; k < p->addresses; k++) {
        na_text(&p->at[k], a, sizeof(a));
        n += (size_t)snprintf(out + n, cap - n, "at %s\n", a);
    }
    return n;
}

static void met_save(void) {
    char path[PATH_CAP], *out;
    size_t each = 128 + MET_ADDRESSES * 80, cap = 256 + (size_t)MET_MAX * each, n;
    int k;
    if (!M.met_dirty) return;
    out = xmalloc(cap);
    n = (size_t)snprintf(out, cap, "# Open-rFactor: the players this machine met (their keys, last addresses), tried "
                                   "first.\n");
    for (k = 0; k < M.players; k++) n += met_text(&M.met[k], out + n, cap - n);
    port_dir_path(path, sizeof(path), "players_met.txt");
    write_file(path, out, n);
    free(out);
    M.met_dirty = 0;
}

/* Its place in the table: its own, a free one, or that of the player met longest ago. */
static MetPlayer *met_place(const uint8_t key[32]) {
    int k = met_find(key), i;
    if (k >= 0) return &M.met[k];
    if (M.players < MET_MAX) {
        k = M.players++;
    } else {
        for (k = 0, i = 1; i < M.players; i++) {
            if (M.met[i].when < M.met[k].when) k = i;
        }
    }
    memset(&M.met[k], 0, sizeof(M.met[k]));
    memcpy(M.met[k].key, key, 32);
    return &M.met[k];
}

void netmet_met(const uint8_t key[32], const char *name, int host, const PlatAddr *addr, int n) {
    PlatAddr all[MET_ADDRESSES];
    MetPlayer *p;
    int i, j, m = 0;
    if (!key || bytes_all_zero(key, 32)) return;
    key_load();
    if (M.has_key && memcmp(key, M.key, 32) == 0) return;
    met_load();
    p = met_place(key);
    if (name && name[0]) str_copy(p->name, sizeof(p->name), name);
    p->when = (long long)time(0);
    p->host = host != 0;
    /* its addresses of this meeting first, the earlier ones after */
    for (j = 0; j < n && m < MET_ADDRESSES; j++) {
        if (usable(&addr[j])) all[m++] = addr[j];
    }
    for (j = 0; j < p->addresses && m < MET_ADDRESSES; j++) {
        for (i = 0; i < m && !na_eq(&all[i], &p->at[j]); i++) {}
        if (i == m) all[m++] = p->at[j];
    }
    memcpy(p->at, all, sizeof(all[0]) * (size_t)m);
    p->addresses = m;
    M.met_dirty = 1;
    say("net: a player met: \"%s\" (%s), remembered with %d address(es)", p->name,
        host ? "its server" : "it joined this one", p->addresses);
    met_save();
}

/* The players met lately, the most recent first: their places into idx. */
static int met_recent(int idx[MET_USED]) {
    long long now = (long long)time(0);
    int k, n = 0, i;
    for (k = 0; k < M.players; k++) {
        if (now - M.met[k].when > (long long)MET_DAYS * 86400) continue;
        for (i = n; i > 0 && M.met[idx[i - 1]].when < M.met[k].when; i--) {
            if (i < MET_USED) idx[i] = idx[i - 1];
        }
        if (i >= MET_USED) continue;
        idx[i] = k;
        if (n < MET_USED) n++;
    }
    return n;
}

/* ---- their use ---- */

/* The cache of nodes the versions up to 0.8.1 kept for their Internet list, BitTorrent's then: of no use any more. */
static void old_list_remove(void) {
    char path[PATH_CAP];
    port_dir_path(path, sizeof(path), "dht_nodes.txt");
    plat_remove(path);
}

void netmet_start(void (*log)(const char *line), int loopback) {
    M.log = log;
    M.loopback = loopback;
    if (M.on) return;
    M.on = 1;
    old_list_remove();
    lines_read("servers_seen.txt", seen_line);
    met_load();
}

void netmet_ask(void (*ask)(const PlatAddr *query, int met)) {
    int idx[MET_USED], n, i, k;
    if (!M.on) return;
    for (k = 0; k < M.servers; k++) {
        /* (a miss until it answers) */
        if (!M.seen[k].answered) M.seen[k].misses++, M.seen_dirty = 1;
        M.seen[k].answered = 0;
        ask(&M.seen[k].at, 0);
    }
    for (k = 0; k < M.servers;) {
        if (M.seen[k].misses >= SEEN_MISSES) M.seen[k] = M.seen[--M.servers];
        else k++;
    }
    n = met_recent(idx);
    for (i = 0; i < n; i++) {
        const MetPlayer *p = &M.met[idx[i]];
        for (k = 0; p->host && k < p->addresses; k++) ask(&p->at[k], 1);
    }
}

void netmet_host_frame(double now, void (*punch)(const PlatAddr *to)) {
    int idx[MET_USED], n, i, k;
    if (!M.on || (M.hosting && now - M.punched < MET_PUNCH_EVERY)) return;
    n = met_recent(idx);
    if (!M.hosting && n) {
        say("net: this server reaches out to the %d player(s) met lately: its router's way opened towards each, every "
            "%.0f s", n, MET_PUNCH_EVERY);
    }
    M.hosting = 1;
    M.punched = now;
    for (i = 0; i < n; i++) {
        const MetPlayer *p = &M.met[idx[i]];
        for (k = 0; !p->host && k < p->addresses; k++) punch(&p->at[k]);
    }
}

void netmet_host_over(void) {
    M.hosting = 0;
}

void netmet_save(void) {
    seen_save();
    met_save();
}
