/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* Step 5 of the multiplayer: the server that moves (~Host Migration), its server's and clients' sides, the two
   machines' return, and the driver who comes back (~MP Car Hold). */

#include "net.h"

#include "ai.h"
#include "apps.h"
#include "build_id.h"
#include "common.h"
#include "net_internal.h"
#include "netauth.h"
#include "netcar.h"
#include "netdl.h"
#include "netmet.h"
#include "netgate.h"
#include "netrel.h"
#include "netreplay.h"
#include "physics.h"
#include "plat.h"
#include "port.h"
#include "porttext.h"
#include "race.h"
#include "results.h"
#include "settings.h"
#include "track.h"
#include "water.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static int mg_hold_take(int s, double now);

static void back_proof(const uint8_t secret[16], const NetJoin *j, uint8_t out[32]);

/* Step 5's rest: the two machines' return (docs/MULTIPLAYER.md, "Step 5: the two machines' return"). A server a lone
   backup took over (no client could say whether the first server was gone: two machines, its own line cut) asks the
   first server's address whether that session is still open there, each 2 s for 10 minutes (PROBE); the first server
   answers with the nonce signed by its session key (HOME); this one then closes (BYE 8 to its clients, the first
   server's address in it) and joins the first one again, its car held there and its secret proving it. The first
   server's password key (its Argon2id key and salt, which a backup receives in its state; the clear password is never
   kept) proves that join, for 150 s at most. The first server answers only the addresses of the backups it named. */
static struct {
    int on, said;
    PlatAddr addr;
    uint32_t token;
    uint8_t sid[8], pk[32], nonce[24];
    uint16_t epoch;
    double next, until;
} g_ret;

static struct {
    uint16_t epoch;
    PlatAddr addr;
} g_named[4];

static int g_named_n;

static double g_home_t;

static int hold_session(void);

static void mg_announce(Peer *pe);

static void mg_take_over(double now, const char *why);

static void mg_ret_arm(double now);

/* ---- step 5: the server that moves (port choice ~Host Migration; docs/MULTIPLAYER.md, "Step 5"; manual "Multiplayer:
   the server that moves and the driver who comes back") ----

   The game's server closes with its host (spec_multijoueur 8.8.1: "Connection lost" on the
   clients, the main menu 5 s later). The port's: the server names a backup among its clients that passed its checks
   (a driver of the session for 10 s, a PC first, then the shortest round trip), which makes its own Ed25519 key for the
   epoch and gives the server its public half; the server names it to every client, signed with the session's key
   (NAME), and sends it each second what it owns that a client does not follow (STATE: its other clients' connections,
   its field cars' inner state, the drivers who left, its options and passwords), sealed under their channel's key. The
   backup asks the other clients each 2 s (ASK, TELL: its reach, given back to the server). When the server goes quiet
   for a second (its program ended, its line cut) the backup asks every client whether it hears the server: none does
   (or none answers within 2 s) and it takes the server over, announcing itself to each client with its key of the epoch
   (ANNOUNCE); a client checks that key against the NAME the session's key signed, and follows. A host who leaves on
   purpose passes the server (GO) instead of closing it. */

#define MG_SILENCE 1.0  /* the server's silence at its backup before it asks the clients, s */
#define MG_SURE 10.0    /* the silence that alone makes the backup take over when no other client can say (two machines:
                           its own line cut and the server gone look alike; a cut shorter than this heals with no second
                           server), s */
#define MG_STALE 5.0    /* a state record older than this is not taken, s (at the take-over: older than this before the
                           server's last word, the time the backup's state stopped: a lone backup takes the server 10 s
                           after it, MG_SURE) */

/* The server: its backup (a peer, -1 none), the epoch named last, the backup's key and reach, when it was asked, its
   state last sent, since when it hears too few clients, the last choice; "/close" closes for everyone. */
int g_mg_peer = -1, g_mg_keyed, g_mg_reach;
static uint16_t g_mg_epoch;
static uint8_t g_mg_key[32];
static double g_mg_t, g_mg_state_t, g_mg_low_t, g_mg_pick_t, g_mg_took_t;
/* A client: the backup named by the session's key (its epoch, slot and key); the server gone on purpose (BYE 6) at. */
static int g_mc_named, g_mc_slot = -1;
static uint16_t g_mc_epoch;
static uint8_t g_mc_key[32];
double g_srv_gone_t;
/* The backup: its epoch and key pair, the GO received, its key and questions last sent, since when it suspects the
   server; the server's state as its records came (each with its time, and the client's answers to the questions). */
static int g_mb_on, g_mb_suspect, g_mb_reach0;
static uint16_t g_mb_epoch;
static uint8_t g_mb_sk[64], g_mb_pk[32];
static double g_mb_go, g_mb_bkey_t, g_mb_ask_t, g_mb_suspect_t;
static double g_mb_fed_t; /* when it was named or last received the server's state (a backup given up gets none) */
typedef struct BsRec {
    NetMRec r;
    double t, heard, told;
    int dead;
} BsRec;
#define BS_MAX (NET_PEERS + 2 * NET_SLOTS + GONE_MAX + AKEY_MAX + 4)
static BsRec *g_bs;
static int g_bs_n;

/* A record of the server's state too old to be taken over: older than MG_STALE before the server's last word. */
static int mg_stale(const BsRec *b) {
    return b->t < g_srv.conn.last_recv - MG_STALE;
}

/* Only a server a player opened from the game moves (the author's rule: "the migration is useful only for the servers
   made from the game, not from the dedicated one"): a server of the dedicated program names no backup and never moves,
   and its clients never take it over; when it stops or dies its clients read "Connection lost" and go back to the menu,
   as the game's (spec_multijoueur 8.8.1). */
static int mg_on(void) {
    if (g_ded) return 0;
    if (g_role == NET_ROLE_CLIENT && (g_si.bits & NET_SI_DEDICATED)) return 0;
    return port_on(PORT_HOST_MIGRATION);
}

void mg_reset(void) {
    g_mg_peer = -1;
    g_mg_keyed = g_mg_reach = g_close_all = 0;
    g_mg_epoch = 0;
    g_mg_t = g_mg_state_t = g_mg_low_t = g_mg_pick_t = g_mg_took_t = 0;
    g_mc_named = 0;
    g_mc_slot = -1;
    g_srv_gone_t = 0;
    g_mb_on = g_mb_suspect = 0;
    g_mb_go = g_mb_bkey_t = g_mb_ask_t = g_mb_suspect_t = 0;
    netauth_wipe(g_mb_sk, sizeof(g_mb_sk));
    netauth_wipe(g_sess_sk, sizeof(g_sess_sk));
    netauth_wipe(g_chan, sizeof(g_chan));
    g_chan_ok = 0;
    g_seal_n = 0;
    if (g_bs) netauth_wipe(g_bs, sizeof(BsRec) * BS_MAX);
    free(g_bs);
    g_bs = 0;
    g_bs_n = 0;
    /* (the two machines' return: its questions with the server; BYE 8's address and the first server's password key
       stay for the join again) */
    memset(&g_ret, 0, sizeof(g_ret));
    memset(g_named, 0, sizeof(g_named));
    g_named_n = 0;
    g_home_t = 0;
}

int mg_key_proved(const NetJoin *j) {
    uint8_t m[128];
    int n, k, any = 0;
    for (k = 0; k < 32; k++) any |= j->key[k];
    if (!any) return 0;
    n = net_join_signed(j, 0, m);
    return n > 0 && netauth_check(j->key, m, (size_t)n, j->ksig);
}

/* A join that comes back for a held car (step 5): the slot and the proof of its secret for this join's bytes. */
void mg_join_retake(NetJoin *j) {
    if (g_test_retake >= 0) {
        /* "mpretake=S": a claim with a wrong secret (the test of a stolen claim) */
        j->rslot = (uint8_t)g_test_retake;
        plat_random(j->rproof, sizeof(j->rproof));
        memset(j->key, 0, sizeof(j->key)); /* nor this machine's player key: another machine's claim */
        net_say("net: test: mpretake: slot %d claimed with a wrong secret", g_test_retake);
        return;
    }
    if (!g_back.on || g_back.slot < 0 || g_back.slot >= NET_SC_SLOT) return;
    j->rslot = (uint8_t)g_back.slot;
    back_proof(g_back.secret, j, j->rproof);
}

/* A datagram on a client's connection outside its reliable layer (the backup's question and a client's answer, the
   announcement): its header carries the connection's token, which only the server and its backup know. */
static void send_tok(const PlatAddr *to, uint32_t token, const NetMigrate *m) {
    uint8_t dg[NET_MTU], pl[NET_PAYLOAD];
    NetHeader h;
    int len = net_write_migrate(pl, NET_PAYLOAD, m);
    if (len <= 0) return;
    memset(&h, 0, sizeof(h));
    h.version = NET_PROTOCOL;
    h.type = NET_MIGRATE;
    h.token = token;
    h.len = (uint16_t)len;
    net_header_write(dg, &h);
    memcpy(dg + NET_HEADER, pl, (size_t)len);
    send_raw(g_sock, to, dg, NET_HEADER + len);
}

Peer *mg_peer_by_token(uint32_t token) {
    int k;
    for (k = 0; g_peer && token && k < NET_PEERS; k++) {
        if (g_peer[k].on && g_peer[k].token == token) return &g_peer[k];
    }
    return 0;
}

static void mg_inner_pack(const PhysInner *in, uint8_t out[NET_INNER_BYTES]) {
    NetInner ni;
    int k, j;
    memset(&ni, 0, sizeof(ni));
    for (k = 0; k < 4; k++) {
        ni.off[k] = ni.corner[k] = (uint8_t)(in->off[k] != 0);
        ni.flat[k] = (uint8_t)(in->flat[k] != 0);
        ni.bend[k] = in->bend[k];
        for (j = 0; j < 3; j++) ni.tread[k][j] = in->tread[k][j];
        ni.carcass[k] = in->carcass[k];
        ni.wear[k] = in->wear[k];
        ni.brake_temp[k] = in->brake_temp[k];
        ni.disc[k] = in->disc[k];
        ni.disc_fail[k] = in->disc_fail[k];
    }
    ni.fuel = in->fuel;
    for (k = 0; k < 7; k++) ni.aero[k] = in->aero[k];
    ni.life = (float)(in->life > 3.4028235e38 ? 3.4028235e38 : in->life);
    net_inner_pack(&ni, out);
}

static int mg_inner_unpack(const uint8_t *d, PhysInner *in) {
    NetInner ni;
    int k, j;
    memset(in, 0, sizeof(*in));
    if (!net_inner_unpack(d, &ni)) return 0;
    for (k = 0; k < 4; k++) {
        in->off[k] = ni.off[k];
        in->flat[k] = ni.flat[k];
        in->bend[k] = ni.bend[k];
        for (j = 0; j < 3; j++) in->tread[k][j] = ni.tread[k][j];
        in->carcass[k] = ni.carcass[k];
        in->wear[k] = ni.wear[k];
        in->brake_temp[k] = ni.brake_temp[k];
        in->disc[k] = ni.disc[k];
        in->disc_fail[k] = ni.disc_fail[k];
    }
    in->fuel = ni.fuel;
    for (k = 0; k < 7; k++) in->aero[k] = ni.aero[k];
    in->life = ni.life;
    return 1;
}

/* ---- the server's side ---- */

/* A client that may be the backup: a driver with a car in the session for 10 s (its files checked: a mismatch boots it),
   not leaving, not one that failed lately; a PC first, then the shortest round trip. */
static int mg_pick(double now) {
    int k, best = -1;
    for (k = 0; k < NET_PEERS; k++) {
        const Peer *pe = &g_peer[k], *b;
        if (!pe->on || !pe->ready || pe->closing || pe->slot < 0 || pe->spectator || now - pe->joined < 10.0 || now < pe->bk_bad_until) continue;
        if (best < 0) {
            best = k;
            continue;
        }
        b = &g_peer[best];
        if ((pe->platform == 1) != (b->platform == 1)) {
            if (pe->platform == 1) best = k;
            continue;
        }
        if (pe->ping_best > 0 && (b->ping_best <= 0 || pe->ping_best < b->ping_best)) best = k;
    }
    return best;
}

void mg_name_send(Peer *only) {
    NetMigrate m;
    uint8_t pl[NET_PAYLOAD], sb[96];
    int n;
    if (g_role != NET_ROLE_HOST || !g_mg_keyed || g_mg_peer < 0) return;
    memset(&m, 0, sizeof(m));
    m.kind = NET_MG_NAME;
    m.epoch = g_mg_epoch;
    m.slot = (uint8_t)g_peer[g_mg_peer].slot;
    memcpy(m.sid, g_sid, 8);
    memcpy(m.key, g_mg_key, 32);
    n = net_mg_signed(&m, sb);
    if (!n) return;
    netauth_sign(g_sess_sk, sb, (size_t)n, m.sig);
    n = net_write_migrate(pl, NET_PAYLOAD, &m);
    if (only) send_rel(only, NET_MIGRATE, pl, n);
    else broadcast_rel(NET_MIGRATE, pl, n, 0);
}

static void mg_state_ad(uint16_t epoch, uint32_t token, uint8_t ad[8]) {
    ad[0] = 'O', ad[1] = 'S';
    ad[2] = (uint8_t)(epoch >> 8), ad[3] = (uint8_t)epoch;
    ad[4] = (uint8_t)(token >> 24), ad[5] = (uint8_t)(token >> 16), ad[6] = (uint8_t)(token >> 8), ad[7] = (uint8_t)token;
}

/* The records sealed under the backup's channel key, one STATE. */
static void mg_seal_send(Peer *to, const uint8_t *plain, int n) {
    NetMigrate m;
    uint8_t pl[NET_PAYLOAD], ad[8];
    if (n <= 0 || n > NET_MG_SEALED) return;
    memset(&m, 0, sizeof(m));
    m.kind = NET_MG_STATE;
    m.epoch = g_mg_epoch;
    m.size = (uint16_t)n;
    plat_random(m.nonce, sizeof(m.nonce));
    mg_state_ad(m.epoch, to->token, ad);
    netauth_lock(to->chan, m.nonce, ad, sizeof(ad), plain, (size_t)n, m.mac, m.data);
    send_msg(to, NET_MIGRATE, pl, net_write_migrate(pl, NET_PAYLOAD, &m));
}

static void mg_put(Peer *to, uint8_t *buf, int *at, const NetMRec *r) {
    int w = net_write_mrec(buf + *at, NET_MG_SEALED - *at, r);
    if (!w) {
        mg_seal_send(to, buf, *at);
        *at = 0;
        w = net_write_mrec(buf, NET_MG_SEALED, r);
    }
    *at += w;
}

/* A client's channel key with the server of an epoch: a keyed BLAKE2b of its channel with the server before (the
   client and that server make it alike; the backup gets it in the client's PEER record, never the channel before). */
static void mg_chan_next(const uint8_t chan[NETAUTH_KEY], uint16_t epoch, uint8_t out[NETAUTH_KEY]) {
    uint8_t m[22];
    memcpy(m, "Open-rFactor mg chan", 20);
    m[20] = (uint8_t)(epoch >> 8);
    m[21] = (uint8_t)epoch;
    netauth_derive(chan, m, sizeof(m), out);
}

static void mg_peer_rec(const Peer *pe, NetMRec *r) {
    memset(r, 0, sizeof(*r));
    r->type = NET_MR_PEER;
    r->slot = (uint8_t)(pe->slot >= 0 && pe->slot < NET_SC_SLOT ? pe->slot : 255);
    r->token = pe->token;
    r->node = (uint8_t)pe->node;
    r->v6 = pe->addr.v6;
    memcpy(r->ip, pe->addr.ip, 16);
    r->port = pe->addr.port;
    str_copy(r->name, sizeof(r->name), pe->name);
    r->uid = pe->uid;
    r->hz = pe->hz;
    r->nation = pe->nation;
    r->platform = pe->platform;
    r->spectator = pe->spectator;
    r->admin = (uint8_t)(pe->admin >= 0 && pe->admin <= 2 ? pe->admin : 0);
    r->ride = (uint8_t)(pe->ride >= 0 && pe->ride < NET_SLOTS ? pe->ride : 255);
    memcpy(r->pkey, pe->pkey, 32);
    memcpy(r->secret, pe->secret, 16);
    mg_chan_next(pe->chan, g_mg_epoch, r->chan);
}

/* A car's scoring in a CAR record. */
static void mg_score_rec(const AiNetScore *sc, NetMRec *r) {
    r->laps = (uint16_t)(sc->laps < 0 ? 0 : sc->laps > 9999 ? 9999 : sc->laps);
    r->lap_open = (uint8_t)(sc->lap_open != 0);
    r->s1 = (uint8_t)(sc->s1 & 3);
    r->lap_start = sc->lap_open && sc->lap_start >= 0 && sc->lap_start <= 1.0e7f ? sc->lap_start : -1.0f;
    r->split[0] = sc->split[0] > 0 && sc->split[0] < 1.0e6f ? sc->split[0] : 0;
    r->split[1] = sc->split[1] > 0 && sc->split[1] < 1.0e6f ? sc->split[1] : 0;
    r->best = sc->best > 0 && sc->best < 1.0e6f ? sc->best : 0;
    r->last = sc->last > 0 && sc->last < 1.0e6f ? sc->last : 0;
}

/* A car this server's AI drives: its inner state (fuel, wear, damage, engine life), gear and scoring. */
static int mg_car_rec(int s, NetMRec *r) {
    PhysInner in;
    AiNetScore sc;
    int ai = g_slot[s].ai;
    memset(r, 0, sizeof(*r));
    if (ai < 0 || !ai_net_inner_get(ai, &in)) return 0;
    r->type = NET_MR_CAR;
    r->slot = (uint8_t)s;
    mg_inner_pack(&in, r->inner);
    r->gear = (int8_t)(ai_net_gear(ai) < -1 ? -1 : ai_net_gear(ai) > 40 ? 40 : ai_net_gear(ai));
    ai_net_score_get(ai, &sc);
    mg_score_rec(&sc, r);
    return 1;
}

/* The host's own car (his player's): its inner state, gear and scoring, for the hold of his car when he leaves. */
static int mg_own_car_rec(NetMRec *r) {
    PhysInner in;
    AiNetScore sc;
    int g = phys_gear();
    memset(r, 0, sizeof(*r));
    if (!race_active() || !phys_inner_get(&in)) return 0;
    r->type = NET_MR_CAR;
    r->slot = (uint8_t)g_host_own;
    mg_inner_pack(&in, r->inner);
    r->gear = (int8_t)(g < -1 ? -1 : g > 40 ? 40 : g);
    memset(&sc, 0, sizeof(sc));
    race_net_score_get(&sc);
    mg_score_rec(&sc, r);
    return 1;
}

/* The server's state for its backup: its options first, its passwords, its other clients, its field cars, the drivers
   who left. */
static void mg_send_state(Peer *to) {
    uint8_t buf[NET_MG_SEALED];
    NetMRec r;
    int at = 0, k;
    memset(&r, 0, sizeof(r));
    r.type = NET_MR_OPTS;
    r.count = (uint8_t)(g_opt_count < NET_MR_OPTS_MAX ? g_opt_count : NET_MR_OPTS_MAX);
    for (k = 0; k < r.count; k++) r.opt[k] = g_opt[k].v;
    mg_put(to, buf, &at, &r);
    memset(&r, 0, sizeof(r));
    r.type = NET_MR_SERVER;
    r.pw_on = (uint8_t)(g_pw_on != 0);
    memcpy(r.pw_salt, g_pw_salt, 16);
    memcpy(r.pw_key, g_pw_key, 32);
    str_copy(r.admin_pw, sizeof(r.admin_pw), g_admin_password);
    str_copy(r.super_pw, sizeof(r.super_pw), g_super_password);
    r.hold = (uint16_t)(g_hold_s <= 0 ? 0 : g_hold_s >= 3600 ? 3600 : (int)(g_hold_s + 0.5f));
    mg_put(to, buf, &at, &r);
    if (g_host_own >= 0 && g_slot[g_host_own].used) {
        /* the host's own car and his way back to it (his slot's secret, his player key) */
        const uint8_t *pk = netmet_player_key();
        if (mg_own_car_rec(&r)) mg_put(to, buf, &at, &r);
        memset(&r, 0, sizeof(r));
        r.type = NET_MR_SLOT;
        r.slot = (uint8_t)g_host_own;
        memcpy(r.secret, g_own_secret, 16);
        if (pk) memcpy(r.pkey, pk, 32);
        mg_put(to, buf, &at, &r);
    }
    for (k = 0; k < NET_SC_SLOT; k++) {
        /* the cars the AI holds for their drivers: their secrets and keys, the hold left */
        double left;
        if (!g_slot[k].used || !g_slot[k].held) continue;
        left = g_slot[k].held_until - thread_now_s();
        memset(&r, 0, sizeof(r));
        r.type = NET_MR_SLOT;
        r.slot = (uint8_t)k;
        memcpy(r.secret, g_slot[k].secret, 16);
        memcpy(r.pkey, g_slot[k].pkey, 32);
        r.held = (float)(left < 1.0 ? 1.0 : left > 86400.0 ? 86400.0 : left);
        mg_put(to, buf, &at, &r);
    }
    for (k = 0; k < NET_PEERS; k++) {
        const Peer *pe = &g_peer[k];
        if (!pe->on || pe->closing || pe == to) continue;
        mg_peer_rec(pe, &r);
        mg_put(to, buf, &at, &r);
    }
    for (k = 0; k < NET_SC_SLOT; k++) {
        if (!g_slot[k].used || !g_slot[k].local || k == g_host_own) continue;
        if (mg_car_rec(k, &r)) mg_put(to, buf, &at, &r);
    }
    for (k = 0; k < g_akey_n; k++) {
        /* the administrators by a key: the same rights at the backup */
        memset(&r, 0, sizeof(r));
        r.type = NET_MR_ADMKEY;
        r.admin = g_akey[k].level;
        memcpy(r.pkey, g_akey[k].key, 32);
        str_copy(r.name, sizeof(r.name), g_akey[k].name);
        mg_put(to, buf, &at, &r);
    }
    for (k = 0; k < g_gone_n; k++) {
        memset(&r, 0, sizeof(r));
        r.type = NET_MR_GONE;
        str_copy(r.name, sizeof(r.name), g_gone[k].name);
        str_copy(r.veh, sizeof(r.veh), g_gone[k].veh);
        r.uid = g_gone[k].uid;
        memcpy(r.upgrade, g_gone[k].upgrade, 8);
        r.laps = (uint16_t)(g_gone[k].laps < 0 ? 0 : g_gone[k].laps > 9999 ? 9999 : g_gone[k].laps);
        if (r.name[0]) mg_put(to, buf, &at, &r);
    }
    netauth_wipe(&r, sizeof(r));
    if (at) mg_seal_send(to, buf, at);
    netauth_wipe(buf, sizeof(buf));
}

/* The host leaves on purpose: its last state and GO to the backup (three times: the program closes its socket next);
   0 when the server closes instead (no backup keyed, the choice off, "/close"). */
int mg_handover(void) {
    NetMigrate m;
    uint8_t pl[NET_PAYLOAD];
    char line[160];
    Peer *to;
    int k, n;
    if (!mg_on() || g_close_all || !g_peer || g_mg_peer < 0 || !g_mg_keyed) return 0;
    to = &g_peer[g_mg_peer];
    if (!to->on || to->closing) return 0;
    mg_send_state(to);
    memset(&m, 0, sizeof(m));
    m.kind = NET_MG_GO;
    m.epoch = g_mg_epoch;
    n = net_write_migrate(pl, NET_PAYLOAD, &m);
    for (k = 0; k < 3; k++) send_msg(to, NET_MIGRATE, pl, n);
    /* his way back to his car, which the new server's AI holds (~MP Car Hold); a dedicated server has none */
    g_back.on = g_host_own >= 0;
    g_back.slot = g_host_own;
    memcpy(g_back.secret, g_own_secret, 16);
    snprintf(line, sizeof(line), port_tr("The server moves to %s."), to->name);
    show(line);
    net_say("net: migration: the host leaves, the server passed to %s (slot %d, epoch %u)", to->name, to->slot, (unsigned)g_mg_epoch);
    return 1;
}

void mg_host_frame(double now) {
    NetMigrate m;
    uint8_t pl[NET_PAYLOAD];
    int others = 0, k;
    if (!mg_on() || !g_peer) return;
    for (k = 0; k < NET_PEERS; k++) others += g_peer[k].on && !g_peer[k].closing;
    /* a server just taken over: its announcement again to each client not heard from yet (its first seconds) */
    if (g_mg_took_t > 0 && now - g_mg_took_t < 5.0) {
        static double last;
        if (now - last >= 0.25) {
            last = now;
            for (k = 0; k < NET_PEERS; k++) {
                Peer *pe = &g_peer[k];
                if (!pe->on || pe->conn.pkts_in > 0) continue;
                mg_announce(pe);
            }
        }
    }
    if (g_mg_peer >= 0) {
        Peer *pe = &g_peer[g_mg_peer];
        int bad = !pe->on || pe->closing || pe->slot < 0;
        /* named 10 s ago and never keyed, or deaf to the other clients for 20 s: another one */
        if (!bad && !g_mg_keyed && now - g_mg_t > 10.0) bad = 2;
        if (!bad && g_mg_keyed && g_mg_reach + 1 < others) {
            if (g_mg_low_t <= 0) g_mg_low_t = now;
            else if (now - g_mg_low_t > 20.0) bad = 3;
        } else {
            g_mg_low_t = 0;
        }
        if (bad) {
            if (pe->on) pe->bk_bad_until = now + 120.0;
            net_say("net: migration: the backup %s is given up (%s)", pe->name,
                bad == 1 ? "gone" : bad == 2 ? "it never gave its key" : "it does not reach the other clients");
            g_mg_peer = -1;
            g_mg_keyed = 0;
        }
    }
    if (g_mg_peer < 0) {
        if (now - g_mg_pick_t < 2.0) return;
        g_mg_pick_t = now;
        k = mg_pick(now);
        if (k < 0) return;
        g_mg_peer = k;
        g_mg_epoch = (uint16_t)(g_mg_epoch >= 65535 ? 1 : g_mg_epoch + 1);
        g_mg_keyed = 0;
        g_mg_low_t = 0;
        g_mg_t = now;
        memset(&m, 0, sizeof(m));
        m.kind = NET_MG_BACKUP;
        m.epoch = g_mg_epoch;
        send_rel(&g_peer[k], NET_MIGRATE, pl, net_write_migrate(pl, NET_PAYLOAD, &m));
        /* (its address kept with the epoch: the only one a question of the two machines' return is answered from) */
        memmove(&g_named[1], &g_named[0], sizeof(g_named[0]) * (sizeof(g_named) / sizeof(g_named[0]) - 1));
        g_named[0].epoch = g_mg_epoch;
        g_named[0].addr = g_peer[k].addr;
        if (g_named_n < (int)(sizeof(g_named) / sizeof(g_named[0]))) g_named_n++;
        net_say("net: migration: %s (slot %d, %s, %.0f ms) asked to be the backup, epoch %u", g_peer[k].name, g_peer[k].slot,
            g_peer[k].platform == 1 ? "PC" : "other", (double)g_peer[k].ping_best * 1000.0, (unsigned)g_mg_epoch);
        return;
    }
    if (g_mg_keyed && now - g_mg_state_t >= 1.0) {
        g_mg_state_t = now;
        mg_send_state(&g_peer[g_mg_peer]);
    }
}

void mg_host_in(Peer *pe, const uint8_t *p, int n) {
    NetMigrate m;
    if (!net_read_migrate(p, n, &m)) {
        refused(__func__);
        return;
    }
    if (m.kind == NET_MG_BKEY && g_mg_peer >= 0 && pe == &g_peer[g_mg_peer] && m.epoch == g_mg_epoch) {
        int fresh = !g_mg_keyed || memcmp(g_mg_key, m.key, 32) != 0;
        memcpy(g_mg_key, m.key, 32);
        g_mg_keyed = 1;
        if (fresh || m.reach != g_mg_reach) net_say("net: migration: the backup %s keyed for epoch %u, it reaches %d client(s)", pe->name, (unsigned)m.epoch, m.reach);
        g_mg_reach = m.reach;
        if (fresh) {
            mg_name_send(0);
            g_mg_state_t = 0;
        }
        return;
    }
    /* a client that follows this server (it took it over) */
    if (m.kind == NET_MG_HERE) return;
    refused(__func__);
}

/* ---- the clients' side ---- */

static void bs_store(const NetMRec *r, double now) {
    int k;
    for (k = 0; k < g_bs_n; k++) {
        const NetMRec *o = &g_bs[k].r;
        if (o->type != r->type) continue;
        if ((r->type == NET_MR_OPTS || r->type == NET_MR_SERVER) || (r->type == NET_MR_PEER && o->token == r->token) ||
            ((r->type == NET_MR_CAR || r->type == NET_MR_SLOT) && o->slot == r->slot) ||
            (r->type == NET_MR_ADMKEY && memcmp(o->pkey, r->pkey, 32) == 0) ||
            (r->type == NET_MR_GONE && o->uid == r->uid && strcmp(o->name, r->name) == 0 && strcasecmp(o->veh, r->veh) == 0))
            break;
    }
    if (k == g_bs_n) {
        if (g_bs_n >= BS_MAX) return;
        memset(&g_bs[k], 0, sizeof(g_bs[k]));
        g_bs_n++;
    }
    g_bs[k].r = *r;
    g_bs[k].t = now;
}

static void mg_state_in(const NetMigrate *m, double now) {
    uint8_t plain[NET_MG_SEALED], ad[8];
    NetMRec r;
    int at, nrec = 0, ok = 1;
    mg_state_ad(m->epoch, g_srv.token, ad);
    if (!g_chan_ok || !netauth_unlock(g_chan, m->nonce, ad, sizeof(ad), m->mac, m->data, m->size, plain)) {
        refused(__func__);
        return;
    }
    /* every record valid, or none taken */
    for (at = 0; ok && at < m->size;) {
        int next = net_read_mrec(plain, m->size, at, &r);
        if (next <= at) ok = 0;
        else at = next, nrec++;
    }
    if (!ok) {
        refused(__func__);
        netauth_wipe(plain, sizeof(plain));
        return;
    }
    if (!g_bs) {
        g_bs = xmalloc(sizeof(BsRec) * BS_MAX);
        memset(g_bs, 0, sizeof(BsRec) * BS_MAX);
    }
    for (at = 0; at < m->size;) {
        at = net_read_mrec(plain, m->size, at, &r);
        bs_store(&r, now);
    }
    g_mb_fed_t = now;
    netauth_wipe(plain, sizeof(plain));
    netauth_wipe(&r, sizeof(r));
}

/* From the server (its connection): be the backup, the backup named, its state, its GO. */
void mg_client_in(const uint8_t *p, int n) {
    NetMigrate m;
    double now = thread_now_s();
    if (!net_read_migrate(p, n, &m)) {
        refused(__func__);
        return;
    }
    switch (m.kind) {
    case NET_MG_BACKUP: {
        uint8_t seed[32];
        if (g_own_slot < 0 || !mg_on()) {
            refused(__func__);
            return;
        }
        if (g_mb_on && g_mb_epoch == m.epoch) return;
        plat_random(seed, sizeof(seed));
        netauth_sign_keypair(seed, g_mb_sk, g_mb_pk);
        netauth_wipe(seed, sizeof(seed));
        g_mb_on = 1;
        g_mb_epoch = m.epoch;
        g_mb_fed_t = now;
        g_mb_bkey_t = g_mb_ask_t = 0;
        g_mb_go = 0;
        g_mb_suspect = 0;
        g_bs_n = 0;
        net_say("net: migration: this machine is the server's backup, epoch %u", (unsigned)m.epoch);
        return;
    }
    case NET_MG_NAME: {
        uint8_t sb[96];
        int sn = net_mg_signed(&m, sb), k, any = 0;
        for (k = 0; k < 32; k++) any |= g_sess_c_pk[k];
        if (!any || !sn || memcmp(m.sid, g_si.sid, 8) != 0 || !netauth_check(g_sess_c_pk, sb, (size_t)sn, m.sig)) {
            net_say("net: migration: a backup's name not signed by the session's key: refused");
            refused(__func__);
            return;
        }
        g_mc_named = 1;
        g_mc_epoch = m.epoch;
        g_mc_slot = m.slot;
        memcpy(g_mc_key, m.key, 32);
        if (g_mb_on && (m.epoch != g_mb_epoch || m.slot != g_own_slot || memcmp(m.key, g_mb_pk, 32) != 0)) g_mb_on = 0;
        net_say("net: migration: the server's backup is %s (slot %d), epoch %u%s", slot_name(m.slot), m.slot, (unsigned)m.epoch, g_mb_on ? " (this machine)" : "");
        return;
    }
    case NET_MG_STATE:
        if (g_mb_on && m.epoch == g_mb_epoch) mg_state_in(&m, now);
        return;
    case NET_MG_GO:
        if (g_mb_on && m.epoch == g_mb_epoch && g_mb_go <= 0) {
            g_mb_go = now;
            net_say("net: migration: the host leaves and passes the server to this machine");
        }
        return;
    default: refused(__func__); return;
    }
}

/* The server left on purpose (BYE 6): its backup takes it over; 1 waited for (the announcement follows). */
int mg_server_moves(void) {
    char line[160];
    if (!mg_on() || !g_mc_named) return 0;
    if (g_srv_gone_t <= 0) {
        g_srv_gone_t = thread_now_s();
        snprintf(line, sizeof(line), port_tr("The server moves to %s."), slot_name(g_mc_slot));
        show(line);
        net_say("net: migration: the host leaves; this machine waits for the backup (slot %d)", g_mc_slot);
    }
    return 1;
}

/* How long the server has been silent here, ms (65535: it left). */
static unsigned mg_silent_ms(double now) {
    double s = g_srv_gone_t > 0 ? 1.0e9 : (now - g_srv.conn.last_recv) * 1000.0;
    return s >= 65535.0 ? 65535u : s < 0 ? 0u : (unsigned)s;
}

/* From another address than the server's: the backup's question, a client's answer, the new server's announcement.
   1 taken. */
int mg_stranger(const PlatAddr *from, const uint8_t *d, int n) {
    NetHeader h;
    NetMigrate m;
    double now = thread_now_s();
    int off = net_header_read(d, n, &h), k;
    if (off < 0 || h.type != NET_MIGRATE || h.flags || !net_read_migrate(d + off, h.len, &m)) return 0;
    if (m.kind == NET_MG_ASK) {
        NetMigrate t;
        if (h.token != g_srv.token || !g_mc_named || m.epoch != g_mc_epoch) return 0;
        memset(&t, 0, sizeof(t));
        t.kind = NET_MG_TELL;
        t.epoch = m.epoch;
        t.silent_ms = (uint16_t)mg_silent_ms(now);
        send_tok(from, g_srv.token, &t);
        return 1;
    }
    if (m.kind == NET_MG_TELL) {
        if (!g_mb_on || m.epoch != g_mb_epoch || !g_bs) return 0;
        for (k = 0; k < g_bs_n; k++) {
            BsRec *b = &g_bs[k];
            if (b->r.type != NET_MR_PEER || b->r.token != h.token) continue;
            b->heard = now;
            if (g_mb_suspect) {
                b->told = now;
                b->dead = m.silent_ms >= 500;
            }
            return 1;
        }
        return 0;
    }
    if (m.kind == NET_MG_ANNOUNCE) {
        uint8_t sb[96];
        char line[160], a[64];
        int sn = net_mg_signed(&m, sb);
        double silent = now - g_srv.conn.last_recv;
        if (h.token != g_srv.token || !g_mc_named || m.epoch != g_mc_epoch || m.slot != g_mc_slot || memcmp(m.sid, g_si.sid, 8) != 0) return 0;
        if (!sn || !netauth_check(g_mc_key, sb, (size_t)sn, m.sig)) {
            net_say("net: migration: an announcement not signed by the backup's key: refused");
            refused(__func__);
            return 1;
        }
        /* a client that still hears its server keeps it (the backup alone lost it) */
        if (g_srv_gone_t <= 0 && silent < 0.5) {
            net_say("net: migration: %s announces itself, but the server is heard here (%.0f ms ago): kept", slot_name(m.slot), silent * 1000.0);
            return 1;
        }
        addr_text(from, a, sizeof(a));
        net_say("net: migration: the server is %s at %s now, epoch %u; the old one silent here for %.0f ms%s", slot_name(m.slot), a, (unsigned)m.epoch,
            silent * 1000.0, g_srv_gone_t > 0 ? " (it left on purpose)" : "");
        g_srv.addr = *from;
        netrel_init(&g_srv.conn, now);
        g_srv.conn.last_recv = now;
        memcpy(g_sess_c_pk, g_mc_key, 32);
        /* the channel with the new server: the one before, derived for the epoch (the old server gave the backup the same) */
        if (g_chan_ok) mg_chan_next(g_chan, m.epoch, g_chan);
        g_mc_named = 0;
        g_srv_gone_t = 0;
        g_mb_on = 0;
        snprintf(line, sizeof(line), port_tr("%s takes the server over: the session goes on."), slot_name(m.slot));
        show(line);
        {
            NetMigrate here;
            uint8_t pl[NET_PAYLOAD];
            memset(&here, 0, sizeof(here));
            here.kind = NET_MG_HERE;
            here.epoch = m.epoch;
            send_msg(&g_srv, NET_MIGRATE, pl, net_write_migrate(pl, NET_PAYLOAD, &here));
        }
        return 1;
    }
    return 0;
}

/* The backup's frame: its key and reach to the server, its questions to the clients, the take-over when the server is
   gone. 1 when it took the server over (the frame ends). */
int mg_backup_frame(double now) {
    NetMigrate m;
    uint8_t pl[NET_PAYLOAD];
    double silent;
    int k, reach = 0, dead = 0, alive = 0, asking;
    if (!g_mb_on || !mg_on()) return 0;
    if (!race_active()) return 0;
    silent = now - g_srv.conn.last_recv;
    if (silent < 1.0 && g_srv_gone_t <= 0 && now - g_mb_fed_t > 8.0) {
        /* the server heard but its state no longer sent here: it gave this backup up (another named, or none fit) */
        net_say("net: migration: this machine is no longer the server's backup (no state from it for %.0f s)", now - g_mb_fed_t);
        g_mb_on = g_mb_suspect = 0;
        return 0;
    }
    for (k = 0; g_bs && k < g_bs_n; k++) {
        const BsRec *b = &g_bs[k];
        if (b->r.type != NET_MR_PEER || now - b->t > MG_STALE) continue;
        if (now - b->heard < 6.0) reach++;
        if (g_mb_suspect && b->told >= g_mb_suspect_t) {
            if (b->dead) dead++;
            else alive++;
        }
    }
    if (now - g_mb_bkey_t >= 2.0 && silent < MG_SILENCE && g_srv_gone_t <= 0) {
        g_mb_bkey_t = now;
        memset(&m, 0, sizeof(m));
        m.kind = NET_MG_BKEY;
        m.epoch = g_mb_epoch;
        memcpy(m.key, g_mb_pk, 32);
        m.reach = (uint8_t)(reach > 104 ? 104 : reach);
        send_msg(&g_srv, NET_MIGRATE, pl, net_write_migrate(pl, NET_PAYLOAD, &m));
    }
    asking = silent >= MG_SILENCE || g_srv_gone_t > 0;
    if (asking && !g_mb_suspect) {
        g_mb_suspect = 1;
        g_mb_suspect_t = now;
        g_mb_ask_t = 0;
        g_mb_reach0 = reach;
        net_say("net: migration: the server silent for %.0f ms%s: the clients asked", silent * 1000.0, g_srv_gone_t > 0 ? " (it left)" : "");
    } else if (!asking && g_mb_suspect) {
        g_mb_suspect = 0;
        net_say("net: migration: the server heard again after %.0f ms", (now - g_mb_suspect_t + MG_SILENCE) * 1000.0);
    }
    if (now - g_mb_ask_t >= (g_mb_suspect ? 0.2 : 2.0) && g_bs) {
        g_mb_ask_t = now;
        memset(&m, 0, sizeof(m));
        m.kind = NET_MG_ASK;
        m.epoch = g_mb_epoch;
        for (k = 0; k < g_bs_n; k++) {
            const BsRec *b = &g_bs[k];
            PlatAddr a;
            if (b->r.type != NET_MR_PEER || now - b->t > MG_STALE) continue;
            memset(&a, 0, sizeof(a));
            a.v6 = b->r.v6;
            memcpy(a.ip, b->r.ip, 16);
            a.port = b->r.port;
            send_tok(&a, b->r.token, &m);
        }
    }
    if (g_mb_go > 0) {
        mg_take_over(now, "the host passed it");
        return 1;
    }
    /* (no answer at all: the server is taken over only when no client could be asked before, as when this machine is its
       only client; a backup whose own line is cut, the others heard until then, waits for its line or its timeout) */
    if (g_mb_suspect && ((dead > 0 && dead >= alive) || g_srv_gone_t > 0 || (alive == 0 && dead == 0 && g_mb_reach0 == 0 && silent >= MG_SURE))) {
        char why[96];
        int lone = !(dead > 0 && dead >= alive) && g_srv_gone_t <= 0;
        snprintf(why, sizeof(why), "%d client(s) do not hear it, %d do", dead, alive);
        if (lone) mg_ret_arm(now);
        mg_take_over(now, why);
        return 1;
    }
    return 0;
}

/* The new server's announcement to one client, signed with its key of the epoch (the NAME the session key signed). */
static void mg_announce(Peer *pe) {
    NetMigrate m;
    uint8_t sb[96];
    int sn;
    memset(&m, 0, sizeof(m));
    m.kind = NET_MG_ANNOUNCE;
    m.epoch = g_mg_epoch;
    m.slot = (uint8_t)g_host_own;
    memcpy(m.sid, g_sid, 8);
    m.clock = race_active() ? race_clock() : -1.0;
    if (m.clock < -1.0) m.clock = -1.0;
    sn = net_mg_signed(&m, sb);
    if (!sn) return;
    netauth_sign(g_sess_sk, sb, (size_t)sn, m.sig);
    send_tok(&pe->addr, pe->token, &m);
}

/* What a client that joins receives, again for every client of a server taken over. */
static void mg_resync(Peer *pe, double now) {
    NetVehicle vh;
    uint8_t pl[NET_PAYLOAD];
    int k;
    for (k = 0; k < NET_SLOTS; k++) {
        vehicle_of(k, &vh);
        if (!g_slot[k].used && k != NET_SC_SLOT) continue;
        send_rel(pe, NET_VEHICLE, pl, net_write_vehicle(pl, NET_PAYLOAD, &vh));
    }
    send_session_ev(pe);
    host_control(now, pe);
    host_follow(pe);
    host_grid(pe);
    host_standings(now, pe);
    host_weather(pe);
    ready_start_send(pe);
}

/* A client of the old server, from its record r, as this server's peer pe: its address, its connection started now,
   its driver, its slot, its keys. */
static void mg_peer_from_record(Peer *pe, const NetMRec *r, double now) {
    pe->on = 1;
    pe->token = r->token;
    pe->addr.v6 = r->v6;
    memcpy(pe->addr.ip, r->ip, 16);
    pe->addr.port = r->port;
    netrel_init(&pe->conn, now);
    pe->conn.last_recv = now;
    pe->node = r->node;
    str_copy(pe->name, sizeof(pe->name), r->name);
    pe->nation = r->nation;
    pe->platform = r->platform;
    pe->spectator = r->spectator;
    pe->uid = r->uid;
    pe->hz = r->hz;
    pe->slot = r->slot == 255 ? -1 : r->slot;
    pe->admin = r->admin;
    pe->ride = r->ride == 255 ? -1 : r->ride;
    pe->ready = 1;
    pe->joined = pe->last_car = pe->relay_t = pe->ask_t = now;
    pe->fixed_serial = -2;
    memcpy(pe->pkey, r->pkey, 32);
    memcpy(pe->secret, r->secret, 16);
    memcpy(pe->chan, r->chan, 32);
    if (pe->node >= g_next_node) g_next_node = pe->node + 1;
}

/* The server's state as the backup's records gave it (the stale ones left out): its options, its passwords, the
   drivers who left, the administrators by a key, the clients as peers. Returns the clients. */
static int mg_take_records(double now) {
    int k, n = 0;
    g_peer = xmalloc(sizeof(Peer) * NET_PEERS);
    memset(g_peer, 0, sizeof(Peer) * NET_PEERS);
    g_next_node = 1;
    g_gone_n = 0;
    g_akey_n = g_akey_file = 0;
    for (k = 0; g_bs && k < g_bs_n; k++) {
        const NetMRec *r = &g_bs[k].r;
        if (mg_stale(&g_bs[k])) continue;
        if (r->type == NET_MR_OPTS && r->count == (g_opt_count < NET_MR_OPTS_MAX ? g_opt_count : NET_MR_OPTS_MAX)) {
            int i;
            for (i = 0; i < r->count; i++) g_opt[i].v = fminf(g_opt[i].hi, fmaxf(g_opt[i].lo, r->opt[i]));
        } else if (r->type == NET_MR_SERVER) {
            g_pw_on = r->pw_on;
            memcpy(g_pw_salt, r->pw_salt, 16);
            memcpy(g_pw_key, r->pw_key, 32);
            str_copy(g_admin_password, sizeof(g_admin_password), r->admin_pw);
            str_copy(g_super_password, sizeof(g_super_password), r->super_pw);
            g_hold_s = r->hold;
        } else if (r->type == NET_MR_GONE && g_gone_n < GONE_MAX) {
            str_copy(g_gone[g_gone_n].name, sizeof(g_gone[0].name), r->name);
            str_copy(g_gone[g_gone_n].veh, sizeof(g_gone[0].veh), r->veh);
            g_gone[g_gone_n].uid = r->uid;
            memcpy(g_gone[g_gone_n].upgrade, r->upgrade, 8);
            g_gone[g_gone_n].laps = r->laps;
            g_gone_n++;
        } else if (r->type == NET_MR_ADMKEY && g_akey_n < AKEY_MAX) {
            /* the server's administrators by a key: the same rights here, for the session */
            memset(&g_akey[g_akey_n], 0, sizeof(g_akey[0]));
            g_akey[g_akey_n].level = r->admin;
            memcpy(g_akey[g_akey_n].key, r->pkey, 32);
            str_copy(g_akey[g_akey_n].name, sizeof(g_akey[0].name), r->name);
            g_akey_n++;
        } else if (r->type == NET_MR_PEER && r->token != g_srv.token && n < NET_PEERS) {
            mg_peer_from_record(&g_peer[n++], r, now);
        }
    }
    if (g_next_node > 104) g_next_node = 1;
    return n;
}

/* This machine as the server: its own car's slot, its secrets and keys (the backup's session key), the migration's
   state reset. */
static void mg_take_keys(double now) {
    g_role = NET_ROLE_HOST;
    g_host_own = g_own_slot;
    /* this machine's own way back to its car is its join's secret (its record at the old server's other clients) */
    if (g_back.on && g_back.slot == g_host_own) memcpy(g_own_secret, g_back.secret, 16);
    else plat_random(g_own_secret, sizeof(g_own_secret));
    memcpy(g_sid, g_si.sid, 8);
    plat_random(g_secret, sizeof(g_secret));
    plat_random(g_kx_key, sizeof(g_kx_key));
    memset(g_pwfail, 0, sizeof(g_pwfail));
    memcpy(g_sess_sk, g_mb_sk, 64);
    memcpy(g_sess_pk, g_mb_pk, 32);
    g_mg_epoch = g_mb_epoch;
    g_mg_peer = -1;
    g_mg_keyed = 0;
    g_mg_pick_t = now;
    g_mg_took_t = now;
    g_mb_on = g_mb_suspect = 0;
    g_mc_named = 0;
    g_srv_gone_t = 0;
}

/* The old host's car s, not held: out as the game's leaving drops it (spec_multijoueur 8.8: its laps kept for his
   return). */
static void mg_old_host_out(int s) {
    Slot *sl = &g_slot[s];
    int laps = 0, kk = g_gone_n < GONE_MAX ? g_gone_n++ : GONE_MAX - 1;
    float best = 0;
    if (sl->ai >= 0) ai_timing(sl->ai, &laps, &best, 0, 0);
    str_copy(g_gone[kk].name, sizeof(g_gone[kk].name), sl->name);
    str_copy(g_gone[kk].veh, sizeof(g_gone[kk].veh), sl->veh);
    g_gone[kk].uid = sl->uid;
    memcpy(g_gone[kk].upgrade, sl->upgrade, 8);
    g_gone[kk].laps = laps;
    if (sl->ai >= 0) race_boot(sl->ai);
    slot_clear(s);
}

/* A car of the field driven by this machine's AI from now (ai_take_remote) from where it is shown. A car hidden (no
   state younger than Extrapolation Time: a lone backup takes the server 10 s after its last word) has no shown pose:
   the last one carried its latest state on by its velocity and the gravity's share, off the road or under it. It is
   taken from that latest state, where its machine last had it. */
static int mg_take_ai(Slot *sl, const PhysInner *in) {
    AiRemote at;
    if (!ai_remote_hidden(sl->ai) || !sl->rc.has) return ai_take_remote(sl->ai, in, 0);
    memset(&at, 0, sizeof(at));
    netcar_extrapolate(&sl->rc.s, sl->rc.s.stamp, &g_params, at.pos, at.rot, at.vel, at.w);
    net_say("net: %s's car (slot %d) hidden here: taken from its latest state, %.1f s old", sl->name,
        (int)(sl - g_slot), race_active() ? race_clock() - sl->rc.s.stamp : 0.0);
    return ai_take_remote(sl->ai, in, &at);
}

/* The old server's field car s driven here from where it is shown (its inner state as the server sent it); a car the
   old server held for its driver held here as long as it had left. 1 when its AI takes it. */
static int mg_take_field_car(int s, double now) {
    Slot *sl = &g_slot[s];
    PhysInner in, *pin = 0;
    int k, taken = 0;
    for (k = 0; g_bs && k < g_bs_n; k++) {
        if (g_bs[k].r.type == NET_MR_CAR && g_bs[k].r.slot == s && !mg_stale(&g_bs[k]) && mg_inner_unpack(g_bs[k].r.inner, &in)) pin = &in;
    }
    if (sl->ai >= 0 && mg_take_ai(sl, pin)) taken = 1;
    sl->local = 1;
    for (k = 0; g_bs && k < g_bs_n; k++) {
        const NetMRec *r = &g_bs[k].r;
        if (r->type != NET_MR_SLOT || r->slot != s || r->held <= 0 || mg_stale(&g_bs[k]) || !hold_session()) continue;
        memcpy(sl->secret, r->secret, 16);
        memcpy(sl->pkey, r->pkey, 32);
        sl->held = 1;
        sl->held_until = now + r->held;
        if (sl->ai >= 0) {
            float best = 0;
            ai_timing(sl->ai, &sl->ctl_laps, &best, 0, 0);
        }
        sl->ctl_cur = 1;
    }
    return taken;
}

/* The cars: this machine's own as the server's; the old server's field cars driven here from where they are shown;
   the old host's own car held for his return (~MP Car Hold) or out (*gone_host: its slot, *hold_msg: held); a
   client's car its peer's keys. Returns the cars driven here. */
static int mg_take_cars(double now, int *gone_host, int *hold_msg) {
    int s, k, cars = 0;
    for (s = 0; s < NET_SC_SLOT; s++) {
        Slot *sl = &g_slot[s];
        if (!sl->used) continue;
        if (s == g_host_own) {
            sl->local = 1;
            sl->role |= NET_VR_HOST;
        } else if ((sl->role & NET_VR_HOST) && mg_hold_take(s, now)) {
            /* the old host's car held for his return (~MP Car Hold), driven here from where it is shown */
            *gone_host = s;
            cars++;
            *hold_msg = 1;
        } else if (sl->role & NET_VR_HOST) {
            *gone_host = s;
            mg_old_host_out(s);
        } else if (sl->role & NET_VR_AI) {
            cars += mg_take_field_car(s, now);
        } else {
            Peer *pe = 0;
            sl->local = 0;
            for (k = 0; k < NET_PEERS && !pe; k++) {
                if (g_peer[k].on && g_peer[k].slot == s) pe = &g_peer[k];
            }
            if (pe) {
                memcpy(sl->secret, pe->secret, 16);
                memcpy(sl->pkey, pe->pkey, 32);
            }
        }
    }
    return cars;
}

/* The session as this server's: the race under the network, its numbers, its session port (its client socket's:
   the list's rows and the joins go there), its query socket (from qport, *qport the one opened), the downloads, the
   slots and the server's info. */
static void mg_take_session(int *qport) {
    PlatAddr me;
    int k;
    race_net_mode(1);
    results_network(g_si.name, g_motd);
    g_host_serial = net_session_serial();
    g_wx_serial = g_host_serial;
    g_ctl_ok = 0;
    follow_reset();
    g_grid_sent.count = g_stand_sent.count = 0;
    /* protocol 23: the race's start goes on waiting as its backup last heard it */
    ready_start_take_over();
    if (g_sock >= 0 && plat_udp_local(g_sock, &me) == 0 && me.port) g_game_port = me.port;
    for (k = 0; k < 10 && g_qsock < 0; k++) {
        g_qsock = open_sock(*qport + k, 0);
        if (g_qsock >= 0) *qport += k;
    }
    netdl_host_open(apps_root(), net_downloads_served(), dl_send, dl_room, dl_raw, dl_log);
    host_slots();
    build_si();
    g_si.session = (uint8_t)race_session_kind();
    dl_items_update();
}

/* As a server's opening on the Internet: announced, then the router asked for its two ports (or the hosting test
   alone). */
static void mg_take_internet(int qport, double now) {
    internet_start();
    listclient_moved(LC_QUERY);
    g_gate_asked = g_gate_done = 0;
    if (port_on(PORT_ROUTER_PORT) && g_game_port) {
        unsigned short ports[2] = {g_game_port, (unsigned short)qport};
        netgate_open(ports, g_test_gateway, v6_on(), g_test_gateway6, gate_log, now);
        g_gate_asked = 1;
    } else {
        reach_start(0);
    }
}

/* The backup takes the server over: the server's state as its records gave it (its options, passwords, clients, the
   drivers who left), its field cars driven here from where they are shown (their inner state as the server sent it),
   the session going on with its numbers; then the announcement to every client and the list server. */
static void mg_take_over(double now, const char *why) {
    char line[160];
    int k, n, qport = (int)net_option("Query Port Start", 34297), cars, gone_host = -1, hold_msg = 0;
    net_say("net: migration: this machine takes the server over (%s; the server silent for %.0f ms), epoch %u", why,
        (now - g_srv.conn.last_recv) * 1000.0, (unsigned)g_mb_epoch);
    n = mg_take_records(now);
    mg_take_keys(now);
    cars = mg_take_cars(now, &gone_host, &hold_msg);
    mg_take_session(&qport);
    for (k = 0; k < NET_PEERS; k++) {
        if (!g_peer[k].on) continue;
        mg_announce(&g_peer[k]);
        mg_resync(&g_peer[k], now);
    }
    if (gone_host >= 0) send_vehicle_all(gone_host, 0);
    if (hold_msg) {
        snprintf(line, sizeof(line), port_tr("%s left: the AI holds his car for %d s."), g_slot[gone_host].name, (int)(g_hold_s + 0.5f));
        system_message(line);
    }
    if (g_qsock >= 0 && port_on(PORT_INTERNET_LIST)) mg_take_internet(qport, now);
    if (g_bs) netauth_wipe(g_bs, sizeof(BsRec) * BS_MAX);
    g_bs_n = 0;
    snprintf(line, sizeof(line), port_tr("%s takes the server over: the session goes on."), slot_name(g_host_own));
    system_message(line);
    net_say("net: migration: the server is this machine's now: %d client(s), %d field car(s) driven here, session %d at %.3f s", n, cars,
        race_session_kind(), race_active() ? race_clock() : -1.0);
}

/* ---- step 5's rest: the two machines' return (docs/MULTIPLAYER.md, "Step 5: the two machines' return") ----

   Two machines, a host and its only client (its backup): the client's own line cut for more than MG_SURE, it cannot
   tell that from the server gone and takes the server over while the host still runs; each then holds the other's car.
   The rule: the first server goes on. The server a lone backup took over asks the first server's address each 2 s for
   10 minutes whether the session is still open there (PROBE); the first server, still its host, answers with the
   question's nonce signed by its session key (HOME); this one then closes its server, its own clients told to follow
   (BYE 8: a driver who joined it meanwhile goes to the first server too), and joins the first one again with its
   car's secret (the first server's AI holds the car meanwhile, ~MP Car Hold). */

/* A lone backup about to take the server over: the first server's address, session and key kept for the questions. */
static void mg_ret_arm(double now) {
    memset(&g_ret, 0, sizeof(g_ret));
    if (!g_srv.token) return;
    g_ret.on = 1;
    g_ret.addr = g_srv.addr;
    g_ret.token = g_srv.token;
    memcpy(g_ret.sid, g_si.sid, 8);
    memcpy(g_ret.pk, g_sess_c_pk, 32);
    g_ret.epoch = g_mb_epoch;
    g_ret.next = now + 2.0;
    g_ret.until = now + 600.0;
}

/* The server a lone backup took over: its question to the first server, each 2 s. */
void mg_ret_frame(double now) {
    NetMigrate m;
    char a[64];
    if (!g_ret.on || g_role != NET_ROLE_HOST || now < g_ret.next) return;
    addr_text(&g_ret.addr, a, sizeof(a));
    if (now > g_ret.until) {
        g_ret.on = 0;
        net_say("net: migration: the first server at %s did not answer in 10 minutes: this server goes on", a);
        return;
    }
    g_ret.next = now + 2.0;
    memset(&m, 0, sizeof(m));
    m.kind = NET_MG_PROBE;
    m.epoch = g_ret.epoch;
    memcpy(m.sid, g_ret.sid, 8);
    plat_random(g_ret.nonce, sizeof(g_ret.nonce));
    memcpy(m.nonce, g_ret.nonce, 24);
    send_tok(&g_ret.addr, g_ret.token, &m);
    if (!g_ret.said++) net_say("net: migration: taken over alone (two machines): the first server at %s asked each 2 s whether the session is open there", a);
}

/* The first server: a server one of its backups took over alone asks whether the session is still open here. It is: the
   nonce signed with the session's key, to the address of a backup it named for that epoch only, twice a second at most
   (the answer is no bigger than the question). */
static void mg_probe_in(const PlatAddr *from, uint32_t token, const NetMigrate *m) {
    NetMigrate h;
    uint8_t sb[96];
    char a[64];
    double now = thread_now_s();
    int sn, k, named = 0;
    if (g_role != NET_ROLE_HOST || !mg_on() || memcmp(m->sid, g_sid, 8) != 0) return;
    for (k = 0; k < g_named_n; k++) {
        if (g_named[k].epoch == m->epoch && g_named[k].addr.v6 == from->v6 && memcmp(g_named[k].addr.ip, from->ip, 16) == 0) named = 1;
    }
    if (!named || now - g_home_t < 0.5) return;
    g_home_t = now;
    memset(&h, 0, sizeof(h));
    h.kind = NET_MG_HOME;
    h.epoch = m->epoch;
    memcpy(h.sid, g_sid, 8);
    memcpy(h.nonce, m->nonce, 24);
    sn = net_mg_signed(&h, sb);
    if (!sn) return;
    netauth_sign(g_sess_sk, sb, (size_t)sn, h.sig);
    send_tok(from, token, &h);
    addr_text(from, a, sizeof(a));
    net_say("net: migration: %s took this server over alone (epoch %u) and asks whether the session is open here: it is (the first server goes on)", a,
        (unsigned)m->epoch);
}

/* The server a lone backup took over: the first server's answer, its session key's signature on this machine's last
   nonce. This server closes (BYE 8) and the session is left for the main menu, which joins the first server again
   (main.c, net_rejoin_take), proved by the car's secret (and the first server's password key, when it has one). */
static void mg_home_in(const PlatAddr *from, const NetMigrate *m) {
    uint8_t sb[96];
    char a[64];
    int sn;
    if (!g_ret.on || g_role != NET_ROLE_HOST || !addr_eq(from, &g_ret.addr) || m->epoch != g_ret.epoch ||
        memcmp(m->sid, g_ret.sid, 8) != 0 || memcmp(m->nonce, g_ret.nonce, 24) != 0)
        return;
    sn = net_mg_signed(m, sb);
    if (!sn || !netauth_check(g_ret.pk, sb, (size_t)sn, m->sig)) {
        net_say("net: migration: an answer of the first server not signed by its session key: refused");
        refused(__func__);
        return;
    }
    addr_text(from, a, sizeof(a));
    net_say("net: migration: the first server at %s answers: the session is open there; this server closes and this machine joins it again", a);
    g_ret.on = 0;
    if (g_pw_on) {
        g_ret_pw.on = 1;
        g_ret_pw.until = thread_now_s() + 150.0;
        memcpy(g_ret_pw.salt, g_pw_salt, NETAUTH_SALT);
        memcpy(g_ret_pw.key, g_pw_key, NETAUTH_KEY);
    }
    g_ret_bye = 1;
    g_ret_to = *from;
    rejoin_to(from);
    show(port_tr("The first server is back: this machine joins it again."));
    g_lost_t = thread_now_s() - 5.0;
}

/* PROBE and HOME reach a server from addresses that are no connection's: 1 taken. */
int mg_probe_home(const PlatAddr *from, const NetHeader *h, const uint8_t *p) {
    NetMigrate m;
    if (h->type != NET_MIGRATE || h->flags || !net_read_migrate(p, h->len, &m)) return 0;
    if (m.kind == NET_MG_PROBE) mg_probe_in(from, h->token, &m);
    else if (m.kind == NET_MG_HOME) mg_home_in(from, &m);
    else return 0;
    return 1;
}

/* The old host's car on the machine that took the server over: held for him (its inner state from the server's last
   STATE, his secret and key from its SLOT record); 0 not held (the hold off, his car not on the track here). */
static int mg_hold_take(int s, double now) {
    PhysInner in, *pin = 0;
    Slot *sl = &g_slot[s];
    int k;
    for (k = 0; g_bs && k < g_bs_n; k++) {
        const NetMRec *r = &g_bs[k].r;
        if (r->slot != s || mg_stale(&g_bs[k])) continue;
        if (r->type == NET_MR_CAR && mg_inner_unpack(r->inner, &in)) pin = &in;
        if (r->type == NET_MR_SLOT) {
            memcpy(sl->secret, r->secret, 16);
            memcpy(sl->pkey, r->pkey, 32);
        }
    }
    if (!car_hold(s, pin)) return 0;
    sl->role &= ~NET_VR_HOST;
    net_say("net: migration: the old host %s's car (slot %d) held by the AI for %.0f s", sl->name, s, (double)g_hold_s);
    return 1;
}

/* ---- step 5: the driver who comes back (port choice ~MP Car Hold; docs/MULTIPLAYER.md, "Step 5"; manual "Multiplayer:
   the server that moves and the driver who comes back") ----

   The game's server unloads a departed driver's car at once (spec_multijoueur 8.8: the game keeps his name, Unique
   ID, VEH, upgrade code and laps, and the same four at a later join outside a race get his laps back; in a
   race "Not Ready In Time For Race"). The port's, in a race only (the author's rule: in practice,
   qualifying, the warm-up and a test day the lost connection is closed and the car goes as the game's): for ~MP Car Hold
   seconds (the host's /carhold) the server's AI drives the car of a driver who left or whose line went silent, from
   where it is shown. His machine kept the 128-bit secret
   the server sealed to it at his join under the join's channel key; his next join proves it (a keyed BLAKE2b of that
   join's cookie, nonce, key and the slot: nothing to replay) or proves his player key (Ed25519, the one he proved at his
   first join), never his name alone. The server then hands him the car as a hot swap hands it to a co-driver (its
   state and its laps, the take-over's way), and the laps of each are marked in the results (ControlAndAids: AIControl,
   MixedControl for the laps of the changes). The hold over, the car goes as the game's. */

static void back_proof(const uint8_t secret[16], const NetJoin *j, uint8_t out[32]) {
    uint8_t key[NETAUTH_KEY], m[128];
    int n = net_join_signed(j, 1, m);
    memcpy(key, secret, 16);
    memcpy(key + 16, "Open-rFactor bk1", 16);
    netauth_derive(key, m, (size_t)(n > 0 ? n : 0), out);
    netauth_wipe(key, sizeof(key));
}

/* The held car a join comes back for: the slot it names with its secret's proof, or the one held for its player key
   (proved by this join, and proved at the driver's own join); -1 none (a wrong proof: the join goes on as any other). */
int back_slot(const NetJoin *j) {
    int s;
    if (g_role != NET_ROLE_HOST) return -1;
    if (j->rslot < NET_SC_SLOT) {
        Slot *sl = &g_slot[j->rslot];
        uint8_t want[32];
        int dropped = 0;
        if (sl->used && !sl->held && !bytes_all_zero(sl->secret, 16) && peer_by_slot(j->rslot)) {
            /* he joins again before this server saw his old connection end (his line cut, his program started again):
               the old connection goes at once, his car held (in a race) or gone as the game's (his laps kept for his
               join); his place is the secret's, never the old connection's */
            Peer *old = peer_by_slot(j->rslot);
            back_proof(sl->secret, j, want);
            if (netauth_equal(want, j->rproof)) {
                drop_peer(old, "its driver back on a new connection", 1);
                dropped = 1;
            }
        }
        if (sl->used && sl->held && !bytes_all_zero(sl->secret, 16)) {
            back_proof(sl->secret, j, want);
            if (netauth_equal(want, j->rproof)) {
                netauth_wipe(want, sizeof(want));
                net_say("net: %s comes back for the car of slot %d (its secret proved)", j->name, j->rslot);
                return j->rslot;
            }
        }
        netauth_wipe(want, sizeof(want));
        if (dropped)
            net_say("net: %s back on a new connection: his car gone as the game's (not a race), his laps kept for this join", j->name);
        else
            net_say("net: %s claims the car of slot %d: refused (%s)", j->name, j->rslot, sl->used && sl->held ? "not its secret" : "no car held there");
    }
    if (mg_key_proved(j)) {
        for (s = 0; s < NET_SC_SLOT; s++) {
            /* (the same with his player key proved: his old connection goes at once) */
            if (g_slot[s].used && !g_slot[s].held && !bytes_all_zero(g_slot[s].pkey, 32) && memcmp(g_slot[s].pkey, j->key, 32) == 0 && peer_by_slot(s))
                drop_peer(peer_by_slot(s), "its driver back on a new connection (his player key)", 1);
            if (g_slot[s].used && g_slot[s].held && !bytes_all_zero(g_slot[s].pkey, 32) && memcmp(g_slot[s].pkey, j->key, 32) == 0) {
                net_say("net: %s comes back for the car of slot %d (his player key proved)", j->name, s);
                return s;
            }
        }
    }
    return -1;
}

/* A car is held for its departed driver only in a race (session type 7): in the other sessions the game's rule at once
   (spec_multijoueur 8.8, the car unloaded, its laps kept for a join with the same name, Unique ID, VEH and upgrade
   code). The author's rule (the AI had taken a car over in practice). */
static int hold_session(void) {
    return race_active() && race_session_kind() == 7;
}

/* The server's AI takes a departed driver's car from where this machine shows it (its inner state when known: the old
   host's from his server's last state); 1 held, 0 the game's rule (outside a race, the hold off). */
int car_hold(int s, const PhysInner *in) {
    Slot *sl = &g_slot[s];
    int laps = 0;
    float best = 0;
    if (g_hold_s <= 0 || !hold_session() || sl->ai < 0 || !ai_present(sl->ai) || !ai_remote(sl->ai)) return 0;
    if (!mg_take_ai(sl, in)) return 0;
    ai_timing(sl->ai, &laps, &best, 0, 0);
    if (!sl->ctl_cur) {
        /* the laps so far its driver's, the lap under way both's */
        results_lap_control_fill(ai_slot(sl->ai), 2u);
        sl->ctl_laps = laps;
    }
    sl->ctl_cur |= 1u;
    sl->held = 1;
    sl->held_until = thread_now_s() + g_hold_s;
    sl->local = 1;
    sl->has = 0;
    sl->role |= NET_VR_AI;
    return 1;
}

/* The driver back is ready (his track loaded): every car as a spectator gets them, then his car's time to him (a hot
   swap's SWAPAT: "You Gain Control In:" on his machine, his car loaded there); 0 when his car is no longer held. */
int back_ready(Peer *pe) {
    int s = pe->back - 1, k;
    NetVerify v;
    NetVehicle vh;
    NetEvent e;
    NetSwap w;
    uint8_t pl[NET_PAYLOAD];
    if (s < 0 || s >= NET_SC_SLOT || !g_slot[s].used || !g_slot[s].held || !race_active()) {
        net_say("net: %s: his car is no longer held: he joins as any other", pe->name);
        pe->back = 0;
        return 0;
    }
    memset(&v, 0, sizeof(v));
    v.slot = 255;
    v.clock = race_clock();
    send_rel(pe, NET_VERIFY, pl, net_write_verify(pl, NET_PAYLOAD, &v));
    for (k = 0; k < NET_SLOTS; k++) {
        if (!g_slot[k].used) continue;
        vehicle_of(k, &vh);
        send_rel(pe, NET_VEHICLE, pl, net_write_vehicle(pl, NET_PAYLOAD, &vh));
    }
    send_session_ev(pe);
    host_control(thread_now_s(), pe);
    host_follow(pe);
    host_grid(pe);
    host_standings(thread_now_s(), pe);
    host_weather(pe);
    ready_start_send(pe);
    mg_name_send(pe);
    memset(&w, 0, sizeof(w));
    w.slot = (uint8_t)s;
    w.at = (float)(race_clock() + 2.0);
    str_copy(w.name, sizeof(w.name), pe->name);
    memset(&e, 0, sizeof(e));
    e.slot = (uint8_t)s;
    e.stamp_ms = net_stamp_ms(race_clock());
    net_make_swap(&e, &w);
    send_rel(pe, NET_EVENT, pl, net_write_event(pl, NET_PAYLOAD, &e));
    pe->back_at = w.at;
    net_say("net: %s is back: the car of slot %d is his at %.2f s", pe->name, s, (double)w.at);
    return 1;
}

/* His car at its time: its state and laps to his machine (a hot swap's SWAP), shown here from the network again from
   its last state as the AI left it, its slot his. */
static void back_go(Peer *pe) {
    int s = pe->back - 1;
    Slot *sl = &g_slot[s];
    NetEvent e;
    NetSwap w;
    NetCar c;
    NetCarState st;
    PhysInner in;
    AiNetScore sc;
    NetMRec r;
    uint8_t pl[NET_PAYLOAD];
    char line[160];
    pe->back = 0;
    pe->back_at = 0;
    if (s < 0 || s >= NET_SC_SLOT || !sl->used || !sl->held || sl->ai < 0 || !race_active() || !ai_net_inner_get(sl->ai, &in)) {
        net_say("net: %s: his car is no longer held", pe->name);
        return;
    }
    memset(&w, 0, sizeof(w));
    w.slot = (uint8_t)s;
    w.at = (float)race_clock();
    str_copy(w.name, sizeof(w.name), pe->name);
    w.has_state = 1;
    mg_inner_pack(&in, w.inner);
    ai_net_score_get(sl->ai, &sc);
    memset(&r, 0, sizeof(r));
    mg_score_rec(&sc, &r);
    w.laps = r.laps;
    w.lap_open = r.lap_open;
    w.s1 = r.s1;
    w.lap_start = r.lap_start;
    w.split[0] = r.split[0];
    w.split[1] = r.split[1];
    w.best = r.best;
    w.last = r.last;
    memset(&e, 0, sizeof(e));
    e.slot = (uint8_t)s;
    e.stamp_ms = net_stamp_ms(race_clock());
    net_make_swap(&e, &w);
    send_rel(pe, NET_EVENT, pl, net_write_event(pl, NET_PAYLOAD, &e));
    if (sample_slot(s, 1 + sl->ai)) {
        memset(&c, 0, sizeof(c));
        c.slot = (uint8_t)s;
        c.gear = sl->gear;
        c.stamp_ms = net_stamp_ms(sl->stamp);
        memcpy(c.data, sl->data, NET_CAR_BYTES);
        memset(&sl->rc, 0, sizeof(sl->rc));
        decode_car(&c, &st);
        st.stamp = sl->stamp;
        netcar_take(&sl->rc, &st);
    }
    ai_set_remote(sl->ai, 1);
    sl->held = 0;
    sl->local = 0;
    sl->has = 0;
    sl->role &= ~(NET_VR_AI | NET_VR_HOST);
    sl->node = pe->node;
    str_copy(sl->name, sizeof(sl->name), pe->name);
    sl->uid = pe->uid;
    sl->nation = pe->nation;
    memcpy(sl->secret, pe->secret, 16);
    memcpy(sl->pkey, pe->pkey, 32);
    sl->ctl_cur |= 2u;
    pe->slot = s;
    pe->spectator = 0;
    pe->ready = 1;
    pe->last_car = thread_now_s();
    send_vehicle_all(s, 0);
    snprintf(line, sizeof(line), port_tr("%s takes his car back."), pe->name);
    system_message(line);
    admin_by_key(pe);
    net_say("net: %s takes his car back (slot %d, %d laps) at %.3f s", pe->name, s, (int)w.laps, race_clock());
}

/* This server's router kept open towards a held car's driver: home routers forget a way after some 30 s. */
#define HOLD_PUNCH_EVERY 15.0

/* Each frame on the server: the drivers back given their cars, the holds over, the held cars' laps' control. */
void hold_frame(double now) {
    int s, k;
    for (k = 0; g_peer && k < NET_PEERS; k++) {
        Peer *pe = &g_peer[k];
        if (pe->on && pe->back && pe->back_at > 0 && race_active() && race_clock() >= pe->back_at) back_go(pe);
    }
    for (s = 0; s < NET_SC_SLOT; s++) {
        Slot *sl = &g_slot[s];
        int laps = 0, waits = 0;
        float best = 0;
        if (!sl->used || sl->ai < 0) continue;
        if (sl->ctl_cur) {
            ai_timing(sl->ai, &laps, &best, 0, 0);
            if (laps > sl->ctl_laps) {
                results_lap_control(ai_slot(sl->ai), sl->ctl_cur);
                sl->ctl_laps = laps;
                sl->ctl_cur = sl->held ? 1u : 2u;
            }
        }
        if (!sl->held) continue;
        if (now - sl->driver_punched >= HOLD_PUNCH_EVERY) {
            sl->driver_punched = now;
            rdv_punch_session(&sl->driver_at);
        }
        if (hold_session()) {
            if (now < sl->held_until) continue;
            for (k = 0; g_peer && k < NET_PEERS; k++) waits |= g_peer[k].on && g_peer[k].back == s + 1;
            if (waits) continue;
        }
        {
            /* the hold over: the car goes as the game's leaving drops it, his laps kept for a return */
            char line[160];
            int kk = g_gone_n < GONE_MAX ? g_gone_n++ : GONE_MAX - 1;
            ai_timing(sl->ai, &laps, &best, 0, 0);
            str_copy(g_gone[kk].name, sizeof(g_gone[kk].name), sl->name);
            str_copy(g_gone[kk].veh, sizeof(g_gone[kk].veh), sl->veh);
            g_gone[kk].uid = sl->uid;
            memcpy(g_gone[kk].upgrade, sl->upgrade, 8);
            g_gone[kk].laps = laps;
            /* (the session no longer the race: the weekend begun again; the game's rule at once) */
            net_say("net: %s's car (slot %d) leaves the session: %s (%d laps kept for his return)", sl->name, s,
                hold_session() ? "its hold is over" : "the session is no longer the race", laps);
            for (k = 0; g_peer && k < NET_PEERS; k++) {
                if (g_peer[k].on && g_peer[k].back == s + 1) g_peer[k].back = 0;
            }
            snprintf(line, sizeof(line), "%s left the game.", sl->name);
            race_boot(sl->ai);
            slot_clear(s);
            send_vehicle_all(s, 0);
            system_message(line);
        }
    }
}
