/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The race's start when every driver is ready (port choice ~MP Ready Start, protocol 23; docs/MULTIPLAYER.md, "The
   start when every driver is ready"; the author's request of 7 December 2026). The game starts an online race on the
   session's clock whoever is in his car (spec_multijoueur 8.9: a formation or a rolling start at 35 s, a standing
   start's lights once 32 s have passed) and has no setting for it (spec_multijoueur 2). With the choice the server
   waits: each driver says he is ready (DRIVE at the monitor, or the READY button), every ready driver gets into his
   car on the grid at the same moment once all are ready, and a countdown (~MP Ready Countdown, 90 s) ends the wait:
   those not ready then stay in their garages, disqualified. The game's clock rule still applies after it (the start
   never comes before 32 or 35 s), with START_MARGIN_S (3 s) for every car to be in place.

   The server decides for every driver and every platform (its own choice and countdown at the race's start); the
   clients follow what it sends (NET_EV_START) and send their driver's Ready (NET_EV_READY). The drivers waited for are
   the session's human drivers with a machine in the session: the host's player, each client with a car (a spectator,
   the AI and a car held for a driver who left, ~MP Car Hold, are not). A joiner during the countdown gets a car
   (net_cars.c host_ready: the game refuses one in a race, "Not Ready In Time For Race") and is waited for too. A server
   taken over by its backup (~Host Migration) goes on with the wait its backup last received, its drivers given 10 s to
   come back first. */

#include "net.h"

#include "common.h"
#include "lang.h"
#include "net_internal.h"
#include "port.h"
#include "porttext.h"
#include "race.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

enum { GRACE_S = 10, START_MARGIN_S = 3 };

typedef struct ReadyStart {
    int on;             /* the server's wait for the race session of `serial` (the server: its own choice at the race's
                           start; a client: what the server sent) */
    int serial;         /* that session (-1 none) */
    NetStart st;        /* the wait (the server's own; a client's as received) */
    NetStart sent;      /* the server: as last sent */
    int sent_ok;
    double decided_at;  /* the server: the session clock of its outcome (-1 none) */
    double grace_until; /* the server: no outcome before this session clock (a server taken over) */
    int acted;          /* this machine's driver put in his car or disqualified at the outcome: its session + 1 */
    int told;           /* the wait explained to this machine's driver in the chat box: its session + 1 */
    int want;           /* this machine's driver's Ready as last asked for the session want_serial (-1 none) */
    int want_serial;
} ReadyStart;

static ReadyStart g_rs = {0, -1};
static NetStart g_rs_in; /* a client: the server's last */
static int g_rs_in_ok;
float g_test_ready = -1; /* "mpready=T": this machine's driver says Ready at the race's clock T (test) */
static int g_test_ready_serial = -1;

static int bit_get(const uint8_t *b, int s) {
    return (b[s >> 3] >> (s & 7)) & 1;
}

static void bit_put(uint8_t *b, int s, int on) {
    if (on) b[s >> 3] = (uint8_t)(b[s >> 3] | 1u << (s & 7));
    else b[s >> 3] = (uint8_t)(b[s >> 3] & ~(1u << (s & 7)));
}

static int bits_count(const uint8_t *b) {
    int s, n = 0;
    for (s = 0; s < NET_SLOTS; s++) n += bit_get(b, s);
    return n;
}

/* The countdown's length in seconds: ~MP Ready Countdown within the range the messages carry. */
static int countdown_s(void) {
    float v = port_value(PORT_MP_READY_COUNTDOWN);
    return v < NET_READY_MIN ? NET_READY_MIN : v > NET_READY_MAX ? NET_READY_MAX : (int)v;
}

/* The wait this machine follows now: the server's own, or the one a client received for the race it follows. */
static const NetStart *followed_wait(void) {
    if (!race_active() || !race_session_is_race()) return 0;
    if (g_role == NET_ROLE_HOST) return g_rs.on && g_rs.serial == net_session_serial() ? &g_rs.st : 0;
    if (g_role == NET_ROLE_CLIENT && g_rs_in_ok && (int)g_rs_in.serial == g_follow_serial) return &g_rs_in;
    return 0;
}

/* A driver the server waits for: a human driver's car with his machine in the session (the host's player, a client's
   car: never the AI, a spectator or a car held for a driver who left). */
static int counted_slot(int s) {
    int k;
    if (s < 0 || s >= NET_SC_SLOT || !g_slot[s].used || (g_slot[s].role & (NET_VR_AI | NET_VR_SPECTATOR))) return 0;
    if (g_slot[s].local) return s == own_slot() && !g_ded;
    for (k = 0; k < NET_PEERS; k++) {
        const Peer *pe = &g_peer[k];
        if (pe->on && !pe->closing && pe->ready && pe->slot == s) return 1;
    }
    return 0;
}

/* The words the log gives a wait's state. */
static const char *start_state_name(int state) {
    if (state == NET_START_WAIT) return "waiting";
    return state == NET_START_ALL_READY ? "every driver ready" : "the countdown ended";
}

/* The server's wait in the log: what happened, then each driver waited for and whether he is ready. */
static void say_state(const char *what) {
    char names[400];
    size_t at = 0;
    int s, ready = 0;
    names[0] = 0;
    for (s = 0; s < NET_SLOTS && at < sizeof(names); s++) {
        if (!bit_get(g_rs.st.counted, s)) continue;
        ready += bit_get(g_rs.st.ready, s);
        at += (size_t)snprintf(names + at, sizeof(names) - at, "%s%s(%d) %s", at ? ", " : "", g_slot[s].name, s,
                               bit_get(g_rs.st.ready, s) ? "ready" : "not ready");
    }
    /* (a Ready kept for a driver not waited for now, one whose machine left, is not counted: the messages' rule) */
    net_say("net: ready start: %s at %.1f s: %d of %d ready, the countdown's end at %.1f s%s%s", what, race_clock(),
            ready, bits_count(g_rs.st.counted), (double)g_rs.st.until, names[0] ? "; " : "", names);
}

/* The server's wait to its clients: at each change, and whatever to one (a joiner). */
void ready_start_send(Peer *only) {
    NetEvent e;
    if (g_role != NET_ROLE_HOST || !followed_wait()) return;
    if (!only && g_rs.sent_ok && memcmp(&g_rs.sent, &g_rs.st, sizeof(g_rs.st)) == 0) return;
    memset(&e, 0, sizeof(e));
    e.slot = 255;
    e.stamp_ms = net_stamp_ms(race_clock());
    net_make_start(&e, &g_rs.st);
    send_event(only, &e);
    if (only) return;
    g_rs.sent = g_rs.st;
    g_rs.sent_ok = 1;
}

/* The server: a race session begins its wait with the server's own choice and countdown (none in the other sessions,
   with reconnaissance laps, whose laps are driven from the garage before the start, or a start already begun). */
static void host_session(void) {
    int serial = net_session_serial();
    if (serial == g_rs.serial) return;
    memset(&g_rs, 0, sizeof(g_rs));
    g_rs.serial = serial;
    g_rs.decided_at = -1;
    g_rs.want = -1;
    if (!race_session_is_race() || !port_on(PORT_MP_READY_START)) return;
    if (!race_start_waitable()) {
        net_say("net: ready start: not for this race (reconnaissance laps, or its start begun): the game's start");
        return;
    }
    g_rs.on = 1;
    g_rs.st.serial = (uint16_t)serial;
    g_rs.st.state = NET_START_WAIT;
    g_rs.st.countdown = (uint16_t)countdown_s();
    g_rs.st.until = (float)(race_clock() + g_rs.st.countdown);
    net_say("net: ready start: the race waits for its drivers (~MP Ready Start), %d s of countdown", g_rs.st.countdown);
}

/* The server's drivers counted again (a ready driver who left loses nothing until his slot is given to another), then
   the outcome: every driver ready, or the countdown's end. */
static void host_decide(void) {
    NetStart *st = &g_rs.st;
    double t = race_clock();
    int s, n, r;
    for (s = 0; s < NET_SLOTS; s++) {
        bit_put(st->counted, s, counted_slot(s));
        if (!g_slot[s].used) bit_put(st->ready, s, 0);
    }
    if (st->state != NET_START_WAIT) return;
    if (!race_start_waitable()) {
        /* (begun another way: every driver free to get in, nobody disqualified) */
        st->state = NET_START_ALL_READY;
    } else if (t < g_rs.grace_until) {
        return;
    } else {
        uint8_t ready[NET_SLOT_BYTES];
        for (s = 0; s < NET_SLOT_BYTES; s++) ready[s] = st->ready[s] & st->counted[s];
        n = bits_count(st->counted);
        r = bits_count(ready);
        /* (every driver ready: never before the game's own start less the cars' margin, so that the drivers still
           loading the race and the joiners of its first seconds get in too) */
        if (n > 0 && r == n && t >= race_start_clock() - START_MARGIN_S) st->state = NET_START_ALL_READY;
        else if (t >= st->until) st->state = NET_START_TIME_UP;
    }
    if (st->state != NET_START_WAIT) {
        g_rs.decided_at = t;
        say_state(start_state_name(st->state));
    }
}

/* This machine's driver's Ready already asked for the wait st (his press waiting for the server's answer). */
static int own_ready_asked(const NetStart *st) {
    return g_rs.want == 1 && g_rs.want_serial == (int)st->serial;
}

/* This machine's driver at the outcome: into his car on the grid when he was ready (every machine at once), else
   disqualified when the countdown ended (his car left in its garage); one the server does not wait for, nothing. Before
   it, a driver already in his car is ready. */
static void own_frame(void) {
    const NetStart *st = followed_wait();
    int own = own_slot();
    if (!st || own < 0) return;
    if (st->state == NET_START_WAIT) {
        /* (once a session, what the monitor's short band means: the band holds the count and the time only) */
        if (g_rs.told != (int)st->serial + 1 && bit_get(st->counted, own)) {
            g_rs.told = (int)st->serial + 1;
            show(port_tr("The race starts when every driver is ready: press READY"));
        }
        if (g_test_ready >= 0 && g_test_ready_serial != (int)st->serial && race_clock() >= g_test_ready) {
            g_test_ready_serial = (int)st->serial;
            net_say("net: test: mpready at %.1f s", race_clock());
            net_ready_set(1);
        }
        /* (a driver already in his car is ready, unless his Ready was asked already) */
        if (race_driving() && !bit_get(st->ready, own) && !own_ready_asked(st)) net_ready_set(1);
        return;
    }
    if (g_rs.acted == (int)st->serial + 1) return;
    g_rs.acted = (int)st->serial + 1;
    if (!bit_get(st->counted, own)) return;
    if (bit_get(st->ready, own)) {
        show(port_tr(st->state == NET_START_ALL_READY ? "Every driver is ready: to the grid"
                                                      : "The countdown is over: to the grid"));
        if (!race_driving() && race_can_drive()) race_start_drive();
    } else if (st->state == NET_START_TIME_UP) {
        /* (the reason in the chat box too: the message centre is the car's, not seen at the monitor) */
        char line[200];
        snprintf(line, sizeof(line), "%s %s", lang_tr("Disqualified:"), port_tr("Not ready for the start"));
        show(line);
        race_net_not_ready(port_tr("Not ready for the start"));
    }
}

void ready_start_host_frame(void) {
    if (!race_active()) return;
    host_session();
    if (!g_rs.on) return;
    host_decide();
    ready_start_send(0);
    own_frame();
}

void ready_start_client_frame(void) {
    if (!race_active()) return;
    own_frame();
}

/* The server: a driver's Ready (or its withdrawal) from his machine. */
static void host_ready_in(const NetEvent *e, const Peer *from) {
    NetReadyEv r;
    if (!net_read_ready_ev(e, &r) || from->slot < 0 || from->slot >= NET_SLOTS) return;
    if (!g_rs.on || (int)r.serial != g_rs.serial || g_rs.st.state != NET_START_WAIT) return;
    if (bit_get(g_rs.st.ready, from->slot) == r.ready) return;
    bit_put(g_rs.st.ready, from->slot, r.ready);
    net_say("net: ready start: %s(%d) %s at %.1f s", from->name, from->slot, r.ready ? "ready" : "not ready any more",
            race_clock());
}

/* A client: the server's wait, kept as received. */
static void client_wait_in(const NetEvent *e) {
    NetStart s;
    if (!net_read_start(e, &s)) return;
    if (!g_rs_in_ok || s.serial != g_rs_in.serial || s.state != g_rs_in.state)
        net_say("net: ready start: the server's wait for session %u: %s, %d of %d ready, the countdown's end at %.1f s",
                (unsigned)s.serial, start_state_name(s.state), bits_count(s.ready), bits_count(s.counted),
                (double)s.until);
    g_rs_in = s;
    g_rs_in_ok = 1;
}

/* A driver's Ready from his machine (the server), the server's wait (a client). */
void ready_start_in(const NetEvent *e, Peer *from) {
    if (from) host_ready_in(e, from);
    else client_wait_in(e);
}

/* The backup that takes the server over goes on with the wait it last received, its drivers given GRACE_S s to
   come back to it before an outcome. */
void ready_start_take_over(void) {
    double t;
    if (!g_rs_in_ok || (int)g_rs_in.serial != g_follow_serial || !race_active() || !race_session_is_race()) return;
    t = race_clock();
    memset(&g_rs, 0, sizeof(g_rs));
    g_rs.on = 1;
    g_rs.serial = g_rs_in.serial;
    g_rs.st = g_rs_in;
    g_rs.decided_at = g_rs.st.state == NET_START_WAIT ? -1 : t;
    g_rs.grace_until = t + GRACE_S;
    if (g_rs.st.state == NET_START_WAIT && g_rs.st.until < g_rs.grace_until) g_rs.st.until = (float)g_rs.grace_until;
    g_rs.want = -1;
    g_rs.acted = g_rs.st.state == NET_START_WAIT ? 0 : (int)g_rs.st.serial + 1;
    say_state("taken over");
}

void ready_start_reset(void) {
    memset(&g_rs, 0, sizeof(g_rs));
    g_rs.serial = -1;
    g_rs.decided_at = -1;
    g_rs.want = -1;
    g_rs_in_ok = 0;
}

int ready_start_open(void) {
    const NetStart *st = g_role == NET_ROLE_HOST ? followed_wait() : 0;
    return st && st->state == NET_START_WAIT && race_start_waitable();
}

/* net.h: the race's and the pages' side. */
int net_ready_wait(void) {
    const NetStart *st = g_role == NET_ROLE_HOST ? followed_wait() : 0;
    if (!st) return 0;
    return st->state == NET_START_WAIT || (g_rs.decided_at >= 0 && race_clock() < g_rs.decided_at + START_MARGIN_S);
}

void net_ready_set(int ready) {
    const NetStart *st = followed_wait();
    int own = own_slot();
    if (!st || st->state != NET_START_WAIT || own < 0) return;
    ready = ready != 0;
    g_rs.want = ready;
    g_rs.want_serial = st->serial;
    if (g_role == NET_ROLE_HOST) {
        if (bit_get(g_rs.st.ready, own) == ready) return;
        bit_put(g_rs.st.ready, own, ready);
        net_say("net: ready start: %s(%d) %s at %.1f s (this machine)", g_slot[own].name, own,
                ready ? "ready" : "not ready any more", race_clock());
    } else {
        NetEvent e;
        NetReadyEv r;
        memset(&e, 0, sizeof(e));
        r.serial = st->serial;
        r.ready = (uint8_t)ready;
        e.slot = (uint8_t)own;
        e.stamp_ms = net_stamp_ms(race_clock());
        net_make_ready_ev(&e, &r);
        send_event(0, &e);
        net_say("net: ready start: %s sent at %.1f s", ready ? "ready" : "not ready", race_clock());
    }
    if (ready) show(port_tr("Ready: waiting for the other drivers"));
}

int net_ready_hold_drive(void) {
    const NetStart *st = followed_wait();
    if (!st || st->state != NET_START_WAIT || !race_start_waitable() || own_slot() < 0) return 0;
    net_ready_set(1);
    return 1;
}

int net_ready_view(NetReadyView *v) {
    const NetStart *st = followed_wait();
    int own = own_slot(), s;
    memset(v, 0, sizeof(*v));
    v->own = -1;
    if (!st) return 0;
    v->state = st->state;
    v->countdown = st->countdown;
    for (s = 0; s < NET_SLOTS; s++) {
        v->counted += bit_get(st->counted, s);
        v->ready += bit_get(st->counted, s) && bit_get(st->ready, s);
    }
    v->left = st->until - (float)race_clock();
    if (v->left < 0) v->left = 0;
    /* every driver ready: the cars go to the grid at the game's own start less their margin (host_decide) */
    v->go_in = v->left;
    if (v->counted > 0 && v->ready == v->counted) {
        float go = (float)(race_start_clock() - START_MARGIN_S - race_clock());
        v->go_in = go > 0 ? go : 0;
    }
    if (own >= 0 && bit_get(st->counted, own)) {
        v->own = bit_get(st->ready, own);
        /* (a client's own press shown at once, before the server's next wait comes back with it) */
        if (g_role == NET_ROLE_CLIENT && g_rs.want >= 0 && g_rs.want_serial == (int)st->serial &&
            st->state == NET_START_WAIT)
            v->own = g_rs.want;
    }
    return 1;
}

int net_ready_slot(int slot) {
    const NetStart *st = followed_wait();
    if (!st || slot < 0 || slot >= NET_SLOTS || !bit_get(st->counted, slot)) return -1;
    return bit_get(st->ready, slot);
}
