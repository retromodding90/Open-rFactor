/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The multiplayer's rendezvous (docs/MULTIPLAYER.md, "The list server"): two players at home meet
   without setting anything, each behind a router that lets nobody in. A router lets an address in once something was
   sent to it: both send at once (UDP hole punching).
   - The list: the client asks the list server to tell the server its list socket's address (listclient_meet); the
     server's query socket sends towards it, and the client's questions, sent meanwhile, come in.
   - The join: the session's sockets are others, their routers' ways too. The client's session socket is named to the
     server the same way (listclient_join), and over the way the list just opened (NET_NAT_RDV_JOIN), which needs no
     list server; the open servers the server registered with (net_internet.c) are asked as well. The first answer gives
     the server's session address and opens this machine's way towards it.
   Addresses alone pass, never traffic. A server sends only to an address that proved to the list server or to an open
   server that it is there, or to the asker's own host: a few empty datagrams, in series that are counted. A router
   that gives another port to each address it sends to (a symmetric NAT) defeats it: its owner is told so. */

#include "net.h"

#include "apps.h"
#include "common.h"
#include "listclient.h"
#include "net_internal.h"
#include "netaddr.h"
#include "plat.h"
#include "port.h"

#include <stdio.h>
#include <string.h>

/* ---- a server: its ways opened towards the players ---- */

#define PUNCH_TARGETS 128
#define PUNCH_FOR 4.0      /* a series of punches towards one address */
#define PUNCH_GAP 0.25
#define PUNCH_NEW_MOST 64  /* new series in 10 s */
#define RDV_JOINS_MOST 20  /* RDV_JOIN answered in a second */

typedef struct PunchTarget {
    PlatAddr to;
    int session;           /* from the session socket (a join), else from the query socket (a list) */
    double until, next;
} PunchTarget;

static PunchTarget g_punch[PUNCH_TARGETS];
static int g_punch_n;

const char *way_text(int way, int si_way) {
    if (way == LW_RDV) return "by a rendezvous (hole punching)";
    if (way == LW_INTRO) return "through an open server's introduction (hole punching)";
    return si_way == NET_WAY_ROUTER   ? "directly, at the port its router opened"
           : si_way == NET_WAY_CLOSED ? "directly (its router lets this machine in)"
                                      : "directly";
}

static void punch_once(int sock, const PlatAddr *to) {
    NetNat m;
    memset(&m, 0, sizeof(m));
    m.kind = NET_NAT_PUNCH;
    if (sock >= 0 && addr_usable(to)) nat_send(sock, to, &m);
}

/* A series of punches towards an address; one under way goes on. 1 a new one begun. */
int rdv_target(const PlatAddr *to, int session, double now) {
    static double count_t;
    static int count;
    PunchTarget *free_one = 0;
    int k;
    if (!addr_usable(to)) return 0;
    for (k = 0; k < g_punch_n; k++) {
        PunchTarget *t = &g_punch[k];
        if (now < t->until && t->session == session && addr_eq(&t->to, to)) {
            t->until = now + PUNCH_FOR;
            return 0;
        }
        if (!free_one && now >= t->until) free_one = t;
    }
    if (now - count_t > 10.0) count_t = now, count = 0;
    if (count >= PUNCH_NEW_MOST) return 0;
    if (!free_one && g_punch_n < PUNCH_TARGETS) free_one = &g_punch[g_punch_n++];
    if (!free_one) return 0;
    count++;
    *free_one = (PunchTarget){*to, session, now + PUNCH_FOR, now};
    return 1;
}

/* A datagram came from a punched address: its way is open. */
void rdv_reached(const PlatAddr *from, int session) {
    int k;
    for (k = 0; k < g_punch_n; k++) {
        if (g_punch[k].session == session && addr_eq(&g_punch[k].to, from)) g_punch[k].until = 0;
    }
}

/* The list server: this player wants to reach this server. */
void rdv_peer(const PlatAddr *player, int session) {
    char a[64];
    if (g_role != NET_ROLE_HOST || !rdv_target(player, session, thread_now_s())) return;
    addr_text(player, a, sizeof(a));
    net_say("net: punch: %s wants in (%s), told by the list server: the way opened towards it", a, session ? "a join" : "the list");
}

/* A player met who may come back. */
void rdv_punch_met(const PlatAddr *to) {
    punch_once(g_qsock, to);
}

/* A driver who lost his connection, his car held: his way back kept open. */
void rdv_punch_session(const PlatAddr *to) {
    punch_once(g_sock, to);
}

/* This server's router gives another port to each address it sends to: said once. */
void rdv_symmetric(void) {
    if (g_symmetric) return;
    g_symmetric = 1;
    net_say("net: punch: this server's router gives another port to each address it sends to (a symmetric NAT): no rendezvous reaches "
        "it in IPv4; forward its ports by hand, or let another player host%s", internet_v6() ? " (IPv6 still can)" : "");
    if (g_reach != 2) apps_set_message("Your router changes the port for each address: this server cannot be reached from the Internet");
}

/* The session's port as the Internet sees it, when the router changed it: this server's information says it. */
static void public_port_watch(int v6, unsigned short *told) {
    PlatAddr seen;
    if ((v6 ? g_reach6 : g_reach) == 2 || !listclient_seen(LC_SESSION, v6, &seen, 1)) return;
    if (seen.port == my_game_port() || seen.port == *told) return;
    *told = seen.port;
    net_say("net: %s: this server's session port as the Internet sees it: %u (its information says so)", v6 ? "ipv6" : "punch", seen.port);
}

static void server_ways(double now) {
    int k;
    if (listclient_ports_vary(LC_QUERY) || listclient_ports_vary(LC_SESSION)) rdv_symmetric();
    if (!g_symmetric) public_port_watch(0, &g_public_port);
    public_port_watch(1, &g_public_port6);
    for (k = 0; k < g_punch_n; k++) {
        PunchTarget *t = &g_punch[k];
        if (now >= t->until || now < t->next) continue;
        t->next = now + PUNCH_GAP;
        punch_once(t->session ? g_sock : g_qsock, &t->to);
    }
}

/* NET_NAT_RDV_JOIN on the query socket: a player whose list reached this server asks its session's socket to send
   towards his own: at the host he asks from, and nowhere else, at the port he names. */
static void join_asked(const PlatAddr *from, const NetNat *m, double now) {
    static double count_t;
    static int count;
    PlatAddr to = *from, seen;
    char a[64];
    NetNat r;
    if (now - count_t >= 1.0) count_t = now, count = 0;
    if (++count > RDV_JOINS_MOST || !m->a_port) return;
    to.port = m->a_port;
    if (rdv_target(&to, 1, now)) {
        addr_text(&to, a, sizeof(a));
        net_say("net: punch: a join's rendezvous over the list's way: the session's socket sends towards %s", a);
    }
    memset(&r, 0, sizeof(r));
    r.kind = NET_NAT_RDV_OK;
    r.which = 1;
    r.nonce = m->nonce;
    if (!g_symmetric && listclient_seen(LC_SESSION, from->v6, &seen, 1)) nat_put(&r, 0, &seen);
    nat_send(g_qsock, from, &r);
}

/* ---- a client: the join's rendezvous ---- */

/* One of the two ways to a server: its session's and its query's addresses in a family (port 0: none), how its list
   answer came (LW_*), what the server says of this way (NET_WAY_*). */
typedef struct JoinWay {
    PlatAddr session, query;
    int way, si_way;
} JoinWay;

enum { RDV_NONE, RDV_ASKING, RDV_ANSWERED, RDV_OVER };

static struct {
    JoinWay way[2];        /* the list's row first, then its other family */
    int at;                /* the one tried */
    ListWho who;
    int named;             /* who is known: the list server can tell the server */
    int pending;           /* the row itself had not answered yet */
    int state, tried;
    double t, asked;
    uint32_t nonce;
} J;

/* The last server joined, for a driver's return: the list may know it no more, or no list server answer. */
static struct {
    int on;
    ListWho who;
    int named;
    JoinWay way;
    PlatAddr intro[NET_INTRO_MAX];
    int intro_n;
    int port;              /* this machine's session port then: the server's router may still let it in */
} g_last_join;

static int join_unanswered(void) {
    return bytes_all_zero(g_cookie, sizeof(g_cookie));
}

static void join_go(const char *why) {
    J.state = RDV_ASKING;
    J.tried = 1;
    J.t = thread_now_s();
    J.asked = 0;
    plat_random(&J.nonce, sizeof(J.nonce));
    if (J.named) listclient_join(&J.who, J.t);
    net_say("net: punch: %s%s", why, J.way[J.at].session.v6 ? " (IPv6)" : "");
}

static void join_over(void) {
    J.state = RDV_OVER;
    listclient_join(0, thread_now_s());
}

/* The introducers of a join: the one that opened the list's way, then those the server named when it was last joined. */
static void join_introducers(const PlatAddr *via) {
    int k;
    g_join_via_n = g_join_intro_n = 0;
    g_join_intro_t = 0;
    if (via && via->port) g_join_via[g_join_via_n++] = *via;
    if (!g_last_join.on || memcmp(&g_last_join.who, &J.who, sizeof(J.who)) != 0) return;
    for (k = 0; k < g_last_join.intro_n && g_join_via_n < NET_INTRO_MAX; k++) g_join_via[g_join_via_n++] = g_last_join.intro[k];
}

static void join_from_row(int k) {
    const ServerList *s = &g_list[k];
    J.way[0] = (JoinWay){s->addr, s->qaddr, s->way, s->qaddr.v6 ? s->si.way6 : s->si.way};
    if (s->alt.port) J.way[1] = (JoinWay){s->alt, s->alt_q, s->alt_way, s->si.way};
    J.named = s->source != LQ_LAN && list_who(k, &J.who);
    J.pending = s->pend_t > 0;
    g_join_way = s->way;
}

/* A join begins towards this address: what the list, or the last join of this server, knows of its ways. Its
   rendezvous goes at once unless the server's session port is known to be open, beside the HELLO: the first way open
   is taken. */
void rdv_join_begin(const PlatAddr *server) {
    const PlatAddr *via = 0;
    int k;
    memset(&J, 0, sizeof(J));
    for (k = 0; k < g_list_n && !addr_eq(&g_list[k].addr, server); k++) {}
    if (k < g_list_n) {
        join_from_row(k);
        via = &g_list[k].via;
    } else if (g_last_join.on && addr_eq(&g_last_join.way.session, server)) {
        J.way[0] = g_last_join.way;
        J.who = g_last_join.who;
        J.named = g_last_join.named;
    } else {
        return;
    }
    g_join_target = J.way[0].query;
    g_join_target_who = J.who;
    join_introducers(via);
    if (J.way[0].way == LW_RDV) join_go("the join goes through a rendezvous, as the list did");
    else if (!way_open(J.way[0].si_way)) join_go("the server's session port is not known to be open: the join's rendezvous goes beside it");
}

/* The port of this machine's last session, for a driver who comes back to the same server; 0 any. */
int rdv_last_port(const PlatAddr *server) {
    return g_last_join.on && addr_eq(&g_last_join.way.session, server) ? g_last_join.port : 0;
}

/* The server that let this machine in, remembered for its return. */
void rdv_joined(const NetSession *s) {
    PlatAddr local;
    int k;
    g_last_join.on = 1;
    memcpy(g_last_join.who.sid, s->si.sid, LIST_SID);
    memcpy(g_last_join.who.key, s->si.key, LIST_KEY_SHORT);
    g_last_join.named = sid_set(s->si.sid) && !bytes_all_zero(s->si.key, LIST_KEY_SHORT) && addr_usable(&g_srv.addr);
    g_last_join.way.session = g_srv.addr;
    if (J.way[J.at].query.port) g_last_join.way.query = J.way[J.at].query;
    if (!na_host_eq(&g_last_join.way.query, &g_srv.addr)) memset(&g_last_join.way.query, 0, sizeof(PlatAddr));
    g_last_join.way.way = LW_DIRECT;
    g_last_join.way.si_way = g_srv.addr.v6 ? s->si.way6 : s->si.way;
    g_last_join.intro_n = 0;
    for (k = 0; k < s->intro_n; k++) {
        PlatAddr *a = &g_last_join.intro[g_last_join.intro_n];
        memset(a, 0, sizeof(*a));
        a->v6 = s->intro[k].v6;
        memcpy(a->ip, s->intro[k].ip, sizeof(a->ip));
        a->port = s->intro[k].port;
        g_last_join.intro_n += addr_usable(a);
    }
    g_last_join.port = plat_udp_local(g_sock, &local) == 0 ? local.port : 0;
}

/* The query addresses of the server joined: a player met. */
int rdv_join_queries(PlatAddr out[2]) {
    int k, n = 0;
    for (k = 0; k < 2; k++) {
        if (J.way[(J.at + k) & 1].query.port) out[n++] = J.way[(J.at + k) & 1].query;
    }
    return n;
}

/* The server's other family (IPv4 after IPv6). 1 taken. */
static int join_try_alt(double now) {
    char a[64];
    if (J.at || !J.way[1].session.port) return 0;
    J.at = 1;
    J.state = RDV_NONE;
    J.tried = 0;
    g_srv.addr = J.way[1].session;
    g_join_way = J.way[1].way;
    g_join_t0 = now;
    g_hello_t = 0;
    g_join_target = J.way[1].query;
    addr_text(&g_srv.addr, a, sizeof(a));
    net_say("net: ipv6: the server did not answer over IPv6: the join tried over IPv4 at %s", a);
    if (J.way[1].way == LW_RDV || !way_open(J.way[1].si_way)) join_go("the IPv4 join goes through a rendezvous");
    return 1;
}

/* The server asked over the list's way: its session's socket is to send towards this one, at the port the list server
   sees it under, else (after a second) at its own: most home routers keep it. */
static void join_ask(double now) {
    const PlatAddr *query = &J.way[J.at].query;
    PlatAddr seen, to, local;
    NetNat m;
    if (!query->port || now - J.asked < (J.state == RDV_ASKING ? 0.5 : 1.0)) return;
    memset(&to, 0, sizeof(to));
    to.v6 = query->v6;
    if (listclient_seen(LC_SESSION, query->v6, &seen, 1)) to.port = seen.port;
    else if (now - J.t >= 1.0 && plat_udp_local(g_sock, &local) == 0) to.port = local.port;
    if (!to.port) return;
    J.asked = now;
    memset(&m, 0, sizeof(m));
    m.kind = NET_NAT_RDV_JOIN;
    m.which = 1;
    m.nonce = J.nonce;
    nat_put(&m, 0, &to);
    list_socket();
    nat_send(g_lsock, query, &m);
}

/* Each frame of a join not yet answered: its rendezvous, then its other family. The join's own time (8 s) counts from
   the rendezvous's answer, waited for 6 s, or 30 s for a server the list was still connecting to. 1 another address is
   tried now. */
int rdv_join_steps(double now) {
    const JoinWay *w = &J.way[J.at];
    double wait = J.pending ? 30.0 : 6.0;
    if (!join_unanswered()) {
        if (J.state == RDV_ASKING || J.state == RDV_ANSWERED) join_over();
        return 0;
    }
    if (!J.tried && w->query.port && now - g_join_t0 >= 3.0)
        join_go("the server's session port does not answer directly: a rendezvous");
    if (J.state == RDV_ASKING && now - J.t > wait) {
        net_say("net: punch: the server did not answer the join's rendezvous within %.0f s: the join tried as it is", wait);
        join_over();
    }
    if (J.state == RDV_ASKING) g_join_t0 = now;
    if (J.state == RDV_ASKING || J.state == RDV_ANSWERED) join_ask(now);
    return now - g_join_t0 > 4.0 && join_try_alt(now);
}

/* The server was told of this machine's session socket; its own address, when it is known (port 0: the one the list
   gave). The first answer is enough. */
void rdv_answered(const PlatAddr *session, const char *by) {
    double now = thread_now_s();
    int known = session->port && session->v6 == g_srv.addr.v6 && addr_usable(session), k;
    char a[64];
    if (g_role != NET_ROLE_CLIENT || g_join_state != NET_JOIN_TRYING || !join_unanswered()) return;
    if (session->port && session->v6 != g_srv.addr.v6) return; /* (the list server answers in each family) */
    if (J.state != RDV_ASKING) return;
    if (known) g_srv.addr = *session;
    for (k = 0; k < 3; k++) punch_once(g_sock, &g_srv.addr);
    addr_text(&g_srv.addr, a, sizeof(a));
    net_say("net: punch: the server was told by %s, %.1f s after JOIN: its session's socket %s (%s)", by, now - g_join_click_t, a,
        known ? "as the Internet sees it" : "at its own port");
    J.state = RDV_ANSWERED;
    g_join_way = LW_RDV;
    g_join_t0 = now;
    g_hello_t = 0;
}

/* NET_NAT's two messages of a join over the list's way. */
void rdv_nat_in(int sock, const PlatAddr *from, const NetNat *m) {
    PlatAddr session;
    if (m->kind == NET_NAT_RDV_JOIN) {
        if (g_role == NET_ROLE_HOST && sock == g_qsock) join_asked(from, m, thread_now_s());
        return;
    }
    if (g_role != NET_ROLE_CLIENT || m->nonce != J.nonce || !addr_eq(from, &J.way[J.at].query)) return;
    nat_get(m, 0, &session);
    if (session.port && !na_host_eq(&session, from)) return;
    rdv_answered(&session, "the way its list answered");
}

void rdv_reset(void) {
    g_punch_n = 0;
    g_symmetric = 0;
    J.state = RDV_NONE;
    listclient_join(0, thread_now_s());
}

void rdv_frame(double now) {
    if (g_role == NET_ROLE_HOST) server_ways(now);
}
