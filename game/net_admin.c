/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The multiplayer's events, chat and commands, the administrators by a key (step 5) and a server without a car of
   its own with its votes. */

#include "net.h"

#include "ai.h"
#include "apps.h"
#include "build_id.h"
#include "common.h"
#include "dedicated.h"
#include "fsutil.h"
#include "lang.h"
#include "net_internal.h"
#include "netaddr.h"
#include "netauth.h"
#include "netfind.h"
#include "netreplay.h"
#include "physics.h"
#include "plat.h"
#include "porttext.h"
#include "race.h"
#include "results.h"
#include "settings.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static void hex_text(const uint8_t *b, int n, char *out);

static double g_quick_t;

static int command_admin(const char *text, Peer *from);

/* ---- events, chat, commands ---- */

void show(const char *line) {
    race_chat_show(line, net_option("Allow Chat In Car", 1) > 0.5f);
    net_say("net chat: %s", line);
}

/* A system message of the server (class 5): shown here and sent to every client. */
void system_message(const char *text) {
    NetChat c;
    uint8_t pl[NET_PAYLOAD];
    show(text);
    if (g_role != NET_ROLE_HOST) return;
    c.from = 255;
    c.to = 255;
    str_copy(c.text, sizeof(c.text), text);
    broadcast_rel(NET_CHAT, pl, net_write_chat(pl, NET_PAYLOAD, &c), 0);
}

const char *slot_name(int s) {
    if (s == NET_SC_SLOT && !g_slot[s].used) return "Safety Car";
    return s >= 0 && s < NET_SLOTS && g_slot[s].used ? g_slot[s].name : "?";
}

/* The slash commands (spec_multijoueur 4.3) typed on this machine; 1 handled here (not sent). */
static int command_local(const char *text) {
    char line[160];
    if (strncasecmp(text, "/ping", 5) == 0) {
        if (g_role == NET_ROLE_CLIENT)
            snprintf(line, sizeof(line), "Ping: %dms (Best: %dms)", (int)(g_rtt * 1000.0f + 0.5f), (int)(g_rtt_best * 1000.0f + 0.5f));
        else
            snprintf(line, sizeof(line), "Ping: 0ms (Best: 0ms)");
        show(line);
        return 1;
    }
    if (strncasecmp(text, "/vote", 5) == 0 || strncasecmp(text, "/callvote", 9) == 0) {
        /* Votes only with a dedicated server (spec_multijoueur 5.2: rFactor.exe looks at the server information's
           dedicated bit); with one, the command goes to it (sealed, as every command). */
        if (g_role == NET_ROLE_CLIENT && (g_si.bits & NET_SI_DEDICATED)) return 0;
        show("Voting not available on non-dedicated servers");
        return 1;
    }
    if (strcasecmp(text, "/mykey") == 0) {
        /* step 5 (the port's): this machine's player key, for a server's admin_keys.txt (its public half only) */
        const uint8_t *key = netfind_player_key();
        char hx[65];
        if (!key || bytes_all_zero(key, 32)) {
            show(port_tr("No player key on this machine."));
        } else {
            hex_text(key, 32, hx);
            snprintf(line, sizeof(line), port_tr("Your player key: %s"), hx);
            show(line);
        }
        return 1;
    }
    if (strncasecmp(text, "/set ", 5) == 0) {
        char what[16];
        int v = 0;
        /* The game's /set upload and /set download (spec_multijoueur 4.3: the declared rates, 10.1): taken, without any
           effect (the modern network measures the line, ~MP Net Rate), and said in the log. */
        if (sscanf(text + 5, "%15s %d", what, &v) == 2 && (strcasecmp(what, "upload") == 0 || strcasecmp(what, "download") == 0)) {
            net_say("net: \"/set %s %d\" ignored: no declared connection, the modern network measures the line (~MP Net Rate %.0f Hz)", what, v,
                (double)own_hz());
            return 1;
        }
        return 0;
    }
    return 0;
}

/* A line to one client (from the server), or shown here for the host's own player. */
void reply(Peer *to, const char *line) {
    uint8_t pl[NET_PAYLOAD];
    if (to) {
        NetChat c;
        memset(&c, 0, sizeof(c));
        c.from = 255;
        c.to = (uint8_t)to->node;
        str_copy(c.text, sizeof(c.text), line);
        send_rel(to, NET_CHAT, pl, net_write_chat(pl, NET_PAYLOAD, &c));
    } else {
        show(line);
    }
}

/* A client's administrator level in its vehicle record's role (NET_VR_ADMIN: the monitor's Monitor Admin Postfix). */
static void admin_role(Peer *pe) {
    int s = pe ? pe->slot : -1;
    if (s < 0 || s >= NET_SLOTS || !g_slot[s].used) return;
    g_slot[s].role = (g_slot[s].role & ~NET_VR_ADMIN) | (pe->admin ? NET_VR_ADMIN : 0);
    send_vehicle_all(s, 0);
}

int net_slot_named(const char *arg) {
    char *end;
    long v;
    int s;
    while (*arg == ' ') arg++;
    if (!*arg) return -1;
    v = strtol(arg, &end, 10);
    if (end != arg && (*end == 0 || *end == ' ') && v >= 0 && v < NET_SLOTS) return g_slot[v].used ? (int)v : -1;
    for (s = 0; s < NET_SLOTS; s++) {
        if (g_slot[s].used && strcasecmp(g_slot[s].name, arg) == 0) return s;
    }
    return -1;
}

/* An event of the administrator for a slot's car: to the machine that drives it (or to every machine: all). */
static void admin_event(int s, NetEvent *e, int all) {
    Peer *pe;
    e->slot = (uint8_t)s;
    e->stamp_ms = net_stamp_ms(race_clock());
    if (all) {
        send_event(0, e);
        return;
    }
    pe = peer_by_slot(s);
    if (pe) send_event(pe, e);
}

/* A slot's penalty mass (on every machine): kept for the slot (a new session's cars take it again, mass_watch), given
   to its car here (the machine's own car's physics, a field car's shown mass), written in the results and said: "<kg>
   kg penalty mass applied to <name>" (lb with Measurement Units 1). */
static void mass_put(int s) {
    Slot *sl = &g_slot[s];
    int own = (g_role == NET_ROLE_HOST && s == g_host_own) || s == g_own_slot;
    if (own) {
        phys_set_ballast((float)sl->ballast, 1);
        ai_player_ballast((float)sl->ballast);
        results_car_ballast(0, (float)sl->ballast);
        sl->bal_ai = -1;
    } else if (sl->ai >= 0) {
        ai_set_ballast(sl->ai, (float)sl->ballast);
        results_car_ballast(ai_slot(sl->ai), (float)sl->ballast);
        sl->bal_ai = sl->ai;
    } else {
        return;
    }
    sl->bal_serial = (int)race_session_serial(0);
    net_say("net: slot %d (%s): penalty mass %d kg on %s (its car's penalty mass now %.1f kg)", s, slot_name(s), sl->ballast,
        own ? "this machine's own car" : "the shown car", own ? (double)phys_ballast() : (double)ai_ballast(sl->ai));
}

void mass_apply(int s, int kg) {
    char line[160];
    if (s < 0 || s >= NET_SLOTS || !g_slot[s].used) return;
    g_slot[s].ballast = kg;
    if (race_active()) mass_put(s);
    if (settings_value("Measurement Units", 0.0f) == 1.0f)
        snprintf(line, sizeof(line), "%.1f %s %s %s", kg * 2.205375731937313, lang_tr("lb"), lang_tr("penalty mass applied to"), slot_name(s));
    else
        snprintf(line, sizeof(line), "%.1f %s %s %s", (double)kg, lang_tr("kg"), lang_tr("penalty mass applied to"), slot_name(s));
    show(line);
}

/* Each frame: the results' drivers of a car this machine shows are its record's (the participant, then its co-drivers:
   the vehicle's drivers of the game), not the names its VEH lists; given again whenever its entry holds others (a new
   session's entry, a driver change, the car's entry moved to another field car by a swap). */
void results_names_watch(void) {
    int s;
    if (!race_active()) return;
    for (s = 0; s < NET_SLOTS; s++) {
        Slot *sl = &g_slot[s];
        char names[4][64];
        int n = 0, k, rs;
        if (!sl->used || sl->ai < 0 || sl->local || (sl->role & NET_VR_SPECTATOR) || !sl->name[0]) continue;
        str_copy(names[n++], sizeof(names[0]), sl->name);
        for (k = 0; k < sl->co_n && n < 4; k++) str_copy(names[n++], sizeof(names[0]), sl->co_name[k]);
        rs = ai_slot(sl->ai);
        if (rs < 0 || results_drivers_same(rs, (const char (*)[64])names, n)) continue;
        results_drivers(rs, (const char (*)[64])names, n, 0);
        net_say("net: slot %d (%s): its results' drivers on this machine: %s%s%s%s%s%s%s (field car %d)", s, sl->name, names[0], n > 1 ? ", " : "",
            n > 1 ? names[1] : "", n > 2 ? ", " : "", n > 2 ? names[2] : "", n > 3 ? ", " : "", n > 3 ? names[3] : "", sl->ai);
    }
}

/* Each frame: a slot with a penalty mass whose car changed (a new session's field, a car loaded again) takes it again. */
void mass_watch(void) {
    int s;
    if (!race_active()) return;
    for (s = 0; s < NET_SLOTS; s++) {
        Slot *sl = &g_slot[s];
        int own = (g_role == NET_ROLE_HOST && s == g_host_own) || s == g_own_slot;
        if (!sl->used || sl->ballast <= 0) continue;
        if (sl->bal_serial == (int)race_session_serial(0) && sl->bal_ai == (own ? -1 : sl->ai)) continue;
        mass_put(s);
    }
}

/* /batch <file> (spec_multijoueur 4.3): the commands of a file of the profile's folder, one a line (an administrator's
   or the host's; "Must be administrator to run batch commands"). The name is a plain file name: no folder, no "..". */
static void command_batch(const char *name, Peer *from) {
    char path[PATH_CAP], *text, *line;
    int fd, n, run = 0;
    while (*name == ' ') name++;
    if (!name[0] || strchr(name, '/') || strchr(name, '\\') || strchr(name, ':') || strstr(name, "..") || strlen(name) > 64) {
        reply(from, "batch: a file name of the profile's folder");
        return;
    }
    snprintf(path, sizeof(path), "%s/%s", g_profile_dir, name);
    fd = plat_open(path, PLAT_O_READ);
    if (fd < 0) {
        reply(from, "batch: file not found");
        return;
    }
    text = xmalloc(16385);
    n = plat_read(fd, text, 16384);
    plat_close(fd);
    text[n > 0 ? n : 0] = 0;
    for (line = text; line && *line && run < 128;) {
        char *e = strchr(line, '\n');
        size_t l;
        if (e) *e = 0;
        l = strlen(line);
        while (l > 0 && (line[l - 1] == '\r' || line[l - 1] == ' ')) line[--l] = 0;
        if (line[0] == '/' && strncasecmp(line, "/batch", 6) != 0 && net_text_ok(line, NET_CHAT_MAX)) {
            command_admin(line, from);
            run++;
        }
        line = e ? e + 1 : 0;
    }
    free(text);
    net_say("net: batch %s: %d command(s)", name, run);
}

AKey g_akey[AKEY_MAX];
int g_akey_n, g_akey_file;

static int hex_bytes(const char *h, uint8_t *out, int n) {
    int k;
    for (k = 0; k < 2 * n; k++) {
        int c = h[k], v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (v < 0) return 0;
        if (k & 1) out[k / 2] = (uint8_t)(out[k / 2] | v);
        else out[k / 2] = (uint8_t)(v << 4);
    }
    return 1;
}

static void hex_text(const uint8_t *b, int n, char *out) {
    static const char d[] = "0123456789abcdef";
    int k;
    for (k = 0; k < n; k++) {
        out[2 * k] = d[b[k] >> 4];
        out[2 * k + 1] = d[b[k] & 15];
    }
    out[2 * n] = 0;
}

/* admin_keys.txt read at the server's opening (its lines bounded: 32 keys, 16 KiB). */
void akeys_load(void) {
    char path[PATH_CAP], *text, *line;
    int fd, n, bad = 0;
    g_akey_n = 0;
    g_akey_file = 1;
    if (!g_profile_dir[0]) return;
    snprintf(path, sizeof(path), "%s/admin_keys.txt", g_profile_dir);
    fd = plat_open(path, PLAT_O_READ);
    if (fd < 0) return;
    text = xmalloc(16385);
    n = plat_read(fd, text, 16384);
    plat_close(fd);
    text[n > 0 ? n : 0] = 0;
    for (line = text; line && *line;) {
        char *e = strchr(line, '\n'), *p = line, *q;
        AKey a;
        size_t l;
        if (e) *e = 0;
        l = strlen(line);
        while (l > 0 && (line[l - 1] == '\r' || line[l - 1] == ' ' || line[l - 1] == '\t')) line[--l] = 0;
        while (*p == ' ' || *p == '\t') p++;
        memset(&a, 0, sizeof(a));
        if (strncasecmp(p, "super", 5) == 0 && (p[5] == ' ' || p[5] == '\t')) a.level = 2;
        else if (strncasecmp(p, "admin", 5) == 0 && (p[5] == ' ' || p[5] == '\t')) a.level = 1;
        if (a.level) {
            p += 5;
            while (*p == ' ' || *p == '\t') p++;
            for (q = p; *q && *q != ' ' && *q != '\t'; q++) {}
            if (q - p == 64 && hex_bytes(p, a.key, 32) && !bytes_all_zero(a.key, 32) && g_akey_n < AKEY_MAX) {
                while (*q == ' ' || *q == '\t') q++;
                str_copy(a.name, sizeof(a.name), q);
                if (!net_text_ok(a.name, NET_NAME_MAX)) a.name[0] = 0;
                g_akey[g_akey_n++] = a;
            } else {
                bad++;
            }
        } else if (*p && *p != '#') {
            bad++;
        }
        line = e ? e + 1 : 0;
    }
    free(text);
    net_say("net: admin_keys.txt: %d administrator key(s)%s", g_akey_n, bad ? ", some lines not read" : "");
}

static void akeys_save(void) {
    char path[PATH_CAP], hx[65], *out;
    size_t at = 0, cap = 512 + (size_t)AKEY_MAX * (80 + NET_NAME_MAX);
    int k;
    if (!g_akey_file || !g_profile_dir[0]) return;
    out = xmalloc(cap);
    at += (size_t)snprintf(out, cap,
                           "# Open-rFactor: this server's administrators by their player key (a player's /mykey shows his).\r\n"
                           "# A line: super or admin, the key's 64 hexadecimal digits, a name.\r\n");
    for (k = 0; k < g_akey_n && at < cap; k++) {
        hex_text(g_akey[k].key, 32, hx);
        at += (size_t)snprintf(out + at, cap - at, "%s %s %s\r\n", g_akey[k].level == 2 ? "super" : "admin", hx, g_akey[k].name);
    }
    snprintf(path, sizeof(path), "%s/admin_keys.txt", g_profile_dir);
    if (!write_file(path, out, at < cap ? at : cap - 1)) net_say("net: %s could not be written", path);
    else net_say("net: admin_keys.txt written: %d key(s)", g_akey_n);
    free(out);
}

static int akey_level(const uint8_t key[32]) {
    int k;
    if (bytes_all_zero(key, 32)) return 0;
    for (k = 0; k < g_akey_n; k++)
        if (memcmp(g_akey[k].key, key, 32) == 0) return g_akey[k].level;
    return 0;
}

/* A key's right (0 none: out of the list); 0 when the list is full. */
static int akey_set(const uint8_t key[32], int level, const char *name) {
    int k;
    for (k = 0; k < g_akey_n && memcmp(g_akey[k].key, key, 32) != 0; k++) {}
    if (level <= 0) {
        if (k < g_akey_n) {
            memmove(&g_akey[k], &g_akey[k + 1], sizeof(AKey) * (size_t)(g_akey_n - k - 1));
            g_akey_n--;
        }
        return 1;
    }
    if (k == g_akey_n) {
        if (g_akey_n >= AKEY_MAX) return 0;
        memset(&g_akey[k], 0, sizeof(g_akey[k]));
        memcpy(g_akey[k].key, key, 32);
        g_akey_n++;
    }
    g_akey[k].level = (uint8_t)level;
    str_copy(g_akey[k].name, sizeof(g_akey[k].name), name);
    return 1;
}

/* A client's right as the game says it (spec_multijoueur 5.1: its status to him, the change to everyone, the vehicle
   record's role). */
static void admin_status(Peer *pe, int level) {
    char line[160];
    if (level == pe->admin) return;
    if (level && !pe->admin) {
        snprintf(line, sizeof(line), "%s has become an administrator", pe->name);
        system_message(line);
    }
    if (!level) {
        snprintf(line, sizeof(line), "%s is no longer an administrator", pe->name);
        system_message(line);
    }
    pe->admin = level;
    snprintf(line, sizeof(line), "Your new admin status is: %s", level == 2 ? "Super" : level == 1 ? "Regular" : "None");
    reply(pe, line);
    admin_role(pe);
}

/* A driver whose join proved a key of the list: its right at once (never lower than one he has). */
void admin_by_key(Peer *pe) {
    int level = bytes_all_zero(pe->pkey, 32) ? 0 : akey_level(pe->pkey);
    if (level <= pe->admin) return;
    net_say("net: %s is an administrator by his player key (%s)", pe->name, level == 2 ? "super" : "regular");
    admin_status(pe, level);
}

/* /apwd <password>, the super-administrator's: a new administrator password, the regular administrators dropped. */
static int admin_password(const char *text, Peer *from) {
    int k;
    if (from && from->admin != 2) {
        reply(from, "Must be administrator");
        return 1;
    }
    str_copy(g_admin_password, sizeof(g_admin_password), text + 6);
    for (k = 0; g_peer && k < NET_PEERS; k++) {
        if (!g_peer[k].on || g_peer[k].admin != 1) continue;
        g_peer[k].admin = 0;
        reply(&g_peer[k], "Your new admin status is: None");
        admin_role(&g_peer[k]);
    }
    system_message("Administrator password has been reset");
    return 1;
}

/* /editgrid <place> <name> (the batch template's form): the car to that place of the race's grid, before the race's
   start ("moved to position ... on the grid by the administrator", spec_multijoueur 8.4). */
static int grid_edit(const char *text, Peer *from) {
    char line[200], name[NET_NAME_MAX + 1];
    int s, k, id[NET_SLOTS + 1], n, at = -1, want, c;
    if (sscanf(text + 10, "%d %23[^\r\n]", &want, name) != 2 || (s = net_slot_named(name)) < 0) {
        reply(from, "editgrid: /editgrid <place> <driver>");
        return 1;
    }
    /* The order the race will start in: in the warm-up, or in the race before its start's procedure. */
    if (!(race_session_kind() == 6 || (race_session_is_race() && !race_start_begun()))) {
        reply(from, "editgrid: the race's grid, in the warm-up or before the race's start");
        return 1;
    }
    n = race_grid_order(id, NET_SLOTS);
    c = s == g_host_own ? -1 : g_slot[s].ai;
    for (k = 0; k < n; k++) at = id[k] == c ? k : at;
    if (at < 0 || want < 1) return 1;
    if (want > n) want = n;
    memmove(&id[at], &id[at + 1], sizeof(int) * (size_t)(n - at - 1));
    memmove(&id[want], &id[want - 1], sizeof(int) * (size_t)(n - want));
    id[want - 1] = c;
    race_grid_set(id, n);
    g_grid_edited = 1;
    snprintf(line, sizeof(line), "%s moved to position %d on the grid by the administrator", g_slot[s].name, want);
    system_message(line);
    return 1;
}

/* /addpenalty <slot> <n>: -2 longest line, -1 drive-through, 0..60 a stop/go of n s; /subpenalty <type> <slot>: one of
   type 0 stop/go, 1 drive-through, 2 longest line, 3 all of them; /changelaps <slot> <n>: -10..10 laps
   (spec_multijoueur 4.3; the slot a number or a driver's name). */
static int admin_penalty(const char *text, Peer *from) {
    char line[200], arg[64];
    int s, v = 0, sub = text[1] == 's' || text[1] == 'S', laps = text[1] == 'c' || text[1] == 'C';
    NetEvent e;
    NetPenalty pn;
    memset(&e, 0, sizeof(e));
    memset(&pn, 0, sizeof(pn));
    if (sub ? sscanf(text + 12, "%d %63[^\r\n]", &v, arg) != 2 : sscanf(text + 12, "%63s %d", arg, &v) != 2) {
        reply(from, laps ? "changelaps: /changelaps <slot> <n>" : sub ? "subpenalty: /subpenalty <type> <slot>" : "addpenalty: /addpenalty <slot> <n>");
        return 1;
    }
    s = net_slot_named(arg);
    if (s < 0 || (laps ? (v < -10 || v > 10 || v == 0) : sub ? (v < 0 || v > 3) : (v < -2 || v > 60))) return 1;
    if (laps) {
        net_make_laps(&e, v);
        if (s == g_host_own) race_net_laps(v);
        else if (g_slot[s].ai >= 0) ai_change_laps(g_slot[s].ai, v);
        admin_event(s, &e, 1);
        snprintf(line, sizeof(line), "lap adjustment applied to %s (%+d)", g_slot[s].name, v);
        system_message(line);
        return 1;
    }
    if (s != g_host_own && g_slot[s].local) {
        reply(from, "penalties: not for an AI car (spec_drapeaux 3.8)");
        return 1;
    }
    pn.add = (uint8_t)!sub;
    pn.type = (uint8_t)(sub ? v : v == -2 ? 2 : v == -1 ? 1 : 0);
    pn.secs = (uint8_t)(!sub && v >= 0 ? v : 0);
    if (s == g_host_own) race_net_penalty(pn.add, pn.type, pn.secs);
    else {
        net_make_penalty(&e, &pn);
        admin_event(s, &e, 0);
    }
    net_say("net: %s penalty type %d (%d s) %s %s", sub ? "removed" : "added", pn.type, pn.secs, sub ? "from" : "to", g_slot[s].name);
    return 1;
}

/* /racelength <criterion> <a> [b]: 1 laps a, 2 minutes a, 3 laps a and minutes b (0, the share of the track's length,
   needs the weekend's track tables: not here). */
static int race_length_set(const char *text, Peer *from) {
    char line[200];
    int crit = -1, v = 0, w = 0;
    if (sscanf(text + 12, "%d %d %d", &crit, &v, &w) < 2 || crit < 1 || crit > 3 || v < 0) {
        reply(from, "racelength: /racelength <1 laps | 2 minutes | 3 laps minutes> <n> [m]");
        return 1;
    }
    race_net_race_length(crit == 2 ? 0 : v > 1500 ? 1500 : v, crit == 1 ? 0 : crit == 2 ? (float)(v > 1440 ? 1440 : v) : (float)(w > 1440 ? 1440 : w));
    snprintf(line, sizeof(line), "Race length: %d laps, %d minutes", race_lap_limit(), (int)(race_net_race_minutes() + 0.5f));
    system_message(line);
    return 1;
}

/* /unthrottle [name]: the client named gets Max Data Per Client (spec_multijoueur 10.3): "Unthrottled Client: <name>". */
static int client_unthrottle(const char *text) {
    char line[200];
    int k;
    Peer *pe = 0;
    for (k = 0; g_peer && k < NET_PEERS; k++) {
        g_peer[k].unthrottled = 0;
        if (g_peer[k].on && text[11] == ' ' && strcasecmp(g_peer[k].name, text + 12) == 0) pe = &g_peer[k];
    }
    if (pe) pe->unthrottled = 1;
    snprintf(line, sizeof(line), "Unthrottled Client: %s", pe ? pe->name : "");
    system_message(line);
    return 1;
}

/* step 5 (the port's): /adminkey <name> [admin|super|none], the super-administrator's or the host's: a connected
   driver's proved player key (the host's own by his name) given that right, kept in admin_keys.txt */
static int admin_key_set(const char *text, Peer *from) {
    char line[200], who[NET_NAME_MAX + 1];
    const char *arg = text + 10, *sp;
    const uint8_t *key = 0;
    Peer *pe = 0;
    int k, level = 1;
    if (from && from->admin != 2) {
        reply(from, "Must be administrator");
        return 1;
    }
    while (*arg == ' ') arg++;
    sp = strrchr(arg, ' ');
    if (sp && strcasecmp(sp + 1, "super") == 0) level = 2;
    else if (sp && strcasecmp(sp + 1, "none") == 0) level = 0;
    else if (!(sp && strcasecmp(sp + 1, "admin") == 0)) sp = 0;
    str_copy(who, sizeof(who), arg);
    if (sp && (size_t)(sp - arg) < sizeof(who)) who[sp - arg] = 0;
    for (k = 0; g_peer && k < NET_PEERS; k++)
        if (g_peer[k].on && !g_peer[k].closing && strcasecmp(g_peer[k].name, who) == 0) pe = &g_peer[k];
    if (pe && !bytes_all_zero(pe->pkey, 32)) key = pe->pkey;
    else if (!pe && strcasecmp(slot_name(g_host_own), who) == 0) key = netfind_player_key();
    if (!key || bytes_all_zero(key, 32)) {
        snprintf(line, sizeof(line), port_tr("%s has no player key proved here."), who);
        reply(from, line);
        return 1;
    }
    if (!akey_set(key, level, who)) {
        snprintf(line, sizeof(line), port_tr("The administrators' keys are full (%d)."), AKEY_MAX);
        reply(from, line);
        return 1;
    }
    akeys_save();
    if (pe) admin_status(pe, level);
    snprintf(line, sizeof(line), port_tr("%s's key: %s."), who, level == 2 ? "super" : level == 1 ? "admin" : "none");
    reply(from, line);
    net_say("net: /adminkey: %s's key %s (%d key(s) in the list)", who, level == 2 ? "super" : level == 1 ? "admin" : "out", g_akey_n);
    return 1;
}

/* /boot <car>, step 5 (the port's: a client administrator's monitor Boot, net_admin_button): the car named leaves as by
   the host's Boot (a client's car: "You have been booted", spec_multijoueur 5.3; an AI's: removed) */
static int car_boot(const char *text, Peer *from) {
    int s = net_slot_named(text + 6);
    if (s < 0 || !g_slot[s].used) return 1;
    if (s == g_host_own) {
        reply(from, "Cannot boot server.");
        return 1;
    }
    if (g_slot[s].ai >= 0 && !(peer_by_slot(s) && net_boot_ai(g_slot[s].ai, ""))) race_boot(g_slot[s].ai);
    net_say("net: /boot: %s (slot %d)", g_slot[s].name, s);
    return 1;
}

/* /addai, step 5 (the port's: a client administrator's monitor Add AI): as the host's button */
static int opponent_add(Peer *from) {
    char line[200];
    if (!race_can_add_ai() || race_add_ai() < 0) {
        snprintf(line, sizeof(line), "Could not generate AI opponent with filter %s", apps_opponent_filter());
        reply(from, line);
    } else {
        net_field_changed();
        net_say("net: /addai: an AI car added");
    }
    return 1;
}

/* /restartrace, /restartweekend and /nextsession, step 5 (the port's: a client administrator's monitor Restart Race,
   Restart Weekend; the host's Next Session): as the host's buttons */
static int session_restart(const char *text) {
    if (text[8] == 'r' || text[8] == 'R') {
        if (!race_session_is_race()) return 1;
        race_restart_race();
    } else if (text[8] == 'w' || text[8] == 'W') {
        race_restart_weekend();
    } else {
        race_next_session();
    }
    net_say("net: %s run", text);
    return 1;
}

/* step 5 (the port's): /carhold <s>, how long the server's AI holds a departed driver's car (0: unloaded at once, the
   game's; 3600 at most); alone, the value now */
static int car_hold_set(const char *text, Peer *from) {
    char line[200];
    int v;
    if (text[8] == ' ') {
        v = atoi(text + 9);
        g_hold_s = (float)(v < 0 ? 0 : v > 3600 ? 3600 : v);
    }
    snprintf(line, sizeof(line), port_tr("Car hold: %d s"), (int)(g_hold_s + 0.5f));
    reply(from, line);
    net_say("net: /carhold: %d s", (int)(g_hold_s + 0.5f));
    return 1;
}

/* /setmass <car> <kg>: 0 to 255 kg on the car (class 2 subtype 6, the slot and the mass, applied on every machine: the
   driver's machine in its car's physics, every machine in its shown car's mass and its results' PenaltyMass). The car a
   slot number or a driver's name. */
static int mass_set(const char *text, Peer *from) {
    char arg[64];
    int s, v = 0;
    NetEvent e;
    memset(&e, 0, sizeof(e));
    if (sscanf(text + 9, "%63s %d", arg, &v) != 2 || (s = net_slot_named(arg)) < 0 || v < 0 || v > 255) {
        reply(from, "setmass: /setmass <slot> <kg 0..255>");
        return 1;
    }
    net_make_mass(&e, v);
    admin_event(s, &e, 1);
    mass_apply(s, v);
    return 1;
}

/* The administrator's commands on the server (spec_multijoueur 4.3: the game runs them where the session is decided):
   from the host's own player (from 0) or a client made administrator by /admin. 1 handled. */
static int command_admin(const char *text, Peer *from) {
    char line[200];
    int v;
    if (from && !from->admin) {
        if (strncasecmp(text, "/batch", 6) == 0) reply(from, "Must be administrator to run batch commands");
        else reply(from, "Must be administrator");
        return 1;
    }
    if (strncasecmp(text, "/apwd ", 6) == 0) return admin_password(text, from);
    if (strncasecmp(text, "/editgrid ", 10) == 0) return grid_edit(text, from);
    if (strncasecmp(text, "/addpenalty ", 12) == 0 || strncasecmp(text, "/subpenalty ", 12) == 0 || strncasecmp(text, "/changelaps ", 12) == 0)
        return admin_penalty(text, from);
    if (strncasecmp(text, "/throwyellow", 12) == 0 && (text[12] == 0 || text[12] == ' ')) {
        /* With Flag Rules 2, the full-course caution pending; a number of laps over 1 for its length. */
        v = 0;
        if (text[12] == ' ') v = atoi(text + 13);
        if (!race_net_throw_yellow(v)) reply(from, "throwyellow: only in a race under way with Flag Rules 2");
        return 1;
    }
    if (strcasecmp(text, "/clearyellow") == 0) {
        race_net_throw_yellow(-1);
        return 1;
    }
    if (strcasecmp(text, "/restartwarmup") == 0) {
        /* Back to the warm-up from the warm-up or the race: every machine follows. */
        if (race_session_kind() == 6 || race_session_kind() == 7) race_goto_session(6);
        return 1;
    }
    if (strncasecmp(text, "/racelength ", 12) == 0) return race_length_set(text, from);
    if (strncasecmp(text, "/unthrottle", 11) == 0 && (text[11] == 0 || text[11] == ' ')) return client_unthrottle(text);
    if (strncasecmp(text, "/batch", 6) == 0 && (text[6] == 0 || text[6] == ' ')) {
        command_batch(text[6] ? text + 7 : "", from);
        return 1;
    }
    if (strncasecmp(text, "/adminkey ", 10) == 0) return admin_key_set(text, from);
    if (strncasecmp(text, "/boot ", 6) == 0) return car_boot(text, from);
    if (strcasecmp(text, "/addai") == 0) return opponent_add(from);
    if (strcasecmp(text, "/restartrace") == 0 || strcasecmp(text, "/restartweekend") == 0 || strcasecmp(text, "/nextsession") == 0)
        return session_restart(text);
    if (strncasecmp(text, "/carhold", 8) == 0 && (text[8] == 0 || text[8] == ' ')) return car_hold_set(text, from);
    if (strncasecmp(text, "/setmass ", 9) == 0) return mass_set(text, from);
    snprintf(line, sizeof(line), "%.40s: unknown command", text);
    reply(from, line);
    return 1;
}

/* The server's administrator commands and the whisper (spec_multijoueur 4.3, 5.1), from its own player (s 0) or a
   client's slot; 1 handled. */
static int command_host(int from_slot, const char *text, Peer *from) {
    char line[200];
    uint8_t pl[NET_PAYLOAD];
    if (strncasecmp(text, "/w ", 3) == 0 || strncasecmp(text, "/whisper ", 9) == 0) {
        const char *t = strchr(text, ' ') + 1, *sp = strchr(t, ' ');
        char who[NET_NAME_MAX + 1];
        int s;
        if (!sp) return 1;
        str_copy(who, sizeof(who) < (size_t)(sp - t + 1) ? sizeof(who) : (size_t)(sp - t + 1), t);
        snprintf(line, sizeof(line), "%s (whisper): %s", slot_name(from_slot), sp + 1);
        for (s = 0; s < NET_SLOTS; s++) {
            if (!g_slot[s].used || strcasecmp(g_slot[s].name, who) != 0) continue;
            if (s == g_host_own || g_slot[s].local) {
                show(line);
            } else {
                Peer *pe = peer_by_slot(s);
                NetChat c;
                if (!pe) continue;
                c.from = (uint8_t)from_slot;
                c.to = (uint8_t)pe->node;
                str_copy(c.text, sizeof(c.text), line);
                send_rel(pe, NET_CHAT, pl, net_write_chat(pl, NET_PAYLOAD, &c));
            }
        }
        return 1;
    }
    if (strcasecmp(text, "/close") == 0 && !from) {
        /* step 5 (the port's): the host closes the server for everyone, as the game's leaving does, instead of passing it
           to its backup (~Host Migration); he goes back to the menus */
        g_close_all = 1;
        g_lost_t = thread_now_s() - 5.0;
        net_say("net: /close: the host closes the server for everyone");
        return 1;
    }
    if (strncasecmp(text, "/admin", 6) == 0 && (text[6] == 0 || text[6] == ' ')) {
        /* /admin <password> (spec_multijoueur 5.1): the Admin Password makes a regular administrator, the
           SuperAdminPassword the super-administrator (one, and three regular at most); /admin alone, none again. */
        const char *pw = text[6] == ' ' ? text + 7 : "";
        int level = 0, n = 0, k;
        if (!from) return 1;
        for (k = 0; g_peer && k < NET_PEERS; k++) n += g_peer[k].on && g_peer[k].admin == 1;
        if (!pw[0]) {
            if (from->admin) {
                snprintf(line, sizeof(line), "%s is no longer an administrator", from->name);
                system_message(line);
            }
            from->admin = 0;
        } else if (!g_admin_password[0] && !g_super_password[0]) {
            reply(from, "Administrator password is not set on the server");
            return 1;
        } else {
            if (g_super_password[0] && strcmp(pw, g_super_password) == 0) level = 2;
            else if (g_admin_password[0] && strcmp(pw, g_admin_password) == 0 && (from->admin == 1 || n < 3)) level = 1;
            if (level && !from->admin) {
                snprintf(line, sizeof(line), "%s has become an administrator", from->name);
                system_message(line);
            }
            from->admin = level;
        }
        snprintf(line, sizeof(line), "Your new admin status is: %s", from->admin == 2 ? "Super" : from->admin == 1 ? "Regular" : "None");
        reply(from, line);
        admin_role(from);
        return 1;
    }
    /* step 5: the dedicated server's votes and /shutdownserver (dedicated.h: the dedicated program's; none in rfpc.exe) */
    if (text[0] == '/' && g_ded && from && ded_command((int)(from - g_peer), text)) return 1;
    if (text[0] == '/') return command_admin(text, from);
    return 0;
}

/* Step 5: a sealed command's additional data (a tag, the connection's token, the count). */
static void seal_ad(uint32_t token, uint32_t count, uint8_t ad[12]) {
    memcpy(ad, "seal", 4);
    ad[4] = (uint8_t)(token >> 24), ad[5] = (uint8_t)(token >> 16), ad[6] = (uint8_t)(token >> 8), ad[7] = (uint8_t)token;
    ad[8] = (uint8_t)(count >> 24), ad[9] = (uint8_t)(count >> 16), ad[10] = (uint8_t)(count >> 8), ad[11] = (uint8_t)count;
}

/* A client's command to its server sealed under the join's channel key (NET_SEAL); 0 not sent (no channel). */
int seal_send(const char *text) {
    NetSeal m;
    uint8_t pl[NET_PAYLOAD], ad[12];
    size_t n = text ? strlen(text) : 0;
    if (g_role != NET_ROLE_CLIENT || !g_chan_ok || n == 0 || n > NET_CHAT_MAX) return 0;
    memset(&m, 0, sizeof(m));
    m.count = ++g_seal_n;
    m.size = (uint8_t)n;
    plat_random(m.nonce, sizeof(m.nonce));
    seal_ad(g_srv.token, m.count, ad);
    netauth_lock(g_chan, m.nonce, ad, sizeof(ad), (const uint8_t *)text, n, m.mac, m.data);
    send_rel(&g_srv, NET_SEAL, pl, net_write_seal(pl, NET_PAYLOAD, &m));
    return 1;
}

int net_chat_send(const char *text) {
    NetChat c;
    uint8_t pl[NET_PAYLOAD];
    char line[NET_CHAT_MAX + NET_NAME_MAX + 4];
    if (!text || !text[0] || g_role == NET_ROLE_NONE) return 0;
    if (command_local(text)) return 1;
    memset(&c, 0, sizeof(c));
    str_copy(c.text, sizeof(c.text), text);
    if (g_role == NET_ROLE_HOST) {
        if (command_host(g_host_own, text, 0)) return 1;
        /* the dedicated server (no car of its own: its launcher's page, dedicated.cmd): the server's own message */
        if (g_ded) {
            system_message(c.text);
            return 1;
        }
        snprintf(line, sizeof(line), "%s: %s", slot_name(g_host_own), c.text);
        c.from = (uint8_t)g_host_own;
        c.to = 255;
        str_copy(c.text, sizeof(c.text), line);
        show(line);
        broadcast_rel(NET_CHAT, pl, net_write_chat(pl, NET_PAYLOAD, &c), 0);
        return 1;
    }
    if (text[0] == '/') {
        /* step 5: a command travels sealed (the /admin password, the administrators' commands; NET_SEAL) */
        if (!seal_send(c.text)) show(port_tr("The command was not sent: no encrypted channel with the server."));
        return 1;
    }
    c.from = (uint8_t)(g_own_slot >= 0 ? g_own_slot : 255);
    c.to = 255;
    send_rel(&g_srv, NET_CHAT, pl, net_write_chat(pl, NET_PAYLOAD, &c));
    return 1;
}

void net_quick_chat(const char *text) {
    char line[NET_CHAT_MAX + 1];
    size_t n;
    double now = thread_now_s();
    if (!text || g_role == NET_ROLE_NONE || now - g_quick_t < 0.667) return;
    g_quick_t = now;
    str_copy(line, sizeof(line), text);
    n = strlen(line);
    while (n > 0 && line[n - 1] == ' ') line[--n] = 0;
    if (line[0]) net_chat_send(line);
}

/* A client's line, its chat's or its sealed command's: the pace, the spectators' and passengers' rules, the commands,
   else to everyone. */
static void host_line(Peer *pe, const char *text) {
    NetChat c;
    uint8_t pl[NET_PAYLOAD];
    char line[NET_CHAT_MAX + NET_NAME_MAX + 4];
    memset(&c, 0, sizeof(c));
    str_copy(c.text, sizeof(c.text), text);
    /* At most one line every 0.667 s from a client (the game's Quick Chat pace, spec_multijoueur 4.2). */
    if (thread_now_s() - pe->last_hello < 0.667) {
        g_dropped++;
        return;
    }
    pe->last_hello = thread_now_s();
    if (pe->spectator && pe->ride < 0 && net_option("Allow Spectator Chat", 1) < 0.5f && c.text[0] != '/') {
        reply(pe, "Chatting Disallowed");
        return;
    }
    if (pe->ride >= 0 && net_option("Allow Passenger Chat", 1) < 0.5f && c.text[0] != '/') {
        reply(pe, "Chatting Disallowed");
        return;
    }
    if (command_host(pe->slot, c.text, pe)) return;
    snprintf(line, sizeof(line), "%s: %s", pe->name, c.text);
    show(line);
    c.from = (uint8_t)(pe->slot >= 0 ? pe->slot : 255);
    c.to = 255;
    str_copy(c.text, sizeof(c.text), line);
    broadcast_rel(NET_CHAT, pl, net_write_chat(pl, NET_PAYLOAD, &c), 0);
}

void host_chat(Peer *pe, const uint8_t *p, int n) {
    NetChat c;
    if (!net_read_chat(p, n, &c)) {
        refused(__func__);
        return;
    }
    if (c.text[0] == '/') {
        /* step 5: a command travels sealed (NET_SEAL): one in clear is refused, its words never read */
        net_say("net: %s's command in clear refused (the commands travel sealed)", pe->name);
        refused(__func__);
        return;
    }
    host_line(pe, c.text);
}

/* Step 5: a client's sealed command: opened with the connection's channel key, its count above the last one taken (a
   replay refused), then run as a chat line's command. */
void host_seal(Peer *pe, const uint8_t *p, int n) {
    NetSeal m;
    uint8_t ad[12];
    char text[NET_CHAT_MAX + 1];
    if (!net_read_seal(p, n, &m) || m.count <= pe->seal_n) {
        refused(__func__);
        return;
    }
    seal_ad(pe->token, m.count, ad);
    if (!netauth_unlock(pe->chan, m.nonce, ad, sizeof(ad), m.mac, m.data, m.size, (uint8_t *)text)) {
        refused(__func__);
        return;
    }
    text[m.size] = 0;
    pe->seal_n = m.count;
    if (text[0] != '/' || !net_text_ok(text, NET_CHAT_MAX)) refused(__func__);
    else host_line(pe, text);
    netauth_wipe(text, sizeof(text));
}

/* ---- step 5: a server without a car of its own (docs/MULTIPLAYER.md, "Step 5: the dedicated server and its votes";
   the game's rule, read in rFactor Dedicated.exe: spec_multijoueur 5.2.1, 7.1, 8.6) ----

   The dedicated server is dedicated.exe, a closed program of Open-rFactor's releases built of the engine (dedicated.h):
   its circuit list, its pause, its automatic advance and its votes are its own files. The engine keeps what a server
   without a car of its own is (g_ded: g_host_own -1, race.c's session without a player, the dedicated bit of its
   information, no migration) and what such a program reads and does through it: its clients as they are proved by
   their connection (their token, their car's slot, their player key), never by their name, its cars, a line to one of
   them or to all, its room, its two ways of closing. */

void net_ded_set(int on) {
    g_ded = on != 0;
}

int net_dedicated(void) {
    return g_ded;
}

void net_room_set(int max_clients) {
    g_room_max = max_clients > 0 ? max_clients : 0;
    if (g_room_max > 0) opt_set("Max MP Players", (float)g_room_max);
}

void net_close_all(const char *why) {
    /* the server closed for everyone, as the game's dedicated program's quit, never passed to a backup (~Host Migration) */
    if (g_role == NET_ROLE_NONE) return;
    g_close_all = 1;
    net_close(why);
}

void net_close_next(const char *why) {
    /* the server closes for its clients with BYE 7 and the text (the next circuit's name): they join it again once it is
       open there (net_rejoin_take) */
    if (g_role != NET_ROLE_HOST) return;
    g_bye_next = 1;
    net_close(why);
}

int net_peer_view(int k, NetPeerView *out) {
    const Peer *pe;
    if (k < 0 || k >= NET_PEERS || !g_peer || g_role != NET_ROLE_HOST) return -1;
    pe = &g_peer[k];
    if (!pe->on) return 0;
    if (out) {
        memset(out, 0, sizeof(*out));
        out->slot = pe->slot;
        out->closing = pe->closing;
        out->active = pe->ready && !pe->closing && pe->slot >= 0 && pe->slot < NET_SC_SLOT && !pe->spectator && pe->ride < 0;
        out->admin = pe->admin;
        out->token = pe->token;
        memcpy(out->key, pe->pkey, sizeof(out->key));
        out->uid = (int)(int16_t)pe->uid;
        str_copy(out->name, sizeof(out->name), pe->name);
        na_host_text(&pe->addr, out->addr, sizeof(out->addr));
    }
    return 1;
}

void net_peer_tell(int k, const char *line) {
    if (k < 0 || k >= NET_PEERS || !g_peer || g_role != NET_ROLE_HOST || !g_peer[k].on || !line) return;
    reply(&g_peer[k], line);
}

void net_system_message(const char *text) {
    if (text && text[0]) system_message(text);
}

int net_slot_view(int s, NetSlotView *out) {
    const Peer *pe;
    if (s < 0 || s >= NET_SLOTS || !g_slot[s].used) return 0;
    if (out) {
        memset(out, 0, sizeof(*out));
        out->local = g_slot[s].local;
        out->role = g_slot[s].role;
        out->ai = g_slot[s].ai;
        pe = g_role == NET_ROLE_HOST ? peer_by_slot(s) : 0;
        out->peer = pe ? (int)(pe - g_peer) : -1;
        str_copy(out->name, sizeof(out->name), g_slot[s].name);
    }
    return 1;
}

int net_ai_room(void) {
    int s, n = 0;
    /* the cars' slots, the safety car's left out */
    for (s = 0; s < NET_SC_SLOT; s++) n += g_slot[s].used && g_slot[s].local && (g_slot[s].role & NET_VR_AI);
    return n < (int)net_option("Maximum AI", 32);
}

int net_admins_possible(void) {
    return g_admin_password[0] || g_super_password[0] || g_akey_n > 0;
}

void net_flow_rates(double *out, double *in) {
    if (out) *out = g_rate_out;
    if (in) *in = g_rate_in;
}

const char *net_build(void) {
    if (!g_build[0]) identity_make();
    return g_build;
}

void net_vote_button(const char *kind, int ai_pick) {
    char line[NET_CHAT_MAX + 1];
    const char *k = kind + (strncmp(kind, "APP_BUTTON_MULTIPLAYER_CALL_VOTE_", 33) == 0 ? 33 : 0);
    int s;
    if (g_role == NET_ROLE_NONE) return;
    if (strcmp(kind, "APP_BUTTON_MULTIPLAYER_VOTE_YES") == 0) str_copy(line, sizeof(line), "/vote yes");
    else if (strcmp(kind, "APP_BUTTON_MULTIPLAYER_VOTE_NO") == 0) str_copy(line, sizeof(line), "/vote no");
    else if (strcmp(k, "ADDAI") == 0) str_copy(line, sizeof(line), "/callvote addai");
    else if (strcmp(k, "ADD5AI") == 0) str_copy(line, sizeof(line), "/callvote add5ai");
    else if (strcmp(k, "SESSION") == 0) str_copy(line, sizeof(line), "/callvote nextsession");
    else if (strcmp(k, "EVENT") == 0) str_copy(line, sizeof(line), "/callvote nextrace");
    else if (strcmp(k, "RESTART_EVENT") == 0) str_copy(line, sizeof(line), "/callvote restartweekend");
    else if (strcmp(k, "RESTART_RACE") == 0) str_copy(line, sizeof(line), "/callvote restartrace");
    else if (strcmp(k, "KICK") == 0 || strcmp(k, "BAN") == 0) {
        /* the driver picked in the grid (none picked: nothing, as the game's tooltip says) */
        s = ai_pick == -1 ? own_slot() : ai_pick >= 0 ? slot_of_ai(ai_pick) : -1;
        if (s < 0 || s >= NET_SLOTS || !g_slot[s].used) return;
        snprintf(line, sizeof(line), "/callvote %s %s", k[0] == 'K' ? "kick" : "ban", g_slot[s].name);
    } else
        return;
    net_say("net: vote button %s: %s", kind, line);
    net_chat_send(line);
}
