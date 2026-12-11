/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The race under the multiplayer's server: its weather, the setups sent and fixed, the session's changes, the
   cheating checks, the re-simulation, and the server's race control (spec_multijoueur 8.4, 8.5, 8.9). */

#include "net.h"

#include "ai.h"
#include "apps.h"
#include "build_id.h"
#include "common.h"
#include "fsutil.h"
#include "garage.h"
#include "lang.h"
#include "net_internal.h"
#include "netcheat.h"
#include "netdl.h"
#include "nethash.h"
#include "netrel.h"
#include "netreplay.h"
#include "netsvm.h"
#include "objects.h"
#include "physics.h"
#include "plat.h"
#include "port.h"
#include "porttext.h"
#include "race.h"
#include "replay.h"
#include "settings.h"
#include "track.h"
#include "vec3.h"
#include "water.h"
#include "weather.h"
#include "weather_fx.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define STANDINGS_GAP 0.1

#define YELLOWS_GAP 0.1

/* The server's race control, grid and standings last sent (a change is sent at once, the local yellows every 0.25 s at
   most), and its grid edited by Edit Grid or /editgrid in this session (a joiner after it is warned). */
static NetControl g_ctl_sent;

static double g_ctl_t;

static double g_stand_t;

/* A client's latest race control of the server (applied once its session is the same). */
static NetControl g_ctl_in;

/* Protocol 24, race control for each driver: the server's last sent to each driver's slot (has: sent once since the
   last reset), a client's last received for its own. */
static NetFollow g_follow_sent[NET_SLOTS];
static uint8_t g_follow_has[NET_SLOTS];
static NetFollow g_follow_in;
static int g_follow_in_ok;

/* ---- the server's weather (spec_multijoueur 9.1: class 1 subtypes 4 and 5) ---- */

/* The server's session weather last told (its serial), and its state last sent and when. */
int g_wx_serial = -1;
static uint8_t g_wx_sent[14];
static double g_wx_t;
/* A client's latest setup and state from the server, and the serial whose setup it applied. */
static NetWeather g_wx_in, g_wx_in_state;
int g_wx_in_ok, g_wx_in_state_ok, g_wx_applied = -1;

/* The server: its session's setup (to every client at each new session, to a joiner), then its state (at once after the
   setup; then when it differs from the last sent or 2.5 s after it, as the game records it, rp_weather_record; 0.5 s
   apart at least: the weather's update runs once a second). only: one client. */
void host_weather(Peer *only) {
    NetEvent e;
    NetWeather w;
    int mode;
    if (!race_active()) return;
    memset(&w, 0, sizeof(w));
    w.serial = (uint16_t)race_session_serial(0);
    race_net_weather_setup(&w.seed, &mode, &w.start, &w.scale);
    w.mode = (uint8_t)(mode < 0 || mode > 6 ? 0 : mode);
    w.m4_seed = wfx_mode4_seed();
    if (w.start < 0) w.start = 0;
    if (w.start > 86400.0) w.start = 86400.0;
    track_cloud_maps(w.cloud_s, w.cloud_r, sizeof(w.cloud_s));
    memset(&e, 0, sizeof(e));
    e.slot = 255;
    e.stamp_ms = net_stamp_ms(race_clock());
    net_make_weather(&e, &w);
    send_event(only, &e);
    w.what = 1;
    weather_pack(w.state);
    net_make_weather(&e, &w);
    send_event(only, &e);
    if (!only) {
        net_say("net: the weather of session %u sent: seed 0x%08X, Weather mode %u, start %.0f s, scale %.2f, mode 4 seed 0x%08X, clouds \"%s\" \"%s\"",
            (unsigned)w.serial, w.seed, (unsigned)w.mode, w.start, (double)w.scale, w.m4_seed, w.cloud_s, w.cloud_r);
        memcpy(g_wx_sent, w.state, sizeof(g_wx_sent));
        g_wx_t = thread_now_s();
    }
}

void host_weather_watch(double now) {
    NetEvent e;
    NetWeather w;
    int serial;
    if (!race_active()) return;
    serial = net_session_serial();
    if (serial != g_wx_serial) {
        g_wx_serial = serial;
        host_weather(0);
        return;
    }
    memset(&w, 0, sizeof(w));
    w.what = 1;
    w.serial = (uint16_t)serial;
    weather_pack(w.state);
    if (memcmp(w.state, g_wx_sent, sizeof(w.state)) == 0 && now - g_wx_t < 2.5) return;
    if (now - g_wx_t < 0.5) return;
    memset(&e, 0, sizeof(e));
    e.slot = 255;
    e.stamp_ms = net_stamp_ms(race_clock());
    net_make_weather(&e, &w);
    send_event(0, &e);
    memcpy(g_wx_sent, w.state, sizeof(g_wx_sent));
    g_wx_t = now;
}

/* A client: the setup of the session it follows starts its weather again with the server's; then each state. */
void client_weather_apply(void) {
    if (g_wx_in_ok && (int)g_wx_in.serial == g_follow_serial && g_wx_applied != g_follow_serial && race_active()) {
        race_net_weather(g_wx_in.seed, g_wx_in.mode, g_wx_in.m4_seed, g_wx_in.start, g_wx_in.scale, g_wx_in.cloud_s, g_wx_in.cloud_r);
        g_wx_applied = g_follow_serial;
        net_say("net: the server's weather for session %d: seed 0x%08X, Weather mode %u, start %.0f s, scale %.2f, clouds \"%s\" \"%s\"",
            g_follow_serial, g_wx_in.seed, (unsigned)g_wx_in.mode, g_wx_in.start, (double)g_wx_in.scale, g_wx_in.cloud_s, g_wx_in.cloud_r);
    }
    if (g_wx_in_state_ok && g_wx_applied == g_follow_serial && (int)g_wx_in_state.serial == g_follow_serial && race_active()) {
        race_net_weather_state(g_wx_in_state.state);
        g_wx_in_state_ok = 0;
    }
}

void weather_in(const NetEvent *e) {
    NetWeather w;
    if (!net_read_weather(e, &w)) {
        refused(__func__);
        return;
    }
    if (w.what == 0) {
        g_wx_in = w;
        g_wx_in_ok = 1;
    } else {
        g_wx_in_state = w;
        g_wx_in_state_ok = 1;
    }
}

/* ---- the setups sent and fixed (spec_multijoueur 6.3; docs/MULTIPLAYER.md, step 3) ---- */

/* The game's message holds the garage's notches (class 5 subtype 38) and its receiver writes them as a .svm; the port's
   holds the .svm text the sender's garage writes, notes blanked (netsvm.h), in parts on the reliable layer (NET_SVM).
   Only a text a bounded reader took (netsvm_check) is relayed, kept or loaded; it is written only under the profile's
   Settings folder (garage.c), never run. */
static uint16_t g_svm_serial;
NetSvmRx g_svm_crx;           /* a client's setup being received (the server's relay, one at a time) */
static char g_svm_out[NET_SVM_MAX + 2];
static double g_svm_press = -10.0;   /* the vote page's Setup pressed (its 3 s) */

/* This machine's own car's slot: the server's is always slot 0 (the port's server drives it), a client's the one the
   server gave it (-1 none: a spectator, a passenger). */
static int svm_own(void) {
    return own_slot();
}

/* One setup to one peer, in parts; 0 when its reliable window cannot take them all now (nothing sent then). */
static int svm_send(Peer *p, int what, int from, int to, const char *text, int n) {
    NetSvm m;
    uint8_t pl[NET_PAYLOAD], sha[32];
    int k, parts = (n + NET_SVM_PART - 1) / NET_SVM_PART;
    if (!p || n <= 0 || n > NET_SVM_MAX) return 0;
    net_sha256(text, (size_t)n, sha);
    /* Its parts and room for the session's own messages (the downloads keep to half the window, netdl.c). */
    if (netrel_pending(&p->conn) + parts > NET_REL_WINDOW - 4) return 0;
    g_svm_serial++;
    for (k = 0; k < parts; k++) {
        int at = k * NET_SVM_PART, len = n - at < NET_SVM_PART ? n - at : NET_SVM_PART;
        memset(&m, 0, sizeof(m));
        m.what = (uint8_t)what;
        m.from = (uint8_t)from;
        m.to = (uint8_t)to;
        m.serial = g_svm_serial;
        m.part = (uint8_t)k;
        m.parts = (uint8_t)parts;
        m.total = (uint16_t)n;
        m.len = (uint16_t)len;
        memcpy(m.data, text + at, (size_t)len);
        memcpy(m.sha, sha, 32);
        if (!send_rel(p, NET_SVM, pl, net_write_svm(pl, NET_PAYLOAD, &m))) return 0;
    }
    return 1;
}

/* A setup another player sent, kept as the game keeps it (Keep Received Setups: 0 not accepted, 1 kept until the next
   track, 2 until the program ends, 3 for ever): Settings/Received/<sender's name><NN>.svm, then "<name> sent a garage
   setup (see Received folder)" in the chat box. */
static void svm_keep(int from, const char *text) {
    int keep = (int)settings_value("Keep Received Setups", 1);
    const char *name = from >= 0 && from < NET_SLOTS && g_slot[from].used ? g_slot[from].name : lang_tr("Unknown");
    char base[64], path[PATH_CAP], line[NET_CHAT_MAX + NET_NAME_MAX + 8];
    if (keep <= 0) {
        net_say("net: setup: %s's setup not kept (Keep Received Setups 0)", name);
        return;
    }
    netsvm_file_base(name, base, sizeof(base));
    if (!garage_received_save(base, text, path, sizeof(path))) {
        net_say("net: setup: %s's setup could not be written (no player's folder?)", name);
        return;
    }
    net_say("net: setup: %s's setup kept as %s (%d bytes)", name, path, (int)strlen(text));
    snprintf(line, sizeof(line), "%s %s", name, lang_tr("sent a garage setup (see Received folder)"));
    show(line);
}

/* The server's relay of a setup: to the node of every client's car but the sender's whose slot is the target, or to all
   of them for 255 ("everybody or player selected in grid"); a spectator has no car and gets none. */
static void svm_relay(const Peer *except, int from, int to, const char *text, int n) {
    int k, sent = 0, busy = 0;
    for (k = 0; g_peer && k < NET_PEERS; k++) {
        Peer *q = &g_peer[k];
        if (!q->on || !q->ready || q == except || q->slot < 0 || q->spectator || q->slot == from) continue;
        if (to != 255 && to != q->slot) continue;
        if (svm_send(q, NET_SVM_SENT, from, to, text, n)) sent++;
        else busy++;
    }
    net_say("net: setup: %s's setup relayed to %d client(s)%s", slot_name(from), sent,
        busy ? ", not to the ones whose window is full" : "");
}

/* The vote page's Setup (code 167): this player's garage setup to the others, or to the driver picked in the monitor's
   grid (ai_pick: its field entry; -1 this machine's own car; -2 none: everybody). Pressed again only 3 s later. 1 sent
   ("You sent a garage setup."). */
int net_send_setup(int ai_pick) {
    char *raw, why[96];
    double now = thread_now_s();
    int n, to;
    if (g_role != NET_ROLE_HOST && g_role != NET_ROLE_CLIENT) return 0;
    if (now - g_svm_press < 3.0) return 0;
    g_svm_press = now;
    /* A car of its own: a spectator or a passenger has no setup to send. */
    if (svm_own() < 0 || net_spectating()) return 0;
    raw = garage_setup_text();
    if (!raw) return 0;
    n = netsvm_check(raw, (int)strlen(raw), g_svm_out, (int)sizeof(g_svm_out), 1, why, sizeof(why));
    free(raw);
    if (!n) {
        net_say("net: setup: the garage's setup not sent: %s", why);
        return 0;
    }
    to = ai_pick >= 0 ? slot_of_ai(ai_pick) : ai_pick == -1 ? svm_own() : 255;
    if (to < 0 || to >= NET_SLOTS) to = 255;
    if (g_role == NET_ROLE_CLIENT) {
        if (!svm_send(&g_srv, NET_SVM_SENT, g_own_slot, to, g_svm_out, n)) {
            net_say("net: setup: not sent, the connection's window is full");
            return 0;
        }
        net_say("net: setup: the garage's setup sent to the server for %s (%d bytes)", to == 255 ? "everybody" : slot_name(to), n);
    } else {
        svm_relay(0, 0, to, g_svm_out, n);
    }
    return 1;
}

/* The game's Request Replay (APP_Button_Multiplayer_Request_Replay, code 166): a client asks the server's file
   REPLAYFILE (the transfer's type 2, spec_multijoueur 14), which the server turns into its current replay; the port's
   download (netdl.h: manifest, the box, the SHA-256, the type's limit) brings it into this machine's replays. Pressed
   again only 3 s later; nothing on a server (the game asks only as a client). 1 asked. */
static double g_replay_press = -10.0;

int net_request_replay(void) {
    double now = thread_now_s();
    if (g_role != NET_ROLE_CLIENT || now - g_replay_press < 3.0) return 0;
    g_replay_press = now;
    return netdl_client_ask_replay();
}

/* A setup from a client (the server): its own slot's only, one whole every 3 s at most (the button's own wait). */
void host_svm(Peer *pe, const uint8_t *p, int n) {
    NetSvm m;
    char why[96];
    int r, len;
    if (!net_read_svm(p, n, &m) || m.what != NET_SVM_SENT || pe->slot < 0 || m.from != pe->slot || pe->spectator) {
        refused(__func__);
        return;
    }
    if (!pe->svm) {
        pe->svm = xmalloc(sizeof(NetSvmRx));
        memset(pe->svm, 0, sizeof(NetSvmRx));
    }
    r = netsvm_rx_add(pe->svm, &m);
    if (r == -2) net_say("net: setup: %s's setup refused: its SHA-256 is not its parts' (changed on the way)",
        pe->name);
    else if (r < 0) refused(__func__);
    if (r != 1) return;
    if (thread_now_s() - pe->svm_t < 3.0) {
        net_say("net: setup: %s's setup dropped (another within 3 s)", pe->name);
        return;
    }
    pe->svm_t = thread_now_s();
    len = netsvm_check(pe->svm->text, pe->svm->total, g_svm_out, (int)sizeof(g_svm_out), 0, why, sizeof(why));
    if (!len) {
        net_say("net: setup: %s's setup refused: %s", pe->name, why);
        return;
    }
    svm_relay(pe, m.from, m.to, g_svm_out, len);
    /* The server keeps it too when it has a car of its own and is the target or everybody is. */
    if (m.to == 255 || m.to == svm_own()) svm_keep(m.from, g_svm_out);
}

/* A setup from the server (a client): another player's, or the server's fixed setup. */
void client_svm(const uint8_t *p, int n) {
    NetSvm m;
    char why[96];
    int r, len;
    if (!net_read_svm(p, n, &m) || (m.what == NET_SVM_SENT && (m.from >= NET_SLOTS || m.from == g_own_slot)) ||
        (m.what == NET_SVM_FIXED && m.from != 255)) {
        refused(__func__);
        return;
    }
    r = netsvm_rx_add(&g_svm_crx, &m);
    if (r == -2) net_say("net: setup: a setup from the server refused: its SHA-256 is not its parts' (changed on the way)");
    else if (r < 0) refused(__func__);
    if (r != 1) return;
    len = netsvm_check(g_svm_crx.text, g_svm_crx.total, g_svm_out, (int)sizeof(g_svm_out), 0, why, sizeof(why));
    if (!len) {
        net_say("net: setup: a setup from the server refused: %s", why);
        return;
    }
    if (m.what == NET_SVM_SENT) {
        svm_keep(m.from, g_svm_out);
    } else {
        /* the server's fixed setup: kept for the session, loaded into the garage now and at each arrival, the garage
           held to the FreeSettings (class 5 subtype 39 kept) */
        int loaded = garage_fixed_hold(g_svm_out);
        net_say("net: fixed setup: the server's taken (%d bytes)%s; the garage holds it, only the FreeSettings change",
            len,
            loaded ? ", loaded into the garage (the car takes it when it next leaves the garage)" : ", loaded when the car arrives");
    }
}

/* The server with Fixed Setups: when it loads a client's car, the setup the .gal of its own profile assigns to the
   track and to that car's class is sent to the car's node (class 5 subtype 39), unless the last one sent there was the
   same; "Failed to send fixed setup to" when it cannot go. A car without one gets none (its garage stays free). Looked
   for again at each session. */
static void host_fixed(Peer *pe) {
    char path[PATH_CAP], cls[160], file[PATH_CAP], why[96], *text;
    uint8_t *data = 0;
    size_t size = 0;
    int len;
    if (g_role != NET_ROLE_HOST || settings_value("Fixed Setups", 0) <= 0.5f || !pe->on || !pe->ready || pe->slot < 0 || pe->spectator ||
        !g_slot[pe->slot].used || !g_slot[pe->slot].veh[0])
        return;
    pe->fixed_serial = race_active() ? (int)race_session_serial(0) : -1;
    if (!apps_net_vehicle_path(g_slot[pe->slot].veh, path, sizeof(path))) return;
    ai_veh_classes(path, cls, sizeof(cls));
    if (!garage_fixed_setup(cls, file, sizeof(file))) {
        if (pe->fixed_sent[0] != '-') net_say("net: fixed setup: none for %s's car (class \"%s\") in this server's FavoriteAndFixedSetups.gal", pe->name, cls);
        str_copy(pe->fixed_sent, sizeof(pe->fixed_sent), "-");
        return;
    }
    if (strcasecmp(pe->fixed_sent, file) == 0) return;
    if (!read_file(file, &data, &size) || !data || size > NET_SVM_MAX) {
        free(data);
        net_say("net: fixed setup: %s cannot be read or is larger than a setup file", file);
        return;
    }
    text = xmalloc(size + 1);
    memcpy(text, data, size);
    text[size] = 0;
    free(data);
    len = netsvm_check(text, (int)size, g_svm_out, (int)sizeof(g_svm_out), 1, why, sizeof(why));
    free(text);
    if (!len) {
        net_say("net: fixed setup: %s not sent: %s", file, why);
        return;
    }
    if (!svm_send(pe, NET_SVM_FIXED, 255, pe->slot, g_svm_out, len)) {
        char line[160];
        snprintf(line, sizeof(line), "Failed to send fixed setup to %s", pe->name);
        net_say("net: %s", line);
        return;
    }
    str_copy(pe->fixed_sent, sizeof(pe->fixed_sent), file);
    net_say("net: fixed setup: %s sent to %s (class \"%s\", %d bytes)", file, pe->name, cls, len);
}

/* Each frame on the server: its own garage held with Fixed Setups, each client's car's fixed setup looked for once per
   session (its car loaded again there) and once its record is in. */
void host_fixed_watch(void) {
    int k, serial = race_active() ? (int)race_session_serial(0) : -1;
    garage_net_fixed(g_role == NET_ROLE_HOST && settings_value("Fixed Setups", 0) > 0.5f);
    if (g_role != NET_ROLE_HOST || settings_value("Fixed Setups", 0) <= 0.5f) return;
    for (k = 0; g_peer && k < NET_PEERS; k++) {
        if (g_peer[k].on && g_peer[k].ready && g_peer[k].slot >= 0 && g_peer[k].fixed_serial != serial) host_fixed(&g_peer[k]);
    }
}

/* ---- the session's changes (spec_multijoueur 8.1: class 3 subtype 0, "Next session") ---- */

static void forget_states(void) {
    int s;
    for (s = 0; s < NET_SLOTS; s++) {
        g_slot[s].rc.has = 0;
        g_slot[s].rc.shown_ok = 0;
        g_slot[s].xq_n = 0;
        g_slot[s].status = 0;
        if (!g_slot[s].local) g_slot[s].has = 0;
    }
}

/* ---- the cheating checks (port choice ~MP Cheat Checks; netcheat.h; docs/MULTIPLAYER.md, "Cheating") ----

   The game checks none of a received car's values (spec_multijoueur 12.1, 12.2). The port's server watches each car a
   client drives: each state it sends of its own car and each line it crosses go to netcheat.c with the track's answers
   (the places the game puts a car, the ground, the lap's course and length) and the car's top speed by its gearing; a
   report is written in the server's log, shown on its host's screen and told to its administrators with its numbers,
   and with ~MP Cheat Kick the driver is kicked after that many reports. Nothing of the simulation is read or written:
   the states as received, the track's and the AIW's questions that write nothing. */

/* A car's watch: its checks, the driver it watches (his connection's token: another one, a swap's co-driver or a driver
   come back, starts it afresh), the ground probe's triangle of last time, his reports in the session. */
typedef struct NcSlot {
    NetCheatCar car;
    uint32_t token;
    int tri, reports;
} NcSlot;
static NcSlot *g_nc;     /* NET_SLOTS, while a server watches */
static double g_nc_quiet; /* a new session's first 2 s (the wall clock): the session before's last states still on their way */
static float g_nc_lap;
static int g_nc_lap_ok;
static unsigned g_nc_reports;

/* The places the game puts a car (30 m around them): the garages (Escape, a tow), the grid, the AIW's teleport places,
   the pit lanes and their stalls (an AIW branch other than the lap's). */
static int nc_place(void *ctx, const float p[3]) {
    float q[3], yaw;
    int i, k, wp;
    TrackPoint tp;
    (void)ctx;
    for (i = 0; i < track_pit_count(); i++) {
        for (k = 0; k < 3; k++) {
            if (track_garage(i, k, q, &yaw) && v3_dist(p, q) < 30.0f) return 1;
        }
    }
    for (i = 0; i < track_grid_count(); i++) {
        if (track_grid(i, q, &yaw) && v3_dist(p, q) < 30.0f) return 1;
    }
    for (i = 0; i < 64 && track_teleport(i, q, &yaw); i++) {
        if (v3_dist(p, q) < 30.0f) return 1;
    }
    wp = track_nearest_wp(p, -1, 0);
    if (wp >= 0 && track_line(wp, &tp) && tp.branch != 0) {
        q[0] = tp.x, q[1] = tp.y, q[2] = tp.z;
        if (v3_dist(p, q) < 30.0f) return 1;
    }
    return 0;
}

/* The height of p over the ground under it (the probe the AI's wheels ask, writing nothing). */
static int nc_ground(void *ctx, const float p[3], float *h) {
    NcSlot *n = ctx;
    float y;
    if (!track_ground_mt(p[0], p[1], p[2], 2.0f, &n->tri, &y, 0, 0)) return 0;
    *h = p[1] - y;
    return 1;
}

/* p's distance into the lap: its nearest waypoint's (the game's search), on the lap's own course only. */
static int nc_along(void *ctx, const float p[3], int *hint, float *along) {
    TrackPoint tp;
    int wp = track_nearest_wp(p, *hint, 0);
    (void)ctx;
    if (wp < 0 || !track_line(wp, &tp)) return 0;
    *hint = wp;
    if (tp.branch != 0) return 0;
    *along = tp.along;
    return 1;
}

/* The lap's length: the AIW's, or its dry line's own length on the lap when shorter (an AIW whose key says more than its
   line); once a session. */
static float nc_lap(void) {
    if (!g_nc_lap_ok) {
        int i, n = track_line_count();
        double sum = 0;
        for (i = 0; i < n; i++) {
            TrackPoint a, b;
            float pa[3], pb[3];
            if (!track_line(i, &a) || a.branch != 0 || a.next < 0 || !track_line(a.next, &b) || b.branch != 0) continue;
            pa[0] = a.x, pa[1] = a.y, pa[2] = a.z;
            pb[0] = b.x, pb[1] = b.y, pb[2] = b.z;
            sum += v3_dist(pa, pb);
        }
        g_nc_lap = track_lap_length();
        if (sum > 100.0 && (!(g_nc_lap > 0) || sum < g_nc_lap)) g_nc_lap = (float)sum;
        g_nc_lap_ok = 1;
        net_say("net: cheat: the lap's length for the checks %.0f m (the AIW's %.0f m, its dry line's %.0f m)", (double)g_nc_lap,
            (double)track_lap_length(), sum);
    }
    return g_nc_lap;
}

/* A watch ended (the driver gone, another one, a new session): its margins logged (the largest share of each bound a
   measure reached: an honest car stays under 1), then forgotten. */
static void nc_forget(int s, const char *why) {
    NcSlot *n;
    char line[512];
    size_t k;
    int i;
    if (!g_nc || s < 0 || s >= NET_SLOTS) return;
    n = &g_nc[s];
    if (n->car.on) {
        k = (size_t)snprintf(line, sizeof(line), "net: cheat: margins of %s (slot %d, %s):", g_slot[s].name, s, why);
        for (i = 1; i <= NETCHEAT_BAD && k < sizeof(line); i++)
            k += (size_t)snprintf(line + k, sizeof(line) - k, " %s %.2f", netcheat_kind_name(i), (double)n->car.worst[i]);
        if (k < sizeof(line))
            snprintf(line + k, sizeof(line) - k, "; %u move(s) to a place of the game; %d report(s)", n->car.moves, n->reports);
        net_say("%s", line);
    }
    memset(n, 0, sizeof(*n));
}

void nc_peer_gone(const Peer *pe, const char *why) {
    if (g_nc && pe->slot >= 0 && pe->slot < NET_SLOTS && g_nc[pe->slot].token == pe->token) nc_forget(pe->slot, why);
}

/* A new session (host_session_watch) or the server closed: every watch ended. */
void nc_session(const char *why, int close) {
    int s;
    for (s = 0; g_nc && s < NET_SLOTS; s++) nc_forget(s, why);
    /* the re-simulation's watches too (each one's line) */
    netreplay_judge_reset(-1);
    if (close) {
        char line[320];
        netreplay_judge_totals(line, sizeof(line));
        if (port_on(PORT_MP_CHEAT_CHECKS)) net_say("net: resim: %s", line);
        if (g_nc_reports || g_nc) net_say("net: cheat: %u report(s) in all", g_nc_reports);
        free(g_nc);
        g_nc = 0;
        g_nc_reports = 0;
    }
    g_nc_quiet = thread_now_s() + 2.0;
    g_nc_lap_ok = 0;
}

/* A report: the server's log (English), its host's screen and its administrators' chat (the port's texts in the host's
   language, as its other messages), the kick with ~MP Cheat Kick. */
static void nc_report(int s, Peer *pe, const NetCheatReport *r) {
    char ev[200], line[NET_CHAT_MAX + 1], why[64];
    int kick = (int)port_value(PORT_MP_CHEAT_KICK), k;
    NcSlot *n = &g_nc[s];
    n->reports++;
    g_nc_reports++;
    netcheat_text(r, 0, ev, sizeof(ev));
    net_say("net: cheat: %s (slot %d) reported: %s: %s at %.2f s (report %d)", pe->name, s, netcheat_kind_name(r->kind), ev, r->t, n->reports);
    netcheat_text(r, port_tr, ev, sizeof(ev));
    snprintf(line, sizeof(line), port_tr("Check: %s: %s [%d]"), pe->name, ev, n->reports);
    for (k = 0; g_peer && k < NET_PEERS; k++) {
        if (g_peer[k].on && g_peer[k].admin && &g_peer[k] != pe) reply(&g_peer[k], line);
    }
    if (!g_ded) reply(0, line);
    if (kick > 0 && n->reports >= kick && g_slot[s].ai >= 0) {
        net_say("net: cheat: %s kicked after %d reports (~MP Cheat Kick %d)", pe->name, n->reports, kick);
        snprintf(why, sizeof(why), "its car reported %d times by the checks", n->reports);
        net_boot_ai(g_slot[s].ai, why);
    }
}

/* A state of a car a client drives (host_cars_in): its checks. */
void nc_state(Peer *pe, const NetCar *c) {
    NcSlot *n;
    NetCheatWorld w;
    NetCheatReport r[4];
    ReplayCar rc;
    float acc[3];
    double wall = thread_now_s();
    int s = pe->slot, i, k, moved = 0;
    unsigned past;
    if (!port_on(PORT_MP_CHEAT_CHECKS) || !race_active() || s < 0 || s >= NET_SC_SLOT || g_slot[s].held) return;
    if (!g_nc) {
        g_nc = calloc(NET_SLOTS, sizeof(NcSlot));
        if (!g_nc) return;
        net_say("net: cheat: the server checks the cars its clients drive (~MP Cheat Checks; ~MP Cheat Kick %d)", (int)port_value(PORT_MP_CHEAT_KICK));
    }
    n = &g_nc[s];
    if (n->token != pe->token) {
        nc_forget(s, "another driver");
        n->token = pe->token;
    }
    if (wall < g_nc_quiet) return;
    replay_car_unpack(c->data, &rc, acc);
    memset(&w, 0, sizeof(w));
    w.ctx = n;
    w.place = nc_place;
    w.ground = nc_ground;
    w.along = nc_along;
    w.top = g_slot[s].ai >= 0 ? ai_top_speed(g_slot[s].ai) : 0;
    w.lap = nc_lap();
    w.rtt = pe->ping > 0 ? pe->ping : 0.5f;
    past = n->car.w_past;
    k = netcheat_state(&n->car, &w, wall, race_clock(), c->stamp_ms / 1000.0, rc.pos, rc.vel,
                       rc.in_pits ? NETCHEAT_F_PITS : 0u, r, 4, &moved);
    if (n->car.w_past != past)
        net_say("net: cheat: %s (slot %d): a window's positions %.1f m off its speeds at %.2f s, at most %.1f m (%.1f m/s%s)", pe->name, s,
            (double)n->car.w_past_res, n->car.w_past_t, (double)n->car.w_past_tol,
            (double)sqrtf(rc.vel[0] * rc.vel[0] + rc.vel[1] * rc.vel[1] + rc.vel[2] * rc.vel[2]), rc.in_pits ? ", in the pits" : "");
    if (moved) net_say("net: cheat: %s (slot %d) put in a place of the game at %.2f s: its watch again", pe->name, s, c->stamp_ms / 1000.0);
    for (i = 0; i < k; i++) nc_report(s, pe, &r[i]);
}

/* A line its car crossed (its machine's word): judged once its states around it have come. */
void nc_cross(Peer *pe, const NetEvent *e) {
    NetCrossing x;
    int s = pe->slot;
    if (!g_nc || s < 0 || s >= NET_SC_SLOT || g_nc[s].token != pe->token || !net_read_crossing(e, &x)) return;
    netcheat_cross(&g_nc[s].car, x.line, x.crossing);
}

/* ---- the re-simulation (netreplay.h; docs/MULTIPLAYER.md, "Cheating: the re-simulation") ----

   The server, with ~MP Cheat Checks, asks each client now and then for a span of its driving already past (2 to 3 s,
   ending 0.3 to 2.5 s before its newest state), every 15 to 30 s; the client answers with its window, deflated, in
   parts paced at 4 KiB/s beside its car's states (the pace of the modern network's first trials, ~MP Net Rate; less in
   the share the line took from its car's own stream, g_own_rate), or with a refusal. The server replays the window in
   slices of its frames
   (1.5 ms of each at most) and judges it against the states the client sent. Nothing of the simulation is changed: the
   recorder reads the player's car through accessors that write nothing, and the server's copy of a client's car is a
   physics of its own (physrp.h). */

#define RESIM_BUDGET_MS 1.5f
#define RESIM_NEAR 15.0f /* m: another car near enough for a contact the client may not tell */
#define RESIM_OBJ_NEAR 3.0f /* m beyond an object's radius: near enough for the car to touch it */

static uint32_t g_rs_token[NET_SLOTS]; /* the driver each judge watches (his connection's token) */
static double g_rs_credit;             /* the client's bytes of window it may send now */
static double g_rs_last;
static uint16_t g_rs_serial;
static int g_rs_parts;

/* The car a client drives as the server has it (its VEH, its record's code, its own model's body, its ballast). */
static int resim_car(int s, NetReplayCar *out) {
    const Slot *sl;
    if (s < 0 || s >= NET_SC_SLOT || !g_slot[s].used || g_slot[s].ai < 0) return 0;
    sl = &g_slot[s];
    memset(out, 0, sizeof(*out));
    if (!apps_net_vehicle_path(sl->veh, out->veh, sizeof(out->veh))) return 0;
    memcpy(out->code, sl->upgrade, 8);
    out->body = ai_own_body(sl->ai);
    out->ballast = (float)sl->ballast;
    return 1;
}

/* Another car within RESIM_NEAR of p (their latest states here), or one of the track's objects within reach. */
static int resim_near(int s, const float p[3]) {
    int k;
    for (k = 0; k < NET_SLOTS; k++) {
        const Slot *o = &g_slot[k];
        if (k == s || !o->used || !o->has) continue;
        if (k == NET_SC_SLOT && !(ai_sc_bits() & NET_SC_SHOWN)) continue;
        if (v3_dist(p, o->pos) < RESIM_NEAR) return 1;
    }
    /* one of the track's objects (a cone, a sign, a piece lost by a car): its motion is not the copy's */
    for (k = 0; k < objects_count(); k++) {
        float q[3], rot[9];
        if (objects_pose(k, q, rot) && v3_dist(p, q) < objects_radius(k) + RESIM_OBJ_NEAR) return 1;
    }
    return 0;
}

/* A state a client sent of its car (host_cars_in): kept for the judge. */
void resim_state(Peer *pe, const NetCar *c) {
    ReplayCar rc;
    float acc[3];
    int s = pe->slot;
    if (!port_on(PORT_MP_CHEAT_CHECKS) || !race_active() || s < 0 || s >= NET_SC_SLOT || g_slot[s].held) return;
    if (g_rs_token[s] != pe->token) {
        netreplay_judge_reset(s);
        g_rs_token[s] = pe->token;
    }
    replay_car_unpack(c->data, &rc, acc);
    netreplay_judge_state(s, c->stamp_ms / 1000.0, rc.pos, rc.vel, rc.in_pits, resim_near(s, rc.pos));
}

/* The server's own track wet now (a client's refusal for the wet confirmed). */
static int resim_wet(void) {
    return water_any() || (water_surface_present() && !water_surface_dry());
}

static void resim_verdict(const NetReplayVerdict *v) {
    Peer *pe = peer_by_slot(v->slot);
    const char *who = v->slot >= 0 && v->slot < NET_SLOTS ? g_slot[v->slot].name : "?";
    switch (v->kind) {
    case NETREPLAY_V_EQUAL:
    case NETREPLAY_V_APART:
        net_say("net: resim: %.1f s: %s (slot %d): %s, %.3f .. %.3f s, %d calls (%d steps), %d states compared, the largest gap %.4f m, %.3f m/s "
            "(%d past %.2f m), the state at the end %s%s; %d B (%d raw), load %.1f ms, replay %.1f ms%s",
            race_clock(), who, v->slot, v->kind == NETREPLAY_V_EQUAL ? "equal" : "APART", v->t0, v->t1, v->calls, v->steps, v->states, (double)v->gap,
            (double)v->vgap, v->far, 0.05, v->hash_equal ? "equal" : "apart", v->broken ? ", the car broken" : "", v->bytes, v->raw, (double)v->load_ms, (double)v->run_ms,
            v->kind == NETREPLAY_V_APART ? (v->reason ? " (a window that does not read)" : "") : "");
        if (v->timing)
            net_say("net: resim: %d of its %d states stamped at no call's end, the first at %.4f s (a call's end %+.4f s from it)", v->timing,
                v->inside, v->untimed, v->untimed_d);
        break;
    case NETREPLAY_V_SKIP:
        net_say("net: resim: %.1f s: %s (slot %d): not judged (%s), %.3f .. %.3f s, %d calls, %d B, load %.1f ms, replay %.1f ms", race_clock(), who, v->slot,
            netreplay_skip_name(v->reason), v->t0, v->t1, v->calls, v->bytes, (double)v->load_ms, (double)v->run_ms);
        break;
    case NETREPLAY_V_REFUSED:
        net_say("net: resim: %.1f s: %s (slot %d) refused %.3f .. %.3f s: %s (%s; %d refusals in a row unconfirmed)", race_clock(), who, v->slot, v->t0, v->t1,
            netreplay_reason_name(v->reason), v->confirmed ? "confirmed by its states" : "not confirmed", v->refusal_streak);
        break;
    case NETREPLAY_V_TIMEOUT:
        net_say("net: resim: %.1f s: %s (slot %d) did not answer for %.3f .. %.3f s (%d refusals in a row unconfirmed)", race_clock(), who, v->slot, v->t0, v->t1,
            v->refusal_streak);
        break;
    default: break;
    }
    if (v->report && pe && v->slot >= 0 && v->slot < NET_SC_SLOT) {
        NetCheatReport r;
        memset(&r, 0, sizeof(r));
        r.t = v->t1;
        if (v->kind == NETREPLAY_V_APART) {
            r.kind = NETCHEAT_RESIM;
            r.value = v->far >= 2 ? v->gap : -1.0f;
            r.limit = 0.05f;
            r.span = (float)(v->t1 - v->t0);
        } else {
            r.kind = NETCHEAT_UNCHECKED;
            r.value = 6;
        }
        if (!g_nc) {
            g_nc = calloc(NET_SLOTS, sizeof(NcSlot));
            if (!g_nc) return;
        }
        nc_report(v->slot, pe, &r);
    }
}

/* The server's frame: the asks due, the windows' replays. */
void resim_host_frame(double now) {
    NetReplayVerdict v;
    int k, guard;
    if (!port_on(PORT_MP_CHEAT_CHECKS) || !race_active()) return;
    /* a watch whose driver no longer drives the car (the host took his car back, the AI holds it, he left): ended, its
       ask with it */
    for (k = 0; k < NET_SC_SLOT; k++) {
        int i, still = 0;
        if (!g_rs_token[k]) continue;
        for (i = 0; g_peer && i < NET_PEERS && !still; i++)
            still = g_peer[i].on && g_peer[i].slot == k && g_peer[i].token == g_rs_token[k];
        if (still && !g_slot[k].held) continue;
        netreplay_judge_reset(k);
        g_rs_token[k] = 0;
    }
    for (k = 0; g_peer && k < NET_PEERS; k++) {
        Peer *pe = &g_peer[k];
        NetRpAsk a;
        uint8_t pl[NET_PAYLOAD];
        double t0, t1;
        int s = pe->slot;
        if (!pe->on || pe->closing || pe->spectator || s < 0 || s >= NET_SC_SLOT || g_slot[s].held || !g_slot[s].has ||
            g_rs_token[s] != pe->token)
            continue;
        if (!netreplay_judge_due(s, g_slot[s].stamp, now, &a.serial, &t0, &t1)) continue;
        a.t0_ms = net_stamp_ms(t0);
        a.t1_ms = net_stamp_ms(t1);
        send_rel(pe, NET_RPASK, pl, net_write_rpask(pl, NET_PAYLOAD, &a));
    }
    for (guard = 0; guard < 4 && netreplay_judge_work(now, RESIM_BUDGET_MS, resim_car, resim_wet(), &v); guard++) resim_verdict(&v);
}

/* A part of a client's window, or its refusal. */
void host_rpwin(Peer *pe, const uint8_t *p, int n) {
    NetRpWin m;
    if (!net_read_rpwin(p, n, &m) || pe->slot < 0 || pe->slot >= NET_SC_SLOT) {
        refused(__func__);
        return;
    }
    if (g_rs_token[pe->slot] != pe->token) return;
    netreplay_judge_part(pe->slot, m.serial, m.status, m.part, m.parts, (int)m.total, m.data, m.len, thread_now_s());
}

/* The server's ask: the window made (its parts go at the client's pace) or the refusal sent now. */
void client_rpask(const uint8_t *p, int n) {
    NetRpAsk a;
    int status = 0;
    if (!net_read_rpask(p, n, &a)) {
        refused(__func__);
        return;
    }
    if (!netreplay_answer(a.serial, a.t0_ms / 1000.0, a.t1_ms / 1000.0, &status)) {
        NetRpWin m;
        uint8_t pl[NET_PAYLOAD];
        memset(&m, 0, sizeof(m));
        m.serial = a.serial;
        m.status = (uint8_t)status;
        send_rel(&g_srv, NET_RPWIN, pl, net_write_rpwin(pl, NET_PAYLOAD, &m));
        net_say("net: resim: ask %u (%.3f .. %.3f s) refused: %s", a.serial, a.t0_ms / 1000.0, a.t1_ms / 1000.0, netreplay_reason_name(status));
        return;
    }
    g_rs_parts = 0;
}

/* The client's frame: the recorder on while it drives its own car; the window's parts at 4 KiB/s, less on a line that
   took its car's stream below its top. */
void resim_client_frame(double now) {
    NetRpWin m;
    uint8_t pl[NET_PAYLOAD];
    float bps = 4096.0f;
    int part, parts, total, len, budget;
    netreplay_record(race_active() && race_driving() && g_own_slot >= 0);
    if (g_own_rate.top > 0 && g_own_rate.bps < g_own_rate.top) bps *= (float)(g_own_rate.bps / g_own_rate.top);
    if (g_rs_last > 0 && now > g_rs_last) g_rs_credit += bps * (now - g_rs_last);
    g_rs_last = now;
    if (g_rs_credit > 4.0 * NET_RP_PART) g_rs_credit = 4.0 * NET_RP_PART;
    budget = (int)g_rs_credit;
    g_rs_credit -= budget;
    while (netrel_pending(&g_srv.conn) < 16 && netreplay_answer_part(budget, &m.serial, &part, &parts, &total, m.data, &len)) {
        m.status = 0;
        m.part = (uint16_t)part;
        m.parts = (uint16_t)parts;
        m.total = (uint32_t)total;
        m.len = (uint16_t)len;
        send_rel(&g_srv, NET_RPWIN, pl, net_write_rpwin(pl, NET_PAYLOAD, &m));
        budget = 0;
        g_rs_serial = m.serial;
        if (++g_rs_parts == parts) net_say("net: resim: window %u sent (%d parts, %d bytes)", m.serial, parts, total);
    }
}

/* ---- the server's race control (spec_multijoueur 8.4, 8.5, 8.9) ---- */

void send_event(Peer *only, NetEvent *e) {
    uint8_t pl[NET_PAYLOAD];
    int n = net_write_event(pl, NET_PAYLOAD, e);
    if (g_role == NET_ROLE_HOST) {
        if (only) send_rel(only, NET_EVENT, pl, n);
        else broadcast_rel(NET_EVENT, pl, n, 0);
    } else {
        send_rel(&g_srv, NET_EVENT, pl, n);
    }
}

/* The steward's state to the clients: at once when the phase, the start's times, the caution, the laps or the safety
   car's state change; the local yellows every YELLOWS_GAP at most (they move with every slow car). only: one client
   (its join), sent whatever. */
void host_control(double now, Peer *only) {
    NetControl c;
    NetEvent e;
    size_t core = offsetof(NetControl, zones);
    if (!race_active()) return;
    race_net_control_get(&c);
    if (!only && g_ctl_ok && memcmp(&c, &g_ctl_sent, core) == 0 && c.sc == g_ctl_sent.sc) {
        int same = c.zones == g_ctl_sent.zones && memcmp(c.zone_dist, g_ctl_sent.zone_dist, sizeof(float) * c.zones) == 0 &&
                   memcmp(c.zone_until, g_ctl_sent.zone_until, sizeof(float) * c.zones) == 0;
        if (same || now - g_ctl_t < YELLOWS_GAP) return;
    }
    memset(&e, 0, sizeof(e));
    e.slot = 255;
    e.stamp_ms = net_stamp_ms(race_clock());
    net_make_control(&e, &c);
    send_event(only, &e);
    if (only) return;
    if (!g_ctl_ok || c.phase != g_ctl_sent.phase || c.yellow != g_ctl_sent.yellow || c.lights_t0 != g_ctl_sent.lights_t0 || c.green != g_ctl_sent.green ||
        c.sc != g_ctl_sent.sc)
        net_say("net: race control: session %d phase %d%s, yellow %d, lights %.2f, green at %.2f%s, %d local yellow(s), safety car %d at %.2f s", c.session,
            c.phase, c.started ? " (started)" : "", c.yellow, (double)c.lights_t0, (double)c.green_at, c.green ? " (green)" : "", c.zones, c.sc,
            race_clock());
    g_ctl_sent = c;
    g_ctl_ok = 1;
    g_ctl_t = now;
}

/* The race's grid (spec_multijoueur 8.4, "Set slot %d to place %d"): the slots in their places, sent while it can still
   change (the race before its start: the qualifying's order, Edit Grid, /editgrid) and to a joiner. */
void host_grid(Peer *only) {
    int id[NET_SLOTS + 1], n, k;
    NetStandings g;
    NetEvent e;
    if (!race_active() || !race_session_is_race()) return;
    n = race_grid_order(id, NET_SLOTS);
    memset(&g, 0, sizeof(g));
    for (k = 0; k < n; k++) {
        int sl = id[k] < 0 ? 0 : slot_of_ai(id[k]), j, dup = 0;
        if (sl < 0 || sl >= NET_SLOTS || !g_slot[sl].used) continue;
        for (j = 0; j < g.count; j++) dup |= g.slot[j] == sl;
        if (!dup) g.slot[g.count++] = (uint8_t)sl;
    }
    if (!only && g.count == g_grid_sent.count && memcmp(g.slot, g_grid_sent.slot, g.count) == 0) return;
    memset(&e, 0, sizeof(e));
    e.slot = 255;
    e.stamp_ms = net_stamp_ms(race_clock());
    net_make_grid(&e, &g);
    send_event(only, &e);
    if (only) return;
    g_grid_sent = g;
    {
        char line[400];
        size_t at = (size_t)snprintf(line, sizeof(line), "net: the race's grid sent:");
        for (k = 0; k < g.count && at < sizeof(line); k++) at += (size_t)snprintf(line + at, sizeof(line) - at, " %d", g.slot[k]);
        net_say("%s", line);
    }
}

/* The standings (spec_multijoueur 8.5, 9.1: class 3 subtype 5 at each change of order; spec_replay 10.5): the server's
   order of the slots, sent when it changes, every STANDINGS_GAP at most; each client shows it (race_net_order). */
/* only: a joiner, sent the order as it stands (the others got it at its last change). */
void host_standings(double now, Peer *only) {
    RaceStanding st[race_field_n() > 0 ? race_field_n() : 1];
    NetStandings o;
    NetEvent e;
    int n, k;
    if (!race_active() || (!only && now - g_stand_t < STANDINGS_GAP)) return;
    n = race_standings(st, race_field_n());
    memset(&o, 0, sizeof(o));
    for (k = 0; k < n && o.count < NET_SLOTS; k++) {
        int sl = st[k].ai < 0 ? 0 : slot_of_ai(st[k].ai), j, dup = 0;
        if (sl < 0 || sl >= NET_SLOTS || !g_slot[sl].used) continue;
        for (j = 0; j < o.count; j++) dup |= o.slot[j] == sl;
        if (!dup) o.slot[o.count++] = (uint8_t)sl;
    }
    if (!only && o.count == g_stand_sent.count && memcmp(o.slot, g_stand_sent.slot, o.count) == 0) return;
    memset(&e, 0, sizeof(e));
    e.slot = 255;
    e.stamp_ms = net_stamp_ms(race_clock());
    net_make_standings(&e, &o);
    send_event(only, &e);
    if (only) return;
    g_stand_sent = o;
    g_stand_t = now;
}

void standings_in(const NetEvent *e) {
    NetStandings o;
    int id[NET_SLOTS], m = 0, k;
    if (!net_read_standings(e, &o)) return;
    if (g_gap) net_say("mpgap standings in: %d cars, the first slot %d", o.count, o.count ? o.slot[0] : -1);
    for (k = 0; k < o.count; k++) {
        int sl = o.slot[k];
        if (sl == g_own_slot) id[m++] = -1;
        else if (g_slot[sl].used && g_slot[sl].ai >= 0) id[m++] = g_slot[sl].ai;
    }
    race_net_order(id, m);
}

/* A car's finish status from the machine that drives it (spec_multijoueur 12): the player's on every machine, the
   server's AI cars on the server; a change goes to the server, which applies and relays it. */
static void send_status(int sl, int st, int why, float t, int laps) {
    NetEvent e;
    NetStatus ns;
    memset(&e, 0, sizeof(e));
    ns.status = (uint8_t)(st < 0 ? 0 : st > 3 ? 3 : st);
    ns.why = (uint8_t)(why < 0 ? 0 : why > 15 ? 15 : why);
    ns.laps = (uint16_t)(laps < 0 ? 0 : laps > 9999 ? 9999 : laps);
    ns.finish_t = t > 0 && t < 1.0e7f ? t : 0;
    e.slot = (uint8_t)sl;
    e.stamp_ms = net_stamp_ms(race_clock());
    net_make_status(&e, &ns);
    send_event(0, &e);
    net_say("net: slot %d's finish status %d (reason %d, %d laps, %.3f s)", sl, ns.status, ns.why, ns.laps, (double)ns.finish_t);
}

void status_watch(void) {
    int sl, st, why = 0, laps = 0;
    float t = 0, best = 0;
    if (!race_active()) return;
    sl = own_slot();
    if (sl >= 0 && g_slot[sl].used) {
        st = race_player_status(&why, &t);
        if (st != g_slot[sl].status) {
            g_slot[sl].status = st;
            send_status(sl, st, why, t, race_lap());
        }
    }
    if (g_role != NET_ROLE_HOST) return;
    for (sl = 1; sl < NET_SLOTS; sl++) {
        Slot *s2 = &g_slot[sl];
        if (!s2->used || !s2->local || s2->ai < 0) continue;
        st = ai_finish_status(s2->ai);
        if (st == s2->status) continue;
        s2->status = st;
        ai_result(s2->ai, &t, &why);
        ai_timing(s2->ai, &laps, &best, 0, 0);
        send_status(sl, st, why, t, laps);
    }
}

void status_in(const NetEvent *e) {
    NetStatus ns;
    Slot *sl;
    if (!net_read_status(e, &ns) || e->slot >= NET_SLOTS) return;
    sl = &g_slot[e->slot];
    if (!sl->used || sl->local || e->slot == g_own_slot) return;
    sl->status = ns.status;
    if (sl->ai >= 0) ai_remote_status(sl->ai, ns.status, ns.why, ns.finish_t);
}

/* The server's administrator's penalty or laps for a car (spec_multijoueur 4.3): applied by the machine that drives it
   (the penalty) or by every machine (the laps). */
void admin_in(const NetEvent *e) {
    if (e->kind == NET_EV_PENALTY) {
        NetPenalty pn;
        if (net_read_penalty(e, &pn) && e->slot == g_own_slot) race_net_penalty(pn.add, pn.type, pn.secs);
    } else if (e->kind == NET_EV_LAPS) {
        int d;
        if (!net_read_laps(e, &d) || e->slot >= NET_SLOTS) return;
        if (e->slot == g_own_slot) race_net_laps(d);
        else if (g_slot[e->slot].used && g_slot[e->slot].ai >= 0) ai_change_laps(g_slot[e->slot].ai, d);
    } else if (e->kind == NET_EV_MASS) {
        int kg;
        if (!net_read_mass(e, &kg) || e->slot >= NET_SLOTS || !g_slot[e->slot].used) return;
        mass_apply(e->slot, kg);
    }
}

/* A client's race control and grid from the server. */
void control_in(const NetEvent *e) {
    if (e->kind == NET_EV_CONTROL) {
        NetControl c;
        if (!net_read_control(e, &c)) return;
        if (!g_ctl_in_ok || c.sc != g_ctl_in.sc)
            net_say("net: the server's safety car %d (shown %d, leading %d, waiting %d, going in %d, parked %d) at %.2f s", c.sc, c.sc & 1, (c.sc >> 1) & 1,
                (c.sc >> 2) & 1, (c.sc >> 3) & 1, (c.sc >> 4) & 1, race_active() ? race_clock() : -1.0);
        g_ctl_in = c;
        g_ctl_in_ok = 1;
        if ((int)c.serial == g_follow_serial) race_net_control_set(&c);
    } else if (e->kind == NET_EV_GRID) {
        NetStandings g;
        int k;
        if (!net_read_grid(e, &g)) return;
        for (k = 0; k < g.count; k++) {
            if (g.slot[k] != g_own_slot) continue;
            net_say("net: Set slot %d to place %d (the server's grid)", g_own_slot, k + 1);
            race_net_grid_place(k);
        }
    }
}

/* ---- protocol 24: the car each driver follows (race control for one driver) ---- */

void follow_reset(void) {
    memset(g_follow_has, 0, sizeof(g_follow_has));
    g_follow_in_ok = 0;
}

/* The car a slot's driver follows as the server's queue has it (race_net_follow_of), in slots: NET_FOLLOW_NONE none. */
static void follow_of_slot(int sl, NetFollow *f) {
    int fa = -1, file = 0, file0 = 0, k = race_active() ? race_net_follow_of(g_slot[sl].ai, &fa, &file, &file0) : 0;
    memset(f, 0, sizeof(*f));
    f->serial = (uint16_t)race_session_serial(0);
    f->follow = NET_FOLLOW_NONE;
    if (k == 2) {
        f->follow = NET_SC_SLOT;
    } else if (k == 1) {
        int t = fa < 0 ? own_slot() : slot_of_ai(fa);
        if (t >= 0 && t < NET_SC_SLOT && t != sl && g_slot[t].used) f->follow = (uint8_t)t;
    }
    if (f->follow != NET_FOLLOW_NONE) {
        f->file = (uint8_t)(file != 0);
        f->file0 = (uint8_t)(file0 != 0);
    }
}

/* The server: each remote driver's car followed, to every client at each change (each keeps its own slot's), and to a
   joiner its own as it stands. A game-hosted server and a dedicated one alike (their drivers' cars are remote AI cars
   of their queue). */
void host_follow(Peer *only) {
    int sl;
    for (sl = 0; sl < NET_SC_SLOT; sl++) {
        Slot *s = &g_slot[sl];
        NetFollow f;
        NetEvent e;
        if (!s->used || s->local || s->ai < 0) {
            g_follow_has[sl] = 0;
            continue;
        }
        if (only && only->slot != sl) continue;
        follow_of_slot(sl, &f);
        if (!only && g_follow_has[sl] && memcmp(&f, &g_follow_sent[sl], sizeof(f)) == 0) continue;
        memset(&e, 0, sizeof(e));
        e.slot = (uint8_t)sl;
        e.stamp_ms = net_stamp_ms(race_active() ? race_clock() : 0);
        net_make_follow(&e, &f);
        send_event(only, &e);
        if (only) continue;
        g_follow_sent[sl] = f;
        g_follow_has[sl] = 1;
        net_say("net: race control: slot %d follows %d (file %d, first file %d) at %.2f s", sl,
                f.follow == NET_FOLLOW_NONE ? -1 : f.follow, f.file, f.file0, race_active() ? race_clock() : -1.0);
    }
}

/* A client: the car its own driver follows, from the server (the others' are passed over). */
void follow_in(const NetEvent *e) {
    NetFollow f;
    if (!net_read_follow(e, &f) || (int)e->slot != g_own_slot) return;
    if (!g_follow_in_ok || f.follow != g_follow_in.follow || f.file != g_follow_in.file)
        net_say("net: race control: this driver follows %d (file %d, first file %d) at %.2f s",
                f.follow == NET_FOLLOW_NONE ? -1 : f.follow, f.file, f.file0, race_active() ? race_clock() : -1.0);
    g_follow_in = f;
    g_follow_in_ok = 1;
}

int net_follow_view(int *ai, int *file, int *file0) {
    const NetFollow *f = &g_follow_in;
    *ai = -1;
    *file = *file0 = 0;
    if (g_role != NET_ROLE_CLIENT || !g_follow_in_ok || f->follow == NET_FOLLOW_NONE) return 0;
    if ((int)f->serial != g_follow_serial) return 0;
    *file = f->file;
    *file0 = f->file0;
    if (f->follow == NET_SC_SLOT) return 2;
    if (f->follow >= NET_SLOTS || !g_slot[f->follow].used || g_slot[f->follow].ai < 0) return 0;
    *ai = g_slot[f->follow].ai;
    return 1;
}

void send_session_ev(Peer *only) {
    NetEvent e;
    NetSessionEv se;
    uint8_t pl[NET_PAYLOAD];
    int how = 0;
    memset(&e, 0, sizeof(e));
    memset(&se, 0, sizeof(se));
    se.serial = (uint16_t)race_session_serial(&how);
    se.how = (uint8_t)(how >= 0 && how <= 2 ? how : 0);
    se.session = (uint8_t)race_session_kind();
    se.clock = race_clock();
    e.slot = 255;
    e.stamp_ms = (uint32_t)(se.clock > 0 ? se.clock * 1000.0 : 0);
    net_make_session_ev(&e, &se);
    if (only) send_rel(only, NET_EVENT, pl, net_write_event(pl, NET_PAYLOAD, &e));
    else broadcast_rel(NET_EVENT, pl, net_write_event(pl, NET_PAYLOAD, &e), 0);
}

/* A new session on the server (the next one, Restart Race, Restart Weekend, its automatic advance, /restartwarmup):
   every client follows it (spec_multijoueur 8.1: class 3 subtypes 0 and 44), its race control and grid start again, its
   edited grid forgotten. */
void host_session_watch(void) {
    int how = 0, serial = race_active() ? (int)(race_session_serial(&how) & 0xFFFFu) : -1;
    if (serial < 0 || serial == g_host_serial) return;
    if (g_host_serial >= 0) {
        send_session_ev(0);
        net_say("net: the session changes to %d (%s, %.1f s): the clients follow", race_session_kind(),
            how == 1 ? "the race again" : how == 2 ? "the weekend again" : "the next one", race_clock());
        forget_states();
        nc_session("a new session", 0);
    }
    g_host_serial = serial;
    g_si.session = (uint8_t)race_session_kind();
    if (race_session_is_race() && net_option("Allow Spectators", 1) < 0.5f) {
        /* "Spectators Disallowed In Race": the spectators go when the race begins. */
        int k;
        for (k = 0; g_peer && k < NET_PEERS; k++) {
            Peer *pe = &g_peer[k];
            NetBye b = {1, "Spectators Disallowed In Race"};
            uint8_t pl[NET_PAYLOAD];
            if (!pe->on || !pe->spectator || pe->closing) continue;
            send_rel(pe, NET_BYE, pl, net_write_bye(pl, NET_PAYLOAD, &b));
            pe->closing = 1;
            pe->close_at = thread_now_s() + 2.0;
        }
    }
    g_ctl_ok = 0;
    g_grid_edited = 0;
    g_grid_sent.count = 0;
    g_stand_sent.count = 0;
    follow_reset();
}

/* The host's automatic advance (spec_multijoueur 8.6): Server Session End Timeout seconds after its session ended, the next
   session (none after the race). */
void host_auto_advance(double now) {
    static double over_since = -1;
    static int over_kind = -1;
    float timeout = net_option("Server Session End Timeout", 300);
    if (!race_active() || !race_session_over()) {
        over_since = -1;
        return;
    }
    if (over_since < 0 || over_kind != race_session_kind()) {
        over_since = now;
        over_kind = race_session_kind();
        return;
    }
    if (now - over_since < timeout) return;
    over_since = -1;
    if (race_next_session()) net_say("net: Server Session End Timeout (%.0f s): the next session", (double)timeout);
}

/* A client's session follows the server's (spec_multijoueur 8.1): its kind begun (race_goto_session: the weekend's
   session of that kind from its start, as the game's client copies the server's session state), a restart begun again;
   at the first session after the track's load only when the kind differs. A client without a slot ("Not Ready In Time
   For Race", spec_multijoueur 8.3) asks again for one at the next session. */
void client_session_follow(void) {
    int first = g_follow_serial < 0;
    if (g_srv_serial < 0 || g_srv_serial == g_follow_serial || !race_active()) return;
    if (!(first && race_session_kind() == g_srv_kind)) race_goto_session(g_srv_kind);
    net_say("net: Next session: %d (the server's, serial %d%s), now %d", g_srv_kind, g_srv_serial,
        g_srv_how == 1 ? ", the race again" : g_srv_how == 2 ? ", the weekend again" : "", race_session_kind());
    g_si.session = (uint8_t)g_srv_kind;
    g_follow_serial = g_srv_serial;
    /* step 5: this machine's session numbered as the server's (a backup that takes the server over goes on with them) */
    race_net_serial((unsigned)g_follow_serial);
    if (!first) g_synced = 0;
    forget_states();
    race_net_control_set(0);
    race_net_order(0, 0);
    if (g_ctl_in_ok && g_ctl_in.serial == (uint16_t)g_follow_serial) race_net_control_set(&g_ctl_in);
    if (g_ready_sent && g_own_slot < 0 && net_option("Spectator Mode", 0) < 0.5f) {
        g_ready_sent = 0;
        net_client_ready();
    }
}
