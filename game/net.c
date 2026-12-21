/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The multiplayer's session (spec_multijoueur; docs/MULTIPLAYER.md): its log, Multiplayer.ini's keys, the rates, the
   session's state, the test words, the sockets and the sending, the slots and the field, the server's information,
   the server's start, the downloads' channel, the opening and the closing. The rest of the session is in the net_*.c
   files (net_internal.h). */

#include "net.h"

#include "ai.h"
#include "apps.h"
#include "build_id.h"
#include "common.h"
#include "dedicated.h"
#include "fsutil.h"
#include "garage.h"
#include "lang.h"
#include "net_internal.h"
#include "netaddr.h"
#include "netauth.h"
#include "netcar.h"
#include "netdl.h"
#include "netmet.h"
#include "netflow.h"
#include "netgate.h"
#include "nethash.h"
#include "netrel.h"
#include "netreplay.h"
#include "physics.h"
#include "plat.h"
#include "port.h"
#include "porttext.h"
#include "profile.h"
#include "race.h"
#include "replay.h"
#include "results.h"
#include "rfm.h"
#include "settings.h"
#include "track.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* The multiplayer's session (net.h; docs/MULTIPLAYER.md step 2, PORTING "Multiplayer (step 2)"; the game's rule:
   spec_multijoueur). Everything here runs on the main thread between the frames' steps, but for the two functions the
   steps call (remote_pose, net_take_cross, through ai.c) and net_cross (race.c's crossings, from the steps): those
   read what net_frame left and queue what it will send, never a socket. */

#ifndef RFV_NET_ID
#define RFV_NET_ID "unknown"
#endif

/* ---- the log ---- */

static NetLogFn g_log;

void net_set_log(NetLogFn fn) {
    g_log = fn;
}

void net_say(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    log_vline(g_log, 512, fmt, ap);
    va_end(ap);
}

/* ---- Multiplayer.ini (spec_multijoueur 2): the keys the port reads, the game's defaults and bounds ---- */

/* (Net Connection Type and Upstream / Downstream Rated KBPS are not read: the modern network measures the line, ~MP Net
   Rate, the author's choice) */
Opt g_opt[] = {
    {"Net Join Timeout", 150, 10, 1200, 0, 1},
    {"Query Port Start", 34297, 1025, 65535, 0},
    {"Port Start", 34397, 1025, 65535, 0},
    {"Allow Chat In Car", 1, 0, 1, 0},
    {"Leave/Join Messages", 3, 0, 3, 0},
    {"Extrapolation Time", 2.0f, 0, 3.4028235e38f, 0, 1},
    {"Position Spring", 16, 8, 512, 0, 1},
    {"Orientation Spring", 28, 14, 512, 0, 1},
    {"Damping Multiplier", 1, 0.25f, 4, 0, 1},
    {"Path Prediction", 1, 0, 1, 0, 1},
    {"Remote Vehicle Collision", 200, 0, 3.4028235e38f, 0, 1},
    {"Spectator Mode", 0, 0, 1, 0},
    {"Collision Fade Thresh", 0.7f, 0, 65, 0, 1},
    {"Closed MP Qualify Sessions", 0, 0, 1, 0},
    {"Spectators When Closed", 0, 0, 1, 0},
    {"Report Mismatches", 3, 0, 3, 0},
    {"Mismatch Response", 1, 0, 3, 0},
    {"Forced Driving View", 0, 0, 4, 0},
    {"Must Be Stopped", 1, 0, 1, 0},
    {"Allow AI Toggle", 0, 0, 1, 0},
    {"Allow Spectators", 1, 0, 1, 0},
    {"Allow Passengers", 1, 0, 1, 0},
    {"Allow Hotswaps", 0, 0, 1, 0},
    {"Allow Spectator Chat", 1, 0, 1, 0},
    {"Allow Passenger Chat", 1, 0, 1, 0},
    {"Driver Swap Setups", 1, 0, 1, 0},
    {"Max MP Players", 16, 2, 104, 0},
    {"Max Data Per Client", 9999, 10, 9999, 0},
    {"Unique Vehicle Check", 0, 0, 1, 0},
    {"Server Session End Timeout", 300, 0, 3.4028235e38f, 0},
    {"Enable Autodownloads", 0, 0, 1, 0},
    {"Request Autodownloads", 0, 0, 1, 0},
    {"Minimum AI", 0, 0, 32, 0},
    {"Maximum AI", 32, 0, 32, 0},
    /* a server's session lengths (spec_seances 3.1; 0 the GDB's; race.h RaceWeekend's mp_minutes) */
    {"Practice 1 Time", 20, 0, 165, 0},
    {"Qualifying Time", 10, 0, 165, 0},
    {"Qualifying Laps", 255, 0, 255, 0},
    {"Warmup Time", 5, 0, 165, 0},
    /* the dedicated server's and its votes' (step 5; spec_multijoueur 5.2.1, 7.1, 8.6: rFactor.exe registers them in
       Multiplayer.ini, which the game reads and writes whole; the dedicated program, dedicated.exe, reads them) */
    {"Dedicated Target Rate", 250, 32, 1024, 0},
    {"Pause While Zero Players", 1, 0, 1, 0},
    {"Delay Between Sessions", 30, 5, 900000, 0, 1},
    {"Delay After Race", 90, 0, 900000, 0, 1},
    {"Allow Hotlap Completion", 16, 1, 63, 0},
    {"Vote Percentage Add AI", 50, 0, 100, 0},
    {"Vote Percentage Next Session", 60, 0, 100, 0},
    {"Vote Percentage Other", 70, 0, 100, 0},
    {"Vote Min Voters", 2, 1, 104, 0},
    {"Vote Max Race Restarts", 1, 0, 2147483647.0f, 0},
    {"Admin Functionality", 1, 0, 3, 0},
    {"Allow Any Event", 1, 0, 2, 0},
    {"Gamelist AutoRefresh (LAN)", 1, 0, 1, 0},
    {"Multiplayer Enum Type", 1, 0, 1, 0},
    {"Concurrent Server Updates", 400, 1, 1000, 0},
    {"Game List Sort Method", 1, 0, 4, 0},
    {"Display Laggy Labels", 0, 0, 1, 0},
    {"Show Seating", 0, 0, 1, 0},
    {"Delay Vehicle Graphics", 1, 0, 1, 0},
    {"Temporary Vehicle Graphics", 10, 0, 104, 0},
    {"Allowed Traction Control", 3, 0, 3, 0},
    {"Allowed Antilock Brakes", 2, 0, 2, 0},
    {"Allowed Stability Control", 2, 0, 2, 0},
    {"Allowed Auto Shift", 3, 0, 3, 0},
    {"Allowed Auto Clutch", 1, 0, 1, 0},
    {"Allowed Invulnerability", 0, 0, 1, 0},
    {"Allowed Opposite Lock", 1, 0, 1, 0},
    {"Allowed Steering Help", 2, 0, 3, 0},
    {"Allowed Brake Help", 2, 0, 2, 0},
    {"Allowed Spin Recovery", 1, 0, 1, 0},
    {"Allowed Auto Pit", 1, 0, 1, 0},
    {"Allowed Auto Lift", 1, 0, 1, 0},
    {"Allowed Auto Blip", 1, 0, 1, 0},
    /* the rules page's RaceCast rank (MPRULESSETTINGS' first three rows, spec_multijoueur 3.4): the ranking a driver
       needs to join, 0 off, 1 overall, 2 series, 3 vehicle, between a minimum and a maximum (normalized). The ranking
       is RaceCast's (closed, spec_multijoueur 16): without its plugin the game lets every driver join, and so does the
       port (host_rank_rule). */
    {"RC Rank Type", 0, 0, 3, 0},
    {"RC Rank Minimum", 0, 0, 0.99f, 0, 1},
    {"RC Rank Maximum", 1, 0.01f, 1, 0, 1},
};
#define OPTS ((int)(sizeof(g_opt) / sizeof(g_opt[0])))
const int g_opt_count = OPTS; /* g_opt's options, for the session's other files */
static const char *const k_aid_key[NET_AIDS] = {"Allowed Traction Control", "Allowed Antilock Brakes", "Allowed Stability Control",
                                                "Allowed Auto Shift", "Allowed Auto Clutch", "Allowed Invulnerability", "Allowed Opposite Lock",
                                                "Allowed Steering Help", "Allowed Brake Help", "Allowed Spin Recovery", "Allowed Auto Pit",
                                                "Allowed Auto Lift", "Allowed Auto Blip"};

/* The server's current rules in its information (spec_multijoueur 9.3: the start, the flag rules, the multipliers, the
   failures, the time scale and start, the fixed upgrades...), in this order; a client takes them for the session as its
   current values (the game's CURNT copy, spec_reglages E.1) and its own come back when it leaves (keep_restore). */
const char *const k_rule_key[NET_RULES] = {
    "Formation Lap", "Force Formation", "Flag Rules", "Grid Walkthrough", "Reconnaissance", "Recon Pit Open", "Recon Pit Closed",
    "Recon Timer", "BlueFlags", "ParcFerme", "Damage Multiplier", "Fuel Consumption Multiplier", "Tire Wear Multiplier",
    "Failure Rate", "RaceTimeScale", "RaceStartingTime", "Safety Car Thresh", "Safety Car Collidable", "CrashRecovery",
    "Speed Compensation", "TimeScaledWeather", "PrivateQualifying", "FreeSettings", "Fixed Upgrades"};
#define KEPT_MAX 48
static struct {
    char key[48];
    float old;
} g_kept[KEPT_MAX];
static int g_kept_n;

/* A value of the player file for the session, its own (or none) kept for its return. */
void keep_set(const char *key, float v) {
    int k;
    for (k = 0; k < g_kept_n && strcmp(g_kept[k].key, key) != 0; k++) {
    }
    if (k == g_kept_n) {
        if (g_kept_n >= KEPT_MAX) return;
        str_copy(g_kept[k].key, sizeof(g_kept[k].key), key);
        g_kept[k].old = settings_raw(key);
        g_kept_n++;
    }
    settings_test_value(key, v);
}

static void keep_restore(void) {
    int k;
    for (k = 0; k < g_kept_n; k++) settings_test_value(g_kept[k].key, g_kept[k].old);
    g_kept_n = 0;
}

char g_game_name[NET_GAME_MAX + 1], g_join_password[64], g_admin_password[64], g_motd[96], g_super_password[64];
char g_profile_dir[PATH_CAP];

static Opt *opt_find(const char *key) {
    int i;
    for (i = 0; i < OPTS; i++) {
        if (strcasecmp(g_opt[i].key, key) == 0) return &g_opt[i];
    }
    return 0;
}

static int g_opts_loaded;

float net_option(const char *key, float fallback) {
    const Opt *o = opt_find(key);
    return o ? (g_opts_loaded ? o->v : o->def) : fallback;
}

void opt_set(const char *key, float v) {
    Opt *o = opt_find(key);
    if (!o) return;
    if (v < o->lo) v = o->lo;
    if (v > o->hi) v = o->hi;
    o->v = v;
}

/* A key="value" line's value, quotes removed. */
static int ini_value(const char *line, const char *key, char *out, size_t cap) {
    size_t kl = strlen(key), n = 0;
    const char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (strncasecmp(p, key, kl) != 0) return 0;
    p += kl;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '=') return 0;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '"') {
        p++;
        while (*p && *p != '"' && n + 1 < cap) out[n++] = *p++;
    } else {
        while (*p && *p != '/' && *p != '\r' && *p != '\n' && n + 1 < cap) out[n++] = *p++;
        while (n > 0 && (out[n - 1] == ' ' || out[n - 1] == '\t')) n--;
    }
    out[n] = 0;
    return 1;
}

/* The player's own list server (the game's keys of its matchmaker; net_listserver.c): its name or address, its two
   ports (the game's UDP one, then the TCP one's number, used in UDP too). */
char g_matchmaker[64];
int g_matchmaker_port[2] = {LIST_PORT, LIST_PORT_SECOND};

static int port_number(const char *text, int fallback) {
    int port = atoi(text);
    return port > 0 && port < 65536 ? port : fallback;
}

static int g_test_port, g_test_aitoggle;

int g_room_max; /* a program's room in place of Max MP Players (net_room_set: the dedicated server's circuit list's
                          [SETTINGS] MaxClients=), kept across the loads of Multiplayer.ini; 0 none */

void net_options_load(const char *profile_dir) {
    static const char *const k_declared[3] = {"Net Connection Type", "Upstream Rated KBPS", "Downstream Rated KBPS"};
    char path[PATH_CAP], *text = 0, val[128], declared[160] = "";
    int fd, n = 0, i;
    for (i = 0; i < OPTS; i++) g_opt[i].v = g_opt[i].def;
    g_opts_loaded = 1;
    str_copy(g_game_name, sizeof(g_game_name), "Open-rFactor");
    g_join_password[0] = g_admin_password[0] = g_motd[0] = g_super_password[0] = g_matchmaker[0] = 0;
    g_matchmaker_port[0] = LIST_PORT;
    g_matchmaker_port[1] = LIST_PORT_SECOND;
    str_copy(g_profile_dir, sizeof(g_profile_dir), profile_dir ? profile_dir : "");
    if (profile_dir && profile_dir[0]) {
        snprintf(path, sizeof(path), "%s/Multiplayer.ini", profile_dir);
        fd = plat_open(path, PLAT_O_READ);
        if (fd >= 0) {
            text = xmalloc(65537);
            n = plat_read(fd, text, 65536);
            plat_close(fd);
            if (n < 0) n = 0;
            text[n] = 0;
        }
    }
    if (text) {
        char *line = text;
        while (*line) {
            char *e = strchr(line, '\n');
            if (e) *e = 0;
            for (i = 0; i < OPTS; i++) {
                if (ini_value(line, g_opt[i].key, val, sizeof(val))) opt_set(g_opt[i].key, (float)atof(val));
            }
            /* the declared connection: said, not read (~MP Net Rate) */
            for (i = 0; i < 3; i++) {
                if (ini_value(line, k_declared[i], val, sizeof(val)) && strlen(declared) + strlen(k_declared[i]) + strlen(val) + 6 < sizeof(declared))
                    snprintf(declared + strlen(declared), sizeof(declared) - strlen(declared), "%s%s %s", declared[0] ? ", " : "", k_declared[i], val);
            }
            if (ini_value(line, "Default Game Name", val, sizeof(val)) && val[0]) str_copy(g_game_name, sizeof(g_game_name), val);
            if (ini_value(line, "Join Password", val, sizeof(val))) str_copy(g_join_password, sizeof(g_join_password), val);
            if (ini_value(line, "Admin Password", val, sizeof(val))) str_copy(g_admin_password, sizeof(g_admin_password), val);
            if (ini_value(line, "SuperAdminPassword", val, sizeof(val))) str_copy(g_super_password, sizeof(g_super_password), val);
            if (ini_value(line, "MOTD", val, sizeof(val))) str_copy(g_motd, sizeof(g_motd), val);
            if (ini_value(line, "Alternate Matchmaker Address", val, sizeof(val))) str_copy(g_matchmaker, sizeof(g_matchmaker), val);
            if (ini_value(line, "Matchmaker UDP Port", val, sizeof(val))) g_matchmaker_port[0] = port_number(val, LIST_PORT);
            if (ini_value(line, "Matchmaker TCP Port", val, sizeof(val))) g_matchmaker_port[1] = port_number(val, LIST_PORT_SECOND);
            if (!e) break;
            line = e + 1;
        }
        free(text);
    }
    if (g_test_port > 0) {
        opt_set("Port Start", (float)g_test_port);
        opt_set("Query Port Start", (float)(g_test_port - 100));
    }
    if (g_test_aitoggle) opt_set("Allow AI Toggle", 1);
    /* a program's room (net_room_set: the dedicated server's circuit list's MaxClients=) in place of Max MP Players */
    if (g_room_max > 0) opt_set("Max MP Players", (float)g_room_max);
    /* A running server keeps its password's key only (netauth.h). */
    if (g_role == NET_ROLE_HOST) netauth_wipe(g_join_password, sizeof(g_join_password));
    net_say("net: Multiplayer.ini %s: the modern network at %.0f Hz (~MP Net Rate; the declared connection ignored%s%s), ports %g / %g, "
        "springs %g / %g x%g, extrapolation %g s, fade %g s, max players %g",
        text ? "read" : "not found (the game's defaults)", (double)own_hz(), declared[0] ? ": " : "", declared,
        net_option("Port Start", 0), net_option("Query Port Start", 0),
        net_option("Position Spring", 0), net_option("Orientation Spring", 0), net_option("Damping Multiplier", 0),
        net_option("Extrapolation Time", 0), net_option("Collision Fade Thresh", 0), net_option("Max MP Players", 0));
}

/* A key of Multiplayer.ini changed by the rules page (settings.c's second file): bounded as the game registers it, and
   written in the profile's file at once (the game writes the whole file with the profile, every key on its line, its
   comment after it). The file's own lines are kept: the key's line has its value replaced between its quotes, its
   comment kept; a key the file lacks is added at the end of "[ Multiplayer Server Options ]" (the file made with its
   two section lines when there is none). Its line ends are the file's. */
static void ini_set_value(const char *key, const char *num, int secret) {
    char path[PATH_CAP], *text = 0, *out, *line, *sec = 0;
    int fd, n = 0, found = 0, crlf = 0;
    size_t kl = strlen(key), at = 0, cap;
    if (!g_profile_dir[0]) return;
    snprintf(path, sizeof(path), "%s/Multiplayer.ini", g_profile_dir);
    fd = plat_open(path, PLAT_O_READ);
    text = xmalloc(65537);
    if (fd >= 0) {
        n = plat_read(fd, text, 65536);
        plat_close(fd);
        if (n < 0) n = 0;
    }
    text[n] = 0;
    crlf = strstr(text, "\r\n") != 0 || n == 0;
    cap = (size_t)n + kl + strlen(num) + 256;
    out = xmalloc(cap);
    if (n == 0) at += (size_t)snprintf(out, cap, "[MULTIPLAYER]\r\n[ Multiplayer Server Options ]\r\n");
    for (line = text; line && *line;) {
        char *e = strchr(line, '\n'), *p = line;
        size_t len = e ? (size_t)(e - line + 1) : strlen(line);
        while (*p == ' ' || *p == '\t') p++;
        if (!found && strncasecmp(p, key, kl) == 0) {
            const char *q = p + kl;
            while (*q == ' ' || *q == '\t') q++;
            if (*q == '=') {
                /* key="value" // comment: the value between the quotes replaced. */
                const char *v0 = strchr(q, '"'), *v1 = v0 ? strchr(v0 + 1, '"') : 0;
                if (v0 && v1 && v1 < line + len) {
                    memcpy(out + at, line, (size_t)(v0 + 1 - line));
                    at += (size_t)(v0 + 1 - line);
                    at += (size_t)snprintf(out + at, cap - at, "%s", num);
                    memcpy(out + at, v1, len - (size_t)(v1 - line));
                    at += len - (size_t)(v1 - line);
                } else {
                    at += (size_t)snprintf(out + at, cap - at, "%s=\"%s\"%s", key, num, crlf ? "\r\n" : "\n");
                }
                found = 1;
                line = e ? e + 1 : 0;
                continue;
            }
        }
        if (strncmp(p, "[ Multiplayer Server Options ]", 30) == 0) sec = out + at + len;
        memcpy(out + at, line, len);
        at += len;
        line = e ? e + 1 : 0;
    }
    if (!found) {
        /* At the end of the server section (before the next section line), or of the file. */
        char add[300];
        size_t al = (size_t)snprintf(add, sizeof(add), "%s=\"%s\"%s", key, num, crlf ? "\r\n" : "\n"), off;
        if (at > 0 && out[at - 1] != '\n') at += (size_t)snprintf(out + at, cap - at, "%s", crlf ? "\r\n" : "\n");
        off = at;
        if (sec) {
            char *q = sec;
            while (q < out + at && *q != '[') {
                char *e = memchr(q, '\n', (size_t)(out + at - q));
                if (!e) break;
                q = e + 1;
            }
            off = (size_t)(q - out);
        } else {
            at += (size_t)snprintf(out + at, cap - at, "[ Multiplayer Server Options ]%s", crlf ? "\r\n" : "\n");
            off = at;
        }
        memmove(out + off + al, out + off, at - off);
        memcpy(out + off, add, al);
        at += al;
    }
    if (!write_file(path, out, at)) net_say("net: %s could not be written", path);
    else if (secret) net_say("net: Multiplayer.ini: %s written", key);
    else net_say("net: Multiplayer.ini: %s=\"%s\" written", key, num);
    free(out);
    free(text);
}

static void ini_set_line(const Opt *o) {
    char num[32];
    if (o->real) snprintf(num, sizeof(num), "%.5f", (double)o->v);
    else snprintf(num, sizeof(num), "%d", (int)o->v);
    ini_set_value(o->key, num, 0);
}

/* The creation page's three fields (spec_multijoueur 3.4: online game name, password, message of the day) are
   Multiplayer.ini's Default Game Name, Join Password and MOTD, as the game registers them: shown from the file when the
   page opens, written to it when the server opens. Quotes and control characters are left out (the file's value is
   between quotes). */
const char *net_server_text(int which) {
    return which == 0 ? g_game_name : which == 1 ? g_join_password : g_motd;
}

void net_server_texts_set(const char *name, const char *password, const char *motd) {
    const char *in[3] = {name, password, motd};
    static const char *const key[3] = {"Default Game Name", "Join Password", "MOTD"};
    char *dst[3] = {g_game_name, g_join_password, g_motd};
    size_t cap[3] = {sizeof(g_game_name), sizeof(g_join_password), sizeof(g_motd)};
    int k;
    for (k = 0; k < 3; k++) {
        char clean[128];
        size_t i, o = 0;
        if (!in[k]) continue;
        for (i = 0; in[k][i] && o + 1 < sizeof(clean) && o + 1 < cap[k]; i++) {
            unsigned char c = (unsigned char)in[k][i];
            if (c >= 32 && c != 127 && c != '"') clean[o++] = (char)c;
        }
        clean[o] = 0;
        if (k == 0 && !clean[0]) str_copy(clean, sizeof(clean), "Open-rFactor");
        if (strcmp(clean, dst[k]) == 0) continue;
        str_copy(dst[k], cap[k], clean);
        ini_set_value(key[k], clean, k == 1);
    }
}

void net_option_set(const char *key, float v) {
    Opt *o = opt_find(key);
    if (!o) return;
    opt_set(key, v);
    ini_set_line(o);
}

/* The downloads (netdl.h; docs/MULTIPLAYER.md, step 3): the game's server serves its files with Enable Autodownloads
   and its client asks for them with Request Autodownloads, both 0 by default and both needed (spec_multijoueur 14);
   the port choice ~Mod Downloads (1 by default) turns both on whatever the file says. The box still asks the player at
   each join. */
int net_downloads_served(void) {
    return port_on(PORT_MOD_DOWNLOADS) || net_option("Enable Autodownloads", 0) > 0.5f;
}

int downloads_asked(void) {
    return port_on(PORT_MOD_DOWNLOADS) || net_option("Request Autodownloads", 0) > 0.5f;
}

/* ---- the rates: the modern network (~MP Net Rate; docs/MULTIPLAYER.md, "The modern network") ----

   The author's choice: one modern network, no declared connection and no mode of the game's. The
   game's rule stays in spec_multijoueur 10 for the record: a client's car at 4 to 35 Hz from its declared upload and its
   server's (10.2), the relay at an interval by the client's class and each other car at 6 to 32 Hz from its declared
   download (10.4), within a budget made of the declared rates (10.3); nothing measured, the 64 / 64 kbit/s of the
   game's default held every remote car to 10 states a second. The port sends at the lower of this machine's rate and the
   other end's, each stream at what its line carries (netflow.h, NetFlowRate: its own measures of the connection's
   datagrams), never under the game's slowest; when the bytes run short, the game's order (10.4). */

float own_hz(void) {
    float v = port_value(PORT_MP_NET_RATE);
    return v < NET_HZ_MIN ? (float)NET_HZ_MIN : v > NET_HZ_MAX ? (float)NET_HZ_MAX : v;
}

/* The rate of a stream to or from a machine of rate other (Hz, 0 not known): the lower of the two. */
float hz_with(unsigned other) {
    float o = own_hz();
    return other >= NET_HZ_MIN && (float)other < o ? (float)other : o;
}

/* A stream's round trip since the last frame for its rate: the least of the reliable layer's (its datagrams'
   acknowledgements, which wait for the other end's next datagram) and the clock's question and answer (answered at once,
   4 a second), the latter taken. */
float rate_rtt(float rel, float *clk) {
    float s = *clk > 0 && (rel <= 0 || *clk < rel) ? *clk : rel;
    *clk = 0;
    return s;
}

/* The bytes of one relay of n cars, every one in full (the relay's own count, 10.4: 7 and its state each, a CARS
   message's header and count for each NET_CARS_MAX). */
float relay_bytes(int n) {
    return n <= 0 ? 0.0f : (float)n * (7 + NET_CAR_BYTES) + (float)((n + NET_CARS_MAX - 1) / NET_CARS_MAX) * (NET_HEADER + 1);
}

/* The next send of a stream at the interval iv: the game's from now; with ~MP Smooth Cars on its due time (the last
   due + iv: a frame's lateness not lost each time, the stream's rate kept), from now when that is already past. */
double due_next(double due, double iv, double now) {
    return port_on(PORT_MP_SMOOTH_CARS) && due + iv > now ? due + iv : now + iv;
}

/* The server's Max Data Per Client (kbit/s, the host's own bound of each client, 10.3) as usable bytes a second: a
   peer's rate. */
float usable_peer(float kbps) {
    float b = kbps * 1024.0f / 8.0f;
    return b * (b < 5000 ? 0.70f : b < 10000 ? 0.75f : b < 500000 ? 0.80f : 0.85f);
}

/* ---- the state of the session ---- */

int g_role;
int g_sock = -1, g_qsock = -1, g_lsock = -1;
uint16_t g_game_port; /* step 5: a server taken over listens on its client socket's port (0: Port Start's) */
int g_loop_only;
PlatAddr g_bind;
uint8_t g_identity[32];
char g_build[NET_BUILD_MAX + 1];
NetServerInfo g_si;
Peer *g_peer;            /* the server's clients (NET_PEERS) */
Peer g_srv;              /* a client's server */
Slot g_slot[NET_SLOTS];
int g_own_slot = -1;
/* The server's own car's slot: 0 on the machine that opened the server; on a machine that took a server over (step 5,
   the host's migration) the slot it had as a client, the slots being the session's and never renumbered. */
int g_host_own;
/* Step 5: this server is a dedicated server (net_ded_set: the dedicated program, dedicated.exe): no car of its own
   (g_host_own -1); its circuit list, its automatic advance and its votes are the program's (dedicated.h ded_command,
   ded_net_frame; the section "step 5: a server without a car of its own"). */
int g_ded;
int g_bye_next; /* the next net_close is the server's change of circuit (BYE 7: its clients join it again) */
int own_slot(void) {
    return g_role == NET_ROLE_HOST ? g_host_own : g_own_slot;
}
/* Step 5 (port choice ~Host Migration): the session's Ed25519 key pair, the server's (made at its opening; on a machine
   that took the server over, its backup key of the epoch); its private half never leaves its machine. */
uint8_t g_sess_sk[64], g_sess_pk[32];
/* The driver who comes back (below): the server's hold of a departed driver's car (s, ~MP Car Hold or /carhold) and its
   own player's slot secret. */
float g_hold_s;
uint8_t g_own_secret[16];
int g_close_all; /* "/close": the host closes the server for everyone (no migration) */
uint8_t g_secret[16];
int g_next_node = 1;
/* A client's join. */
int g_join_state;
char g_join_why[128];
uint8_t g_nonce[16], g_cookie[16];
double g_join_t0, g_hello_t;
int g_joined_sent, g_ready_sent;
char g_password[64];
static int g_test_dl = -1;
/* The password's channel (netauth.h; docs/MULTIPLAYER.md, step 3). The client: its key pair for the join, the server's
   public key, salt and flags from its CHALLENGE, and the sealed proof its JOIN carries (made once per CHALLENGE; the
   typed password is wiped once its key is made). */
uint8_t g_c_secret[NETAUTH_KEY], g_c_pub[NETAUTH_KEY], g_s_pub[NETAUTH_KEY];
uint8_t g_box_nonce[NETAUTH_NONCE], g_box_mac[NETAUTH_MAC], g_box[NETAUTH_PROOF];
int g_s_password, g_box_made;
/* Step 5: the client's channel key with its server (netauth_channel at its CHALLENGE; kept for the connection: the
   server's state its backup receives is sealed under it), and the session's Ed25519 public key (its SESSION). */
uint8_t g_chan[NETAUTH_KEY], g_sess_c_pk[32];
int g_chan_ok;
CarWayBack g_back;
int g_ret_bye;
PlatAddr g_ret_to;
ReturnKey g_ret_pw;
JoinedServerKey g_upw;
uint8_t g_jsecret[16];
int g_jsecret_ok, g_hold_c;
uint32_t g_seal_n; /* step 5: this client's sealed commands sent (NET_SEAL's count) */
/* The server: its secret for the join key pairs (each made from the cookie and the client's key: nothing kept per address
   before the JOIN), its password's Argon2id key and salt (the clear password is not kept), and the addresses whose
   proofs failed: three failures, then a wait of 10 s that doubles at each further one (15 min at most); a success
   forgets them. */
uint8_t g_kx_key[NETAUTH_KEY], g_pw_salt[NETAUTH_SALT], g_pw_key[NETAUTH_KEY];
int g_pw_on;
PasswordFailures g_pwfail[PWFAIL_MAX];
/* Passengers and hot swaps (spec_multijoueur 6.2) on a client: the car ridden (-1 none); a swap under way (1 this
   machine's driver loses the car at g_swap_t, 2 this passenger gains it then), its slot and co-driver; the setup
   received with a swap (Driver Swap Setups). */
int g_ride = -1, g_swap_mode, g_swap_slot = -1, g_swap_pit;
HostRide g_hp;
float g_rtt, g_rtt_best;
double g_pending_shift;
int g_synced;
/* The modern network (~MP Net Rate): the own car's stream's rate (the bytes its line to the server carries; top 0: not
   begun), its rate now (Hz), the states sent since the last line of the log. */
NetFlowRate g_own_rate;
float g_own_hz;
unsigned g_own_sent_n;
float g_clk_rtt; /* the round trip of the server's last clock answer, not yet given to g_own_rate (s, 0) */
int g_xout_n;
ServerList *g_list; /* grows with the list */
int g_list_n, g_list_cap;
uint32_t g_list_nonce;
double g_list_sent;
const char *const k_lq_name[] = {"the LAN", "an address typed", "a favourite", "the servers already seen", "the list server",
                                 "a player met", "the list servers' file"};
ListQuery *g_lq;
int g_lq_n, g_lq_cap;
double g_list_t0;
int g_list_first;
int g_test_list, g_unreach_n;
int g_symmetric;
unsigned short g_public_port, g_public_port6;
static int g_test_v6 = -1; /* "mpipv6=0|1" (test), -1 ~IPv6's value */
/* The server's identifier for this opening (its information's sid: one row of the list in both families). */
uint8_t g_sid[8];
int sid_set(const uint8_t sid[8]) {
    int k;
    for (k = 0; k < 8; k++) {
        if (sid[k]) return 1;
    }
    return 0;
}

/* A server of this machine (the user's trial): 1 the one it runs now, known by its opening's identifier whatever
   address answered (a virtual private network's, another of its IPv6 addresses); 2 another one under this machine's
   host key (one that no longer runs, the list server not yet knowing it); 0 none. key: the server's, or its first
   bytes. The game never shows a host his own server: its JOIN tab opens the monitor while his session is loaded, and
   leaving it closes the server (spec_multijoueur 8.8.1). */
int own_server(const uint8_t sid[8], const uint8_t *key, size_t key_bytes) {
    const uint8_t *me = netmet_player_key();
    if (g_role == NET_ROLE_HOST && sid_set(sid) && memcmp(sid, g_sid, 8) == 0) return 1;
    return !bytes_all_zero(key, key_bytes) && me && memcmp(key, me, key_bytes) == 0 ? 2 : 0;
}
double g_join_click_t;
int g_join_way;
/* Stats. */
unsigned g_cars_sent, g_cars_recv, g_dropped, g_refused_pk;
/* The downloads' flow's datagrams and bytes each way since the last line of counts (netflow.h; outside the reliable
   layer's counts). */
uint64_t g_fl_out, g_fl_in, g_fl_bytes_out, g_fl_bytes_in; /* (the server's sender thread adds to the first two) */
double g_stats_t;
double g_rate_out, g_rate_in; /* the last stats window's bytes a second out and in (net_flow_rates) */
/* Gap lines (mpgap). */
int g_gap;
/* Test words. */
int g_test_host, g_test_lan, g_test_kick_done, g_test_leave_done, g_test_chat_done, g_test_drive, g_drive_serial = -1;
int g_test_run; /* a test run (net_test_read) */
static float g_test_join_wait;
float g_test_ride = -1, g_test_swap = -1, g_test_swap_v;
int g_test_ride_host; /* "mpride=T,host": the host's own car ridden (step 5's rest) */
float g_test_kick = -1, g_test_leave = -1, g_test_chat_at = -1, g_test_quit = -1;
/* "mpsilent=T0,T1[,T2,T3...]" (test): the windows of the session's clock in which a client sends no state of its
   car. */
float g_test_silent[2 * TEST_SILENT_MAX];
int g_test_silent_n;
/* "mppit=T" (test, the remote cars' pit crews): from the session clock T each of this machine's own cars asks for a stop
   once a session, the first time it is on the track (the AI driving its player's car; on the server its AI cars too). */
float g_test_pit = -1;
int g_test_cheat;
float g_test_cheat_t = -1;
/* "mpcut=T,D" (test, step 5): the client's line cut at its session clock T for D s (default 27; nothing sent, nothing
   received); "mpretake=S": its next join claims slot S's car with a wrong secret (a stolen claim). */
float g_test_cut = -1, g_test_cut_len = 27;
int g_test_cut_on, g_test_retake = -1;
/* "mpvanish=S" (test, step 5): this machine gone S s (real time) after its session began, without a word to anyone (as
   a crash or a cut line: no farewell; its backup takes the server over). */
float g_test_vanish = -1;
int g_join_n; /* the joins of this run */
TestSay g_test_say[SAY_MAX];
int g_test_say_n;
char g_test_join[96], g_test_name[NET_NAME_MAX + 1], g_test_chat[NET_CHAT_MAX + 1], g_test_kick_name[NET_NAME_MAX + 1];

NetCarParams g_params;
GoneDrivers g_gone[GONE_MAX];
int g_gone_n;
/* A datagram or a message refused (malformed, out of its bounds, not this sender's, a wrong token or cookie): counted
   (the "net:" line), the first 20 named in the log with the reader that refused it. Never partly applied. */
void refused(const char *where) {
    static int said;
    g_refused_pk++;
    if (said < 20) {
        said++;
        net_say("net: a datagram refused (%s)", where);
    }
}
/* The session followed (spec_multijoueur 8.1): the server's serial last told (a restart is a new session); a client's
   latest known server session (its kind, serial and how it began) and the server serial its own session follows (0 none
   yet). */
int g_host_serial = -1;
int g_srv_kind = -1, g_srv_how, g_srv_serial = -1, g_follow_serial = -1;
int g_ctl_ok, g_grid_edited;
NetStandings g_grid_sent, g_stand_sent;
int g_ctl_in_ok;

int net_role(void) {
    return g_role;
}

int net_active(void) {
    return g_role != NET_ROLE_NONE;
}

int net_spectating(void) {
    /* (a player's server whose host gave his car at a hot swap: he rides it, without a car of his own) */
    if (g_role == NET_ROLE_HOST) return !g_ded && g_host_own < 0 && g_ride >= 0;
    return g_role == NET_ROLE_CLIENT && g_own_slot < 0 && (net_option("Spectator Mode", 0) > 0.5f || g_ride >= 0);
}

int net_own_slot(void) {
    return g_own_slot;
}

int net_ai_toggle_ok(void) {
    return g_role != NET_ROLE_CLIENT || (g_si.bits & NET_SI_AI_TOGGLE) != 0;
}

const NetServerInfo *net_server(void) {
    return g_role == NET_ROLE_NONE && g_join_state != NET_JOIN_ACCEPTED ? 0 : &g_si;
}

void net_loopback_only(int on) {
    g_loop_only = on;
}

/* ---- test words ---- */

static void word_text(const char *text, const char *word, char *out, size_t cap) {
    const char *t = strstr(text, word);
    size_t k = 0;
    out[0] = 0;
    if (!t) return;
    t += strlen(word);
    while (*t > ' ' && k + 1 < cap) out[k++] = *t++ == '_' ? ' ' : t[-1];
    out[k] = 0;
}

void net_test_read(const char *text) {
    const char *t;
    char buf[160];
    g_test_run = 1;
    g_test_host = strstr(text, "mphost") != 0;
    g_test_lan = strstr(text, "mplan") != 0;
    /* "mplist": the server list opened at the menus as the JOIN tab opens it (the LAN, the favourites and the Internet
       list at once); "listserver=127.0.0.1:P/Q,[::1]:P/Q": the list servers of the run, on the loopback; "listsite="
       and "listkey=": the signed file that names them (net_listfile.c). */
    g_test_list = strstr(text, "mplist") != 0;
    word_text(text, "listserver=", g_test_listserver, sizeof(g_test_listserver));
    word_text(text, "listsite=", g_test_listsite, sizeof(g_test_listsite));
    word_text(text, "listkey=", g_test_listkey, sizeof(g_test_listkey));
    /* "mpnat=127.0.0.1:P": behind tools/natsim.py's simulated NAT; "mpgateway=127.0.0.1:P": its simulated router (or
       tools/natsim.py's router alone); "mprouter=0|1": the creation page's box for the run; "mpreach": the network
       settings' Hosting Test at the menus. Only on the loopback (a test run). */
    {
        char a[64] = "";
        word_text(text, "mpnat=", a, sizeof(a));
        memset(&g_nat, 0, sizeof(g_nat));
        g_nat_on = na_parse(a, &g_nat) && na_loopback(&g_nat);
        word_text(text, "mpgateway=", g_test_gateway, sizeof(g_test_gateway));
        a[0] = 0;
        word_text(text, "mprouter=", a, sizeof(a));
        g_test_router = a[0] ? atoi(a) : -1;
        if (g_test_router >= 0) port_override(PORT_ROUTER_PORT, (float)g_test_router);
        g_test_reach = strstr(text, "mpreach") != 0;
        /* "mpipv6=0|1": IPv6 beside IPv4 for the run (~IPv6's value else) */
        a[0] = 0;
        word_text(text, "mpipv6=", a, sizeof(a));
        g_test_v6 = a[0] ? atoi(a) != 0 : -1;
        /* "mpgateway6=[::1]:P": a test's IPv6 gateway (PCP at P + 1) */
        word_text(text, "mpgateway6=", g_test_gateway6, sizeof(g_test_gateway6));
    }
    g_gap = strstr(text, "mpgap") != 0;
    g_test_aitoggle = strstr(text, "mpaitoggle") != 0;
    g_test_drive = strstr(text, "mpdrive") != 0;
    word_text(text, "mpjoin=", g_test_join, sizeof(g_test_join));
    /* "mpjoinwait=S": mpjoin=list clicks S s after the list showed the server (a player's own time to read the list) */
    t = strstr(text, "mpjoinwait=");
    g_test_join_wait = t ? (float)atof(t + 11) : 0.0f;
    word_text(text, "mpname=", g_test_name, sizeof(g_test_name));
    word_text(text, "mppass=", g_password, sizeof(g_password));
    {
        /* "mpdl=accept" / "mpdl=refuse": the download box answered by the test, 2 s after it opens (netdl.h). */
        char a[16] = "";
        word_text(text, "mpdl=", a, sizeof(a));
        g_test_dl = strcmp(a, "accept") == 0 ? 1 : strcmp(a, "refuse") == 0 ? 0 : -1;
        a[0] = 0;
        word_text(text, "mpdlfree=", a, sizeof(a));
        t = strstr(text, "mpdlbad=");
        netdl_test(t ? atoi(t + 8) : 0, a[0] ? atof(a) : -1.0);
    }
    word_text(text, "mpkickname=", g_test_kick_name, sizeof(g_test_kick_name));
    g_test_say_n = 0;
    for (t = strstr(text, "mpsay="); t && g_test_say_n < SAY_MAX; t = strstr(t + 6, "mpsay=")) {
        int kind = -1, at = 0, k = 0;
        float tt = 0;
        const char *p;
        if (sscanf(t + 6, "%d,%f,%n", &kind, &tt, &at) < 2 || at <= 0) continue;
        p = t + 6 + at;
        while (p[k] > ' ' && k < NET_CHAT_MAX) {
            g_test_say[g_test_say_n].text[k] = p[k] == '_' ? ' ' : p[k];
            k++;
        }
        g_test_say[g_test_say_n].text[k] = 0;
        g_test_say[g_test_say_n].kind = kind;
        g_test_say[g_test_say_n].t = tt;
        g_test_say[g_test_say_n].done = 0;
        g_test_say_n++;
    }
    t = strstr(text, "mpport=");
    g_test_port = t ? atoi(t + 7) : 0;
    t = strstr(text, "mpkick=");
    g_test_kick = t ? (float)atof(t + 7) : -1;
    t = strstr(text, "mpquit=");
    g_test_quit = t ? (float)atof(t + 7) : -1;
    t = strstr(text, "mpready=");
    g_test_ready = t ? (float)atof(t + 8) : -1;
    t = strstr(text, "mpvanish=");
    g_test_vanish = t ? (float)atof(t + 9) : -1;
    t = strstr(text, "mpcut=");
    g_test_cut = t ? (float)atof(t + 6) : -1;
    if (t && strchr(t, ',') && strchr(t, ',') < t + 16) g_test_cut_len = (float)atof(strchr(t, ',') + 1);
    t = strstr(text, "mpretake=");
    g_test_retake = t ? atoi(t + 9) : -1;
    if (g_test_retake >= NET_SC_SLOT) g_test_retake = -1;
    t = strstr(text, "mpsilent=");
    g_test_silent_n = 0;
    for (t = t ? t + 9 : 0; t && g_test_silent_n < TEST_SILENT_MAX; t = *t == ',' ? t + 1 : 0) {
        float *w = &g_test_silent[2 * g_test_silent_n];
        int used = 0;
        if (sscanf(t, "%f,%f%n", &w[0], &w[1], &used) != 2 || used <= 0) break;
        g_test_silent_n++;
        t += used;
    }
    t = strstr(text, "mpcheat=");
    g_test_cheat = !t                             ? TC_NONE
                   : strncmp(t + 8, "jump", 4) == 0  ? TC_JUMP
                   : strncmp(t + 8, "speed", 5) == 0 ? TC_SPEED
                   : strncmp(t + 8, "clock", 5) == 0 ? TC_CLOCK
                   : strncmp(t + 8, "line", 4) == 0  ? TC_LINE
                   : strncmp(t + 8, "power", 5) == 0 ? TC_POWER
                   : strncmp(t + 8, "grip", 4) == 0  ? TC_GRIP
                   : strncmp(t + 8, "mass", 4) == 0  ? TC_MASS
                   : strncmp(t + 8, "cmd", 3) == 0   ? TC_CMD
                                                     : TC_NONE;
    netreplay_test_read(text);
    g_test_cheat_t = g_test_cheat && strchr(t, ',') && strchr(t, ',') < t + 20 ? (float)atof(strchr(t, ',') + 1) : -1;
    t = strstr(text, "mppit=");
    g_test_pit = t ? (float)atof(t + 6) : -1;
    t = strstr(text, "mpleave=");
    g_test_leave = t ? (float)atof(t + 8) : -1;
    t = strstr(text, "mpride=");
    g_test_ride = t ? (float)atof(t + 7) : -1;
    g_test_ride_host = t && strchr(t, ',') && strchr(t, ',') < t + 16 && strncmp(strchr(t, ',') + 1, "host", 4) == 0;
    t = strstr(text, "mpswap=");
    g_test_swap = t ? (float)atof(t + 7) : -1;
    g_test_swap_v = 0;
    if (t && strchr(t, ',') && strchr(t, ',') < t + 16) g_test_swap_v = (float)atof(strchr(t, ',') + 1);
    word_text(text, "mpchat=", buf, sizeof(buf));
    if (buf[0]) {
        char *at = strrchr(buf, '@');
        g_test_chat_at = at ? (float)atof(at + 1) : 10.0f;
        if (at) *at = 0;
        str_copy(g_test_chat, sizeof(g_test_chat), buf);
    }
}

int net_test_host(void) {
    return g_test_host;
}

/* The client's server gone once its join was accepted (its farewell, a boot, 25 s without a word): the game's network
   frame says "Connection lost", then 5 s later leaves the session for the main menu (main.c, spec_multijoueur 8.8.1). 0
   none pending. */
double g_lost_t;

void server_gone(const char *line) {
    if (g_join_state == NET_JOIN_ACCEPTED) {
        g_lost_t = thread_now_s();
        net_say("net: the server is gone (%s): the main menu in 5 s", line);
    }
    show(line);
}

DedicatedRejoin g_rejoin;

void rejoin_note(void) {
    g_rejoin.on = 1;
    g_rejoin.pick = 0;
    addr_text(&g_srv.addr, g_rejoin.addr, sizeof(g_rejoin.addr));
    net_say("net: the dedicated server loads its next circuit: this machine joins %s again", g_rejoin.addr);
}

/* Step 5's rest: the first server's address to join once the session is left (BYE 8, or this machine's own server
   closed for it). */
void rejoin_to(const PlatAddr *a) {
    g_rejoin.on = 1;
    g_rejoin.pick = 0;
    addr_text(a, g_rejoin.addr, sizeof(g_rejoin.addr));
    net_say("net: the server goes back to the first server: this machine joins %s", g_rejoin.addr);
}

int net_rejoin_take(char *addr, size_t cap) {
    int pick = g_rejoin.pick;
    if (!g_rejoin.on) return 0;
    g_rejoin.on = g_rejoin.pick = 0;
    str_copy(addr, cap, g_rejoin.addr);
    return pick ? 2 : 1;
}

int net_session_lost(void) {
    if (g_lost_t <= 0 || thread_now_s() - g_lost_t < 5.0) return 0;
    g_lost_t = 0;
    return 1;
}

const char *net_test_join(void) {
    return g_test_join;
}

float net_test_join_wait(void) {
    return g_test_join_wait;
}

int net_test_download(void) {
    return g_test_dl;
}

int net_test_lan(void) {
    return g_test_lan;
}

int net_test_list(void) {
    return g_test_list;
}

/* ---- identity, sockets, sending ---- */

/* The network identity (docs/MULTIPLAYER.md, "The decisions"): the protocol's version and a hash of the code that
   touches the simulation (build_id.cmake's RFV_NET_ID), tagged "unofficial build" by a build from the sources (the
   official release's build defines RFV_OFFICIAL_BUILD with its version). */
void identity_make(void) {
    NetSha256 h;
    char text[160];
#ifdef RFV_OFFICIAL_BUILD
    str_copy(g_build, sizeof(g_build), RFV_OFFICIAL_BUILD);
#else
    str_copy(g_build, sizeof(g_build), "unofficial build");
#endif
    snprintf(text, sizeof(text), "Open-rFactor network identity|protocol %d|%s|%s", NET_PROTOCOL, g_build, RFV_NET_ID);
    net_sha256_init(&h);
    net_sha256_add(&h, text, strlen(text));
    net_sha256_end(&h, g_identity);
}

int addr_eq(const PlatAddr *a, const PlatAddr *b) {
    return na_eq(a, b);
}

void addr_text(const PlatAddr *a, char *out, size_t cap) {
    na_text(a, out, cap);
}

/* IPv6 beside IPv4 on every socket of the multiplayer (~IPv6; the test word "mpipv6=0" a run without it). */
int v6_on(void) {
    return g_test_v6 >= 0 ? g_test_v6 : port_on(PORT_IPV6);
}

int open_sock(int port, int broadcast) {
    PlatAddr at = g_bind;
    at.port = (unsigned short)port;
    return plat_udp_open(&at, (broadcast ? PLAT_UDP_BROADCAST : 0) | (v6_on() ? PLAT_UDP_BOTH : 0));
}

void send_raw(int sock, const PlatAddr *to, const uint8_t *d, int n) {
    if (g_test_cut_on) return;
    if (sock >= 0 && n > 0) nat_wrap_send(sock, to, d, n);
}

/* An unreliable message on a connection (with its acknowledgements). */
void send_msg(Peer *p, int type, const uint8_t *payload, int len) {
    uint8_t dg[NET_MTU];
    int n = netrel_pack(&p->conn, thread_now_s(), p->token, type, payload, len, dg);
    send_raw(g_sock, &p->addr, dg, n);
}

/* A reliable message: queued, then sent (and sent again) by flush_conn. 0 when the connection's window is full. */
int send_rel(Peer *p, int type, const uint8_t *payload, int len) {
    uint8_t dg[NET_MTU];
    int n;
    if (!netrel_queue(&p->conn, type, payload, len)) return 0;
    while ((n = netrel_due(&p->conn, thread_now_s(), p->token, dg)) > 0) send_raw(g_sock, &p->addr, dg, n);
    return 1;
}

/* A message outside any connection (the handshake, the list): a header without numbers. */
void send_bare(int sock, const PlatAddr *to, int type, const uint8_t *payload, int len) {
    uint8_t dg[NET_MTU];
    NetHeader h;
    if (len < 0 || len > NET_PAYLOAD) return;
    memset(&h, 0, sizeof(h));
    h.version = NET_PROTOCOL;
    h.type = (uint8_t)type;
    h.len = (uint16_t)len;
    net_header_write(dg, &h);
    if (len) memcpy(dg + NET_HEADER, payload, (size_t)len);
    send_raw(sock, to, dg, NET_HEADER + len);
}

void flush_conn(Peer *p, double now) {
    uint8_t dg[NET_MTU];
    int n;
    while ((n = netrel_due(&p->conn, now, p->token, dg)) > 0) send_raw(g_sock, &p->addr, dg, n);
    /* Acknowledgements owed (a reliable message, or NET_REL_ACK_EVERY datagrams received without one sent: the other
       side's measures of its line, ~MP Net Rate), or a second without anything sent: an empty datagram (the keep-alive). */
    if (p->conn.ack_owed > 0 || p->conn.in_unacked >= NET_REL_ACK_EVERY || now - p->conn.last_send > 1.0) send_msg(p, NET_NONE, 0, 0);
}

/* ---- the slots and the field ---- */

void slot_clear(int s) {
    memset(&g_slot[s], 0, sizeof(g_slot[s]));
    g_slot[s].ai = -1;
    g_slot[s].vslot = -1;
    g_slot[s].wp_hint = -1;
    g_slot[s].gpit = g_slot[s].gspot = -2;
    g_slot[s].bal_ai = -2;
    g_slot[s].bal_serial = -1;
}

/* A slot's car's pit and garage on this machine (-1/-1 none): the host's player is slot 0, a field car its AI index. */
void slot_garage(int s, int *pit, int *spot) {
    *pit = *spot = -1;
    if (s < 0 || s >= NET_SLOTS || !g_slot[s].used) return;
    if ((g_role == NET_ROLE_HOST && s == g_host_own) || s == g_own_slot) ai_garage(-1, pit, spot);
    else if (g_slot[s].ai >= 0) ai_garage(g_slot[s].ai, pit, spot);
}

/* The AI path for a slot's car (Path Prediction): ai.c's from its last waypoint. */
static int slot_path(void *ctx, const float pos[3], float vel[3], float up[3]) {
    Slot *sl = (Slot *)ctx;
    return ai_path_at(pos, &sl->wp_hint, vel, up);
}

/* The AI index of each slot and the slot of each AI index, made again at every frame on the main thread (a new session
   builds the field again, ai_start): the steps read the table made before them. A slot's car simulated elsewhere is
   marked remote again there. */
static int g_ai_net[GAME_SLOTS];

void map_build(void) {
    int i, n = ai_count(), s;
    for (i = 0; i < GAME_SLOTS; i++) g_ai_net[i] = -1;
    for (s = 0; s < NET_SLOTS; s++) {
        if (g_slot[s].used && s != g_own_slot && !(g_role == NET_ROLE_HOST && s == g_host_own)) g_slot[s].ai = -1;
    }
    for (i = 0; i < n && i < GAME_SLOTS; i++) {
        int v = ai_slot(i);
        for (s = 0; s < NET_SLOTS; s++) {
            Slot *sl = &g_slot[s];
            if (!sl->used || sl->vslot != v || s == g_own_slot || (g_role == NET_ROLE_HOST && s == g_host_own) || !ai_present(i)) continue;
            sl->ai = i;
            g_ai_net[i] = s;
            if (!sl->local && !ai_remote(i)) ai_set_remote(i, 1);
            break;
        }
    }
}

int slot_of_ai(int ai) {
    return ai >= 0 && ai < GAME_SLOTS ? g_ai_net[ai] : -1;
}

/* A field car's latency as the labels show it: a remote car's, its node's latency (the port's measure, the springs'
   own: on the server the client's round trip by half, on a client its own to the server by half), 1; else 0 (the
   machine's own cars). *laggy: above the server's Collision Fade Thresh. */
int net_car_latency(int ai_index, float *latency, int *laggy) {
    int s = slot_of_ai(ai_index);
    if (latency) *latency = 0;
    if (laggy) *laggy = 0;
    if (g_role == NET_ROLE_NONE || s < 0 || g_slot[s].local) return 0;
    if (latency) *latency = g_slot[s].latency;
    if (laggy) *laggy = fabsf(g_slot[s].latency) > g_params.fade;
    return 1;
}

/* The seats of a car: its drivers (the participant, then the passengers riding it), this machine's seat in it counted
   from the driver at the wheel (-1 not in it), and this machine's role (3 a driver, 2 a passenger, 0 a spectator).
   ai_index -1: this machine's own car. */
int net_seating(int ai_index, int *count, int *own, int *role) {
    int s = ai_index < 0 ? own_slot() : slot_of_ai(ai_index), k;
    *count = 1;
    *own = -1;
    *role = g_role == NET_ROLE_HOST || g_own_slot >= 0 ? 3 : g_ride >= 0 ? 2 : 0;
    if (g_role == NET_ROLE_NONE || s < 0 || !g_slot[s].used) return 0;
    if (g_role == NET_ROLE_HOST) {
        int n = 0;
        for (k = 0; g_peer && k < NET_PEERS; k++) n += g_peer[k].on && g_peer[k].ride == s;
        *count = 1 + (n < 3 ? n : 3);
    } else {
        *count = 1 + (g_slot[s].co_n < 3 ? g_slot[s].co_n : 3);
    }
    if ((g_role == NET_ROLE_HOST && s == g_host_own) || s == g_own_slot) {
        *own = 0;
    } else if (g_ride == s) {
        char me[64], team[8], cls[8];
        apps_driver(me, sizeof(me), team, sizeof(team), cls, sizeof(cls));
        if (g_test_name[0]) str_copy(me, sizeof(me), g_test_name);
        for (k = 0; k < g_slot[s].co_n && k < 3; k++) {
            if (strcmp(g_slot[s].co_name[k], me) == 0) *own = 1 + k;
        }
    }
    return 1;
}

int net_slot_info(int slot, char *name, size_t ncap, char *veh, size_t vcap, int *role, int *ping) {
    const Slot *sl;
    int k;
    if (slot < 0 || slot >= NET_SLOTS || !g_slot[slot].used) return 0;
    sl = &g_slot[slot];
    if (name) str_copy(name, ncap, sl->name);
    if (veh) str_copy(veh, vcap, sl->veh);
    if (role) *role = sl->role;
    if (ping) {
        *ping = -1;
        if (g_role == NET_ROLE_HOST && g_peer) {
            for (k = 0; k < NET_PEERS; k++) {
                if (g_peer[k].on && g_peer[k].node == sl->node) *ping = (int)(g_peer[k].ping * 1000.0f + 0.5f);
            }
        } else if (g_role == NET_ROLE_CLIENT) {
            *ping = (int)(g_rtt * 1000.0f + 0.5f);
        }
    }
    return 1;
}

void vehicle_of(int s, NetVehicle *v) {
    const Slot *sl = &g_slot[s];
    memset(v, 0, sizeof(*v));
    v->slot = (uint8_t)s;
    v->role = sl->used ? (uint8_t)(sl->role | NET_VR_PRESENT) : 0;
    str_copy(v->name, sizeof(v->name), sl->name);
    str_copy(v->veh, sizeof(v->veh), sl->veh);
    str_copy(v->skin, sizeof(v->skin), sl->skin);
    v->nation = sl->nation;
    v->unique_id = sl->uid;
    memcpy(v->upgrade, sl->upgrade, 8);
    if (sl->ai >= 0) {
        int laps = 0;
        float best = 0;
        ai_timing(sl->ai, &laps, &best, 0, 0);
        v->laps = (uint16_t)(laps > 0 ? laps : 0);
        v->time_ms = best > 0 ? (uint32_t)(best * 1000.0f) : 0;
    } else if (sl->local && sl->used && race_active()) {
        /* The machine's own player car (the host's slot 0): its laps and best lap too, as every slot's record carries
           them (its laps word and time). */
        int laps = race_lap();
        float best = race_best_lap();
        v->laps = (uint16_t)(laps > 0 ? (laps < 9999 ? laps : 9999) : 0);
        v->time_ms = best > 0 ? (uint32_t)(best * 1000.0f) : 0;
    }
    {
        /* Its co-drivers: on the server the passengers riding it (three at most after its participant), on a client the
           server's. */
        int k;
        if (g_role == NET_ROLE_HOST) {
            for (k = 0; g_peer && k < NET_PEERS && v->co_n < 3; k++) {
                if (!g_peer[k].on || g_peer[k].ride != s) continue;
                str_copy(v->co_name[v->co_n], sizeof(v->co_name[0]), g_peer[k].name);
                v->co_uid[v->co_n++] = g_peer[k].uid;
            }
            /* (step 5's rest: the host who gave this car rides it, its co-driver) */
            if (!g_ded && g_host_own < 0 && g_ride == s && g_hp.name[0] && v->co_n < 3) {
                str_copy(v->co_name[v->co_n], sizeof(v->co_name[0]), g_hp.name);
                v->co_uid[v->co_n++] = g_hp.uid;
            }
        } else {
            for (k = 0; k < sl->co_n && k < 3; k++) {
                str_copy(v->co_name[k], sizeof(v->co_name[0]), sl->co_name[k]);
                v->co_uid[k] = sl->co_uid[k];
            }
            v->co_n = (uint8_t)(sl->co_n < 3 ? sl->co_n : 3);
        }
    }
    {
        /* The car's garage as this server searched it (spec_multijoueur 8.10). */
        int pit, spot;
        slot_garage(s, &pit, &spot);
        v->pit = (int8_t)(pit >= 0 && pit <= 51 && spot >= 0 && spot <= 2 ? pit : -1);
        v->spot = (int8_t)(v->pit >= 0 ? spot : -1);
    }
}

/* The slot whose car this machine shows as vehicle slot v (-1 none). On the machine that opened the server every slot is
   its vehicle slot (its player slot 0, a field car its own); on one that took a server over they differ. */
int slot_by_vslot(int v) {
    int s;
    if (v < 0) return -1;
    if (v < NET_SLOTS && g_slot[v].used && g_slot[v].vslot == v) return v;
    for (s = 0; s < NET_SLOTS; s++) {
        if (g_slot[s].used && g_slot[s].vslot == v) return s;
    }
    return -1;
}

/* A free slot for a new car of the server: its vehicle slot when that one is free (always, on the machine that opened
   the server), else the first free one; -1 none. The safety car's slot is never given. */
int slot_free_for(int v) {
    int s;
    if (v >= 0 && v < NET_SC_SLOT && !g_slot[v].used) return v;
    for (s = 1; s < NET_SC_SLOT; s++) {
        if (!g_slot[s].used) return s;
    }
    return -1;
}

/* The server's own cars: its player (slot 0) and every AI car it simulates (their vehicle slots). */
void host_slots(void) {
    int i, n = ai_count();
    char name[64], team[8], cls[8];
    if (g_host_own >= 0 && !g_slot[g_host_own].used) {
        slot_clear(0);
        g_slot[0].used = 1;
        g_slot[0].local = 1;
        g_slot[0].role = NET_VR_HOST;
        g_slot[0].vslot = 0;
        apps_driver(name, sizeof(name), team, sizeof(team), cls, sizeof(cls));
        str_copy(g_slot[0].name, sizeof(g_slot[0].name), g_test_name[0] ? g_test_name : name);
        str_copy(g_slot[0].veh, sizeof(g_slot[0].veh), apps_net_vehicle_file());
        {
            /* Its record's code is its ready message's (the game makes it on the host too, "Setting self as server
               node"): the owned car's installed levels or, with Fixed Upgrades, the class package's (spec_multijoueur
               9.4). */
            char pkg[48];
            int k = apps_net_ready_code(g_slot[0].upgrade, pkg, sizeof(pkg));
            net_say("net: the host's record: vehicle %s, upgrade code %02x%02x%02x%02x %02x%02x%02x%02x (%s%s%s)", g_slot[0].veh, g_slot[0].upgrade[0],
                g_slot[0].upgrade[1], g_slot[0].upgrade[2], g_slot[0].upgrade[3], g_slot[0].upgrade[4], g_slot[0].upgrade[5], g_slot[0].upgrade[6],
                g_slot[0].upgrade[7], k == 2 ? "Fixed Upgrades: the class package " : k == 1 ? "the installed levels" : "a car not owned",
                k == 2 ? pkg : "", "");
        }
    }
    for (i = 0; i < n; i++) {
        int s = ai_slot(i), v = s;
        if (s <= 0 || s >= NET_SLOTS || !ai_present(i) || ai_remote(i)) continue;
        if (slot_by_vslot(v) >= 0 || (s = slot_free_for(v)) < 0) continue;
        slot_clear(s);
        g_slot[s].used = 1;
        g_slot[s].local = 1;
        g_slot[s].role = NET_VR_AI;
        g_slot[s].ai = i;
        g_slot[s].vslot = v;
        ai_driver(i, name, sizeof(name), 0, 0, 0, 0);
        str_copy(g_slot[s].name, sizeof(g_slot[s].name), name);
        str_copy(g_slot[s].veh, sizeof(g_slot[s].veh), path_base(ai_vehicle_file(i)));
        ai_upgrade_code(i, g_slot[s].upgrade);
    }
}

/* ---- the server's information ---- */

void build_si(void) {
    int k, players = 0;
    NetServerInfo *s = &g_si;
    memset(s, 0, sizeof(*s));
    str_copy(s->name, sizeof(s->name), g_game_name);
    str_copy(s->rfm, sizeof(s->rfm), apps_net_rfm_file());
    str_copy(s->track, sizeof(s->track), path_base(apps_track_path()));
    {
        char *dot = strrchr(s->track, '.');
        if (dot) *dot = 0;
    }
    str_copy(s->build, sizeof(s->build), g_build);
    memcpy(s->identity, g_identity, 32);
    /* the session's port: the server's opened port (Port Start or one of the 9 after it), or the client's socket of a
       machine that took the server over (step 5) */
    s->game_port = g_game_port ? g_game_port : (uint16_t)net_option("Port Start", 34397);
    s->session = (uint8_t)(race_active() ? race_session_kind() : 0);
    for (k = 0; k < NET_SLOTS; k++) players += g_slot[k].used && !(g_slot[k].role & NET_VR_AI);
    s->max_players = (uint8_t)net_option("Max MP Players", 16);
    s->players = (uint8_t)(players < s->max_players ? players : s->max_players);
    {
        /* The weekend as the server's race.c made it (its sessions, lengths and lap limits), the race's laps and minutes
           among them; the current values of its rules (in game mode 5 the profile's MULTI ones, settings_multi). */
        int kind[NET_SESSIONS], laps[NET_SESSIONS], n;
        float secs[NET_SESSIONS];
        n = race_active() ? race_session_table(kind, secs, laps, NET_SESSIONS) : 0;
        for (k = 0; k < n; k++) {
            s->ses_kind[k] = (uint8_t)(kind[k] < 0 ? 0 : kind[k] > 7 ? 7 : kind[k]);
            s->ses_ms[k] = secs[k] > 0 ? (uint32_t)fminf(1440.0f * 60000.0f, secs[k] * 1000.0f + 0.5f) : 0;
            s->ses_laps[k] = (uint16_t)(laps[k] < 0 ? 0 : laps[k] > 1500 ? 1500 : laps[k]);
            if (kind[k] == 7) {
                s->race_laps = s->ses_laps[k];
                s->race_minutes = (uint16_t)fminf(1440.0f, secs[k] / 60.0f + 0.5f);
            }
        }
        if (n <= 0) {
            n = 1;
            s->ses_kind[0] = 7;
        }
        s->ses_n = (uint8_t)n;
        s->serial = (uint16_t)(race_active() ? race_session_serial(0) : 0);
    }
    for (k = 0; k < NET_RULES; k++) s->rule[k] = fminf(1.0e6f, fmaxf(-1.0e6f, settings_value(k_rule_key[k], 0)));
    s->rule_n = NET_RULES;
    s->start_type = (uint8_t)fminf(4, fmaxf(0, settings_value("Formation Lap", 3)));
    s->time_scale = (uint8_t)fminf(60, fmaxf(0, settings_value("RaceTimeScale", 1)));
    s->start_minute = (uint16_t)fminf(1439, fmaxf(0, settings_value("RaceStartingTime", 840)));
    s->flag_rules = (uint8_t)fminf(2, fmaxf(0, settings_value("Flag Rules", 2)));
    s->damage = (uint8_t)fminf(200, fmaxf(0, settings_value("Damage Multiplier", 50)));
    s->fuel_mult = (uint8_t)fminf(7, fmaxf(0, settings_value("Fuel Consumption Multiplier", 1)));
    s->tyre_mult = (uint8_t)fminf(7, fmaxf(0, settings_value("Tire Wear Multiplier", 1)));
    s->mech_fail = (uint8_t)fminf(2, fmaxf(0, settings_value("Failure Rate", 2)));
    s->fixed_upgrades = (uint8_t)(settings_value("Fixed Upgrades", 0) > 0.5f);
    s->fixed_setups = (uint8_t)(settings_value("Fixed Setups", 0) > 0.5f);
    s->parc_ferme = (uint8_t)(settings_value("ParcFerme", 0) > 0.5f);
    s->ai_strength = (uint8_t)fminf(120, fmaxf(0, settings_value("AI Driver Strength", 90)));
    for (k = 0; k < NET_AIDS; k++) s->aids[k] = (uint8_t)net_option(k_aid_key[k], 0);
    s->forced_view = (uint8_t)net_option("Forced Driving View", 0);
    s->fade_ms = (uint16_t)(net_option("Collision Fade Thresh", 0.7f) * 1000.0f + 0.5f);
    s->hz = (uint16_t)(own_hz() + 0.5f);
    if (net_option("Must Be Stopped", 1) > 0.5f) s->bits |= NET_SI_MUST_STOP;
    if (net_option("Allow Spectators", 1) > 0.5f) s->bits |= NET_SI_SPECTATORS;
    if (net_option("Allow Passengers", 1) > 0.5f) s->bits |= NET_SI_PASSENGERS;
    if (net_option("Allow Hotswaps", 0) > 0.5f) s->bits |= NET_SI_HOTSWAPS;
    if (net_option("Allow Spectator Chat", 1) > 0.5f) s->bits |= NET_SI_SPEC_CHAT;
    if (net_option("Allow Passenger Chat", 1) > 0.5f) s->bits |= NET_SI_PASS_CHAT;
    if (net_option("Allow AI Toggle", 0) > 0.5f) s->bits |= NET_SI_AI_TOGGLE;
    if (net_option("Driver Swap Setups", 1) > 0.5f) s->bits |= NET_SI_SWAP_SETUPS;
    if (g_pw_on) s->bits |= NET_SI_PASSWORD;
    /* step 5: a dedicated server (spec_multijoueur 5.2: the dedicated bit, +108 bit 0; the clients' /vote goes to it) */
    if (g_ded) s->bits |= NET_SI_DEDICATED;
    if (net_downloads_served()) s->bits |= NET_SI_AUTODOWNLOADS;
    if (net_option("Closed MP Qualify Sessions", 0) > 0.5f && s->session == 5) s->bits |= NET_SI_CLOSED;
    {
        int acc = (int)port_value(PORT_ACCEPT_PLATFORMS);
        if (acc & 1) s->bits |= NET_SI_ACCEPT_PC;
        if (acc & 2) s->bits |= NET_SI_ACCEPT_VITA;
        if (acc & 4) s->bits |= NET_SI_ACCEPT_ANDROID;
    }
    if (used_on()) s->bits |= NET_SI_USED_CARS;
    s->public_port = g_public_port;
    s->public_port6 = g_public_port6;
    /* protocol 26: the AI as this server runs it (the session's choice; never on a machine that cannot, the Vita) */
    s->ai_physics = (uint8_t)(race_net_ai() && phys_full_possible());
    /* protocol 27: the session's pit crews (forced or not) and this server's crew packs */
    crews_si(s);
    memcpy(s->sid, g_sid, 8);
    {
        /* protocol 12: this host's public key (the players who join remember it by it) */
        const uint8_t *key = netmet_player_key();
        if (key) memcpy(s->key, key, 32);
    }
    {
        /* how the Internet reaches it: its hosting test's outcome (reachable: the router's opened ports or as it is; not
           reachable: a rendezvous) */
        NetGateResult gr;
        netgate_result(&gr);
        s->way = g_reach == 2 ? (gr.state == NETGATE_OPEN ? NET_WAY_ROUTER : NET_WAY_OPEN) : g_reach == 3 ? NET_WAY_CLOSED : NET_WAY_UNKNOWN;
        s->way6 = g_reach6 == 2 ? (gr.state6 == NETGATE_OPEN ? NET_WAY_ROUTER : NET_WAY_OPEN) : g_reach6 == 3 ? NET_WAY_CLOSED : NET_WAY_UNKNOWN;
    }
}

/* ---- the server ---- */

Peer *peer_by_addr(const PlatAddr *a) {
    int k;
    for (k = 0; g_peer && k < NET_PEERS; k++) {
        if (g_peer[k].on && addr_eq(&g_peer[k].addr, a)) return &g_peer[k];
    }
    return 0;
}

Peer *peer_by_slot(int s) {
    int k;
    for (k = 0; g_peer && k < NET_PEERS; k++) {
        if (g_peer[k].on && g_peer[k].slot == s && s >= 0) return &g_peer[k];
    }
    return 0;
}

int peers_on(void) {
    int k, n = 0;
    for (k = 0; g_peer && k < NET_PEERS; k++) n += g_peer[k].on;
    return n;
}

void cookie_of(const PlatAddr *a, const uint8_t nonce[16], long bucket, uint8_t out[16]) {
    uint8_t m[1 + 16 + 2 + 16 + 8 + 1];
    int k;
    memset(m, 0, sizeof(m));
    m[0] = a->v6;
    memcpy(m + 1, a->ip, (size_t)na_len(a));
    m[17] = (uint8_t)a->port, m[18] = (uint8_t)(a->port >> 8);
    memcpy(m + 19, nonce, 16);
    for (k = 0; k < 8; k++) m[35 + k] = (uint8_t)((uint64_t)(int64_t)bucket >> (8 * k));
    for (k = 0; k < 2; k++) {
        uint64_t h;
        int b;
        m[43] = (uint8_t)k;
        h = net_siphash(g_secret, m, sizeof(m));
        for (b = 0; b < 8; b++) out[8 * k + b] = (uint8_t)(h >> (8 * b));
    }
}

/* The server's key pair for a join: its secret made from its own key, the cookie (the address, the client's nonce and the
   time bucket) and the client's public key, so that the JOIN finds it again with nothing kept (netauth.h). */
void join_keys(const uint8_t cookie[16], const uint8_t client_pub[NETAUTH_KEY], uint8_t secret[NETAUTH_KEY], uint8_t pub[NETAUTH_KEY]) {
    uint8_t m[16 + NETAUTH_KEY];
    memcpy(m, cookie, 16);
    memcpy(m + 16, client_pub, NETAUTH_KEY);
    netauth_derive(g_kx_key, m, sizeof(m), secret);
    netauth_keypair(secret, pub);
}

/* The failures of an address (its IP: another port is the same machine). */
static int pwfail_slot(const PlatAddr *a, int make) {
    int k, old = 0;
    for (k = 0; k < PWFAIL_MAX; k++) {
        if (g_pwfail[k].fails > 0 && na_host_eq(&g_pwfail[k].host, a)) return k;
        if (g_pwfail[k].last < g_pwfail[old].last) old = k;
    }
    if (!make) return -1;
    memset(&g_pwfail[old], 0, sizeof(g_pwfail[old]));
    g_pwfail[old].host = *a;
    return old;
}

double pw_wait_left(const PlatAddr *a, double now) {
    int k = pwfail_slot(a, 0);
    if (k < 0) return 0;
    /* An hour without a try forgets the failures. */
    if (now - g_pwfail[k].last > 3600.0 && now >= g_pwfail[k].until) {
        g_pwfail[k].fails = 0;
        return 0;
    }
    return now < g_pwfail[k].until ? g_pwfail[k].until - now : 0;
}

void pw_failed(const PlatAddr *a, double now) {
    int k = pwfail_slot(a, 1);
    char t[64];
    g_pwfail[k].fails++;
    g_pwfail[k].last = now;
    addr_text(a, t, sizeof(t));
    if (g_pwfail[k].fails >= 3) {
        double wait = 10.0;
        int i;
        for (i = 3; i < g_pwfail[k].fails && wait < 900.0; i++) wait *= 2.0;
        if (wait > 900.0) wait = 900.0;
        g_pwfail[k].until = now + wait;
        net_say("net: %d bad passwords from %s: its next join waits %.0f s", g_pwfail[k].fails, t, wait);
    } else {
        net_say("net: a bad password from %s (%d)", t, g_pwfail[k].fails);
    }
}

void pw_ok(const PlatAddr *a) {
    int k = pwfail_slot(a, 0);
    if (k >= 0) g_pwfail[k].fails = 0, g_pwfail[k].until = 0;
}

/* The client's sealed proof for the server's CHALLENGE: the password's key (Argon2id with the server's salt), its HMAC
   of the cookie, the nonces and both keys, sealed under the channel's key. Without a password typed, zeros (the server
   then refuses: "Bad password."). */
void client_proof(const NetChallenge *c) {
    uint8_t key[NETAUTH_KEY], pkey[NETAUTH_KEY], proof[NETAUTH_PROOF], ad[32];
    memset(g_box_nonce, 0, sizeof(g_box_nonce));
    memset(g_box_mac, 0, sizeof(g_box_mac));
    memset(g_box, 0, sizeof(g_box));
    g_box_made = 1;
    if (g_ret_pw.on && thread_now_s() > g_ret_pw.until) {
        netauth_wipe(&g_ret_pw, sizeof(g_ret_pw));
        g_ret_pw.on = 0;
    }
    if ((c->flags & NET_CH_PASSWORD) && !g_password[0] && g_ret_pw.on && memcmp(c->salt, g_ret_pw.salt, NETAUTH_SALT) == 0) {
        /* step 5's rest: the join again of the first server, proved with its password's key (no password typed) */
        memcpy(pkey, g_ret_pw.key, NETAUTH_KEY);
        net_say("net: the first server's password proved with its key, kept since this machine left it");
    } else if (!(c->flags & NET_CH_PASSWORD) || !g_password[0]) {
        if (c->flags & NET_CH_PASSWORD) net_say("net: the server asks a password and none was typed");
        return;
    } else {
        uint64_t t0 = thread_now_us();
        if (!netauth_password_key(g_password, c->salt, pkey)) {
            net_say("net: the password's key could not be made (no memory)");
            return;
        }
        net_say("net: the password's key made (Argon2id, %d KiB, %d passes, %.0f ms); the password sealed in the join, never sent",
            NETAUTH_ARGON_KIB, NETAUTH_ARGON_PASSES, (double)(thread_now_us() - t0) / 1000.0);
    }
    if (!netauth_channel(g_c_secret, c->pub, g_c_pub, c->pub, g_nonce, c->cookie, key)) {
        net_say("net: the server's key is not valid");
        netauth_wipe(pkey, sizeof(pkey));
        return;
    }
    if (port_on(PORT_MP_USED_CARS)) {
        g_upw.on = 1;
        memcpy(g_upw.salt, c->salt, NETAUTH_SALT);
        memcpy(g_upw.key, pkey, NETAUTH_KEY);
    }
    netauth_proof(pkey, c->cookie, g_nonce, g_c_pub, c->pub, proof);
    memcpy(ad, c->cookie, 16);
    memcpy(ad + 16, g_nonce, 16);
    plat_random(g_box_nonce, sizeof(g_box_nonce));
    netauth_seal(key, g_box_nonce, ad, proof, g_box_mac, g_box);
    netauth_wipe(pkey, sizeof(pkey));
    netauth_wipe(key, sizeof(key));
    netauth_wipe(proof, sizeof(proof));
}

void refuse(const PlatAddr *to, int reason, const char *text) {
    NetRefuse r;
    uint8_t pl[NET_PAYLOAD];
    char a[64];
    r.reason = (uint8_t)reason;
    str_copy(r.text, sizeof(r.text), text);
    send_bare(g_sock, to, NET_REFUSE, pl, net_write_refuse(pl, NET_PAYLOAD, &r));
    addr_text(to, a, sizeof(a));
    net_say("net: join from %s refused: %s", a, text);
}

/* The ban list (spec_multijoueur 5.3, 13.6): UserData's bans.txt, "address unique-id name" a line; a joiner scores the
   matching dotted parts of the address (up to 4), +2 the same name, +2 the same profile number; 4 or more refuses
   him. */
int banned(const PlatAddr *a, const char *name, uint16_t uid) {
    char path[PATH_CAP], *text, *line;
    int fd, n, hit = 0;
    snprintf(path, sizeof(path), "%s/UserData/bans.txt", plat_own_root(apps_root()));
    fd = plat_open(path, PLAT_O_READ);
    if (fd < 0) return 0;
    text = xmalloc(65537);
    n = plat_read(fd, text, 65536);
    plat_close(fd);
    text[n > 0 ? n : 0] = 0;
    for (line = text; line && *line && !hit;) {
        char *e = strchr(line, '\n'), ip[64], bname[64];
        int id = 0, score = 0, part = 0, got;
        if (e) *e = 0;
        bname[0] = 0;
        got = sscanf(line, "%63s %d %63[^\r\n]", ip, &id, bname);
        if (got >= 2) {
            unsigned d[4] = {0, 0, 0, 0};
            PlatAddr b6;
            if (!a->v6 && sscanf(ip, "%u.%u.%u.%u", &d[0], &d[1], &d[2], &d[3]) == 4) {
                while (part < 4 && d[part] == a->ip[part]) part++;
            } else if (a->v6 && na_host_parse(ip, &b6) && na_host_eq(&b6, a)) {
                /* (an IPv6 address: the whole of it, the game's file having only IPv4's numbers) */
                part = 4;
            }
            score = part + (got >= 3 && strcasecmp(bname, name) == 0 ? 2 : 0) + ((int16_t)uid == id ? 2 : 0);
            hit = score >= 4;
        }
        line = e ? e + 1 : 0;
    }
    free(text);
    return hit;
}

/* ---- the downloads' channel (netdl.h): FILES messages on the session's reliable layer ---- */

void dl_log(const char *line) {
    net_say("%s", line);
}

int dl_send(int peer, const uint8_t *pl, int n) {
    if (g_role == NET_ROLE_CLIENT) return peer == -1 && g_srv.token && send_rel(&g_srv, NET_FILES, pl, n);
    if (!g_peer || peer < 0 || peer >= NET_PEERS || !g_peer[peer].on) return 0;
    return send_rel(&g_peer[peer], NET_FILES, pl, n);
}

/* A bare datagram of the downloads' flow (netflow.h: NET_FDATA to a client, NET_FACK to the server): the connection's
   token, none of the reliable layer's numbers (its window and acknowledgements are the flow's own). 1 the socket took
   it. */
int dl_raw(int peer, int type, const uint8_t *pl, int n) {
    uint8_t dg[NET_MTU];
    NetHeader h;
    Peer *p;
    if (n < 0 || n > NET_PAYLOAD) return 0;
    if (g_role == NET_ROLE_CLIENT) {
        if (peer != -1 || !g_srv.token) return 0;
        p = &g_srv;
    } else {
        if (!g_peer || peer < 0 || peer >= NET_PEERS || !g_peer[peer].on) return 0;
        p = &g_peer[peer];
    }
    memset(&h, 0, sizeof(h));
    h.version = NET_PROTOCOL;
    h.type = (uint8_t)type;
    h.token = p->token;
    h.len = (uint16_t)n;
    net_header_write(dg, &h);
    if (n > 0) memcpy(dg + NET_HEADER, pl, (size_t)n);
    if (g_sock < 0 || nat_wrap_send(g_sock, &p->addr, dg, NET_HEADER + n) <= 0) return 0;
    /* (the server's segments are sent by netdl's sender thread: the counts added atomically) */
    __atomic_add_fetch(&g_fl_out, 1, __ATOMIC_RELAXED);
    __atomic_add_fetch(&g_fl_bytes_out, (uint64_t)(NET_HEADER + n), __ATOMIC_RELAXED);
    return 1;
}

int dl_room(int peer) {
    if (!g_peer || peer < 0 || peer >= NET_PEERS || !g_peer[peer].on) return 0;
    return NET_REL_WINDOW - netrel_pending(&g_peer[peer].conn);
}

/* What this machine has of an item of the server's (the track by its GDB, a car by its VEH: the catalogue's). */
int dl_known(int kind, const char *name) {
    if (kind == NET_DL_TRACK) return apps_net_track_known(name);
    if (kind == NET_DL_VEHICLE) return apps_net_vehicle_known(name);
    return 0;
}

/* The server's items: its series, its track, the field's cars (its own, its AI, its clients'), offered to each joiner. */
void dl_items_update(void) {
    char paths[NET_SLOTS][PATH_CAP];
    const char *pp[NET_SLOTS];
    const Rfm *rfm = apps_rfm();
    int s, n = 0;
    if (g_role != NET_ROLE_HOST) return;
    for (s = 0; s < NET_SLOTS; s++) {
        if (!g_slot[s].used || (g_slot[s].role & NET_VR_SPECTATOR)) continue;
        if (s == 0 && g_slot[s].local) str_copy(paths[n], sizeof(paths[n]), apps_vehicle_path());
        else if (!apps_net_vehicle_path(g_slot[s].veh, paths[n], sizeof(paths[n]))) continue;
        pp[n] = paths[n];
        n++;
    }
    netdl_host_items(rfm ? rfm->path : "", apps_track_path(), pp, n);
}

void host_hello(const PlatAddr *from, const uint8_t *p, int n) {
    NetHello h;
    NetChallenge c;
    uint8_t pl[NET_PAYLOAD];
    if (!net_read_hello(p, n, &h)) {
        refused(__func__);
        return;
    }
    if (memcmp(h.identity, g_identity, 32) != 0) {
        refuse(from, NET_REFUSE_VERSION, "Incompatible game versions.");
        return;
    }
    memset(&c, 0, sizeof(c));
    memcpy(c.nonce, h.nonce, 16);
    cookie_of(from, h.nonce, (long)(thread_now_s() / 10.0), c.cookie);
    {
        /* The server's key for this join (made again from the cookie at the JOIN), its salt and whether it asks a
           password (netauth.h). */
        uint8_t secret[NETAUTH_KEY];
        join_keys(c.cookie, h.pub, secret, c.pub);
        netauth_wipe(secret, sizeof(secret));
    }
    if (g_pw_on) {
        memcpy(c.salt, g_pw_salt, NETAUTH_SALT);
        c.flags = NET_CH_PASSWORD;
    }
    send_bare(g_sock, from, NET_CHALLENGE, pl, net_write_challenge(pl, NET_PAYLOAD, &c));
}

void send_session(Peer *pe) {
    NetSession s;
    uint8_t pl[NET_PAYLOAD];
    memset(&s, 0, sizeof(s));
    build_si();
    s.token = pe->token;
    s.node = (uint8_t)pe->node;
    s.clock = race_clock();
    s.si = g_si;
    memcpy(s.skey, g_sess_pk, 32);
    if (!bytes_all_zero(pe->chan, NETAUTH_KEY)) {
        /* step 5: its reconnection secret, sealed under the join's channel key (the additional data: the cookie and its
           nonce); only its machine can open it */
        uint8_t ad[32], plain[32];
        memcpy(ad, pe->cookie, 16);
        memcpy(ad + 16, pe->join_nonce, 16);
        memset(plain, 0, sizeof(plain));
        memcpy(plain, pe->secret, 16);
        plat_random(s.box_nonce, sizeof(s.box_nonce));
        netauth_lock(pe->chan, s.box_nonce, ad, sizeof(ad), plain, sizeof(plain), s.box_mac, s.box);
        netauth_wipe(plain, sizeof(plain));
    }
    s.hold = (uint16_t)(g_hold_s <= 0 ? 0 : g_hold_s >= 3600 ? 3600 : (int)(g_hold_s + 0.5f));
    intro_tell(&s);
    send_rel(pe, NET_SESSION, pl, net_write_session(pl, NET_PAYLOAD, &s));
}

/* ---- opening and closing ---- */

static void common_open(void) {
    int i;
    g_game_port = 0;
    identity_make();
    for (i = 0; i < NET_SLOTS; i++) slot_clear(i);
    g_own_slot = -1;
    memset(&g_bind, 0, sizeof(g_bind));
    if (g_loop_only) na_set_loopback(&g_bind, 0);
    g_params.extrapolation_time = net_option("Extrapolation Time", 2);
    g_params.position_spring = net_option("Position Spring", 16);
    g_params.position_max = 512;
    g_params.orientation_spring = net_option("Orientation Spring", 28);
    g_params.orientation_max = 512;
    g_params.damping = net_option("Damping Multiplier", 1);
    g_params.fade = net_option("Collision Fade Thresh", 0.7f);
    g_params.path_prediction = net_option("Path Prediction", 1);
    g_params.path = slot_path;
    g_params.path_ctx = 0;
    ai_set_remote_source(remote_pose, net_take_cross);
    ai_set_remote_kick(remote_kick);
    ai_set_sc_cross_hook(sc_cross);
    g_cars_sent = g_cars_recv = g_dropped = g_refused_pk = 0;
    g_stats_t = thread_now_s();
    g_xout_n = 0;
}

/* The rules page's RaceCast rank (spec_multijoueur 3.4, 16), said once at the server's opening: the game asks its
   RaceCast plugin for a joiner's ranking of that type and lets every driver join without the plugin; the port has no
   RaceCast, the closed service, so no join is refused for it. */
static void host_rank_rule(void) {
    static const char *const k_type[4] = {"None", "Overall", "Series", "Vehicle"};
    int type = (int)net_option("RC Rank Type", 0);
    double lo = net_option("RC Rank Minimum", 0), hi = net_option("RC Rank Maximum", 1);
    net_say("net: RC Rank Type %d (%s), RC Rank Minimum %.2f, RC Rank Maximum %.2f: no RaceCast ranking here, every "
            "driver may join", type, k_type[type & 3], lo, hi);
}

int net_host_start(void) {
    int port = (int)net_option("Port Start", 34397), qport = (int)net_option("Query Port Start", 34297), k;
    if (!plat_net_available()) {
        net_say("net: no network on this machine");
        return 0;
    }
    net_close(0);
    g_lost_t = 0;
    common_open();
    for (k = 0; k < 10 && g_sock < 0; k++) {
        g_sock = open_sock(port + k, 0);
        if (g_sock >= 0) port += k;
    }
    for (k = 0; k < 10 && g_qsock < 0; k++) {
        g_qsock = open_sock(qport + k, 0);
        if (g_qsock >= 0) qport += k;
    }
    if (g_sock < 0) {
        net_say("net: the server's port %d (and the 9 after it) cannot be opened", (int)net_option("Port Start",
            34397));
        net_close(0);
        return 0;
    }
    opt_set("Port Start", (float)port);
    g_peer = xmalloc(sizeof(Peer) * NET_PEERS);
    memset(g_peer, 0, sizeof(Peer) * NET_PEERS);
    plat_random(g_secret, sizeof(g_secret));
    plat_random(g_kx_key, sizeof(g_kx_key));
    do plat_random(g_sid, sizeof(g_sid));
    while (!sid_set(g_sid));
    memset(g_pwfail, 0, sizeof(g_pwfail));
    g_pw_on = 0;
    if (g_join_password[0]) {
        /* The join password's Argon2id key with a salt of this opening; the clear password is not kept (netauth.h). */
        uint64_t t0 = thread_now_us();
        plat_random(g_pw_salt, sizeof(g_pw_salt));
        if (!netauth_password_key(g_join_password, g_pw_salt, g_pw_key)) {
            net_say("net: the join password's key could not be made (no memory): the server is not opened");
            net_close(0);
            return 0;
        }
        g_pw_on = 1;
        net_say("net: the join password's key made (Argon2id, %d KiB, %d passes, %.0f ms); the password itself is not kept", NETAUTH_ARGON_KIB,
            NETAUTH_ARGON_PASSES, (double)(thread_now_us() - t0) / 1000.0);
    }
    netauth_wipe(g_join_password, sizeof(g_join_password));
    g_next_node = 1;
    g_role = NET_ROLE_HOST;
    g_host_own = g_ded ? -1 : 0;
    /* step 5: the hold of a departed driver's car (~MP Car Hold, /carhold) and the host's own way back to his car */
    g_hold_s = port_value(PORT_MP_CAR_HOLD);
    if (!(g_hold_s >= 0)) g_hold_s = 0;
    if (g_hold_s > 3600) g_hold_s = 3600;
    akeys_load();
    plat_random(g_own_secret, sizeof(g_own_secret));
    {
        /* step 5: the session's key (names the backup; its private half stays here) */
        uint8_t seed[32];
        plat_random(seed, sizeof(seed));
        netauth_sign_keypair(seed, g_sess_sk, g_sess_pk);
        netauth_wipe(seed, sizeof(seed));
    }
    race_net_mode(1);
    /* The session's AI: this server's ~AI Player Physics at its opening, for every machine of the session; a server
       taken over goes on with the session's (docs/MULTIPLAYER.md, "The AI the server chooses"). */
    race_net_ai_set(phys_full_wanted());
    net_say("net: the session's AI: %s (this server's ~AI Player Physics)",
            race_net_ai() ? "on the player's physics" : "the original game's");
    /* The session's pit crews: this server's ~MP Force Pit Crews, and its crew packs, which its joiners must have
       (docs/MULTIPLAYER.md, "The pit crews online"). */
    crews_host_start();
    /* The results' network fields (spec_menus_seance_options 3): the server's name and message of the day. */
    results_network(g_game_name, g_motd);
    host_slots();
    build_si();
    g_si.session = (uint8_t)race_session_kind();
    /* The session's files for its joiners (netdl.h; Enable Autodownloads or ~Mod Downloads, sent in the server's
       information). */
    netdl_host_open(apps_root(), net_downloads_served(), dl_send, dl_room, dl_raw, dl_log);
    dl_items_update();
    /* The host applies its own information as a client does: its aids capped by its allowed levels, its Must Be Stopped
       and Forced Driving View (spec_multijoueur 8.7). */
    cap_aids();
    race_net_rules((g_si.bits & NET_SI_MUST_STOP) != 0, g_si.forced_view);
    host_rank_rule();
    g_host_serial = net_session_serial();
    g_ctl_ok = 0;
    follow_reset();
    g_grid_edited = 0;
    g_grid_sent.count = g_stand_sent.count = 0;
    /* The Internet list (~Internet List): this server announced to the list server at each frame (announce_frame); the
       router asked to forward the two ports (~Router Port, the creation page's box), then the hosting test. */
    if (g_qsock >= 0 && port_on(PORT_INTERNET_LIST)) {
        internet_start();
        listclient_moved(LC_QUERY);
        listclient_moved(LC_SESSION);
        g_gate_asked = g_gate_done = 0;
        if (port_on(PORT_ROUTER_PORT)) {
            unsigned short ports[2] = {(unsigned short)port, (unsigned short)qport};
            netgate_open(ports, g_test_gateway, v6_on(), g_test_gateway6, gate_log, thread_now_s());
            g_gate_asked = 1;
        } else {
            net_say("router: not asked (the creation page's box, ~Router Port, is off): forward UDP %d and %d to this machine by hand", port, qport);
            reach_start(0);
        }
    }
    net_say("net: server \"%s\" open on %s:%d (query %d), %s, identity %02x%02x%02x%02x..., track %s, series %s, %d car(s) of its own", g_game_name,
        g_loop_only ? "127.0.0.1" : "0.0.0.0", port, g_qsock >= 0 ? qport : -1, g_build, g_identity[0], g_identity[1], g_identity[2], g_identity[3],
        g_si.track, g_si.rfm, (g_ded ? 0 : 1) + ai_count());
    return 1;
}

/* A name or an address (the join's, a favourite's, one typed in Add server) made an address: a test run resolves no name
   (no request to a name server leaves the machine) and takes the loopback's addresses only. */
int resolve_host(const char *host, PlatAddr *a) {
    if (g_loop_only) {
        memset(a, 0, sizeof(*a));
        if (!na_host_parse(host, a) || !na_loopback(a)) {
            net_say("net: a test run: \"%s\" not resolved (the loopback's addresses only, no name server asked)", host);
            return 0;
        }
        return 1;
    }
    memset(a, 0, sizeof(*a));
    if (na_host_parse(host, a)) return 1;
    return plat_net_resolve(host, a);
}

/* "host", "host:port", "[IPv6]" or "[IPv6]:port", or an IPv6 address alone (more than one ':'): the host into host, the
   port (0 none). */
int split_host(const char *address, char *host, size_t cap, int *port) {
    const char *s = address ? address : "", *c;
    *port = 0;
    if (s[0] == '[') {
        c = strchr(s, ']');
        if (!c || (size_t)(c - s - 1) >= cap) return 0;
        memcpy(host, s + 1, (size_t)(c - s - 1));
        host[c - s - 1] = 0;
        if (c[1] == ':') *port = atoi(c + 2);
        return 1;
    }
    str_copy(host, cap, s);
    c = strchr(host, ':');
    if (c && strchr(c + 1, ':')) return 1; /* an IPv6 address alone */
    if (c) {
        *port = atoi(c + 1);
        host[c - host] = 0;
    }
    return 1;
}

int net_join_start(const char *address) {
    char host[96];
    int port = 0;
    if (!plat_net_available()) {
        str_copy(g_join_why, sizeof(g_join_why), "No network on this machine.");
        g_join_state = NET_JOIN_FAILED;
        return 0;
    }
    net_close(0);
    g_lost_t = 0;
    g_join_n++;
    common_open();
    split_host(address, host, sizeof(host), &port);
    if (port <= 0) port = (int)net_option("Port Start", 34397);
    memset(&g_srv, 0, sizeof(g_srv));
    if (!resolve_host(host, &g_srv.addr)) {
        snprintf(g_join_why, sizeof(g_join_why), port_tr("Cannot find \"%.60s\"."), host);
        g_join_state = NET_JOIN_FAILED;
        return 0;
    }
    g_srv.addr.port = (unsigned short)port;
    /* (the port of the last session with this server, for a driver who comes back: its router may still let him in) */
    port = rdv_last_port(&g_srv.addr);
    if (port) g_sock = open_sock(port, 0);
    if (g_sock < 0) g_sock = open_sock(0, 0);
    g_join_click_t = thread_now_s();
    g_join_way = LW_DIRECT;
    if (g_sock >= 0) rdv_join_begin(&g_srv.addr);
    if (g_sock < 0) {
        str_copy(g_join_why, sizeof(g_join_why), "The network cannot be opened.");
        g_join_state = NET_JOIN_FAILED;
        return 0;
    }
    plat_random(g_nonce, sizeof(g_nonce));
    plat_random(g_c_secret, sizeof(g_c_secret));
    netauth_keypair(g_c_secret, g_c_pub);
    memset(g_cookie, 0, sizeof(g_cookie));
    g_box_made = 0;
    g_join_state = NET_JOIN_TRYING;
    g_join_why[0] = 0;
    g_join_t0 = thread_now_s();
    g_hello_t = 0;
    g_joined_sent = g_ready_sent = 0;
    g_synced = 0;
    g_pending_shift = 0;
    g_rtt = g_rtt_best = 0;
    g_clk_rtt = 0;
    memset(&g_own_rate, 0, sizeof(g_own_rate));
    g_role = NET_ROLE_CLIENT;
    netrel_init(&g_srv.conn, thread_now_s());
    /* this machine's crew packs, which the server compares at the JOIN (net_crews.c) */
    crews_join_start();
    {
        char a[64];
        addr_text(&g_srv.addr, a, sizeof(a));
        net_say("net: Sending Join Request to \"%s\"", a);
    }
    return 1;
}

void net_join_password(const char *password) {
    str_copy(g_password, sizeof(g_password), password ? password : "");
}

int net_join_state(char *why, size_t cap) {
    if (why && cap) str_copy(why, cap, g_join_why);
    return g_join_state;
}

void net_join_why(const char *why) {
    str_copy(g_join_why, sizeof(g_join_why), why ? why : "");
}

void net_close(const char *why) {
    int k, was = g_role;
    uint8_t pl[NET_PAYLOAD];
    NetBye b;
    memset(&b, 0, sizeof(b));
    if (why) str_copy(b.text, sizeof(b.text), why);
    if (g_role == NET_ROLE_HOST && g_peer) {
        /* step 5: a host who leaves on purpose passes the server to its backup (~Host Migration), its other clients told
           to wait for it (BYE 6); "/close" or the choice off: the game's, the server closed for everyone */
        int back = g_ret_bye, next = g_bye_next, moves = why && !next && !back && mg_handover();
        b.reason = back ? 8 : next ? 7 : moves ? 6 : 2;
        if (back) {
            /* step 5's rest: the first server goes on; this server's clients follow this machine there */
            b.v6 = g_ret_to.v6;
            memcpy(b.ip, g_ret_to.ip, 16);
            b.port = g_ret_to.port;
        }
        g_bye_next = g_ret_bye = 0;
        for (k = 0; k < NET_PEERS; k++) {
            if (!g_peer[k].on || (moves && k == g_mg_peer)) continue;
            send_msg(&g_peer[k], NET_BYE, pl, net_write_bye(pl, NET_PAYLOAD, &b));
        }
    } else if (g_role == NET_ROLE_CLIENT && g_srv.token) {
        b.reason = 0;
        send_msg(&g_srv, NET_BYE, pl, net_write_bye(pl, NET_PAYLOAD, &b));
    }
    if (g_role != NET_ROLE_NONE && why) net_say("net: session closed: %s", why);
    if (g_role == NET_ROLE_HOST) {
        nc_session("the server closed", 1);
        /* the list server told that it closes, its router's ports given back */
        announce_over(thread_now_s());
        netgate_close(thread_now_s());
    }
    reach_over();
    introductions_over();
    rdv_reset();
    g_gate_asked = g_gate_done = 0;
    g_public_port = g_public_port6 = 0;
    listclient_moved(LC_SESSION);
    if (g_qsock >= 0) listclient_moved(LC_QUERY);
    netdl_host_close();
    netdl_client_stop();
    if (g_sock >= 0) plat_udp_close(g_sock);
    if (g_qsock >= 0) plat_udp_close(g_qsock);
    g_sock = g_qsock = -1;
    for (k = 0; g_peer && k < NET_PEERS; k++) free(g_peer[k].svm);
    free(g_peer);
    g_peer = 0;
    g_svm_crx.on = 0;
    /* the server's fixed setup and the garage's hold go with the session (the game forgets the message) */
    garage_fixed_hold(0);
    garage_net_fixed(0);
    /* Keep Received Setups 1 ("until the next track"): the received setups go with the session. */
    if (g_role != NET_ROLE_NONE && (int)settings_value("Keep Received Setups", 1) == 1) {
        int gone = garage_received_clear();
        if (gone) net_say("net: setup: %d received setup(s) removed (Keep Received Setups 1)", gone);
    }
    if (g_role != NET_ROLE_NONE) {
        ai_set_remote_source(0, 0);
        ai_set_remote_kick(0);
        ai_set_sc_cross_hook(0);
    }
    g_role = NET_ROLE_NONE;
    g_own_slot = -1;
    g_host_own = 0;
    /* (a ride and a swap under way end with the session; the host's own player who rode his car is his again) */
    g_ride = -1;
    g_swap_mode = 0;
    memset(&g_hp, 0, sizeof(g_hp));
    mg_reset();
    apps_net_field(0);
    race_net_mode(0);
    results_network(0, 0);
    race_net_control_set(0);
    race_net_order(0, 0);
    race_net_sessions(0, 0, 0, 0);
    keep_restore();
    g_srv_kind = g_srv_serial = g_follow_serial = g_host_serial = -1;
    g_ctl_in_ok = g_ctl_ok = 0;
    follow_reset();
    g_wx_serial = g_wx_applied = -1;
    g_wx_in_ok = g_wx_in_state_ok = 0;
    ready_start_reset();
    /* protocol 19: the cars in use go with the session (a list the Join page asked stays for its join) */
    if (was != NET_ROLE_NONE) used_forget();
    memset(&g_usrv, 0, sizeof(g_usrv));
    netauth_wipe(&g_upw, sizeof(g_upw));
}

/* The program ends (main.c's leave, a test's end): the session closed as when it is left, the router's ports given back
   and their exchange waited for (UPnP's DeletePortMapping takes a few round trips: 1.5 s at most; PCP's and NAT-PMP's
   are one datagram), the servers seen and the players met written. Without it a server that quits leaves its router's mappings until their
   hour ends. */
void net_shutdown(void) {
    double t0 = thread_now_s();
    if (g_role != NET_ROLE_NONE) net_close("quit");
    while (netgate_busy() && thread_now_s() - t0 < 1.5) {
        netgate_frame(thread_now_s());
        thread_sleep_us(10000);
    }
    netmet_save();
}

/* The client's track loaded (main.c, after the join): its session follows the server's, then its ready message. */
void net_client_loaded(void) {
    if (g_role != NET_ROLE_CLIENT) return;
    client_session_follow();
    net_client_ready();
}
