/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The cars of the multiplayer: the cars in use (protocol 19), the files' sums, the crossings, the remote cars' pit
   stops (protocol 15), the damaged cars seen by the others (protocol 20), the car states, the cars' effects, and the
   remote cars the steps drive. */

#include "net.h"

#include "ai.h"
#include "apps.h"
#include "build_id.h"
#include "common.h"
#include "fsutil.h"
#include "net_internal.h"
#include "netaddr.h"
#include "netauth.h"
#include "netcar.h"
#include "netdl.h"
#include "netmet.h"
#include "netflow.h"
#include "nethash.h"
#include "netrel.h"
#include "netreplay.h"
#include "physics.h"
#include "plat.h"
#include "port.h"
#include "race.h"
#include "replay.h"
#include "results.h"
#include "rfm.h"
#include "settings.h"
#include "track.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#define HZ_CLIENT_LEAST 4.0f /* the game's slowest client car (10.2) */

#define HZ_RELAY_LEAST 6.0f  /* the game's slowest relayed car (10.4) */

#define RATE_ROOM 1.25f      /* the bytes a stream may use over its cars' own: the effects and the session's messages
                                beside them (the relay's carry, 10.4: a quarter of a second's budget) */

/* A client's own car's sending. */
static double g_send_t;

/* Crossings of this machine's cars, from the steps (net_cross), sent by net_frame. */
static struct {
    int slot, line, lap;
    double t;
    float into;
    uint8_t fuel;
} g_xout[XQ];

static int g_test_cheat_on;

static float g_test_cheat_off[3];

static double g_test_cheat_line;

static void host_hubs(Peer *only);

/* ---- protocol 19: the cars in use (docs/MULTIPLAYER.md, "The cars in use"; ~MP Used Cars) ----
   The game's Unique Vehicle Check (spec_multijoueur 13.5) refuses a driver's car only once his track is loaded and his
   ready message read: he joined, loaded, then is sent away. The port's server with the check on says which cars its
   slots hold (the check's own list, host_ready: every car of the session, the AI's too) and whose; the client's vehicle
   list marks them and refuses one before LOAD CIRCUIT (apps.c). The server's check stays the game's, the last word when
   two drivers take one car at the same time. */

/* A held car's tag: its driver's player key (the one he proved at his join, back_slot's) hashed with the server's
   identifier, so that its driver knows his car and a list of one server says nothing of its drivers on another. */
static void used_tag(const uint8_t key[32], const uint8_t sid[8], uint8_t tag[8]) {
    uint8_t m[32], out[NETAUTH_KEY];
    memset(m, 0, sizeof(m));
    memcpy(m, "Open-rFactor cars in use", 24);
    memcpy(m + 24, sid, 8);
    netauth_derive(key, m, sizeof(m), out);
    memcpy(tag, out, 8);
    netauth_wipe(out, sizeof(out));
}

/* The server says its cars in use: Unique Vehicle Check on, and the port's choice. */
int used_on(void) {
    return g_role == NET_ROLE_HOST && port_on(PORT_MP_USED_CARS) && net_option("Unique Vehicle Check", 0) > 0.5f;
}

UsedCarsServer g_usrv;

/* The cars the check compares a driver's VEH with: every used slot that has a VEH. */
int used_build(NetUsedCar *car) {
    int s, n = 0;
    for (s = 0; s < NET_SLOTS && n < NET_USED_MAX; s++) {
        const Slot *sl = &g_slot[s];
        if (!sl->used || !sl->veh[0]) continue;
        memset(&car[n], 0, sizeof(car[n]));
        car[n].slot = (uint8_t)s;
        car[n].held = (uint8_t)(sl->held ? 1 : 0);
        if (sl->held && !bytes_all_zero(sl->pkey, 32)) used_tag(sl->pkey, g_sid, car[n].tag);
        str_copy(car[n].veh, sizeof(car[n].veh), sl->veh);
        str_copy(car[n].name, sizeof(car[n].name), sl->name);
        n++;
    }
    return n;
}

/* The parts of a list: reliable to a connection (pe), else bare to a list's query (its nonce). */
void used_parts(const NetUsedCar *car, int n, uint32_t nonce, Peer *pe, int sock, const PlatAddr *to) {
    static NetUsed u;
    uint8_t pl[NET_PAYLOAD];
    int p, parts = n > 0 ? (n + NET_USED_PART - 1) / NET_USED_PART : 1;
    for (p = 0; p < parts; p++) {
        int c = n - p * NET_USED_PART, len;
        if (c > NET_USED_PART) c = NET_USED_PART;
        if (c < 0) c = 0;
        memset(&u, 0, sizeof(u));
        u.nonce = nonce;
        memcpy(u.sid, g_sid, 8);
        u.serial = g_usrv.serial;
        u.part = (uint8_t)p;
        u.parts = (uint8_t)parts;
        u.total = (uint8_t)n;
        u.count = (uint8_t)c;
        if (c) memcpy(u.car, car + p * NET_USED_PART, (size_t)c * sizeof(NetUsedCar));
        len = net_write_used(pl, NET_PAYLOAD, &u);
        if (len <= 0) return;
        if (pe) send_rel(pe, NET_USED, pl, len);
        else send_bare(sock, to, NET_USED, pl, len);
    }
}

/* The list made again: changed, its serial moves on and every connection gets it (the drivers still choosing their car
   on CLIENT TEAM SELECT, and those who may come back to it); only: a connection that gets it anyway (its acceptance). */
static void used_refresh(Peer *only) {
    static NetUsedCar car[NET_USED_MAX];
    int n, k, changed;
    if (!used_on() || !g_peer) return;
    n = used_build(car);
    changed = n != g_usrv.n || (n && memcmp(car, g_usrv.car, (size_t)n * sizeof(NetUsedCar)) != 0);
    if (changed) {
        g_usrv.serial++;
        g_usrv.n = n;
        if (n) memcpy(g_usrv.car, car, (size_t)n * sizeof(NetUsedCar));
        net_say("net: the cars in use: %d (list %u)", n, (unsigned)g_usrv.serial);
    }
    for (k = 0; k < NET_PEERS; k++) {
        Peer *pe = &g_peer[k];
        if (!pe->on || pe->closing || (!changed && pe != only)) continue;
        used_parts(g_usrv.car, g_usrv.n, 0, pe, -1, 0);
    }
}

void used_frame(double now) {
    if (now - g_usrv.t < 0.5) return;
    g_usrv.t = now;
    used_refresh(0);
}

UsedCarsClient g_ucl;

void used_forget(void) {
    memset(&g_ucl, 0, sizeof(g_ucl));
}

void used_in(const NetUsed *u) {
    int p;
    if (memcmp(u->sid, g_ucl.sid, 8) != 0) return;
    if (!g_ucl.rx_on || u->serial != g_ucl.rx_serial || u->parts != g_ucl.rx_parts || u->total != g_ucl.rx_total) {
        g_ucl.rx_on = 1;
        g_ucl.rx_serial = u->serial;
        g_ucl.rx_parts = u->parts;
        g_ucl.rx_total = u->total;
        memset(g_ucl.rx_got, 0, sizeof(g_ucl.rx_got));
    }
    if (g_ucl.rx_got[u->part]) return;
    g_ucl.rx_got[u->part] = 1;
    /* (the reader keeps part x NET_USED_PART + count within total, at most NET_USED_MAX) */
    if (u->count) memcpy(g_ucl.rx + u->part * NET_USED_PART, u->car, (size_t)u->count * sizeof(NetUsedCar));
    for (p = 0; p < u->parts && g_ucl.rx_got[p]; p++) {
    }
    if (p < u->parts) return;
    g_ucl.have = 1;
    g_ucl.n = u->total;
    if (u->total) memcpy(g_ucl.car, g_ucl.rx, (size_t)u->total * sizeof(NetUsedCar));
    g_ucl.rx_on = 0;
    {
        char line[600];
        size_t at = (size_t)snprintf(line, sizeof(line), "net: the server's cars in use (list %u): %d", (unsigned)u->serial, u->total);
        for (p = 0; p < u->total && at < sizeof(line); p++)
            at += (size_t)snprintf(line + at, sizeof(line) - at, "%s %s (%s%s)", p ? "," : ":", g_ucl.car[p].veh, g_ucl.car[p].name,
                                   g_ucl.car[p].held ? ", held" : "");
        net_say("%s", line);
    }
}

/* This player's own car among them: his slot in the session, or a car held for him (its tag, his player key's). */
static int used_mine(const NetUsedCar *c) {
    const uint8_t *key = netmet_player_key();
    uint8_t tag[8];
    if (g_role == NET_ROLE_CLIENT && g_own_slot >= 0 && c->slot == g_own_slot) return 1;
    if (!c->held || !key || bytes_all_zero(c->tag, 8)) return 0;
    used_tag(key, g_ucl.sid, tag);
    return memcmp(tag, c->tag, 8) == 0;
}

void net_used_ask(int row) {
    NetQuery q;
    uint8_t pl[NET_PAYLOAD];
    if (row < 0 || row >= g_list_n || g_lsock < 0 || g_role != NET_ROLE_NONE) return;
    if (!g_ucl.have || memcmp(g_ucl.sid, g_list[row].si.sid, 8) != 0) {
        used_forget();
        memcpy(g_ucl.sid, g_list[row].si.sid, 8);
    }
    if (!port_on(PORT_MP_USED_CARS) || !(g_list[row].si.bits & NET_SI_USED_CARS) || g_list[row].version != NET_PROTOCOL ||
        !sid_set(g_list[row].si.sid))
        return;
    memset(&q, 0, sizeof(q));
    q.nonce = g_list_nonce;
    q.ask = NET_ASK_USED;
    g_ucl.nonce = g_list_nonce;
    g_ucl.from = g_list[row].qaddr;
    send_bare(g_lsock, &g_list[row].qaddr, NET_QUERY, pl, net_write_query(pl, NET_PAYLOAD, &q));
    net_say("net: \"%s\" asked for its cars in use", g_list[row].si.name);
}

int net_used_car(const char *veh, char *name, size_t cap) {
    int k;
    if (!port_on(PORT_MP_USED_CARS) || g_role != NET_ROLE_CLIENT || !g_ucl.have || !veh || !veh[0] ||
        memcmp(g_ucl.sid, g_si.sid, 8) != 0)
        return 0;
    for (k = 0; k < g_ucl.n; k++) {
        const NetUsedCar *c = &g_ucl.car[k];
        if (strcasecmp(c->veh, veh) != 0 || used_mine(c)) continue;
        if (name && cap) str_copy(name, cap, c->name);
        return 1;
    }
    return 0;
}

void net_used_line(char *out, size_t cap) {
    size_t at;
    int k;
    if (!cap) return;
    at = (size_t)snprintf(out, cap, "%s, %d car(s)", g_ucl.have ? "a list" : "no list", g_ucl.have ? g_ucl.n : 0);
    for (k = 0; g_ucl.have && k < g_ucl.n && at < cap; k++) {
        const NetUsedCar *c = &g_ucl.car[k];
        at += (size_t)snprintf(out + at, cap - at, "%s %s by %s%s%s", k ? "," : ":", c->veh, c->name, c->held ? " (held)" : "",
                               used_mine(c) ? " (this player's)" : "");
    }
}

/* The password's proof (netauth.h): the channel's key from the server's join key pair (made again from the cookie) and
   the client's public key, the box opened, its HMAC compared with the one the server's Argon2id key gives. Three
   failures from an address, then a growing wait: "Bad password." meanwhile, nothing checked. 0: the join refused. */
static int join_password_ok(const PlatAddr *from, const NetJoin *j) {
    uint8_t secret[NETAUTH_KEY], spub[NETAUTH_KEY], key[NETAUTH_KEY], got[NETAUTH_PROOF], mine[NETAUTH_PROOF], ad[32];
    double now = thread_now_s(), wait = pw_wait_left(from, now);
    int ok;
    if (wait > 0) {
        char t[64];
        addr_text(from, t, sizeof(t));
        net_say("net: a join from %s while it waits (%.0f s left): Bad password.", t, wait);
        refuse(from, NET_REFUSE_PASSWORD, "Bad password.");
        return 0;
    }
    join_keys(j->cookie, j->pub, secret, spub);
    memcpy(ad, j->cookie, 16);
    memcpy(ad + 16, j->nonce, 16);
    ok = netauth_channel(secret, j->pub, j->pub, spub, j->nonce, j->cookie, key) &&
         netauth_open(key, j->box_nonce, ad, j->box_mac, j->box, got);
    if (ok) {
        netauth_proof(g_pw_key, j->cookie, j->nonce, j->pub, spub, mine);
        ok = netauth_equal(got, mine);
    }
    netauth_wipe(secret, sizeof(secret));
    netauth_wipe(key, sizeof(key));
    netauth_wipe(got, sizeof(got));
    netauth_wipe(mine, sizeof(mine));
    if (!ok) {
        pw_failed(from, now);
        refuse(from, NET_REFUSE_PASSWORD, "Bad password.");
        return 0;
    }
    pw_ok(from);
    return 1;
}

/* protocol 12: the player remembered (netmet.h), its list socket's addresses kept only on the join's own host (a
   client names its own machine, never another) */
static void join_remember_player(const PlatAddr *from, const NetJoin *j) {
    PlatAddr la[2];
    int ln = 0;
    memset(la, 0, sizeof(la));
    if (!from->v6) {
        memcpy(la[ln].ip, j->list4, 4);
        la[ln].port = (unsigned short)(j->list4[4] << 8 | j->list4[5]);
        if (la[ln].port && na_host_eq(&la[ln], from)) ln++;
    } else {
        la[ln].v6 = 1;
        memcpy(la[ln].ip, j->list6, 16);
        la[ln].port = (unsigned short)(j->list6[16] << 8 | j->list6[17]);
        if (la[ln].port && na_host_eq(&la[ln], from)) ln++;
    }
    netmet_met(j->key, j->name, 0, la, ln);
}

void host_join(const PlatAddr *from, const uint8_t *p, int n) {
    NetJoin j;
    uint8_t want[16];
    long bucket = (long)(thread_now_s() / 10.0);
    Peer *pe;
    int k, back;
    if (!net_read_join(p, n, &j)) {
        refused(__func__);
        return;
    }
    cookie_of(from, j.nonce, bucket, want);
    if (memcmp(want, j.cookie, 16) != 0) {
        cookie_of(from, j.nonce, bucket - 1, want);
        if (memcmp(want, j.cookie, 16) != 0) {
            refused(__func__);
            return;
        }
    }
    pe = peer_by_addr(from);
    /* The same join again: its acceptance is already on its way (the reliable layer sends it again). */
    if (pe && memcmp(pe->join_nonce, j.nonce, 16) == 0) return;
    if (g_pw_on && !join_password_ok(from, &j)) return;
    /* Another join from its address (the program started again): the old connection goes. */
    if (pe) drop_peer(pe, "joined again", 1);
    if (banned(from, j.name, j.unique_id)) {
        refuse(from, NET_REFUSE_BANNED, "You are banned from this server.");
        return;
    }
    /* step 5: a driver who comes back for the car the server's AI holds (his secret's proof, or his player key): his
       place is kept, the session's closing and the players' count do not refuse him */
    back = back_slot(&j);
    build_si();
    if (back < 0 && 1 + peers_on() >= (int)net_option("Max MP Players", 16)) {
        refuse(from, NET_REFUSE_FULL, "The game is full.");
        return;
    }
    if (j.spectator && net_option("Allow Spectators", 1) < 0.5f) {
        refuse(from, NET_REFUSE_CLOSED, "Spectators Disallowed");
        return;
    }
    if (back < 0 && (g_si.bits & NET_SI_CLOSED) && !(j.spectator && net_option("Spectators When Closed", 0) > 0.5f)) {
        refuse(from, NET_REFUSE_CLOSED, "Current session closed.");
        return;
    }
    for (k = 0; k < NET_PEERS && g_peer[k].on; k++) {
    }
    if (k == NET_PEERS) {
        refuse(from, NET_REFUSE_FULL, "The game is full.");
        return;
    }
    /* the platforms this server takes (~Accept Platforms, ticked at its creation): a filter of the list, and a refusal */
    if (j.platform >= 1 && j.platform <= 3 && !((int)port_value(PORT_ACCEPT_PLATFORMS) & (1 << (j.platform - 1)))) {
        refuse(from, NET_REFUSE_PLATFORM, "This server does not take this platform.");
        return;
    }
    /* protocol 27: the same crew packs as this server's, or no join (net_crews.c) */
    if (!crews_join_ok(from, &j)) return;
    pe = &g_peer[k];
    memset(pe, 0, sizeof(*pe));
    pe->on = 1;
    pe->fixed_serial = -2;
    pe->addr = *from;
    memcpy(pe->join_nonce, j.nonce, 16);
    do {
        plat_random(&pe->token, sizeof(pe->token));
    } while (pe->token == 0);
    netrel_init(&pe->conn, thread_now_s());
    pe->node = g_next_node++;
    if (g_next_node > 104) g_next_node = 1;
    str_copy(pe->name, sizeof(pe->name), j.name);
    join_remember_player(from, &j);
    pe->nation = j.nation;
    pe->platform = j.platform;
    pe->spectator = j.spectator;
    pe->uid = j.unique_id;
    pe->hz = j.hz;
    pe->slot = -1;
    pe->ride = -1;
    pe->joined = pe->last_car = thread_now_s();
    pe->relay_t = thread_now_s();
    plat_random(pe->secret, sizeof(pe->secret));
    pe->back = back + 1;
    {
        char a[64];
        addr_text(from, a, sizeof(a));
        net_say("net: %s (node %d, %s) joining from %s, its rate %u Hz (the cars to it at %.0f Hz at most)%s", pe->name, pe->node,
            pe->platform == 1 ? "PC" : "other", a, pe->hz, (double)hz_with(pe->hz), back >= 0 ? ", for his held car" : "");
    }
    {
        /* step 5: the channel's key of this join, kept for the connection (its half made again from the cookie) */
        uint8_t secret[NETAUTH_KEY], spub[NETAUTH_KEY];
        join_keys(j.cookie, j.pub, secret, spub);
        if (!netauth_channel(secret, j.pub, j.pub, spub, j.nonce, j.cookie, pe->chan)) memset(pe->chan, 0, sizeof(pe->chan));
        netauth_wipe(secret, sizeof(secret));
        memcpy(pe->cookie, j.cookie, 16);
        /* its player key, proved by its signature of this join (zeros: none proved) */
        if (mg_key_proved(&j)) memcpy(pe->pkey, j.key, 32);
    }
    send_session(pe);
    /* protocol 19: the cars in use, for its vehicle choice (CLIENT TEAM SELECT) */
    used_refresh(pe);
    /* The session's files offered once it is accepted (after its password: nothing before it, netdl.h). */
    netdl_host_offer((int)(pe - g_peer));
}

void broadcast_rel(int type, const uint8_t *pl, int n, const Peer *except) {
    int k;
    for (k = 0; g_peer && k < NET_PEERS; k++) {
        Peer *pe = &g_peer[k];
        if (!pe->on || pe == except || !pe->ready || pe->closing) continue;
        send_rel(pe, type, pl, n);
    }
}

void send_vehicle_all(int s, const Peer *except) {
    NetVehicle v;
    uint8_t pl[NET_PAYLOAD];
    vehicle_of(s, &v);
    co_take(&g_slot[s], &v);
    g_slot[s].gpit = v.pit;
    g_slot[s].gspot = v.spot;
    broadcast_rel(NET_VEHICLE, pl, net_write_vehicle(pl, NET_PAYLOAD, &v), except);
    if (g_role == NET_ROLE_HOST && s == g_host_own) host_own_drivers(s);
}

/* The server's garages (spec_multijoueur 8.10): a car's garage found or changed since its record went (the host's player
   searched at its first placement, the race's search again, a car added) goes again to every client. */
void host_garage_watch(void) {
    int s;
    for (s = 0; s < NET_SLOTS; s++) {
        int pit, spot;
        if (!g_slot[s].used || (g_slot[s].role & NET_VR_SPECTATOR)) continue;
        slot_garage(s, &pit, &spot);
        if (pit == g_slot[s].gpit && spot == g_slot[s].gspot) continue;
        send_vehicle_all(s, 0);
        net_say("net: slot %d (%s): garage %d/%d sent", s, g_slot[s].name, pit, spot);
    }
}

/* A client's car joins the session (spec_multijoueur 8.2): its slot, its car added to the field as a remote car, the
   verify with every car's laps, every vehicle record to it and its own to the others. */
/* A spectator: no slot, every car and the session's messages (spec_multijoueur 6.1). */
/* What a node without a car of its own gets at its join (a spectator; a driver refused a slot in the race, "Not Ready In
   Time For Race", who stays without a car until the next session): every car's record, as the game's nodes all have
   every slot's (he watches every car and may ride one), the session, race control, the server's weather (class 1
   subtype 4 goes to every node: the time of day and the weather are the server's for him too), the hubs, the backup. */
static void send_watcher_state(Peer *pe) {
    NetVehicle vh;
    uint8_t pl[NET_PAYLOAD];
    int k;
    for (k = 0; k < NET_SLOTS; k++) {
        if (!g_slot[k].used) continue;
        vehicle_of(k, &vh);
        send_rel(pe, NET_VEHICLE, pl, net_write_vehicle(pl, NET_PAYLOAD, &vh));
    }
    send_session_ev(pe);
    host_control(thread_now_s(), pe);
    host_weather(pe);
    /* protocol 20: every car's hubs as they stand */
    host_hubs(pe);
    ready_start_send(pe);
    mg_name_send(pe);
}

static void ready_spectator(Peer *pe, const NetVerify *v) {
    uint8_t pl[NET_PAYLOAD];
    char line[160];
    pe->spectator = 1;
    send_rel(pe, NET_VERIFY, pl, net_write_verify(pl, NET_PAYLOAD, v));
    send_watcher_state(pe);
    net_say("net: %s has joined as a spectator", pe->name);
    snprintf(line, sizeof(line), "%s has entered the game.", pe->name);
    system_message(line);
    admin_by_key(pe);
}

/* A driver coming back: the same name, Unique ID, VEH and upgrade code get his laps back. */
static void ready_returned_driver(const Peer *pe, const NetReady *r, int ai) {
    char line[160];
    int k;
    for (k = g_gone_n - 1; k >= 0; k--) {
        if (strcmp(g_gone[k].name, pe->name) != 0) continue;
        if (g_gone[k].uid == pe->uid && strcasecmp(g_gone[k].veh, r->veh) == 0 && memcmp(g_gone[k].upgrade, r->upgrade, 8) == 0) {
            ai_remote_laps(ai, g_gone[k].laps);
            snprintf(line, sizeof(line), "%s returned with matching vehicle/upgrades: restoring score (%d laps)", pe->name, g_gone[k].laps);
        } else {
            snprintf(line, sizeof(line), "%s may have returned with a different vehicle or upgrades (all session joins recorded)", pe->name);
        }
        system_message(line);
        g_gone[k] = g_gone[--g_gone_n];
        break;
    }
}

void host_ready(Peer *pe, const uint8_t *p, int n) {
    NetReady r;
    if (!net_read_ready(p, n, &r)) {
        refused(__func__);
        return;
    }
    host_ready_take(pe, &r);
}

void host_ready_take(Peer *pe, const NetReady *rp) {
    NetReady r = *rp;
    NetVerify v;
    NetVehicle vh;
    uint8_t pl[NET_PAYLOAD];
    int e, ai, s, k, vs;
    char line[160];
    memset(&v, 0, sizeof(v));
    v.slot = 255;
    v.clock = race_clock();
    if (pe->slot >= 0) return;
    pe->ready = 1;
    str_copy(pe->rveh, sizeof(pe->rveh), r.veh);
    memcpy(pe->rcode, r.upgrade, 8);
    /* step 5: a driver back for his held car takes it as a hot swap's co-driver does (below, back_ready) */
    if (pe->back && back_ready(pe)) return;
    if (r.spectator || pe->spectator) {
        ready_spectator(pe, &v);
        return;
    }
    /* No slot in the race: "Not Ready In Time For Race" (the port's ready start, ~MP Ready Start, gives one while its
       countdown runs: net_ready.c). He watches the race meanwhile, the server's weather with it. */
    if (race_session_is_race() && !ready_start_open()) {
        v.why = 1;
        send_rel(pe, NET_VERIFY, pl, net_write_verify(pl, NET_PAYLOAD, &v));
        send_watcher_state(pe);
        net_say("net: %s: Not Ready In Time For Race", pe->name);
        return;
    }
    /* Unique Vehicle Check (spec_multijoueur 13.5). */
    if (net_option("Unique Vehicle Check", 0) > 0.5f) {
        for (s = 0; s < NET_SLOTS; s++) {
            if (g_slot[s].used && strcasecmp(g_slot[s].veh, r.veh) == 0) {
                NetBye b = {5, "Unique Vehicle Check"};
                send_rel(pe, NET_BYE, pl, net_write_bye(pl, NET_PAYLOAD, &b));
                pe->closing = 1;
                pe->close_at = thread_now_s() + 2.0;
                return;
            }
        }
    }
    /* its car's model made on the models' load thread first, its slot given once it is in (net_models.c) */
    if (net_model_wait_driver(pe, &r)) return;
    e = apps_net_entry_add(r.veh, pe->name, r.upgrade);
    /* A car of the session from now on (Add AI's way: its results' entry with it), a remote car (its client drives it). */
    ai = e >= 0 ? net_field_add_remote() : -1;
    if (ai < 0) {
        /* "Server Does Not Recognize Vehicle" (spec_multijoueur 13.5). */
        NetBye b = {5, "Server Does Not Recognize Vehicle"};
        send_rel(pe, NET_BYE, pl, net_write_bye(pl, NET_PAYLOAD, &b));
        pe->closing = 1;
        pe->close_at = thread_now_s() + 2.0;
        net_say("net: %s's vehicle %s not added (%s)", pe->name, r.veh, e < 0 ? "not installed" : "the field is full");
        return;
    }
    vs = ai_slot(ai);
    s = vs > 0 && vs < NET_SLOTS ? slot_free_for(vs) : -1;
    if (s <= 0 || s >= NET_SLOTS) {
        ai_boot(ai);
        return;
    }
    if (net_model_temp_shown()) {
        /* Delay Vehicle Graphics: shown with the temporary vehicle until the monitor or the next session. */
        ai_net_temp_body(ai, race_net_temp_body());
        net_say("net: %s's car shown with the temporary vehicle meanwhile (Delay Vehicle Graphics)", pe->name);
    }
    slot_clear(s);
    g_slot[s].used = 1;
    g_slot[s].node = pe->node;
    g_slot[s].ai = ai;
    g_slot[s].vslot = vs;
    g_slot[s].role = 0;
    str_copy(g_slot[s].name, sizeof(g_slot[s].name), pe->name);
    str_copy(g_slot[s].veh, sizeof(g_slot[s].veh), r.veh);
    str_copy(g_slot[s].skin, sizeof(g_slot[s].skin), r.skin);
    memcpy(g_slot[s].upgrade, r.upgrade, 8);
    g_slot[s].nation = pe->nation;
    g_slot[s].uid = pe->uid;
    memcpy(g_slot[s].secret, pe->secret, 16);
    memcpy(g_slot[s].pkey, pe->pkey, 32);
    pe->slot = s;
    pe->last_car = thread_now_s();
    host_slots();
    dl_items_update();
    v.slot = (uint8_t)s;
    for (k = 0; k < NET_SLOTS && v.count < NET_SLOTS; k++) {
        if (!g_slot[k].used) continue;
        vehicle_of(k, &vh);
        v.car_slot[v.count] = (uint8_t)k;
        v.laps[v.count] = vh.laps;
        v.time_ms[v.count] = vh.time_ms;
        v.count++;
    }
    send_rel(pe, NET_VERIFY, pl, net_write_verify(pl, NET_PAYLOAD, &v));
    for (k = 0; k < NET_SLOTS; k++) {
        if (!g_slot[k].used || k == s) continue;
        vehicle_of(k, &vh);
        send_rel(pe, NET_VEHICLE, pl, net_write_vehicle(pl, NET_PAYLOAD, &vh));
    }
    /* Its own record too (the game sends every node the joiner's): its garage as this server searched it. */
    send_vehicle_all(s, 0);
    send_session_ev(pe);
    mg_name_send(pe);
    host_control(thread_now_s(), pe);
    host_follow(pe);
    host_grid(pe);
    /* The standings as they stand (sent to the others at their last change only), so that a joiner does not keep its
       own order until the next change. */
    host_standings(thread_now_s(), pe);
    host_weather(pe);
    /* protocol 20: every car's hubs as they stand */
    host_hubs(pe);
    /* protocol 23: the start's wait (a joiner during its countdown is waited for too) */
    ready_start_send(pe);
    {
        int gp, gs;
        slot_garage(s, &gp, &gs);
        net_say("net: %s(%d) %s has joined as a participant, vehicle %s, upgrade code %02x%02x%02x%02x %02x%02x%02x%02x, garage %d/%d", pe->name, s,
            "(remote car)", r.veh, r.upgrade[0], r.upgrade[1], r.upgrade[2], r.upgrade[3], r.upgrade[4], r.upgrade[5], r.upgrade[6], r.upgrade[7], gp, gs);
    }
    snprintf(line, sizeof(line), "%s has entered the game.", pe->name);
    system_message(line);
    admin_by_key(pe);
    /* A joiner after the qualifying order was edited. */
    if (g_grid_edited) system_message("New client joined after qualifying positions were manually edited.  Please re-check qualifying order!");
    ready_returned_driver(pe, &r, ai);
}

void host_check(Peer *pe, const uint8_t *p, int n) {
    NetCheck got, mine;
    char line[160];
    int k, j, bad = 0;
    static const char *const kind_name[] = {"", "GDB", "rFm", "vehicle", "HDV", "tyres", "engine", "gears", "terrain", "SCN", "AIW"};
    if (!net_read_check(p, n, &got) || pe->slot < 0) {
        refused(__func__);
        return;
    }
    file_sums(&mine, g_slot[pe->slot].veh);
    for (k = 0; k < got.count; k++) {
        int found = 0;
        for (j = 0; j < mine.count; j++) {
            if (mine.kind[j] != got.kind[k]) continue;
            found = 1;
            if (memcmp(mine.sha[j], got.sha[k], 32) != 0) {
                int resp = (int)net_option("Mismatch Response", 1);
                const char *what = got.kind[k] < (int)(sizeof(kind_name) / sizeof(kind_name[0])) ? kind_name[got.kind[k]] : "file";
                bad++;
                snprintf(line, sizeof(line), "%s \"%s\" mismatch%s", pe->name, what,
                         resp == 0 ? ": server allows mismatches" : resp == 3 ? ": will be kicked from qualifying or race" : ": will be kicked from race");
                if (net_option("Report Mismatches", 3) > 0.5f) system_message(line);
                if (resp == 2 || (resp >= 1 && race_session_is_race())) {
                    NetBye b = {5, "Mismatch Detected"};
                    uint8_t pl[NET_PAYLOAD];
                    send_rel(pe, NET_BYE, pl, net_write_bye(pl, NET_PAYLOAD, &b));
                    pe->closing = 1;
                    pe->close_at = thread_now_s() + 2.0;
                }
            }
        }
        (void)found;
    }
    net_say("net: %s's file check: %d sums, %d mismatch(es)", pe->name, got.count, bad);
}

/* ---- files' sums (SHA-256 of whole files through plat.h: the mod archives' members as files) ---- */

static int sha_file(const char *path, uint8_t out[32]) {
    NetSha256 h;
    uint8_t buf[16384];
    int fd = plat_open(path, PLAT_O_READ), n;
    if (fd < 0) return 0;
    net_sha256_init(&h);
    while ((n = plat_read(fd, buf, sizeof(buf))) > 0) net_sha256_add(&h, buf, (size_t)n);
    plat_close(fd);
    net_sha256_end(&h, out);
    return 1;
}

int file_sums(NetCheck *c, const char *veh_file) {
    const char *gdb = apps_track_path();
    const Rfm *rfm;
    memset(c, 0, sizeof(*c));
    if (gdb && gdb[0] && sha_file(gdb, c->sha[c->count])) c->kind[c->count++] = 1;
    rfm = apps_rfm();
    if (rfm && rfm->path[0] && sha_file(rfm->path, c->sha[c->count])) c->kind[c->count++] = 2;
    if (veh_file && veh_file[0]) {
        /* The vehicle: its VEH among the installed (the client's choice, by name). */
        const char *mine = apps_vehicle_path();
        char b[NET_VEH_MAX + 1];
        str_copy(b, sizeof(b), path_base(mine));
        if (strcasecmp(b, veh_file) == 0 && sha_file(mine, c->sha[c->count])) c->kind[c->count++] = 3;
    }
    return c->count;
}

/* ---- crossings ---- */

void net_cross(int vslot, int line, double crossing, float into, int lap, float fuel) {
    int s = -1;
    if (g_role == NET_ROLE_NONE || g_xout_n >= XQ || line < 0 || line > 2) return;
    if (vslot == 0) s = own_slot();
    else if (g_role == NET_ROLE_HOST && vslot > 0 && vslot < NET_SLOTS && (s = slot_by_vslot(vslot)) >= 0 && !g_slot[s].local) s = -1;
    if (s < 0) return;
    if (g_gap) net_say("mpgap cross out s=%d line=%d lap=%d t=%.3f", s, line, lap, crossing);
    g_xout[g_xout_n].slot = s;
    g_xout[g_xout_n].line = line;
    g_xout[g_xout_n].lap = lap < 0 ? 0 : lap > 9999 ? 9999 : lap;
    g_xout[g_xout_n].t = crossing;
    g_xout[g_xout_n].into = into < -1.0f ? -1.0f : into;
    g_xout[g_xout_n].fuel = (uint8_t)(fuel <= 0 ? 0 : fuel >= 1 ? 255 : (int)(fuel * 255.0f + 0.5f));
    g_xout_n++;
}

/* The server's safety car crossed a line (ai.c, on the steps' thread): slot 104's crossing to every client. */
void sc_cross(int line, double crossing) {
    if (g_role != NET_ROLE_HOST || g_xout_n >= XQ || line < 0 || line > 2) return;
    g_xout[g_xout_n].slot = NET_SC_SLOT;
    g_xout[g_xout_n].line = line;
    g_xout[g_xout_n].lap = 0;
    g_xout[g_xout_n].t = crossing;
    g_xout[g_xout_n].into = -1.0f;
    g_xout[g_xout_n].fuel = 0;
    g_xout_n++;
}

int net_take_cross(int ai_index, int *line, double *crossing, float *into) {
    int s = ai_index == -2 ? NET_SC_SLOT : slot_of_ai(ai_index);
    Slot *sl;
    if (s < 0) return 0;
    sl = &g_slot[s];
    if (sl->xq_n <= 0) return 0;
    *line = sl->xq_line[0];
    *crossing = sl->xq_t[0];
    *into = sl->xq_into[0];
    sl->xq_n--;
    memmove(sl->xq_line, sl->xq_line + 1, (size_t)sl->xq_n);
    memmove(sl->xq_t, sl->xq_t + 1, sizeof(double) * (size_t)sl->xq_n);
    memmove(sl->xq_into, sl->xq_into + 1, sizeof(float) * (size_t)sl->xq_n);
    return 1;
}

void cross_in(const NetEvent *e) {
    NetCrossing c;
    Slot *sl;
    if (!net_read_crossing(e, &c) || e->slot >= NET_SLOTS) return;
    sl = &g_slot[e->slot];
    {
        /* The server's safety car's crossings come for slot 104 (a client takes them). */
        int sc = e->slot == NET_SC_SLOT && g_role == NET_ROLE_CLIENT, no = (!sl->used && !sc) || sl->local || e->slot == g_own_slot || sl->xq_n >= XQ;
        if (g_gap || sc) net_say("%s cross in s=%d line=%d lap=%d t=%.3f%s", sc ? "net: the safety car's" : "mpgap", e->slot, c.line, c.lap, c.crossing,
                             no ? " (not taken)" : "");
        if (no) return;
    }
    sl->xq_line[sl->xq_n] = c.line;
    sl->xq_t[sl->xq_n] = c.crossing;
    sl->xq_into[sl->xq_n] = c.into_lap;
    sl->xq_n++;
}

void send_crossings(void) {
    int k;
    for (k = 0; k < g_xout_n; k++) {
        NetEvent e;
        NetCrossing c;
        uint8_t pl[NET_PAYLOAD];
        int n;
        memset(&e, 0, sizeof(e));
        c.line = (uint8_t)g_xout[k].line;
        c.lap = (uint16_t)g_xout[k].lap;
        c.crossing = g_xout[k].t;
        c.into_lap = g_xout[k].into;
        c.fuel = g_xout[k].fuel;
        e.slot = (uint8_t)g_xout[k].slot;
        e.stamp_ms = (uint32_t)(g_xout[k].t > 0 ? g_xout[k].t * 1000.0 : 0);
        net_make_crossing(&e, &c);
        n = net_write_event(pl, NET_PAYLOAD, &e);
        if (g_role == NET_ROLE_HOST) broadcast_rel(NET_EVENT, pl, n, 0);
        else send_rel(&g_srv, NET_EVENT, pl, n);
    }
    g_xout_n = 0;
}

/* ---- the pit stops (protocol 15): what the animated crew of a remote car follows ----

   The game applies its crew's event to a remote car (the replay's too); the port's animated crew
   (crew.h) of a remote car follows the stop its own machine serves: the state (in the lane, served, leaving), the crew's
   call and the car's approach, the service's start and release, each wheel's jacks, the fuel's flow, the tyres changed
   and a stop/go served alone. Each machine sends its own cars' (a client its car, the server its player's and its AI
   cars'), reliably, when it changes (0.25 s apart at most but at a change of state); the server passes a client's to the
   others. Its times are on the session clock, which every machine shares (spec_multijoueur 11.1). The stall, the garage
   and the wheels' places are each machine's own (the garages are the server's: they agree). */
static void stop_pack(const AiCrewStop *a, NetStop *o) {
    int w;
    memset(o, 0, sizeof(*o));
    if (!a || a->call < 0) return;
    o->state = (uint8_t)(a->heading ? 2 : a->stop ? 3 : 4);
    o->plan = (uint8_t)(a->plan & 15);
    o->stopgo = (uint8_t)(a->stopgo != 0);
    o->call = a->call;
    o->app = a->app;
    o->t0 = a->t0;
    o->until = a->until;
    for (w = 0; w < 4; w++) {
        o->up[w] = a->up[w];
        o->down[w] = a->down[w];
    }
    o->flow_t0 = a->flow_t0;
    o->flow_end = a->flow_end;
}

void stops_frame(double now) {
    int s;
    if (!race_active()) return;
    for (s = 0; s < NET_SLOTS; s++) {
        Slot *sl = &g_slot[s];
        AiCrewStop a;
        NetStop n;
        int have;
        if (!sl->used) continue;
        if (s == own_slot()) have = race_net_stop(&a);
        else if (g_role == NET_ROLE_HOST && sl->local && sl->ai >= 0 && ai_present(sl->ai) && !ai_remote(sl->ai)) have = ai_crew_stop(sl->ai, &a) && a.call >= 0;
        else continue;
        stop_pack(have ? &a : 0, &n);
        if (memcmp(&n, &sl->stop_sent, sizeof(n)) == 0 || (n.state == sl->stop_sent.state && now < sl->stop_t + 0.25)) continue;
        {
            NetEvent e;
            uint8_t pl[NET_PAYLOAD];
            int len;
            memset(&e, 0, sizeof(e));
            e.slot = (uint8_t)s;
            e.stamp_ms = net_stamp_ms(race_clock());
            net_make_stop(&e, &n);
            len = net_write_event(pl, NET_PAYLOAD, &e);
            if (g_role == NET_ROLE_HOST) broadcast_rel(NET_EVENT, pl, len, 0);
            else send_rel(&g_srv, NET_EVENT, pl, len);
            if (g_gap) net_say("mpgap stop out s=%d state=%d call=%.2f app=%.2f t0=%.2f until=%.2f plan=%d stopgo=%d", s, n.state, (double)n.call,
                           (double)n.app, (double)n.t0, (double)n.until, n.plan, n.stopgo);
        }
        sl->stop_sent = n;
        sl->stop_t = now;
    }
}

/* A remote car's stop (a client's on the server: passed to the other clients). */
void stop_in(const NetEvent *e, const uint8_t *pl, int len, const Peer *from) {
    NetStop n;
    AiCrewStop a;
    const Slot *sl;
    int w;
    if (!net_read_stop(e, &n) || e->slot >= NET_SLOTS) {
        refused(__func__);
        return;
    }
    if (from) broadcast_rel(NET_EVENT, pl, len, from);
    sl = &g_slot[e->slot];
    if (g_gap) net_say("mpgap stop in s=%d state=%d call=%.2f app=%.2f t0=%.2f until=%.2f plan=%d stopgo=%d", e->slot, n.state, (double)n.call,
                   (double)n.app, (double)n.t0, (double)n.until, n.plan, n.stopgo);
    if (!sl->used || sl->local || e->slot == own_slot() || sl->ai < 0 || !ai_remote(sl->ai)) return;
    memset(&a, 0, sizeof(a));
    a.call = n.state ? n.call : -1.0f;
    a.heading = n.state == 2;
    a.stop = n.state == 3;
    a.app = n.app;
    a.t0 = n.t0;
    a.until = n.until;
    for (w = 0; w < 4; w++) {
        a.up[w] = n.up[w];
        a.down[w] = n.down[w];
    }
    a.flow_t0 = n.flow_t0;
    a.flow_end = n.flow_end;
    a.plan = n.plan;
    a.stopgo = n.stopgo;
    ai_remote_stop(sl->ai, &a);
}

/* ---- the damaged cars seen by the others (protocol 20; docs/MULTIPLAYER.md, "The damaged cars seen by the others") ----

   The game sends a car's class 1 events to the other machines (spec_multijoueur 9.1), its dents among them (class 1
   sub-type 7, its point and vector), and they dent the car there as here; the port's hubs (~Hub Damage: a wheel moved,
   turned, rubbing or locked, the pieces hanging, the halves the air tore off) are the port's own and go the same way.
   Each machine sends its own cars' (a client its car, the server its player's and its AI cars') as its physics leaves
   them (race_replay.c dents_take), reliably: a dent lost would leave the body otherwise for good. The server passes a
   client's to the others and gives a joiner every car's hubs as they stand (a dent before its join it does not see, as
   in the game). */
#define DMG_RING 256
static struct {
    uint8_t slot;
    NetDamage d;
} g_dmg_out[DMG_RING];
static int g_dmg_out_n, g_dmg_lost;
double g_dmg_ev_out, g_dmg_b_out, g_dmg_ev_in; /* since the last statistics' line: events and bytes sent, events taken */

void net_damage_local(int car, const NetDamage *d) {
    int s, k;
    if (g_role == NET_ROLE_NONE || !race_active() || !d || d->kind > 1 || (d->kind == 0 && (d->count < 1 || d->count > NET_DMG_OPS))) return;
    s = car == 0 ? own_slot() : g_role == NET_ROLE_HOST ? slot_of_ai(car - 1) : -1;
    if (s < 0 || s >= NET_SLOTS || !g_slot[s].used || (car && !g_slot[s].local)) return;
    /* A body's operations join the last ones of the same car not sent yet. */
    if (d->kind == 0 && g_dmg_out_n > 0) {
        NetDamage *last = &g_dmg_out[g_dmg_out_n - 1].d;
        if (g_dmg_out[g_dmg_out_n - 1].slot == s && last->kind == 0 && last->count + d->count <= NET_DMG_OPS) {
            for (k = 0; k < d->count; k++) last->op[last->count++] = d->op[k];
            return;
        }
    }
    if (g_dmg_out_n >= DMG_RING) {
        g_dmg_lost++;
        return;
    }
    g_dmg_out[g_dmg_out_n].slot = (uint8_t)s;
    g_dmg_out[g_dmg_out_n].d = *d;
    g_dmg_out_n++;
}

static int ready_peers(const Peer *except) {
    int k, n = 0;
    for (k = 0; g_peer && k < NET_PEERS; k++) {
        const Peer *pe = &g_peer[k];
        if (pe->on && pe != except && pe->ready && !pe->closing) n++;
    }
    return n;
}

/* This machine's cars' damage of the frame's steps, out: to every client (the server), to the server (a client). */
void damage_frame(void) {
    int k;
    if (g_dmg_lost) {
        net_say("net: damage: %d change(s) of this machine's cars not sent (more than %d in a frame)", g_dmg_lost, DMG_RING);
        g_dmg_lost = 0;
    }
    for (k = 0; k < g_dmg_out_n; k++) {
        NetEvent e;
        uint8_t pl[NET_PAYLOAD];
        int len;
        memset(&e, 0, sizeof(e));
        e.slot = g_dmg_out[k].slot;
        e.stamp_ms = net_stamp_ms(race_clock());
        net_make_damage(&e, &g_dmg_out[k].d);
        len = net_write_event(pl, NET_PAYLOAD, &e);
        if (len <= 0) continue;
        if (g_role == NET_ROLE_HOST) {
            int n = ready_peers(0);
            broadcast_rel(NET_EVENT, pl, len, 0);
            g_dmg_ev_out += n;
            g_dmg_b_out += (double)n * len;
        } else {
            send_rel(&g_srv, NET_EVENT, pl, len);
            g_dmg_ev_out += 1;
            g_dmg_b_out += len;
        }
        if (g_gap) net_say("mpgap damage out s=%d kind=%d count=%d", e.slot, g_dmg_out[k].d.kind, g_dmg_out[k].d.count);
    }
    g_dmg_out_n = 0;
}

/* A remote car's damage (a client's own car's on the server: passed to the other clients). */
void damage_in(const NetEvent *e, const uint8_t *pl, int len, const Peer *from) {
    NetDamage d;
    const Slot *sl;
    if (!net_read_damage(e, &d) || e->slot >= NET_SLOTS) {
        refused(__func__);
        return;
    }
    g_dmg_ev_in += 1;
    if (from) {
        int n = ready_peers(from);
        broadcast_rel(NET_EVENT, pl, len, from);
        g_dmg_ev_out += n;
        g_dmg_b_out += (double)n * len;
    }
    sl = &g_slot[e->slot];
    if (g_gap) net_say("mpgap damage in s=%d kind=%d count=%d", e->slot, d.kind, d.count);
    if (!sl->used || sl->local || e->slot == own_slot() || sl->ai < 0 || !ai_remote(sl->ai)) return;
    race_damage_remote(sl->ai, &d);
}

/* Every car's hubs as they stand, to a joiner (only: one client). */
static void host_hubs(Peer *only) {
    int s;
    for (s = 0; s < NET_SLOTS; s++) {
        const Slot *sl = &g_slot[s];
        NetDamage d;
        NetEvent e;
        uint8_t pl[NET_PAYLOAD];
        int len, car;
        if (!sl->used || s == only->slot) continue;
        car = s == own_slot() ? 0 : sl->ai >= 0 ? 1 + sl->ai : -1;
        if (car < 0 || !race_net_hubs(car, &d)) continue;
        memset(&e, 0, sizeof(e));
        e.slot = (uint8_t)s;
        e.stamp_ms = net_stamp_ms(race_clock());
        net_make_damage(&e, &d);
        len = net_write_event(pl, NET_PAYLOAD, &e);
        if (len <= 0) continue;
        send_rel(only, NET_EVENT, pl, len);
        g_dmg_ev_out += 1;
        g_dmg_b_out += len;
    }
}

/* ---- car states ---- */

void decode_car(const NetCar *c, NetCarState *st) {
    ReplayCar rc;
    float acc[3];
    replay_car_unpack(c->data, &rc, acc);
    memset(st, 0, sizeof(*st));
    st->stamp = c->stamp_ms / 1000.0;
    st->session = g_si.session;
    memcpy(st->pos, rc.pos, sizeof(st->pos));
    memcpy(st->rot, rc.rot, sizeof(st->rot));
    memcpy(st->vel, rc.vel, sizeof(st->vel));
    memcpy(st->spin, rc.spin, sizeof(st->spin));
    memcpy(st->acc, acc, sizeof(st->acc));
    memcpy(st->susp, rc.susp, sizeof(st->susp));
    memcpy(st->wheel, rc.wheel, sizeof(st->wheel));
    st->engine = rc.engine;
    st->throttle = rc.throttle;
    st->brake = rc.brake;
    st->steer = rc.steer;
    st->gear = c->gear;
    st->headlights = rc.headlights;
    st->in_pits = rc.in_pits;
    st->driver = rc.driver;
    st->parts = rc.parts;
}

/* A slot's latest state packed (the server's pool and a client's own car): the recorder's sample of the car, its
   acceleration from the velocity of its sample before. */
int sample_slot(int s, int car) {
    ReplayCar rc;
    int gear = 0, k;
    float acc[3] = {0, 0, 0};
    Slot *sl = &g_slot[s];
    double t = race_clock();
    if (!race_net_car(car, &rc, &gear)) return 0;
    if (sl->prev_t > 0 && t - sl->prev_t > 1.0e-3 && t - sl->prev_t < 1.0) {
        for (k = 0; k < 3; k++) acc[k] = (rc.vel[k] - sl->prev_vel[k]) / (float)(t - sl->prev_t);
    }
    if (t != sl->prev_t) {
        memcpy(sl->prev_vel, rc.vel, sizeof(sl->prev_vel));
        sl->prev_t = t;
    }
    replay_car_pack(&rc, acc, sl->data);
    sl->gear = (int8_t)(gear < -1 ? -1 : gear > 40 ? 40 : gear);
    sl->stamp = t;
    memcpy(sl->pos, rc.pos, sizeof(sl->pos));
    memcpy(sl->vel, rc.vel, sizeof(sl->vel));
    sl->has = 1;
    if (g_gap && t != sl->gap_t) {
        sl->gap_t = t;
        net_say("mpgap own s=%d t=%.4f p=%.3f,%.3f,%.3f v=%.2f", s, t, (double)rc.pos[0], (double)rc.pos[1], (double)rc.pos[2],
            (double)sqrtf(rc.vel[0] * rc.vel[0] + rc.vel[1] * rc.vel[1] + rc.vel[2] * rc.vel[2]));
    }
    return 1;
}

static void store_car(int s, const NetCar *c) {
    Slot *sl = &g_slot[s];
    NetCarState st;
    if (c->short_form) {
        /* The short form (a far car): its position, orientation and velocity over the state kept. */
        float v[3];
        int k;
        if (!sl->rc.has) return;
        st = sl->rc.s;
        for (k = 0; k < 3; k++) {
            uint32_t u = (uint32_t)c->data[4 * k] | (uint32_t)c->data[4 * k + 1] << 8 | (uint32_t)c->data[4 * k + 2] << 16 |
                         (uint32_t)c->data[4 * k + 3] << 24;
            memcpy(&st.pos[k], &u, 4);
        }
        replay_quat_unpack((unsigned)c->data[12] | (unsigned)c->data[13] << 8 | (unsigned)c->data[14] << 16 | (unsigned)c->data[15] << 24, st.rot);
        {
            float speed = (float)(int16_t)(uint16_t)(c->data[16] | c->data[17] << 8) / 32.0f;
            for (k = 0; k < 3; k++) v[k] = -st.rot[6 + k] * speed;
        }
        memcpy(st.vel, v, sizeof(st.vel));
        memset(st.acc, 0, sizeof(st.acc));
        memset(st.spin, 0, sizeof(st.spin));
        st.stamp = c->stamp_ms / 1000.0;
    } else {
        decode_car(c, &st);
        memcpy(sl->data, c->data, NET_CAR_BYTES);
        sl->gear = c->gear;
        memcpy(sl->pos, st.pos, sizeof(sl->pos));
        memcpy(sl->vel, st.vel, sizeof(sl->vel));
        sl->stamp = st.stamp;
        sl->has = 1;
    }
    if (netcar_take(&sl->rc, &st)) g_cars_recv++;
    {
        /* The floor of the shown car (netcar_floor): the latest state's height over its ground. */
        float gy;
        int tri = 0;
        if (track_ground_mt(st.pos[0], st.pos[1] + 1.0f, st.pos[2], 0.5f, &tri, &gy, 0, 0)) sl->ride = st.pos[1] - gy;
        else sl->ride = -1.0e9f;
    }
}

/* The short form's bytes: the position (3 floats), the replay's packed quaternion, the velocity at 1/32 m/s. */
static void short_of(const Slot *sl, uint8_t *d) {
    ReplayCar rc;
    float acc[3];
    unsigned q;
    int k;
    replay_car_unpack(sl->data, &rc, acc);
    for (k = 0; k < 3; k++) {
        uint32_t u;
        memcpy(&u, &rc.pos[k], 4);
        d[4 * k] = (uint8_t)u, d[4 * k + 1] = (uint8_t)(u >> 8), d[4 * k + 2] = (uint8_t)(u >> 16), d[4 * k + 3] = (uint8_t)(u >> 24);
    }
    q = replay_quat_pack(rc.rot);
    d[12] = (uint8_t)q, d[13] = (uint8_t)(q >> 8), d[14] = (uint8_t)(q >> 16), d[15] = (uint8_t)(q >> 24);
    {
        /* The speed along the car's heading (its -z axis), 1/32 m/s. */
        float sp = -(rc.vel[0] * rc.rot[6] + rc.vel[1] * rc.rot[7] + rc.vel[2] * rc.rot[8]) * 32.0f;
        int q16 = sp > 32767 ? 32767 : sp < -32767 ? -32767 : (int)lrintf(sp);
        d[16] = (uint8_t)q16, d[17] = (uint8_t)((unsigned)q16 >> 8);
    }
}

void host_cars_in(Peer *pe, const uint8_t *p, int n) {
    NetCars cs;
    if (!net_read_cars(p, n, &cs)) {
        refused(__func__);
        return;
    }
    /* A client sends only its own car (docs/MULTIPLAYER.md, "Security for this step"). */
    if (cs.count != 1 || pe->slot < 0 || cs.car[0].slot != pe->slot || cs.car[0].short_form) {
        refused(__func__);
        return;
    }
    pe->last_car = thread_now_s();
    pe->cars_in++;
    store_car(pe->slot, &cs.car[0]);
    nc_state(pe, &cs.car[0]);
    resim_state(pe, &cs.car[0]);
}

void client_cars_in(const uint8_t *p, int n) {
    NetCars cs;
    int k;
    if (!net_read_cars(p, n, &cs)) {
        refused(__func__);
        return;
    }
    for (k = 0; k < cs.count; k++) {
        int s = cs.car[k].slot;
        if (s == g_own_slot || (!g_slot[s].used && s != NET_SC_SLOT)) continue;
        store_car(s, &cs.car[k]);
    }
}

/* ---- the cars' effects (protocol 15; spec_multijoueur 9.1: class 1, the effects of a car, go out through the same
   queue as the car states, the server's relay sending the waiting ones first, 10.4) ----

   The records the recorder takes (vfx.h VfxRecord: a car's compact state at most every 0.125 s and only when it changed,
   or every 4 s; a backfire; a wall skid) of this machine's own cars go into a ring: a client sends its own at each frame
   to the server; the server keeps its own cars' and the clients' there, and its relay gives each client those of the
   other cars first in its budget, 6 bytes and their size each. A receiver keeps each remote car's compact state for its
   40 Hz passes on the car's pose there (race_weather.c fx_remote_pass, as the game decodes a distant car's: spec_effets
   3.3). Unreliable as the car states are: a state lost is sent again within 4 s, a backfire or a skid lost is a picture
   missed. */
#define FX_RING 512
static struct {
    NetFxRec r;
    double t;
} g_fx_ring[FX_RING];
static uint32_t g_fx_head, g_fx_sent; /* records put in the ring, ever; a client's sent to its server */

static void fx_put(int s, int kind, double t, const uint8_t *state, int n, const float *wall) {
    NetFxRec *x = &g_fx_ring[g_fx_head % FX_RING].r;
    memset(x, 0, sizeof(*x));
    x->slot = (uint8_t)s;
    x->kind = (uint8_t)kind;
    if (kind == 0) {
        x->n = (uint8_t)(n == 6 ? 6 : 16);
        memcpy(x->state, state, x->n);
    } else if (kind == 2) {
        memcpy(x->wall, wall, sizeof(x->wall));
    }
    g_fx_ring[g_fx_head % FX_RING].t = t;
    g_fx_head++;
}

void net_fx_local(int car, int kind, double t, const uint8_t *state, int n, const float *wall) {
    int s;
    if (g_role == NET_ROLE_NONE || !race_active() || kind < 0 || kind > 2 || (kind == 0 && (!state || (n != 6 && n != 16))) || (kind == 2 && !wall))
        return;
    s = car == 0 ? own_slot() : g_role == NET_ROLE_HOST ? slot_of_ai(car - 1) : -1;
    if (s < 0 || s >= NET_SLOTS || !g_slot[s].used || (car && !g_slot[s].local)) return;
    if (g_gap) net_say("mpgap fx out s=%d kind=%d t=%.3f%s", s, kind, t, kind == 0 && n == 6 ? " short" : "");
    fx_put(s, kind, t, state, n, wall);
}

/* The effects' records received (a client's own car's on the server: each must be its slot's; the server's on a client):
   each remote car's given to race.c; on the server into the ring for the other clients. */
void fx_in(const NetEvent *e, const Peer *from) {
    NetFx f;
    int k;
    if (!net_read_fx(e, &f)) {
        refused(__func__);
        return;
    }
    for (k = 0; k < f.count; k++) {
        const NetFxRec *x = &f.rec[k];
        const Slot *sl = &g_slot[x->slot];
        double t = e->stamp_ms / 1000.0 + x->dt_ms / 1000.0;
        if (from && x->slot != from->slot) {
            refused(__func__);
            return;
        }
        if (!sl->used || sl->local || x->slot == own_slot()) continue;
        if (g_gap) net_say("mpgap fx in s=%d kind=%d t=%.3f at %.3f", x->slot, x->kind, t, race_clock());
        if (sl->ai >= 0 && ai_remote(sl->ai)) race_fx_remote(sl->ai, x->kind, t, x->state, x->n, x->wall);
        if (from) fx_put(x->slot, x->kind, t, x->state, x->n, x->wall);
    }
}

/* Records [*next, g_fx_head) of the ring to one connection (the server's: not that client's own car's; within *bytes,
   6 + its size each), up to NET_FX_MAX in an event, its stamp the first one's time. */
static int fx_size(const NetFxRec *x) {
    return 4 + (x->kind == 0 ? 1 + x->n : x->kind == 2 ? 16 : 0);
}

static void fx_send(Peer *to, uint32_t *next, int skip_slot, float *bytes) {
    NetFx f;
    double t0 = 0;
    memset(&f, 0, sizeof(f));
    if (g_fx_head - *next > FX_RING) *next = g_fx_head - FX_RING;
    while (*next != g_fx_head) {
        const NetFxRec *x = &g_fx_ring[*next % FX_RING].r;
        double t = g_fx_ring[*next % FX_RING].t;
        int cost = 6 + fx_size(x);
        if (x->slot == skip_slot) {
            (*next)++;
            continue;
        }
        if (bytes && *bytes < (float)cost) break;
        if (f.count && (f.count == NET_FX_MAX || fabs(t - t0) > 9.0)) {
            NetEvent ev;
            uint8_t pl[NET_PAYLOAD];
            memset(&ev, 0, sizeof(ev));
            ev.slot = to == &g_srv ? (uint8_t)own_slot() : 255;
            ev.stamp_ms = net_stamp_ms(t0);
            net_make_fx(&ev, &f);
            send_msg(to, NET_EVENT, pl, net_write_event(pl, NET_PAYLOAD, &ev));
            f.count = 0;
        }
        if (!f.count) t0 = t > 0 ? t : 0;
        f.rec[f.count] = *x;
        f.rec[f.count].dt_ms = (int16_t)((t - t0) * 1000.0 + (t >= t0 ? 0.5 : -0.5));
        f.count++;
        if (bytes) *bytes -= (float)cost;
        (*next)++;
    }
    if (f.count) {
        NetEvent ev;
        uint8_t pl[NET_PAYLOAD];
        memset(&ev, 0, sizeof(ev));
        ev.slot = to == &g_srv ? (uint8_t)own_slot() : 255;
        ev.stamp_ms = net_stamp_ms(t0);
        net_make_fx(&ev, &f);
        send_msg(to, NET_EVENT, pl, net_write_event(pl, NET_PAYLOAD, &ev));
    }
}

/* A client's own car's effects to its server, each frame. */
void fx_flush(void) {
    if (g_own_slot < 0) {
        g_fx_sent = g_fx_head;
        return;
    }
    fx_send(&g_srv, &g_fx_sent, -1, 0);
}

/* The server's relay to one client (spec_multijoueur 10.4 with the modern network, ~MP Net Rate): the bytes its line
   carries (its NetFlowRate, within the server's Max Data Per Client, 10.3), every other car at the rate that fits them
   all in full, from the lower of the two machines' rates down to the game's slowest (6 Hz); below that, the game's order:
   the other cars nearest first, the first half of what fits in full, the rest in the short form. */
void relay(Peer *pe, double now) {
    float maxd = net_option("Max Data Per Client", 9999), budget, interval, dt, bytes, rate, top_hz = hz_with(pe->hz), one;
    int order[NET_SLOTS], cnt = 0, k, j, full_left, rot = 0, fitn = 0, idx = 0, n_cars = 0;
    float d2[NET_SLOTS];
    /* The cars ranked by their distance to the client's car or to the car it views: a passenger's, the car it rides
       (first, at no distance: its passenger sees it from its cockpit). */
    const Slot *me = pe->slot >= 0 ? &g_slot[pe->slot] : pe->ride >= 0 && pe->ride < NET_SLOTS && g_slot[pe->ride].used ? &g_slot[pe->ride] : 0;
    NetCars out;
    /* The bytes one relay of every other car in full takes (and the room beside them), its stream's bounds: the lower
       rate of the two machines at the top, the game's slowest class at the bottom (28k, 10.4: below it the cars no longer
       fit in full and the game's order chooses). */
    for (k = 0; k < NET_SLOTS; k++) n_cars += (g_slot[k].used || k == NET_SC_SLOT) && g_slot[k].has && k != pe->slot;
    one = relay_bytes(n_cars > 0 ? n_cars : 1) * RATE_ROOM;
    if (pe->rate.top <= 0) netflow_rate_init(&pe->rate, one * top_hz, usable_peer(14), now);
    else if (fabs(pe->rate.top - one * top_hz) > 0.5) netflow_rate_bounds(&pe->rate, one * top_hz, usable_peer(14));
    budget = (float)netflow_rate_frame(&pe->rate, rate_rtt(netrel_take_rtt(&pe->conn), &pe->clk_rtt), pe->conn.dg_got, pe->conn.dg_lost,
                                       now);
    /* the server's own bound of each client (10.3); an unthrottled one gets it whatever its line */
    if (pe->unthrottled) budget = usable_peer(maxd);
    else if (usable_peer(maxd) < budget) budget = usable_peer(maxd);
    rate = budget / one;
    if (rate > top_hz) rate = top_hz;
    if (rate < HZ_RELAY_LEAST) rate = HZ_RELAY_LEAST;
    pe->rate_hz = rate;
    interval = 1.0f / rate;
    if (now < pe->relay_t) return;
    pe->relays_n++;
    /* the time since its last relay (on its due time, ~MP Smooth Cars, the last due is not the last send) */
    dt = (float)(now - (pe->relay_at > 0 && port_on(PORT_MP_SMOOTH_CARS) ? pe->relay_at : pe->relay_t - interval));
    if (dt > 0.25f) dt = 0.25f;
    pe->relay_at = now;
    pe->relay_t = due_next(pe->relay_t, interval, now);
    bytes = budget * dt + pe->carry;
    /* the waiting effects not of that client's own car first (protocol 15; 10.4: 6 bytes and their size each) */
    if (!pe->fx_on) pe->fx_on = 1, pe->fx_next = g_fx_head;
    fx_send(pe, &pe->fx_next, pe->slot, &bytes);
    for (k = 0; k < NET_SLOTS; k++) {
        const Slot *sl = &g_slot[k];
        float dx = 0, dz = 0, dy = 0;
        if ((!sl->used && k != NET_SC_SLOT) || !sl->has || k == pe->slot) continue;
        pe->credit[k] += rate * dt;
        if (pe->credit[k] > 2.0f) pe->credit[k] = 2.0f;
        if (me && me->has) {
            dx = sl->pos[0] - me->pos[0], dy = sl->pos[1] - me->pos[1], dz = sl->pos[2] - me->pos[2];
            d2[k] = dx * dx + dy * dy + dz * dz;
        } else {
            /* No car to measure from (a spectator riding none; the game ranks by the car it views, which the port's
               server is not told): the car waiting longest first, so that every car comes in turn (not the slots'
               order, where the last ones never fit a narrow budget). */
            d2[k] = -pe->credit[k];
        }
        /* The safety car first while it leads (the game's start order on). */
        if (k == NET_SC_SLOT && (ai_sc_bits() & NET_SC_ON)) d2[k] = -1.0f;
        order[cnt++] = k;
    }
    for (k = 1; k < cnt; k++) {
        int v = order[k];
        for (j = k; j > 0 && d2[order[j - 1]] > d2[v]; j--) order[j] = order[j - 1];
        order[j] = v;
    }
    /* What fits in full (with a message's header each NET_CARS_MAX cars): every car due when all of them fit (the modern
       network's room), else the game's first half of it in full. */
    {
        int fit = 0, due = 0;
        float b = bytes;
        for (k = 0; k < cnt; k++) due += pe->credit[order[k]] >= 1.0f;
        for (k = 0; k < cnt; k++) {
            int head = fit % NET_CARS_MAX == 0 ? NET_HEADER + 1 : 0;
            if (pe->credit[order[k]] < 1.0f) continue;
            if (b < 7 + NET_CAR_BYTES + head) break;
            b -= 7 + NET_CAR_BYTES + head;
            fit++;
        }
        full_left = fit == due ? fit : (fit + 1) / 2;
        /* (step 5) Without a car to measure from, the half in full taken in turn: with equal waits the order would be
           the slots': its first half would always go in full and the last never, and a short form needs a full one
           before it (a driver back for his held car, a spectator until then, would never have a car of the field's
           second half). */
        if (!(me && me->has) && fit > 0 && fit < due) rot = (int)(pe->turn++ % (unsigned)fit), fitn = fit;
    }
    memset(&out, 0, sizeof(out));
    for (k = 0; k < cnt; k++) {
        const Slot *sl = &g_slot[order[k]];
        int full, cost;
        NetCar *c;
        if (pe->credit[order[k]] < 1.0f) continue;
        full = fitn ? idx < fitn && (idx + fitn - rot) % fitn < (fitn + 1) / 2 : full_left > 0;
        cost = full ? 7 + NET_CAR_BYTES : 7 + NET_CAR_SHORT;
        idx++;
        if (bytes < cost + (out.count == 0 ? NET_HEADER + 1 : 0)) break;
        if (out.count == 0) bytes -= NET_HEADER + 1;
        bytes -= (float)cost;
        pe->credit[order[k]] -= 1.0f;
        c = &out.car[out.count++];
        c->slot = (uint8_t)order[k];
        c->gear = sl->gear;
        c->stamp_ms = net_stamp_ms(sl->stamp);
        if (full) {
            c->short_form = 0;
            memcpy(c->data, sl->data, NET_CAR_BYTES);
            full_left--;
        } else {
            c->short_form = 1;
            short_of(sl, c->data);
        }
        if (out.count == NET_CARS_MAX) {
            uint8_t pl[NET_PAYLOAD];
            send_msg(pe, NET_CARS, pl, net_write_cars(pl, NET_PAYLOAD, &out));
            g_cars_sent += out.count;
            pe->cars_n += out.count;
            out.count = 0;
        }
    }
    if (out.count > 0) {
        uint8_t pl[NET_PAYLOAD];
        send_msg(pe, NET_CARS, pl, net_write_cars(pl, NET_PAYLOAD, &out));
        g_cars_sent += out.count;
        pe->cars_n += out.count;
    }
    /* The carry: at most a quarter of a second's budget either way. */
    if (bytes > budget * 0.25f) bytes = budget * 0.25f;
    if (bytes < -budget * 0.25f) bytes = -budget * 0.25f;
    pe->carry = bytes;
}

/* "mpcheat=KIND,T" (test): the state a client sends of its own car falsified from its session clock T, its simulation
   untouched (the server's checks see what a cheat would send). */
static void test_cheat_car(NetCar *c) {
    static const char *const names[] = {"", "jump", "speed", "clock", "line", "power", "grip", "mass", "cmd"};
    ReplayCar rc;
    float acc[3];
    double t = race_clock();
    int k, repack = 0;
    replay_car_unpack(c->data, &rc, acc);
    if (!g_test_cheat_on) {
        float h[3] = {-rc.rot[6], 0, -rc.rot[8]}, l = sqrtf(h[0] * h[0] + h[2] * h[2]);
        g_test_cheat_on = 1;
        for (k = 0; k < 3; k++) g_test_cheat_off[k] = l > 0.1f ? 300.0f * h[k] / l : 0;
        g_test_cheat_line = t;
        net_say("net: test: mpcheat %s from %.2f s (the car at %.1f, %.1f, %.1f, %.1f m/s)", names[g_test_cheat], t, (double)rc.pos[0],
            (double)rc.pos[1], (double)rc.pos[2], (double)sqrtf(rc.vel[0] * rc.vel[0] + rc.vel[1] * rc.vel[1] + rc.vel[2] * rc.vel[2]));
        /* the re-simulation's: the car's own simulation changed here, once */
        if (g_test_cheat == TC_POWER || g_test_cheat == TC_GRIP || g_test_cheat == TC_MASS) {
            int kind = g_test_cheat == TC_POWER ? PHYS_CHEAT_POWER : g_test_cheat == TC_GRIP ? PHYS_CHEAT_GRIP : PHYS_CHEAT_MASS;
            float f = g_test_cheat == TC_POWER ? 1.2f : g_test_cheat == TC_GRIP ? 1.5f : 0.8f;
            net_say("net: test: mpcheat %s: the car's %s times %.1f on this machine (%s)", names[g_test_cheat],
                g_test_cheat == TC_POWER ? "engine torque" : g_test_cheat == TC_GRIP ? "tyre forces" : "mass", (double)f,
                phys_test_cheat(kind, f) ? "done" : "NOT DONE");
        }
        if (g_test_cheat == TC_CMD) netreplay_fake_commands(1);
    }
    switch (g_test_cheat) {
    case TC_JUMP:
        for (k = 0; k < 3; k++) rc.pos[k] += g_test_cheat_off[k];
        repack = 1;
        break;
    case TC_SPEED:
        for (k = 0; k < 3; k++) rc.vel[k] *= 1.5f;
        repack = 1;
        break;
    case TC_CLOCK: {
        double st = c->stamp_ms / 1000.0;
        if (st > g_test_cheat_t) c->stamp_ms = net_stamp_ms(g_test_cheat_t + (st - g_test_cheat_t) * 1.25);
        break;
    }
    case TC_LINE:
        if (t - g_test_cheat_line >= 30.0) {
            g_test_cheat_line = t;
            net_cross(0, 1, t - 0.5, -1.0f, 0, 0);
            net_cross(0, 0, t, -1.0f, 0, 0);
            net_say("net: test: mpcheat line: sector 1 and the lap's line sent at %.2f s, the car at %.1f, %.1f, %.1f", t, (double)rc.pos[0],
                (double)rc.pos[1], (double)rc.pos[2]);
        }
        break;
    default: break;
    }
    if (repack) replay_car_pack(&rc, acc, c->data);
}

/* The "mpsilent" window (test) the session's clock t is in, -1 none. */
static int silent_window(double t) {
    int k;
    for (k = 0; k < g_test_silent_n; k++) {
        if (t >= g_test_silent[2 * k] && t < g_test_silent[2 * k + 1]) return k;
    }
    return -1;
}

/* A client's own car (spec_multijoueur 10.2 with the modern network, ~MP Net Rate): at the lower of the two machines'
   rates while its line to the server carries it (its NetFlowRate), down to the game's slowest (4 Hz). Every state at
   that rate: the game held one back half an interval while the others' extrapolation of the last stayed within 0.15 m
   and 0.5 m/s, a saving of the declared lines that left the server's picture of the car up to 0.15 m off. */
void client_send_car(double now) {
    Slot *sl;
    float r, one = relay_bytes(1) * RATE_ROOM, top_hz = hz_with(g_si.hz);
    if (g_own_slot < 0 || !race_active()) return;
    sl = &g_slot[g_own_slot];
    if (!sample_slot(g_own_slot, 0)) return;
    /* "mpsilent=T0,T1[,T2,T3...]" (test): no state of the car within those windows of the session's clock (a car silent
       for Extrapolation Time disappears on the other machines, spec_multijoueur 11.4, and comes back with its next
       state). */
    if (silent_window(race_clock()) >= 0) {
        static int said = -1;
        int k = silent_window(race_clock());
        if (said != k) {
            net_say("net: test: mpsilent: no state sent from %.2f s to %.2f s", (double)g_test_silent[2 * k],
                    (double)g_test_silent[2 * k + 1]);
        }
        said = k;
        return;
    }
    /* its stream's bounds: the lower rate of the two machines at the top, the game's slowest at the bottom */
    if (g_own_rate.top <= 0) netflow_rate_init(&g_own_rate, one * top_hz, one * HZ_CLIENT_LEAST, now);
    else if (fabs(g_own_rate.top - one * top_hz) > 0.5) netflow_rate_bounds(&g_own_rate, one * top_hz, one * HZ_CLIENT_LEAST);
    r = (float)netflow_rate_frame(&g_own_rate, rate_rtt(netrel_take_rtt(&g_srv.conn), &g_clk_rtt), g_srv.conn.dg_got, g_srv.conn.dg_lost,
                                  now) / one;
    if (r > top_hz) r = top_hz;
    if (r < HZ_CLIENT_LEAST) r = HZ_CLIENT_LEAST;
    g_own_hz = r;
    if (now < g_send_t) return;
    {
        NetCars cs;
        uint8_t pl[NET_PAYLOAD];
        memset(&cs, 0, sizeof(cs));
        cs.count = 1;
        cs.car[0].slot = (uint8_t)g_own_slot;
        cs.car[0].gear = sl->gear;
        cs.car[0].stamp_ms = net_stamp_ms(sl->stamp);
        memcpy(cs.car[0].data, sl->data, NET_CAR_BYTES);
        if (g_test_cheat && g_test_cheat_t >= 0 && race_clock() >= g_test_cheat_t) test_cheat_car(&cs.car[0]);
        send_msg(&g_srv, NET_CARS, pl, net_write_cars(pl, NET_PAYLOAD, &cs));
        g_cars_sent++;
        g_own_sent_n++;
    }
    g_send_t = due_next(g_send_t, 1.0 / r, now);
}

/* ---- the remote cars for the steps (ai.c's remote source) ---- */

/* Within Remote Vehicle Collision (200 m) of this machine's own car (spec_multijoueur 11.5), or no own car known. */
static int near_own(const float p[3]) {
    int s = own_slot();
    float lim = net_option("Remote Vehicle Collision", 200), d2 = 0;
    int k;
    if (s < 0 || !g_slot[s].has) return 1;
    for (k = 0; k < 3; k++) d2 += (p[k] - g_slot[s].pos[k]) * (p[k] - g_slot[s].pos[k]);
    return d2 <= lim * lim;
}

/* A contact's share given to a remote car (ai.c, spec_contact 8 point 4): 75 % of it to the shown state. by: this
   machine's car whose pass found the contact (-1 its player's car, else its AI index), which took its own impulse in its
   pass (spec_multijoueur 12: each machine judges the contacts of its own cars). The contacts of one pair in a row are
   logged as one line when they end (contact_watch). */
void remote_kick(int index, int by, const float dv[3], const float dw[3], const float dp[3]) {
    int s = slot_of_ai(index), b = by == -2 ? NET_SC_SLOT : by < 0 ? own_slot() : slot_of_ai(by);
    double t = race_clock();
    float m = sqrtf(dv[0] * dv[0] + dv[1] * dv[1] + dv[2] * dv[2]);
    Slot *sl;
    if (s < 0) return;
    sl = &g_slot[s];
    netcar_kick(&sl->rc, dv, dw);
    netcar_move(&sl->rc, dp);
    if (g_gap)
        net_say("mpgap kick s=%d by=%d t=%.4f dv=%.3f,%.3f,%.3f dp=%.3f,%.3f,%.3f", s, b, t, (double)dv[0], (double)dv[1], (double)dv[2],
            (double)(dp ? dp[0] : 0), (double)(dp ? dp[1] : 0), (double)(dp ? dp[2] : 0));
    if (sl->kick_n > 0 && (sl->kick_by != b || t - sl->kick_t1 > 0.5)) {
        /* Another car's, or a new contact: the run before is said now. */
        net_say("net: contact: %s(%d) of this machine with %s(%d) shown here, %.2f s to %.2f s: %d pass(es), the shown car's largest share %.2f m/s",
            sl->kick_by >= 0 && sl->kick_by < NET_SLOTS ? slot_name(sl->kick_by) : "?", sl->kick_by, sl->name, s, sl->kick_t0, sl->kick_t1, sl->kick_n,
            (double)(sl->kick_max * 0.75f));
        sl->kick_n = 0;
    }
    if (sl->kick_n == 0) {
        sl->kick_by = b;
        sl->kick_t0 = t;
        sl->kick_max = 0;
    }
    sl->kick_n++;
    sl->kick_t1 = t;
    if (m > sl->kick_max) sl->kick_max = m;
}

/* The runs of contacts that ended (none for 0.5 s of the session's clock). */
void contact_watch(void) {
    int s;
    double t = race_active() ? race_clock() : 0;
    for (s = 0; s < NET_SLOTS; s++) {
        Slot *sl = &g_slot[s];
        if (sl->kick_n <= 0 || (race_active() && t - sl->kick_t1 <= 0.5 && t >= sl->kick_t1)) continue;
        net_say("net: contact: %s(%d) of this machine with %s(%d) shown here, %.2f s to %.2f s: %d pass(es), the shown car's largest share %.2f m/s",
            sl->kick_by >= 0 && sl->kick_by < NET_SLOTS ? slot_name(sl->kick_by) : "?", sl->kick_by, sl->name, s, sl->kick_t0, sl->kick_t1, sl->kick_n,
            (double)(sl->kick_max * 0.75f));
        sl->kick_n = 0;
    }
}

float net_remote_age(int ai) {
    int s = ai >= 0 ? slot_of_ai(ai) : -1;
    if (s < 0 || !g_slot[s].used || g_slot[s].local || !g_slot[s].rc.has || !race_active()) return -1;
    return (float)(race_clock() - g_slot[s].rc.s.stamp);
}

int remote_pose(int index, double clock, AiRemote *o) {
    int s = index == -2 ? NET_SC_SLOT : slot_of_ai(index), collide = 0, k;
    Slot *sl;
    if (s < 0) return 0;
    sl = &g_slot[s];
    memset(o, 0, sizeof(*o));
    g_params.path_ctx = sl;
    o->shown = netcar_shown(&sl->rc, clock, sl->rc.s.session, sl->latency, &g_params, o->pos, o->rot, o->vel, o->w, &collide);
    if (!o->shown) return 1;
    /* A contact's impulse with it fades with its state's age (spec_contact 6.2). */
    o->fade = collide ? netcar_fade(clock, sl->rc.s.stamp, g_params.fade) : 0;
    /* The shown car on the track: kept at its latest state's height over the ground (the game's remote cars collide
       with the track within Remote Vehicle Collision of the machine's own car; the port has no pass for them). With
       ~MP Grounded Cars at any distance: farther, the game's extrapolation takes a silent car under the road. */
    if (sl->ride > -1.0e8f && (port_on(PORT_MP_GROUNDED_CARS) || near_own(o->pos))) {
        float gy;
        int tri = 0;
        if (track_ground_mt(o->pos[0], o->pos[1] + 1.0f, o->pos[2], 0.5f, &tri, &gy, 0, 0)) {
            netcar_floor(&sl->rc, gy + sl->ride);
            o->pos[1] = sl->rc.pos[1];
        }
    }
    o->collide = collide;
    /* the drawing's carry between ticks: the target's velocities (the game's), the shown car's own with ~MP Smooth Cars
       (the springs' next sub-step moves it by them: no saw-tooth) */
    memcpy(o->cvel, port_on(PORT_MP_SMOOTH_CARS) ? sl->rc.vel : o->vel, sizeof(o->cvel));
    memcpy(o->cw, port_on(PORT_MP_SMOOTH_CARS) ? sl->rc.w : o->w, sizeof(o->cw));
    for (k = 0; k < 4; k++) {
        o->susp[k] = sl->rc.s.susp[k];
        o->wheel[k] = sl->rc.s.wheel[k];
    }
    o->steer = sl->rc.s.steer;
    o->throttle = sl->rc.s.throttle;
    o->brake = sl->rc.s.brake;
    o->rpm = sl->rc.s.engine * 9.5492966f;
    o->gear = sl->rc.s.gear;
    o->headlights = sl->rc.s.headlights;
    o->in_pits = sl->rc.s.in_pits;
    o->parts = sl->rc.s.parts;
    return 1;
}
