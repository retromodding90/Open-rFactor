/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The multiplayer's rendezvous through the DHT (docs/MULTIPLAYER.md, "Step 4: the rendezvous"; port choice ~DHT
   Rendezvous). */

#include "net.h"

#include "apps.h"
#include "build_id.h"
#include "common.h"
#include "fsutil.h"
#include "net_internal.h"
#include "netaddr.h"
#include "netdht.h"
#include "netfind.h"
#include "netgate.h"
#include "netreplay.h"
#include "plat.h"
#include "port.h"
#include "porttext.h"
#include "race.h"
#include "results.h"
#include "settings.h"
#include "water.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ---- the rendezvous through the DHT (docs/MULTIPLAYER.md, "Step 4: the rendezvous"; port choice ~DHT Rendezvous) ----
   The author's request: play with a friend, each at home, without setting anything (no port to
   forward, no address to type), his box refusing UPnP; the DHT alone, no rendezvous service, no relay, no third player.
   - The list: an address of the Internet list that does not answer directly is a server behind a router that lets
     nobody in (or one that is gone). The client announces its list socket's address (as the DHT's nodes see it: BEP 5's
     implied port) under the server's rendezvous key (netfind.h: the port's name, the network identity, the server's
     query address) and asks the server's query port every half second; the server reads its keys every few seconds
     and, for each address it finds, sends from its query socket towards it (a punch every quarter of a second for 10 s):
     each side's router lets the other's datagrams in once it has sent towards them (UDP hole punching, both at once);
     the client's query passes, the server's answer comes back. 150 s at most (RDV_LIST_TIME), then the introducers.
   - The join: the session's sockets are others (their routers' ways are others). The client's session socket learns its
     address as the Internet sees it from the DHT's nodes (a read-only ping, their BEP 42 "ip": the reflection), tells it
     to the server through the list's way just opened (NAT RDV_JOIN), the server answers with its own session socket's
     address (reflected the same way, again every ~NAT Keepalive seconds, which keeps its router's way) and sends
     towards the client's; the client sends towards the server's and joins there.
   Only addresses pass, never traffic; a server sends only to addresses read under its own key or to the asker's own
   address (RDV_JOIN's address must be the asker's), each series bounded, a few new ones every 10 s at most. A router
   that gives another port to each address it sends to (a symmetric NAT) defeats it: its owner is told so (the DHT's
   nodes see that port change), and the list says the server could not be reached and why. */
#define RDV_TARGETS 32
#define RDV_PUNCH_FOR 10.0
#define RDV_PUNCH_GAP 0.25
static struct {
    PlatAddr a;
    int sock_kind; /* 0 the query socket (a list's way), 1 the session socket (a join's) */
    double t0, until, next;
} g_rdv_tg[RDV_TARGETS];
static int g_rdv_tg_n, g_rdv_new_n, g_rdv_said, g_rdv_sym;
static double g_rdv_new_t;
/* The session socket's address as the Internet sees it, per family (the reflection by the DHT's nodes; [1] IPv6's: its
   own address and port with a firewall and no NAT, another port on a test's loopback): a server's, kept fresh; a
   client's at a join through the rendezvous. */
#define REFL_BATCH 3
#define REFL_ROUNDS 4
#define REFL_TIME 3.0
static struct {
    int state; /* 0 none, 1 asking, 2 known, 3 not known (no node answered) */
    uint32_t tid;
    PlatAddr to[REFL_BATCH * REFL_ROUNDS], seen[3];
    int to_n, got, varies, said_varies, said, sock, rounds, base;
    double t, ask_t;
    PlatAddr result;
} g_refl[2];
/* A client's join through the rendezvous: 0 none, 1 the server asked over the list's way (its session socket's address
   being learnt meanwhile), 2 answered (asked again while the join waits), 3 over (the server answered the join, or the
   rendezvous given up: the join goes on as it is). */
static int g_join_rdv;
static PlatAddr g_join_rdv_q, g_join_rdv_to;
static double g_join_rdv_t, g_join_rdv_ask_t;
static uint32_t g_join_rdv_nonce;
/* A join's other way (the same server in IPv4 when IPv6 was tried first; port 0 none), its query address and how the list
   reached it: tried once the first one did not answer (docs/MULTIPLAYER.md, "Step 4: IPv6"). */
PlatAddr g_join_alt, g_join_alt_q;
static int g_join_alt_way, g_join_alt_tried;

void rdv_reset(void) {
    g_rdv_tg_n = 0;
    g_rdv_sym = 0;
    memset(g_refl, 0, sizeof(g_refl));
    g_join_rdv = 0;
    memset(&g_join_alt, 0, sizeof(g_join_alt));
    g_join_alt_tried = 0;
    netfind_rdv_serve(0, 0, thread_now_s());
}

const char *way_text(int way, int si_way) {
    if (way == LW_RDV) return "by a rendezvous through the DHT (hole punching)";
    if (way == LW_INTRO) return "through an introducer (hole punching)";
    return si_way == NET_WAY_ROUTER ? "directly, at the port its router opened" : si_way == NET_WAY_CLOSED ? "directly (its router lets this machine in)" : "directly";
}

/* A series of punches towards an address, from the query or the session socket: one per address and socket at a time,
   again only a minute after the last began (an address stays under the key half an hour), none once it reached this
   server (rdv_reached); 8 new series every 10 s at most (a flood of false addresses under the key costs little). 1
   begun. */
static int rdv_target(const PlatAddr *a, int sock_kind, double now) {
    int k, free_k = -1;
    if (!addr_usable(a)) return 0;
    for (k = 0; k < g_rdv_tg_n; k++) {
        if (addr_eq(&g_rdv_tg[k].a, a) && g_rdv_tg[k].sock_kind == sock_kind) {
            if (now < g_rdv_tg[k].until || now - g_rdv_tg[k].t0 < 60.0) return 0;
            free_k = k;
            break;
        }
        if (free_k < 0 && now > g_rdv_tg[k].until && now - g_rdv_tg[k].t0 >= 60.0) free_k = k;
    }
    if (now - g_rdv_new_t > 10.0) g_rdv_new_t = now, g_rdv_new_n = 0;
    if (g_rdv_new_n >= 8) return 0;
    if (free_k < 0) {
        if (g_rdv_tg_n >= RDV_TARGETS) return 0;
        free_k = g_rdv_tg_n++;
    }
    g_rdv_new_n++;
    g_rdv_tg[free_k].a = *a;
    g_rdv_tg[free_k].sock_kind = sock_kind;
    g_rdv_tg[free_k].t0 = now;
    g_rdv_tg[free_k].until = now + RDV_PUNCH_FOR;
    g_rdv_tg[free_k].next = now;
    return 1;
}

/* An address of a join's rendezvous that belongs to the asker: on its list socket's host, or on a host this server
   found it under (its list socket's addresses under this server's rendezvous key, punched within the last two minutes:
   a router of two public addresses shows it at both), or, from a client whose list socket this server's rendezvous
   reached (punched within the last two minutes: a partner of a hole punched both ways), any host: a router of two
   public addresses sends the session's datagrams through the other one when the server's session port is another
   destination (trials on a real line). Such a series is bounded as the others (10 s, a minute apart, 8 new ones every
   10 s): what a client could aim at another machine is a few empty datagrams. */
static int rdv_own_host(const PlatAddr *to, const PlatAddr *from) {
    int k;
    if (na_host_eq(to, from)) return 1;
    for (k = 0; k < g_rdv_tg_n; k++) {
        if (g_rdv_tg[k].sock_kind != 0 || thread_now_s() - g_rdv_tg[k].t0 >= 120.0) continue;
        if (g_rdv_tg[k].a.port == from->port && na_host_eq(&g_rdv_tg[k].a, to)) return 1;
        if (addr_eq(&g_rdv_tg[k].a, from)) return 1;
    }
    return 0;
}

/* A datagram of a punched address came (its query, its join): its punches stop, the way is open. */
void rdv_reached(const PlatAddr *from, int sock_kind) {
    int k;
    for (k = 0; k < g_rdv_tg_n; k++) {
        if (g_rdv_tg[k].sock_kind == sock_kind && addr_eq(&g_rdv_tg[k].a, from) && thread_now_s() < g_rdv_tg[k].until) g_rdv_tg[k].until = thread_now_s();
    }
}

/* A client's address found under one of this server's rendezvous keys (netfind.h): its query socket sends towards it. */
void rdv_found(const PlatAddr *peer) {
    char a[64];
    if (g_role != NET_ROLE_HOST || !rdv_target(peer, 0, thread_now_s())) return;
    addr_text(peer, a, sizeof(a));
    if (g_rdv_said++ < 40) net_say("net: punch: %s found under this server's rendezvous key: its query socket sends towards it for %.0f s", a, RDV_PUNCH_FOR);
}

/* The session socket's reflection in a family: a read-only ping from it to three good nodes of the DHT (the freshest),
   three others every 0.7 s while none answers, four batches within REFL_TIME; a reflection asked again after none
   answered begins past the nodes the last one asked. A node may stay silent towards a new socket: the author's trial,
   where the three nodes asked did not answer a driver's return within 2 s (the DHT then answered badly: its announces
   taken by no node), and his join went on without its rendezvous ("Join timed out."). */
static void refl_ask(int v6, double now) {
    uint8_t q[128];
    int len = 0, n = 0, k, at = g_refl[v6].to_n, sock = g_refl[v6].sock;
    if (at + REFL_BATCH <= REFL_BATCH * REFL_ROUNDS && sock >= 0 && (plat_udp_families(sock) & (v6 ? 2 : 1)))
        n = netfind_reflect_query(g_refl[v6].tid, v6, g_refl[v6].base + at, g_refl[v6].to + at, REFL_BATCH, q, sizeof(q), &len);
    g_refl[v6].ask_t = now;
    g_refl[v6].rounds++;
    for (k = 0; k < n; k++) send_raw(sock, &g_refl[v6].to[at + k], q, len);
    g_refl[v6].to_n += n;
}

static void refl_start(int sock, int v6, double now) {
    int said = g_refl[v6].said, said_varies = g_refl[v6].said_varies;
    int base = g_refl[v6].state == 3 ? g_refl[v6].base + g_refl[v6].to_n : 0;
    memset(&g_refl[v6], 0, sizeof(g_refl[v6]));
    g_refl[v6].said = said;
    g_refl[v6].said_varies = said_varies;
    g_refl[v6].sock = sock;
    g_refl[v6].t = now;
    g_refl[v6].base = base <= 24 ? base : 0;
    plat_random(&g_refl[v6].tid, sizeof(g_refl[v6].tid));
    refl_ask(v6, now);
    if (!g_refl[v6].to_n && g_refl[v6].base) {
        /* (past the table's good nodes: from the freshest again) */
        g_refl[v6].base = 0;
        g_refl[v6].rounds = 0;
        refl_ask(v6, now);
    }
    g_refl[v6].state = g_refl[v6].to_n ? 1 : 3;
}

/* A bencoded datagram on the session socket: the reflection's answer (1), else nothing of the session's. */
int rdv_reflect_in(const PlatAddr *from, const uint8_t *d, int n) {
    uint32_t tid;
    PlatAddr seen;
    int k, j, f = from->v6 ? 1 : 0;
    if (n <= 0 || d[0] != 'd') return 0;
    /* (a join's: the first answer is enough, the later ones kept for its other address) */
    if (!(g_refl[f].state == 1 || (g_refl[f].state == 2 && g_join_rdv == 1)) || !dht_reflect_answer(d, n, &tid, &seen) || tid != g_refl[f].tid ||
        seen.v6 != from->v6)
        return 1;
    for (k = 0; k < g_refl[f].to_n && !addr_eq(&g_refl[f].to[k], from); k++) {
    }
    if (k == g_refl[f].to_n || g_refl[f].got >= 3 || (g_join_n > 1 && g_refl[f].base + k < g_test_refl_mute)) return 1;
    g_refl[f].seen[g_refl[f].got++] = seen;
    /* a router that maps each destination apart: no two answers agree on the port (one node's odd answer among agreeing
       ones changes nothing; a router of two public addresses keeping the port on both is no such router) */
    {
        int agree = 0;
        for (k = 0; k < g_refl[f].got && !agree; k++) {
            for (j = k + 1; j < g_refl[f].got; j++) agree |= g_refl[f].seen[k].port == g_refl[f].seen[j].port;
        }
        g_refl[f].varies = g_refl[f].got >= 2 && !agree;
    }
    if (g_refl[f].state == 2) return 1;
    /* two answers (one on the loopback of a test with one node, one for a join: it waits for nothing): the address known */
    if (g_refl[f].got >= 2 || (g_loop_only && g_refl[f].to_n == 1) || g_join_rdv == 1) {
        char a[64];
        int i2, j2;
        g_refl[f].state = 2;
        g_refl[f].result = g_refl[f].seen[0];
        for (i2 = 0; i2 < g_refl[f].got; i2++) {
            for (j2 = i2 + 1; j2 < g_refl[f].got; j2++) {
                if (addr_eq(&g_refl[f].seen[i2], &g_refl[f].seen[j2])) g_refl[f].result = g_refl[f].seen[i2];
            }
        }
        addr_text(&g_refl[f].result, a, sizeof(a));
        if (g_refl[f].varies && !g_refl[f].said_varies++)
            net_say("net: punch: the DHT's nodes see this machine's session socket under two ports: its router gives another port to each address "
                "(a symmetric NAT): no hole punching gets through it");
        else if (!g_refl[f].varies && (g_role == NET_ROLE_CLIENT || g_refl[f].said++ < 3))
            net_say("net: punch: this machine's session socket is %s as the Internet sees it (%d DHT node(s) told)", a, g_refl[f].got);
    }
    return 1;
}

static void refl_frame(double now) {
    int f;
    for (f = 0; f < 2; f++) {
        if (g_refl[f].state == 1 && !g_refl[f].got && g_refl[f].rounds < REFL_ROUNDS && now - g_refl[f].ask_t > 0.7) refl_ask(f, now);
        if (g_refl[f].state == 1 && now - g_refl[f].t > REFL_TIME) {
            if (g_refl[f].got) {
                g_refl[f].state = 2;
                g_refl[f].result = g_refl[f].seen[0];
            } else {
                g_refl[f].state = 3;
            }
        }
    }
}

/* The join's rendezvous begun towards the server whose query port answers at q (the list's way, open): this machine's
   session socket asks the DHT's nodes its address, the server asked as soon as it is known (rdv_join_steps). */
static void rdv_join_go(const PlatAddr *q, const char *why) {
    g_join_rdv = 1;
    g_join_rdv_q = *q;
    g_join_rdv_t = thread_now_s();
    g_join_rdv_ask_t = 0;
    memset(&g_join_rdv_to, 0, sizeof(g_join_rdv_to));
    plat_random(&g_join_rdv_nonce, sizeof(g_join_rdv_nonce));
    refl_start(g_sock, q->v6, thread_now_s());
    net_say("net: punch: %s%s: this machine's session socket asks the DHT's nodes its address, the server asked over the list's way meanwhile",
        why, q->v6 ? " (IPv6)" : "");
}

/* A join of a list entry (net_join_start): its other family's way kept, its query port and how the server is reached
   kept for the join's own rendezvous; when the rendezvous reached the list, the join's begins at once. */
PlatAddr g_join_q;
static int g_join_si_way, g_join_si_way4, g_join_rdv_tried, g_join_pend;
void rdv_join_begin(int k) {
    g_join_rdv = 0;
    g_join_rdv_tried = 0;
    memset(&g_join_alt, 0, sizeof(g_join_alt));
    memset(&g_join_q, 0, sizeof(g_join_q));
    g_join_alt_tried = 0;
    if (k < 0 || k >= g_list_n) return;
    if (g_list[k].alt.port) {
        g_join_alt = g_list[k].alt;
        g_join_alt_q = g_list[k].alt_q;
        g_join_alt_way = g_list[k].alt_way;
    }
    g_join_q = g_list[k].qaddr;
    g_join_pend = g_list[k].pend_t > 0;
    g_join_si_way = g_list[k].qaddr.v6 ? g_list[k].si.way6 : g_list[k].si.way;
    g_join_si_way4 = g_list[k].si.way;
    if (!port_on(PORT_DHT_RENDEZVOUS)) return;
    if (g_list[k].way != LW_RDV) {
        /* a server reached directly by its list whose session port is not known open (its router's way, or a public
           address): the list's way may be one opened before (a driver back: his list socket still had it) while the
           session's is new; the join's rendezvous at once, its HELLO going meanwhile, the first of the two answers
           taken */
        if (g_join_si_way == NET_WAY_OPEN || g_join_si_way == NET_WAY_ROUTER) return;
        g_join_rdv_tried = 1;
        rdv_join_go(&g_list[k].qaddr, "the server's session port is not known open: the join's rendezvous over the way its list answered, at once");
        return;
    }
    g_join_rdv_tried = 1;
    rdv_join_go(&g_list[k].qaddr, "the join goes through the rendezvous that reached the list");
}

/* The session's port silent while the server's query port answered (the list's way is open, the session's is another:
   a server behind a router that lets nobody in, reached directly by its list only because their DHT nodes had talked):
   the join's rendezvous over the list's way, once (client_join_steps, 3 s without the server's answer). 1 begun. */
int rdv_join_late(double now) {
    if (g_join_rdv || g_join_rdv_tried || !g_join_q.port || !port_on(PORT_DHT_RENDEZVOUS) || now - g_join_t0 < 3.0) return 0;
    if (g_join_si_way == NET_WAY_OPEN || g_join_si_way == NET_WAY_ROUTER) return 0;
    g_join_rdv_tried = 1;
    rdv_join_go(&g_join_q, "the server's session port does not answer directly: a rendezvous over the way its list answered");
    return 1;
}

/* The join's other family (IPv4 after IPv6): the session's address changed, its rendezvous begun again when the list
   reached it so. 1 taken. */
int join_try_alt(double now) {
    char a[64];
    if (g_join_alt_tried || !g_join_alt.port || g_srv.token) return 0;
    g_join_alt_tried = 1;
    g_srv.addr = g_join_alt;
    memset(g_cookie, 0, sizeof(g_cookie));
    g_join_t0 = now;
    g_hello_t = 0;
    g_join_rdv = 0;
    addr_text(&g_srv.addr, a, sizeof(a));
    net_say("net: ipv6: the server did not answer over IPv6: the join tried over IPv4 at %s", a);
    g_join_q = g_join_alt_q;
    g_join_si_way = g_join_si_way4;
    g_join_rdv_tried = 0;
    if (g_join_alt_way == LW_RDV && port_on(PORT_DHT_RENDEZVOUS)) {
        g_join_rdv_tried = 1;
        rdv_join_go(&g_join_alt_q, "the IPv4 join goes through the rendezvous that reached its list");
    }
    return 1;
}

/* The join's rendezvous (client_join_steps), until the server answers the join itself (its cookie): every half second
   the server is asked over the list's way (NAT RDV_JOIN) to send towards this machine's session socket at its best
   known address: the one the DHT's nodes told (the reflection, asked again of other nodes while none answers), else,
   from 1 s, a guess: the host the nodes see the list's socket under, at the session socket's own port (a router that
   keeps the inside port, most home boxes do). The join's HELLO goes meanwhile (each one opens this machine's router
   towards the server's session port). 6 s without the server's answer (30 s for a row still connecting), then the join
   goes on as it is (its own 8 s); answered, the server is asked again every second while the join waits (a punch lost,
   this machine's address learnt after the guess). */
int rdv_join_steps(double now) {
    int f = g_join_rdv_q.v6 ? 1 : 0, have = 0;
    PlatAddr to, local;
    char a[64];
    if (g_join_rdv != 1 && g_join_rdv != 2) return 0;
    if (g_cookie[0] || g_cookie[1] || g_cookie[2] || g_cookie[3]) {
        g_join_rdv = 3;
        return 0;
    }
    refl_frame(now);
    if (g_join_rdv == 1) {
        /* (a row shown from its record and still connecting: its list's way is still being opened, 30 s) */
        double wait = g_join_pend ? 30.0 : 6.0;
        if (now - g_join_rdv_t > wait) {
            net_say("net: punch: the server did not answer the join's rendezvous within %.0f s: the join tried as it is", wait);
            g_join_rdv = 3;
            g_join_t0 = now;
            return 0;
        }
        /* (the join's own 8 s from the rendezvous's answer) */
        g_join_t0 = now;
        /* no node answered: asked again, of others (none known yet: again 3 s later) */
        if (g_refl[f].state == 3 && now - g_refl[f].t > REFL_TIME) {
            net_say("net: punch: no DHT node told this machine its session socket's address within %.0f s: asked again of others", REFL_TIME);
            refl_start(g_sock, f, now);
        }
    }
    if (now - g_join_rdv_ask_t < (g_join_rdv == 1 ? 0.5 : 1.0)) return 0;
    memset(&to, 0, sizeof(to));
    if (g_refl[f].state == 2) {
        to = g_refl[f].result;
        have = 1;
    } else if (now - g_join_rdv_t >= 1.0 && netfind_public_family(f, &to) && to.v6 == f && plat_udp_local(g_sock, &local) && local.port) {
        to.port = local.port;
        have = 2;
    }
    if (!have) return 0;
    if (!addr_eq(&to, &g_join_rdv_to)) {
        addr_text(&to, a, sizeof(a));
        if (have == 2)
            net_say("net: punch: no DHT node told this machine its session socket's address yet: the server asked towards %s (the list's host at the "
                "session socket's own port, a guess)",
                a);
        else if (g_join_rdv_to.port)
            net_say("net: punch: the server asked again towards %s (this machine's session socket as the DHT's nodes see it)", a);
        g_join_rdv_to = to;
    }
    {
        NetNat m;
        memset(&m, 0, sizeof(m));
        m.kind = NET_NAT_RDV_JOIN;
        m.which = 1;
        m.nonce = g_join_rdv_nonce;
        nat_put(&m, 0, &to);
        if (have == 1) {
            /* a router of two public addresses (the nodes saw the session socket at two: the friend's line): the other
               one too, the server sends towards both */
            int k2, put = 0;
            for (k2 = 0; k2 < g_refl[f].got; k2++) {
                if (!addr_eq(&g_refl[f].seen[k2], &g_refl[f].result)) {
                    nat_put(&m, 1, &g_refl[f].seen[k2]);
                    put = 1;
                    break;
                }
            }
            if (!put) {
                /* (the session socket's few answers all through one of them: the other public address the DHT's
                   nodes see the list's socket under, at the session's port: such a router keeps the port on both) */
                PlatAddr seen[4];
                int n2 = netfind_seen_addrs(f, seen, 4);
                for (k2 = 0; k2 < n2; k2++) {
                    if (!na_host_eq(&seen[k2], &g_refl[f].result)) {
                        seen[k2].port = g_refl[f].result.port;
                        nat_put(&m, 1, &seen[k2]);
                        break;
                    }
                }
            }
        }
        g_join_rdv_ask_t = now;
        list_socket();
        nat_send(g_lsock, &g_join_rdv_q, &m);
    }
    return 0;
}

/* NET_NAT's rendezvous of a join (nat_in): the server's side (RDV_JOIN on its query socket) and the client's (RDV_OK on
   its list socket). */
void rdv_nat_in(int sock, const PlatAddr *from, const NetNat *m) {
    double now = thread_now_s();
    char a[64], b[64];
    if (m->kind == NET_NAT_RDV_JOIN) {
        static double rate_t;
        static int rate_n;
        NetNat r;
        PlatAddr to;
        int f = from->v6 ? 1 : 0;
        if (g_role != NET_ROLE_HOST || sock != g_qsock || !port_on(PORT_DHT_RENDEZVOUS)) return;
        if (now - rate_t >= 1.0) rate_t = now, rate_n = 0;
        if (++rate_n > 20) return;
        nat_get(m, 0, &to);
        /* the asker's own address only (never another machine's): its list socket's host, or a host this server saw it
           under (its addresses under this server's key: a router of two public addresses) */
        if (!rdv_own_host(&to, from) || !addr_usable(&to)) {
            refused("rendezvous of another address");
            return;
        }
        if (rdv_target(&to, 1, now)) {
            addr_text(&to, a, sizeof(a));
            addr_text(from, b, sizeof(b));
            net_say("net: punch: a join's rendezvous from %s: the session socket sends towards %s for %.0f s", b, a, RDV_PUNCH_FOR);
        }
        if (m->b_port) {
            PlatAddr to2;
            nat_get(m, 1, &to2);
            if (to2.v6 == to.v6 && rdv_own_host(&to2, from) && addr_usable(&to2) && rdv_target(&to2, 1, now)) {
                addr_text(&to2, a, sizeof(a));
                net_say("net: punch: the join's other address (a router of two public addresses): the session socket sends towards %s too", a);
            }
        }
        memset(&r, 0, sizeof(r));
        r.kind = NET_NAT_RDV_OK;
        r.which = 1;
        r.nonce = m->nonce;
        if (g_refl[f].state == 2 && !g_refl[f].varies) nat_put(&r, 0, &g_refl[f].result);
        nat_send(g_qsock, from, &r);
        return;
    }
    if (m->kind == NET_NAT_RDV_OK) {
        PlatAddr srv;
        NetNat p;
        int k;
        if (g_role != NET_ROLE_CLIENT || g_join_rdv != 1 || m->nonce != g_join_rdv_nonce || !addr_eq(from, &g_join_rdv_q)) return;
        nat_get(m, 0, &srv);
        if (srv.port && addr_usable(&srv) && na_host_eq(&srv, from)) g_srv.addr = srv;
        memset(&p, 0, sizeof(p));
        p.kind = NET_NAT_PUNCH;
        for (k = 0; k < 3; k++) nat_send(g_sock, &g_srv.addr, &p);
        addr_text(&g_srv.addr, a, sizeof(a));
        net_say("net: punch: the server answered the join's rendezvous %.1f s after JOIN: its session socket %s (%s), this machine's sends towards it",
            now - g_join_click_t, a, srv.port ? "as the Internet sees it" : "its own port");
        g_join_rdv = 2;
        g_join_way = LW_RDV;
        g_join_t0 = now;
        g_hello_t = 0;
    }
}

/* Each frame: a server's keys read and its punches sent, its session socket's addresses kept fresh (~NAT Keepalive);
   the reflection's time limit. */
void rdv_frame(double now) {
    int k, f;
    double keep = port_value(PORT_NAT_KEEPALIVE);
    if (keep < 5.0) keep = 5.0;
    refl_frame(now);
    if (g_role == NET_ROLE_HOST && g_qsock >= 0 && port_on(PORT_DHT_RENDEZVOUS) && port_on(PORT_INTERNET_LIST) && netfind_running() &&
        (g_reach != 2 || (netfind_has_v6() && g_reach6 != 2))) {
        PlatAddr own[4];
        int n = 0;
        NetGateResult gr;
        netgate_result(&gr);
        /* IPv4's keys: the query socket as the DHT's nodes see it, and the router's opened port; none behind a router that
           gives another port to each address it sends to (a symmetric NAT: the DHT's nodes see this server's sockets under
           several ports), whose ways no rendezvous opens: said once, and the list's clients say why they cannot reach it */
        int sym = netfind_ports_vary() || (g_refl[0].state == 2 && g_refl[0].varies);
        if (sym && !g_rdv_sym) {
            g_rdv_sym = 1;
            net_say("net: punch: this server's router gives another port to each address it sends to (a symmetric NAT, as the DHT's nodes see "
                "it): no rendezvous through the DHT can reach it in IPv4; forward its ports by hand, or let another player host%s",
                netfind_has_v6() ? " (IPv6 still can)" : "");
            apps_set_message("Your router changes the port for each address: this server cannot be reached from the Internet");
        }
        if (g_reach != 2 && !sym) {
            if (netfind_public_family(0, &own[n])) n++;
            if (gr.state == NETGATE_OPEN && gr.external_known) {
                PlatAddr r;
                memset(&r, 0, sizeof(r));
                memcpy(r.ip, gr.external, 4);
                r.port = gr.ext_port[1];
                if (!n || !addr_eq(&r, &own[0])) own[n++] = r;
            }
        }
        /* IPv6's: its own address and port, as the IPv6 DHT's nodes see them */
        if (netfind_has_v6() && g_reach6 != 2 && netfind_public_family(1, &own[n])) n++;
        netfind_rdv_serve(own, n, now);
        /* the session socket's addresses, again every ~NAT Keepalive seconds (its router's way kept open by the same
           datagrams), every 2 s while no node told them */
        for (f = 0; f < (netfind_has_v6() ? 2 : 1); f++) {
            if (g_sock >= 0 && g_refl[f].state != 1 && now - g_refl[f].t > (g_refl[f].state == 2 ? keep : 2.0)) refl_start(g_sock, f, now);
        }
        if (g_refl[0].state == 2 && !g_refl[0].varies && g_refl[0].result.port && g_refl[0].result.port != my_game_port() &&
            g_public_port != g_refl[0].result.port && g_reach != 2) {
            g_public_port = g_refl[0].result.port;
            net_say("net: punch: this server's session port as the Internet sees it: %u (its information says so)", g_public_port);
        }
        if (g_refl[1].state == 2 && g_refl[1].result.port && g_refl[1].result.port != my_game_port() && g_public_port6 != g_refl[1].result.port) {
            g_public_port6 = g_refl[1].result.port;
            net_say("net: ipv6: this server's session port as the IPv6 Internet sees it: %u (its information says so)", g_public_port6);
        }
    } else if (g_role == NET_ROLE_HOST) {
        netfind_rdv_serve(0, 0, now);
    }
    for (k = 0; k < g_rdv_tg_n; k++) {
        NetNat p;
        int sock;
        if (now >= g_rdv_tg[k].until || now < g_rdv_tg[k].next) continue;
        sock = g_rdv_tg[k].sock_kind ? g_sock : g_qsock;
        if (sock < 0 || g_role != NET_ROLE_HOST) continue;
        g_rdv_tg[k].next = now + RDV_PUNCH_GAP;
        memset(&p, 0, sizeof(p));
        p.kind = NET_NAT_PUNCH;
        nat_send(sock, &g_rdv_tg[k].a, &p);
    }
}

/* The list's note (MPLOBBY's last line): how the Internet list found its way in, and the servers it could not reach. */
int net_list_note(char *out, size_t cap) {
    int cached = 0, good = 0, kind = netfind_start_kind(&cached, &good);
    if (!kind || !out || !cap) return 0;
    if (g_unreach_n)
        snprintf(out, cap,
                 port_tr("%d server(s) found on the Internet could not be reached, not even by a rendezvous in the DHT: a router lets nobody in "
                         "(see log.txt)"),
                 g_unreach_n);
    else if (g_list_rdv_n + g_list_intro_n)
        snprintf(out, cap, port_tr("%d server(s) behind a router reached by hole punching: a rendezvous in the DHT, without any service or relay"),
                 g_list_rdv_n + g_list_intro_n);
    else if (kind == 2)
        snprintf(out, cap, port_tr("First start: the BitTorrent programs' public DHT nodes were asked this once; from now on, this PC's own cache (%d nodes)"),
                 good);
    else if (kind == 1)
        snprintf(out, cap, port_tr("Internet list: BitTorrent's DHT from this PC's own cache of nodes (%d answering); no Open-rFactor service, no account"),
                 good);
    else
        snprintf(out, cap, port_tr("Internet list: a test's local DHT (%d nodes answering)"), good);
    return 1;
}

void net_list_refresh(void) {
    int k;
    net_lan_search();
    g_list_t0 = thread_now_s();
    g_list_first = 0;
    g_unreach_n = 0;
    g_list_rdv_n = g_list_intro_n = g_unproven_n = 0;
    /* the favourites asked with the rest (their query port: the session's less 100, as the game's defaults) */
    for (k = 0; k < g_book_n; k++) {
        PlatAddr a;
        if (!resolve_host(g_book[k].ip, &a)) continue;
        a.port = (unsigned short)(g_book[k].port > 100 ? g_book[k].port - 100 : g_book[k].port);
        list_query(&a, LQ_BOOKMARK);
    }
    if (net_option("Multiplayer Enum Type", 1) > 0.5f && port_on(PORT_INTERNET_LIST)) {
        internet_start();
        netfind_lookup(thread_now_s());
    }
}

/* The list's socket (and the DHT's node when this machine does not host). Outside a test it keeps its port from one run
   to the next (list_port.txt in the port's folder; another one when that port is taken): a router that keeps a socket's
   port outside (most do when they can) then shows this machine at the same address again, the one the DHT's nodes and
   the players met know (docs/MULTIPLAYER.md, "The DHT made reliable"). */
void list_socket(void) {
    char path[PATH_CAP];
    uint8_t *d = 0;
    size_t n = 0;
    int port = 0;
    PlatAddr me;
    if (g_lsock >= 0) return;
    if (g_loop_only && !na_loopback(&g_bind)) na_set_loopback(&g_bind, 0);
    snprintf(path, sizeof(path), "%s/list_port.txt", plat_port_dir());
    if (!g_loop_only && read_file(path, &d, &n) && d && n > 0 && n < 16) {
        char t[16];
        memcpy(t, d, n);
        t[n] = 0;
        port = atoi(t);
        if (port < 1025 || port > 65535) port = 0;
    }
    free(d);
    if (port) g_lsock = open_sock(port, !g_loop_only);
    if (g_lsock < 0) g_lsock = open_sock(0, !g_loop_only);
    if (g_lsock >= 0 && !g_loop_only && plat_udp_local(g_lsock, &me) == 0 && me.port != port) {
        char t[16];
        int m = snprintf(t, sizeof(t), "%u\n", me.port);
        write_file(path, t, (size_t)m);
    }
}

void net_lan_search(void) {
    NetQuery q = {0, 0};
    uint8_t pl[NET_PAYLOAD];
    PlatAddr to;
    int k, n, qport = (int)net_option("Query Port Start", 34297);
    if (!plat_net_available()) return;
    identity_make();
    list_socket();
    if (g_lsock < 0) return;
    g_list_n = 0;
    plat_random(&g_list_nonce, sizeof(g_list_nonce));
    q.nonce = g_list_nonce;
    n = net_write_query(pl, NET_PAYLOAD, &q);
    /* "Starting LAN update on ports %d - %d": the query ports of the servers of a machine. On the loopback only in a
       test run: no broadcast leaves the machine. */
    memset(&to, 0, sizeof(to));
    if (g_loop_only) na_set_loopback(&to, 0);
    else memset(to.ip, 255, 4);
    net_say("net: Starting LAN update on ports %d - %d%s", qport, qport + 9, g_loop_only ? " (loopback)" : "");
    for (k = 0; k < 10; k++) {
        to.port = (unsigned short)(qport + k);
        send_bare(g_lsock, &to, NET_QUERY, pl, n);
    }
    g_list_sent = thread_now_s();
}

void net_add_server(const char *address) {
    NetQuery q = {0, 0};
    uint8_t pl[NET_PAYLOAD];
    PlatAddr to;
    char host[96];
    int port = (int)net_option("Query Port Start", 34297), typed;
    if (!plat_net_available() || !address) return;
    identity_make();
    split_host(address, host, sizeof(host), &typed);
    if (!resolve_host(host, &to)) return;
    list_socket();
    if (g_lsock < 0) return;
    if (!g_list_nonce) plat_random(&g_list_nonce, sizeof(g_list_nonce));
    q.nonce = g_list_nonce;
    to.port = (unsigned short)port;
    net_say("net: MatcherAddServer(): Adding \"%s\" @ port %d", host, port);
    send_bare(g_lsock, &to, NET_QUERY, pl, net_write_query(pl, NET_PAYLOAD, &q));
    g_list_sent = thread_now_s();
    /* asked again as the list's other addresses (three tries, then the rendezvous through the DHT and the introducers:
       a server typed by its address may be behind a router that lets nobody in) */
    list_query(&to, LQ_TYPED);
    {
        int k;
        for (k = 0; k < g_lq_n; k++) {
            if (addr_eq(&g_lq[k].a, &to) && g_lq[k].sent <= 0) g_lq[k].sent = thread_now_s(), g_lq[k].t0 = thread_now_s(), g_lq[k].tries = 1;
        }
    }
    /* a port node met: a contact of the DHT's node too (it runs one on its query port) */
    netfind_contact(&to, thread_now_s());
}

/* The list's sorts (spec_multijoueur 3.2: GAME NAME, PING, CIRCUIT, PLAYERS, RACE SERIES; Game List Sort Method 0 to
   4): a click on a column sorts the list by it and keeps it in Multiplayer.ini; a click on the column already sorted
   turns its order round, a click on another sorts it in its first order (the game's toggle; which order the
   matchmaker's plugin took first is not in the executable: the port's first is names, circuits and series from A to Z,
   the lowest ping and the most players first). The game sorts the list again when its update is complete; so does the
   port, when its queries and its lookups are over. */
static int g_sort_rev;

static int list_cmp(const void *a, const void *b) {
    const NetServerInfo *x = &((const __typeof__(g_list[0]) *)a)->si, *y = &((const __typeof__(g_list[0]) *)b)->si;
    int m = (int)net_option("Game List Sort Method", 1), r = 0;
    switch (m) {
    case 0: r = strcasecmp(x->name, y->name); break;
    case 1: r = ((const __typeof__(g_list[0]) *)a)->ping - ((const __typeof__(g_list[0]) *)b)->ping; break;
    case 2: r = strcasecmp(x->track, y->track); break;
    case 3: r = (int)y->players - (int)x->players; break;
    default: r = strcasecmp(x->rfm, y->rfm); break;
    }
    if (!r) r = strcasecmp(x->name, y->name);
    return g_sort_rev ? -r : r;
}

static int g_list_gen;

static void list_sort_now(void) {
    if (g_list_n > 1) qsort(g_list, (size_t)g_list_n, sizeof(g_list[0]), list_cmp);
    g_list_gen++;
}

int net_list_generation(void) {
    return g_list_gen;
}

void net_list_sort(int method, int click) {
    if (method < 0 || method > 4) return;
    if (click) {
        g_sort_rev = method == (int)net_option("Game List Sort Method", 1) ? !g_sort_rev : 0;
        net_option_set("Game List Sort Method", (float)method);
    }
    list_sort_now();
}

/* The list's update under way (its queries, its lookups): the status line's "Searching...". */
int net_list_busy(void) {
    return g_lq_n > 0 || (g_list_t0 > 0 && thread_now_s() - g_list_t0 < 3.0) || netfind_looking();
}

/* Stop (REFRESHGAMELISTSTOP): the update ends where it is. */
void net_list_stop(void) {
    g_lq_n = 0;
    netfind_stop_lookups();
    list_sort_now();
}

/* A row shown from its signed record that did not answer within LIST_PEND_MAX: a server gone (its record not yet out
   of date), or one whose way is still closed: taken off the list (it comes back when it answers). */
#define LIST_PEND_MAX 20.0
static void list_pend_watch(double now) {
    int k;
    for (k = 0; k < g_list_n;) {
        if (g_list[k].pend_t > 0 && now - g_list[k].pend_t > LIST_PEND_MAX) {
            char a[64];
            addr_text(&g_list[k].qaddr, a, sizeof(a));
            net_say("net: list: \"%s\" at %s taken off the list: its signed record showed it, it did not answer within %.0f s (a server gone, "
                "or its way still closed: it comes back when it answers)",
                g_list[k].si.name, a, LIST_PEND_MAX);
            g_list[k] = g_list[--g_list_n];
            g_list_gen++;
            continue;
        }
        k++;
    }
}

void list_done_watch(void) {
    static int was;
    int busy = net_list_busy();
    list_pend_watch(thread_now_s());
    if (was && !busy) {
        list_sort_now();
        net_say("net: list: the update is complete, %d server(s), sorted by method %d", g_list_n, (int)net_option("Game List Sort Method", 1));
    }
    was = busy;
}

int net_list_count(void) {
    return g_list_n;
}

/* A row of another version (another protocol, listed by its answer's header; or another network identity): its join
   will be refused ("Incompatible game versions."); 1 with the words that say so. */
int net_list_other(int i, char *what, size_t cap) {
    if (i < 0 || i >= g_list_n || !what || !cap) return 0;
    if (g_list[i].version != NET_PROTOCOL) {
        snprintf(what, cap, "protocol %d", g_list[i].version);
        return 1;
    }
    if (memcmp(g_list[i].si.identity, g_identity, 32) != 0) {
        snprintf(what, cap, "%s", g_list[i].si.build[0] ? g_list[i].si.build : "another build");
        return 1;
    }
    return 0;
}

int net_list_pending(int i) {
    return i >= 0 && i < g_list_n && g_list[i].pend_t > 0;
}

int net_list_way(int i, char *what, size_t cap) {
    if (i < 0 || i >= g_list_n || !what || !cap) return 0;
    if (g_list[i].source == LQ_LAN) return 0;
    if (g_list[i].way == LW_DIRECT) snprintf(what, cap, "direct");
    else if (g_list[i].pend_t > 0) snprintf(what, cap, "rendezvous, connecting %d s", (int)(thread_now_s() - g_list[i].pend_t));
    else snprintf(what, cap, "rendezvous");
    return 1;
}

int net_list_entry(int i, NetServerInfo *si, char *address, size_t acap, int *ping_ms) {
    if (i < 0 || i >= g_list_n) return 0;
    if (si) *si = g_list[i].si;
    if (address) addr_text(&g_list[i].addr, address, acap);
    if (ping_ms) *ping_ms = g_list[i].ping;
    return 1;
}
