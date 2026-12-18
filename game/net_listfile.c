/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* Where the list servers are: the signed file of the project's site (listfile.h), its last good copy kept in the port's
   folder and used at once, the site asked meanwhile. Nothing is asked before the player opens the Internet list,
   creates a server or presses Hosting Test (net_listserver.c). docs/MULTIPLAYER.md, "The signed file on the site". */
#include "common.h"
#include "fsutil.h"
#include "hex.h"
#include "listclient.h"
#include "listfile.h"
#include "listkeys.h"
#include "net_internal.h"
#include "plat.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SITE_FILE "https://retromodding90.github.io/Open-rFactor/servers.txt"
#define KEPT_COPY "servers_signed.txt"
#define SITE_EVERY 3600.0 /* s between two readings of the site */
#define SITE_SOONER 60.0  /* the same while no list server answers, or no file is held */

/* Test words of a run held to the loopback: "listsite=http://127.0.0.1:PORT/NAME", the file's site; "listkey=HEX",
   the public key it is signed with. */
char g_test_listsite[160], g_test_listkey[80];

static struct {
    int loaded;        /* the kept copy was looked for */
    uint8_t key[2][32];
    int keys;
    ListFile file;     /* the one in use: its number 0, none */
    uint8_t *text;     /* its bytes */
    size_t size;
    int asking;
    double asked;      /* the site, the last time (0 never) */
} F;

static void key_add(const char *hex) {
    if (strlen(hex) == 64 && F.keys < 2 && hex_bytes_small(hex, F.key[F.keys], 32)) F.keys++;
}

static void keys_make(void) {
    if (g_loop_only) {
        key_add(g_test_listkey);
        return;
    }
    key_add(LISTFILE_KEY_MAIN);
    key_add(LISTFILE_KEY_BACKUP);
    if (!F.keys) net_say("net: the list servers' file: this build has no key to check it: no Internet list");
}

static void file_use(const ListFile *file, const uint8_t *text, size_t size) {
    uint8_t *copy = malloc(size);
    if (!copy) return;
    memcpy(copy, text, size);
    free(F.text);
    F.file = *file;
    F.text = copy;
    F.size = size;
}

static void said_in_use(const char *from) {
    net_say("net: the list servers' file: number %u of %s, %s: %d address(es) of list servers, %d permanent server(s)",
            (unsigned)F.file.number, F.file.date, from, F.file.lists, F.file.servers);
}

static void kept_read(void) {
    char path[PATH_CAP], why[160];
    uint8_t *text = 0;
    size_t size = 0;
    ListFile file;
    port_dir_path(path, sizeof(path), KEPT_COPY);
    if (!read_file(path, &text, &size)) return;
    if (listfile_read((const char *)text, size, (const uint8_t (*)[32])F.key, F.keys, &file, why, sizeof(why))) {
        file_use(&file, text, size);
        said_in_use("the copy kept on this machine");
    } else {
        net_say("net: the list servers' file: the copy kept on this machine is refused: %s", why);
    }
    free(text);
}

/* The site's file: taken only when it is a good one of a higher number than the one in use. 1: it is in use now. */
static int site_taken(const char *text, size_t size) {
    char path[PATH_CAP], why[160];
    ListFile file;
    if (!listfile_read(text, size, (const uint8_t (*)[32])F.key, F.keys, &file, why, sizeof(why))) {
        net_say("net: the list servers' file: the site's is refused: %s", why);
        return 0;
    }
    if (file.number < F.file.number) {
        net_say("net: the list servers' file: the site's is refused: its number %u is older than %u, already read",
                (unsigned)file.number, (unsigned)F.file.number);
        return 0;
    }
    if (file.number == F.file.number) {
        if (size != F.size || memcmp(text, F.text, size) != 0)
            net_say("net: the list servers' file: the site's is refused: another text under the same number %u", (unsigned)file.number);
        return 0;
    }
    file_use(&file, (const uint8_t *)text, size);
    said_in_use("read from the site");
    port_dir_path(path, sizeof(path), KEPT_COPY);
    if (!write_file(path, text, size)) net_say("net: the list servers' file: its copy cannot be kept (%s)", path);
    return 1;
}

static int site_due(double now) {
    ListClientState s;
    if (F.asked <= 0) return 1;
    listclient_state(&s);
    return now - F.asked >= (F.file.lists && s.answers >= 0 ? SITE_EVERY : SITE_SOONER);
}

void listfile_ask(double now) {
    const char *site = g_loop_only ? g_test_listsite : SITE_FILE;
    if (!F.loaded) {
        F.loaded = 1;
        keys_make();
        if (F.keys) kept_read();
    }
    if (!F.keys || !site[0] || F.asking || !site_due(now)) return;
    F.asked = now;
    F.asking = plat_https_start(site, LISTFILE_MAX);
}

int listfile_awaited(void) {
    return F.asking && !F.file.lists;
}

int listfile_frame(void) {
    char text[LISTFILE_MAX], why[160] = "";
    int n;
    if (!F.asking) return 0;
    n = plat_https_take(text, (int)sizeof(text), why, sizeof(why));
    if (!n) return 0;
    F.asking = 0;
    if (n > 0) return site_taken(text, (size_t)n);
    net_say("net: the list servers' file: the site did not give it (%s)%s", why,
            F.file.number ? ": the copy kept on this machine serves" : " and no copy is kept here: no Internet list for now");
    return 0;
}

const ListFile *listfile_now(void) {
    return &F.file;
}
