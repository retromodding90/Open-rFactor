/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The multiplayer's Internet list (step 4; netfind.h), the Internet's ways in (the router, the hosting test, the
   introductions of hole punching) and the favourites (bookmarks.xml). */

#include "net.h"

#include "apps.h"
#include "build_id.h"
#include "common.h"
#include "net_internal.h"
#include "netaddr.h"
#include "netfind.h"
#include "netgate.h"
#include "plat.h"
#include "port.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A list's rendezvous through the DHT: given up after so long (a trial: the server's box opened late, its reads and the
   client's stores missing each other for half a minute; the client stores again all along, every 10 s) */
#define RDV_LIST_TIME 150.0

/* An address of the DHT, never answered, is no server of the port until its own address is found under its rendezvous
   key (netfind_rdv_proven): no query sent to it meanwhile, left out after so long without the proof. */
#define RDV_PROOF_TIME 40.0

static int intro_ask(int sock, int which, const PlatAddr *target);

static void find_introducer(const PlatAddr *q);

static void find_record(const PlatAddr *q, const NetFindRec *r);

static void register_frame(double now);

/* ---- the Internet list (docs/MULTIPLAYER.md, step 4; netfind.h) ---- */

static int dht_socket(void) {
    if (g_role == NET_ROLE_HOST && g_qsock >= 0) return g_qsock;
    list_socket();
    return g_lsock;
}

static void find_send(const PlatAddr *to, const uint8_t *d, int n) {
    /* a test run: nothing outside the loopback, whatever asks */
    if (g_loop_only && !na_loopback(to)) return;
    send_raw(dht_socket(), to, d, n);
}

static void find_server(const PlatAddr *q, int source) {
    list_query(q, source == NETFIND_CACHE ? LQ_SEEN : source == NETFIND_ANY ? LQ_ANY : source == NETFIND_MET ? LQ_MET : LQ_DHT);
}

static void find_punch(const PlatAddr *to) {
    NetNat p;
    if (g_role != NET_ROLE_HOST || g_qsock < 0 || !addr_usable(to)) return;
    memset(&p, 0, sizeof(p));
    p.kind = NET_NAT_PUNCH;
    nat_send(g_qsock, to, &p);
}

static void find_log(const char *line) {
    net_say("%s", line);
}

/* The DHT's node started, once, when the multiplayer is first used (the list, a server): the port choice ~Internet
   List; a test run: on the loopback only, its stand-ins for the public nodes ("mpdhtboot="). */
void internet_start(void) {
    NetFindIo io;
    if (netfind_running() || !port_on(PORT_INTERNET_LIST) || !plat_net_available()) return;
    identity_make();
    memset(&io, 0, sizeof(io));
    io.send = find_send;
    io.server = find_server;
    io.introducer = find_introducer;
    io.log = find_log;
    io.rendezvous = rdv_found;
    io.punch = find_punch;
    io.record = find_record;
    if (g_loop_only) na_set_loopback(&g_bind, 0);
    if (dht_socket() < 0) return;
    {
        /* the IPv6 node only where the machine has a global IPv6 address (a test run: the loopback's) */
        int fam = plat_udp_families(dht_socket());
        PlatAddr g6, l6;
        if ((fam & 2) && !g_loop_only && !plat_net_gateway6(&g6, &l6)) {
            fam &= 1;
            net_say("net: ipv6: this machine has no global IPv6 address: the DHT in IPv4 alone");
        }
        netfind_start(&io, g_identity, NET_PROTOCOL, g_loop_only, g_test_boot, fam, thread_now_s());
    }
}

/* The first server shown after the list opened: the time it took and where its address came from (the measure of
   docs/MULTIPLAYER.md's "Filling the list"). */
void list_shown(int k) {
    if (g_list_first || g_list_t0 <= 0) return;
    g_list_first = 1;
    net_say("net: list: the first server shown %.0f ms after the list opened (its address from %s)", (thread_now_s() - g_list_t0) * 1000.0,
        k_lq_name[g_list[k].source]);
}

/* An answer's address taken off the queue: where it came from and when it was asked. */
int lq_take(const PlatAddr *from, int *source, double *sent, int *way, double *t0) {
    int k;
    for (k = 0; k < g_lq_n; k++) {
        if (!addr_eq(&g_lq[k].a, from)) continue;
        *source = g_lq[k].source;
        if (g_lq[k].sent > 0) *sent = g_lq[k].sent;
        if (way) *way = g_lq[k].way;
        if (t0) *t0 = g_lq[k].t0;
        g_lq[k] = g_lq[--g_lq_n];
        return 1;
    }
    return 0;
}

void list_query(const PlatAddr *q, int source) {
    int k;
    if (g_loop_only && !na_loopback(q)) return;
    for (k = 0; k < g_list_n; k++) {
        if (addr_eq(&g_list[k].qaddr, q)) return;
    }
    for (k = 0; k < g_lq_n; k++) {
        if (addr_eq(&g_lq[k].a, q)) return;
    }
    if (g_lq_n >= LQ_MAX) return;
    g_lq[g_lq_n].a = *q;
    g_lq[g_lq_n].source = source;
    g_lq[g_lq_n].intro = 0;
    g_lq[g_lq_n].tries = 0;
    g_lq[g_lq_n].sent = 0;
    g_lq[g_lq_n].way = LW_DIRECT;
    g_lq[g_lq_n].t0 = 0;
    g_lq[g_lq_n].rdv_t0 = 0;
    g_lq[g_lq_n].rec_ok = 0;
    g_lq_n++;
    /* An address of the Internet: its signed record looked up at once (shown as soon as it is tied to it, whether it
       answers directly or not), and its rendezvous begun at once beside its direct queries (the user's request: the
       list within 10 s; the way open before the click): this machine's address stored under its key now (an address of
       the DHT once proven), nothing sent to it but its direct queries until it is proven. */
    if (source != LQ_LAN && netfind_running() && addr_usable(q)) {
        netfind_server_probe(q, thread_now_s());
        if (port_on(PORT_DHT_RENDEZVOUS)) {
            PlatAddr me;
            int lport = g_lsock >= 0 && plat_udp_local(g_lsock, &me) == 0 ? me.port : 0;
            netfind_rdv_ask(q, lport, source == LQ_DHT || source == LQ_ANY, thread_now_s());
        }
    }
}

/* A server's signed record found and tied to its address (netfind.h): shown at once with its information, reached by a
   rendezvous meanwhile ("rendezvous, connecting"); its queries go on (it is proven). */
static void find_record(const PlatAddr *q, const NetFindRec *r) {
    int k, j;
    char a[64];
    for (k = 0; k < g_lq_n; k++) {
        if (addr_eq(&g_lq[k].a, q)) g_lq[k].rec_ok = 1;
    }
    if (port_on(PORT_DHT_RENDEZVOUS)) {
        /* its rendezvous, proven by its record (begun now when no place was free at the list's opening) */
        PlatAddr me;
        int lport = g_lsock >= 0 && plat_udp_local(g_lsock, &me) == 0 ? me.port : 0;
        netfind_rdv_ask(q, lport, 0, thread_now_s());
    }
    for (k = 0; k < g_list_n; k++) {
        if (addr_eq(&g_list[k].qaddr, q) || (sid_set(r->sid) && memcmp(g_list[k].si.sid, r->sid, 8) == 0)) return;
    }
    if (g_list_n >= LIST_MAX || r->protocol <= 0) return;
    if (own_server(r->sid, r->key)) {
        /* this machine's own server's record (the one it runs answers by itself; an old one is never offered) */
        addr_text(q, a, sizeof(a));
        net_say("net: list: the signed record at %s is this machine's own server's: not shown from it", a);
        return;
    }
    k = g_list_n++;
    memset(&g_list[k], 0, sizeof(g_list[k]));
    str_copy(g_list[k].si.name, sizeof(g_list[k].si.name), r->name);
    str_copy(g_list[k].si.track, sizeof(g_list[k].si.track), r->track);
    str_copy(g_list[k].si.rfm, sizeof(g_list[k].si.rfm), r->rfm);
    g_list[k].si.max_players = (uint8_t)r->max;
    g_list[k].si.players = (uint8_t)r->players;
    g_list[k].si.game_port = (uint16_t)(r->gport > 1024 ? r->gport : 1025);
    g_list[k].si.way = (uint8_t)r->way;
    g_list[k].si.bits = NET_SI_ACCEPT_PC;
    g_list[k].si.ses_n = 1;
    memcpy(g_list[k].si.sid, r->sid, 8);
    memcpy(g_list[k].si.key, r->key, 32);
    /* (its record is under this network identity's key: another identity's server has another record) */
    if (r->protocol == NET_PROTOCOL) memcpy(g_list[k].si.identity, g_identity, 32);
    g_list[k].version = r->protocol;
    g_list[k].addr = *q;
    g_list[k].addr.port = (unsigned short)(r->gport ? r->gport : q->port + 100);
    g_list[k].qaddr = *q;
    g_list[k].way = LW_RDV;
    g_list[k].kept = thread_now_s();
    g_list[k].pend_t = thread_now_s();
    g_list[k].source = LQ_DHT;
    for (j = 0; j < g_lq_n; j++) {
        if (addr_eq(&g_lq[j].a, q)) g_list[k].source = g_lq[j].source;
    }
    addr_text(q, a, sizeof(a));
    net_say("net: list: \"%s\" at %s, %s, %s, %d/%d players, from its signed record (BEP 44, tied to its address) %.1f s after the list "
        "opened; reached by a rendezvous (connecting)",
        r->name, a, r->track, r->rfm, r->players, r->max, g_list_t0 > 0 ? thread_now_s() - g_list_t0 : 0.0);
    list_shown(k);
}

/* An address of the Internet (the DHT, the servers seen, one typed, a favourite) that a rendezvous through the DHT can
   reach: the node runs, ~DHT Rendezvous. */
static int rdv_can(int k) {
    return port_on(PORT_DHT_RENDEZVOUS) && netfind_running() && g_lq[k].source != LQ_LAN && addr_usable(&g_lq[k].a);
}

/* The reason an address of the list was not reached by any way (log and list): this machine's router, as the DHT's nodes
   see it, keeps one port for every address or not. */
static void lq_failed(int k, double now) {
    char a[64];
    addr_text(&g_lq[k].a, a, sizeof(a));
    if (g_lq[k].way == LW_DIRECT) {
        net_say("net: list: %s (from %s) did not answer", a, k_lq_name[g_lq[k].source]);
    } else {
        net_say("net: list: %s (from %s) did not answer: not directly (3 tries), %s%s; %s", a,
            k_lq_name[g_lq[k].source],
            g_lq[k].rdv_t0 > 0 ? "not by the rendezvous through the DHT (150 s)" : "no rendezvous through the DHT",
            g_lq[k].way == LW_INTRO ? ", not through the introducers" : "",
            netfind_ports_vary() ? "this machine's router gives another port to each address it sends to (a symmetric NAT): no hole punching "
                                   "gets through it; a server whose router opened its ports (or forwarded by hand) can still be joined"
                                 : "this machine's router keeps its port (as the DHT's nodes see it): the server's router changes its ports or "
                                   "lets nothing in, or the server is gone");
    }
    (void)now;
    if (g_lq[k].source >= LQ_DHT) g_unreach_n++;
    netfind_rdv_stop(&g_lq[k].a);
    g_lq[k] = g_lq[--g_lq_n];
}

/* The queue's queries: at most Concurrent Server Updates in flight (the game's larger of it and three times the
   declared download, no declared connection, ~MP Net Rate), 65535 at most; each asked again after a second, given up
   after three. */
void list_queue_frame(double now) {
    int k, flying = 0, limit;
    float csu = net_option("Concurrent Server Updates", 400);
    NetQuery q = {0, 0};
    uint8_t pl[NET_PAYLOAD];
    int n;
    if (!g_lq_n && !g_list_n) return;
    limit = (int)csu;
    if (limit > 65535) limit = 65535;
    for (k = 0; k < g_lq_n; k++) flying += g_lq[k].sent > 0 && now - g_lq[k].sent < 1.0;
    if (!g_list_nonce) plat_random(&g_list_nonce, sizeof(g_list_nonce));
    q.nonce = g_list_nonce;
    n = net_write_query(pl, NET_PAYLOAD, &q);
    list_socket();
    for (k = 0; k < g_lq_n;) {
        char a[64];
        if (g_lq[k].way == LW_RDV) {
            /* the rendezvous through the DHT: the query sent again every half second while the server reads its key and
               opens its router's way towards this machine (its punches and these queries cross); RDV_LIST_TIME at
               most, then the introducers, the last way. An address of the DHT never answered: nothing sent to it until
               it is proven a server of the port, RDV_PROOF_TIME at most (a stranger, or an address a lying node gave,
               gets no datagram from the list beyond its three direct queries) */
            int proven = g_lq[k].rec_ok ? 1 : netfind_rdv_proven(&g_lq[k].a);
            if (proven == 0 && now - g_lq[k].rdv_t0 > RDV_PROOF_TIME) {
                addr_text(&g_lq[k].a, a, sizeof(a));
                net_say("net: list: %s (from %s) left out: not proven a server of the port (its own address not under its rendezvous key in "
                    "the DHT within %.0f s): a stranger, an address a node made up, or a server gone",
                    a, k_lq_name[g_lq[k].source], RDV_PROOF_TIME);
                g_unproven_n++;
                netfind_rdv_stop(&g_lq[k].a);
                g_lq[k] = g_lq[--g_lq_n];
                continue;
            }
            if (proven == 0) {
                /* (its three direct queries still sent meanwhile, a second apart: a server that lost the first one) */
                if (g_lq[k].tries < 3 && now - g_lq[k].sent >= 1.0) {
                    send_bare(g_lsock, &g_lq[k].a, NET_QUERY, pl, n);
                    g_lq[k].sent = now;
                    g_lq[k].tries++;
                    g_list_sent = now;
                }
                k++;
                continue;
            }
            if (now - g_lq[k].rdv_t0 > RDV_LIST_TIME) {
                netfind_rdv_stop(&g_lq[k].a);
                addr_text(&g_lq[k].a, a, sizeof(a));
                if (g_lq[k].source >= LQ_SEEN && intro_ask(g_lsock, 0, &g_lq[k].a)) {
                    net_say("net: list: %s (from %s) did not answer the rendezvous through the DHT either: asked through %d introducer(s)", a,
                        k_lq_name[g_lq[k].source], g_introducer_n < 4 ? g_introducer_n : 4);
                    g_lq[k].way = LW_INTRO;
                    g_lq[k].intro = 1;
                    g_lq[k].tries = 0;
                    g_lq[k].sent = now;
                    k++;
                    continue;
                }
                lq_failed(k, now);
                continue;
            }
            if (now - g_lq[k].sent >= 0.5) {
                send_bare(g_lsock, &g_lq[k].a, NET_QUERY, pl, n);
                g_lq[k].sent = now;
                g_list_sent = now;
            }
            k++;
            continue;
        }
        /* an address from the Internet that did not answer its first query within a second: a rendezvous through the
           DHT at once (its queries go on within it, every half second), then the introducers (hole punching, step 4);
           an address that a rendezvous cannot take: three direct queries first */
        if (g_lq[k].sent > 0 && now - g_lq[k].sent >= 1.0 && (g_lq[k].tries >= 3 || (g_lq[k].way == LW_DIRECT && rdv_can(k)))) {
            addr_text(&g_lq[k].a, a, sizeof(a));
            if (g_lq[k].way == LW_DIRECT && rdv_can(k)) {
                PlatAddr me;
                int lport = plat_udp_local(g_lsock, &me) == 0 ? me.port : 0;
                /* (an address of the DHT needs its proof first; the servers already seen, the favourites, the addresses
                   typed, the players met are the player's own) */
                int need = g_lq[k].source == LQ_DHT || g_lq[k].source == LQ_ANY;
                if (netfind_rdv_ask(&g_lq[k].a, lport, need, now)) {
                    net_say("net: punch: %s (from %s) did not answer directly: a rendezvous through the DHT (%sthis machine's address announced "
                        "under the server's key, again every 10 s; 150 s at most)",
                        a, k_lq_name[g_lq[k].source], need ? "its proof looked for under its key first, then " : "");
                    g_lq[k].way = LW_RDV;
                    g_lq[k].rdv_t0 = now;
                    k++;
                    continue;
                }
            }
            if (g_lq[k].tries >= 3) {
                if (!g_lq[k].intro && g_lq[k].source >= LQ_SEEN && intro_ask(g_lsock, 0, &g_lq[k].a)) {
                    net_say("net: list: %s (from %s) did not answer: asked through %d introducer(s)", a,
                        k_lq_name[g_lq[k].source], g_introducer_n < 4 ? g_introducer_n : 4);
                    g_lq[k].way = LW_INTRO;
                    g_lq[k].intro = 1;
                    g_lq[k].tries = 0;
                    g_lq[k].sent = now;
                    k++;
                    continue;
                }
                lq_failed(k, now);
                continue;
            }
            /* (no rendezvous free yet: its three direct queries first, the rendezvous asked again after each) */
        }
        if (flying < limit && (g_lq[k].sent <= 0 || now - g_lq[k].sent >= 1.0)) {
            send_bare(g_lsock, &g_lq[k].a, NET_QUERY, pl, n);
            if (g_lq[k].t0 <= 0) g_lq[k].t0 = now;
            g_lq[k].sent = now;
            g_lq[k].tries++;
            g_list_sent = now;
            flying++;
        }
        k++;
    }
    /* The list's punched ways kept open while the player looks at the list (~NAT Keepalive): their query ports asked
       again (their answers refresh the rows). */
    if (g_role == NET_ROLE_NONE) {
        double every = port_value(PORT_NAT_KEEPALIVE);
        if (every < 5.0) every = 5.0;
        for (k = 0; k < g_list_n; k++) {
            if ((g_list[k].way == LW_DIRECT && (!g_list[k].alt.port || g_list[k].alt_way == LW_DIRECT)) || now - g_list[k].kept < every) continue;
            g_list[k].kept = now;
            if (g_list[k].way != LW_DIRECT) send_bare(g_lsock, &g_list[k].qaddr, NET_QUERY, pl, n);
            /* (the same server's other family, punched too) */
            if (g_list[k].alt.port && g_list[k].alt_way != LW_DIRECT) send_bare(g_lsock, &g_list[k].alt_q, NET_QUERY, pl, n);
        }
    }
}

NetBookmark g_book[BOOK_MAX];
int g_book_n;

/* ---- the Internet's ways in (docs/MULTIPLAYER.md, step 4, "Home routers"): the router, the hosting test, the
   introductions of hole punching ---- */

/* A test run's simulated routers (tools/natsim.py, on the loopback): "mpnat=127.0.0.1:P" puts every datagram of this
   machine through the simulated NAT at P (its destination in a 6-byte prefix) and takes only what comes from it (the
   true sender in the prefix): the machine is behind it as behind a home router; "mpgateway=127.0.0.1:P" is the default
   gateway netgate.h asks (SSDP at P, PCP / NAT-PMP at P + 1). */
PlatAddr g_nat;
int g_nat_on;
char g_test_gateway[40], g_test_gateway6[64];
int g_test_router = -1, g_test_reach;

/* Every datagram of the session, the list, the DHT and the hosting test goes out here: a test run sends nothing outside
   the loopback, whatever asks (the router's client, netgate.c, has its own guard, netgate_loopback_only). */
int nat_wrap_send(int sock, const PlatAddr *to, const uint8_t *d, int n) {
    uint8_t w[1500];
    int l = na_len(to);
    PlatAddr ctl = g_nat;
    if (g_loop_only && !na_loopback(to)) {
        static int said;
        char a[64];
        na_text(to, a, sizeof(a));
        if (said++ < 5) net_say("net: a test run: a datagram to %s not sent (the loopback only)", a);
        return -1;
    }
    if (!g_nat_on || n > (int)sizeof(w) - 19) return plat_udp_send(sock, to, d, n);
    /* [4 or 6][the address][the port, big-endian] then the datagram, to the NAT's control port of the destination's
       family (tools/natsim.py) */
    w[0] = (uint8_t)(to->v6 ? 6 : 4);
    memcpy(w + 1, to->ip, (size_t)l);
    w[1 + l] = (uint8_t)(to->port >> 8);
    w[2 + l] = (uint8_t)to->port;
    memcpy(w + 3 + l, d, (size_t)n);
    na_set_loopback(&ctl, to->v6);
    ctl.port = g_nat.port;
    return plat_udp_send(sock, &ctl, w, n + 3 + l);
}

/* A datagram of a socket: behind the simulated NAT, only what it forwards (its true sender put back). */
int net_recv(int sock, PlatAddr *from, uint8_t *d, int cap) {
    int n, guard;
    for (guard = 0; guard < 64; guard++) {
        int l;
        n = plat_udp_recv(sock, from, d, cap);
        if (n <= 0 || !g_nat_on) return n;
        /* a datagram that did not come through the router (its control port, either family): dropped */
        if (!na_loopback(from) || from->port != g_nat.port || n < 7 || (d[0] != 4 && d[0] != 6)) continue;
        l = d[0] == 6 ? 16 : 4;
        if (n < 3 + l) continue;
        memset(from, 0, sizeof(*from));
        from->v6 = (unsigned char)(d[0] == 6);
        memcpy(from->ip, d + 1, (size_t)l);
        from->port = (unsigned short)((d[1 + l] << 8) | d[2 + l]);
        memmove(d, d + 3 + l, (size_t)(n - 3 - l));
        return n - 3 - l;
    }
    return 0;
}

/* The hosting test (the game's Hosting Test, its matchmaker connected back to the host's ports; the port: a reachable
   port node is asked to send to them). States: 0 none, 1 asking, 2 reachable, 3 not reachable, 4 unknown. */
int g_rsock = -1, g_reach, g_reach_page, g_reach_acks, g_reach_got[2], g_reach_helpers;
/* IPv6's (docs/MULTIPLAYER.md, "Step 4: IPv6"): the probes that came over IPv6, the IPv6 nodes that answered, how many
   were asked; its outcome g_reach6 (2 reachable, 3 not, 4 unknown). */
static int g_reach_got6[2], g_reach_acks6, g_reach_helpers6;
static uint32_t g_reach_nonce;
static double g_reach_t0, g_reach_t, g_reach_first_ack;
static PlatAddr g_reach_helper[4];
static unsigned short g_reach_port[2];
/* The router's mapping of this server (netgate.h): asked once at its opening when ~Router Port is on. */
int g_gate_asked, g_gate_done;
/* An introducer's registrations (a server that cannot be reached keeps one with it), and their limits. */
#define REG_MAX 64
static struct {
    uint32_t id;
    PlatAddr q, g;
    double t;
} g_reg[REG_MAX];
int g_reg_n;
/* A server that cannot be reached: its introducers and its registration. */
static PlatAddr g_my_intro[3];
int g_my_intro_n, g_registered;
static uint32_t g_reg_id;
static double g_reg_t;
unsigned short g_seen_game_port; /* its session port as an introducer saw it */
/* The introducers known (the DHT's introducers' key, reachable servers) and the list's introductions. */
#define INTRO_KNOWN 16
static PlatAddr g_introducer[INTRO_KNOWN];
int g_introducer_n;
static double g_intro_rate_t;
static int g_intro_rate_n;
/* A join through an introduction: the introducer, the server's query address; asked again each second. */
PlatAddr g_join_via, g_join_target;
int g_join_intro, g_join_intro_n;
double g_join_intro_t;
/* The list's introductions answered: the server's query address, its introducer, its session address as seen. */
static struct {
    PlatAddr q, via, game;
} g_introduced[16];
static int g_introduced_n;
/* The Hosting Test of the network settings without a server: the two ports opened for the test only. */
int g_tsock[2] = {-1, -1};

int introduced_of(const PlatAddr *q, PlatAddr *via, PlatAddr *game) {
    int k;
    for (k = 0; k < g_introduced_n; k++) {
        if (addr_eq(&g_introduced[k].q, q)) {
            *via = g_introduced[k].via;
            *game = g_introduced[k].game;
            return 1;
        }
    }
    return 0;
}

void nat_send(int sock, const PlatAddr *to, const NetNat *m) {
    uint8_t pl[NET_PAYLOAD];
    int n = net_write_nat(pl, NET_PAYLOAD, m);
    if (n > 0) send_bare(sock, to, NET_NAT, pl, n);
}

/* A NAT message's address a (b 0) or b (b 1), with its family (protocol 10). */
void nat_put(NetNat *m, int b, const PlatAddr *a) {
    memcpy(b ? m->b_ip : m->a_ip, a->ip, 16);
    if (b) m->b_v6 = a->v6, m->b_port = a->port;
    else m->a_v6 = a->v6, m->a_port = a->port;
}

void nat_get(const NetNat *m, int b, PlatAddr *a) {
    memset(a, 0, sizeof(*a));
    a->v6 = b ? m->b_v6 : m->a_v6;
    memcpy(a->ip, b ? m->b_ip : m->a_ip, (size_t)(a->v6 ? 16 : 4));
    a->port = b ? m->b_port : m->a_port;
}

int addr_usable(const PlatAddr *a) {
    if (!a->port || na_zero(a)) return 0;
    return g_loop_only ? na_loopback(a) : na_public(a);
}

/* A port node that can be reached (it answered directly): kept as an introducer and a helper of the hosting test. */
void introducer_add(const PlatAddr *q) {
    int k;
    if (!addr_usable(q)) return;
    for (k = 0; k < g_introducer_n; k++) {
        if (addr_eq(&g_introducer[k], q)) return;
    }
    if (g_introducer_n < INTRO_KNOWN) g_introducer[g_introducer_n++] = *q;
}

static void find_introducer(const PlatAddr *q) {
    introducer_add(q);
}

static int my_query_port(void) {
    PlatAddr a;
    int s = g_qsock >= 0 ? g_qsock : g_tsock[1];
    return s >= 0 && plat_udp_local(s, &a) == 0 ? a.port : 0;
}

int my_game_port(void) {
    PlatAddr a;
    int s = g_role == NET_ROLE_HOST ? g_sock : g_tsock[0];
    return s >= 0 && plat_udp_local(s, &a) == 0 ? a.port : 0;
}

void net_host_ports(int *game, int *query) {
    int host = g_role == NET_ROLE_HOST;
    if (game) *game = host ? my_game_port() : 0;
    if (query) *query = host ? my_query_port() : 0;
}

/* The network settings' Hosting Test (APP_BUTTON_TESTFIREWALL, spec_multijoueur 3.3): as a server would be, the two ports
   opened (the router asked with ~Router Port), then reached from another port node; the game's three texts. */
void net_hosting_test(void) {
    int k, port = (int)net_option("Port Start", 34397), qport = (int)net_option("Query Port Start", 34297);
    if (g_reach == 1 || !plat_net_available()) return;
    if (g_role == NET_ROLE_HOST) {
        reach_start(1);
        return;
    }
    if (g_role != NET_ROLE_NONE) return;
    internet_start();
    for (k = 0; k < 2; k++) {
        PlatAddr at = g_bind;
        if (g_tsock[k] >= 0) plat_udp_close(g_tsock[k]);
        at.port = (unsigned short)(k ? qport : port);
        g_tsock[k] = plat_udp_open(&at, 0);
    }
    if (g_tsock[0] < 0 || g_tsock[1] < 0) {
        apps_set_message("Could not determine the status of your connection");
        net_say("net: hosting test: the ports %d and %d cannot be opened here (a server or another program has them)", port, qport);
        return;
    }
    if (port_on(PORT_ROUTER_PORT)) {
        unsigned short ports[2] = {(unsigned short)port, (unsigned short)qport};
        netgate_open(ports, g_test_gateway, v6_on(), g_test_gateway6, gate_log, thread_now_s());
        g_gate_asked = 1;
        g_gate_done = 0;
        g_reach_page = 1;
        return;
    }
    reach_start(1);
}

/* The hosting test begun: the two ports as the Internet should reach them (the router's mapping, else the same numbers:
   a forward made by hand), asked of up to three port nodes from a socket of its own (so that the probes find no way the
   test itself opened). */
void reach_start(int from_page) {
    PlatAddr any;
    NetGateResult gr;
    int k;
    memset(&any, 0, sizeof(any));
    if (g_loop_only) na_set_loopback(&any, 0);
    if (g_rsock < 0) g_rsock = plat_udp_open(&any, v6_on() ? PLAT_UDP_BOTH : 0);
    netgate_result(&gr);
    g_reach_port[0] = (unsigned short)(gr.state == NETGATE_OPEN ? gr.ext_port[0] : my_game_port());
    g_reach_port[1] = (unsigned short)(gr.state == NETGATE_OPEN ? gr.ext_port[1] : my_query_port());
    plat_random(&g_reach_nonce, sizeof(g_reach_nonce));
    g_reach = 1;
    g_reach_page = from_page;
    g_reach_acks = g_reach_got[0] = g_reach_got[1] = 0;
    g_reach_acks6 = g_reach_got6[0] = g_reach_got6[1] = g_reach_helpers6 = 0;
    g_reach6 = 1;
    g_reach_t0 = thread_now_s();
    g_reach_t = 0;
    g_reach_first_ack = 0;
    g_reach_helpers = 0;
    for (k = 0; k < g_introducer_n && g_reach_helpers < 4; k++) g_reach_helper[g_reach_helpers++] = g_introducer[k];
    if (!g_reach_helpers) netfind_find_introducers(thread_now_s());
    net_say("net: hosting test: UDP %u and %u to be reached from another Open-rFactor node (%d known)", g_reach_port[0], g_reach_port[1],
        g_reach_helpers);
}

/* Its outcome: the game's texts. */
static const char *reach_text(int st) {
    return st == 2 ? "Your connection should work with rFactor"
           : st == 3 ? "Please verify that your firewall is setup correctly"
                     : "Could not determine the status of your connection";
}

static void reach_done(int st) {
    NetGateResult gr;
    int k, st6, best;
    g_reach = st;
    netgate_result(&gr);
    net_say("net: hosting test: %s (game port %s, query port %s; %d node(s) answered)%s", reach_text(st), g_reach_got[0] ? "reached" : "not reached",
        g_reach_got[1] ? "reached" : "not reached", g_reach_acks,
        st == 4 ? ": no other Open-rFactor node could be asked" : "");
    /* IPv6's (its own ports: no NAT), from the IPv6 nodes asked; a firewall whose pinholes the router opened is taken at
       its word when no IPv6 node could be asked */
    st6 = g_reach_got6[0] && g_reach_got6[1] ? 2 : g_reach_acks6 ? 3 : 4;
    if (st6 == 4 && gr.state6 == NETGATE_OPEN) st6 = 2;
    g_reach6 = netfind_has_v6() ? st6 : 0;
    if (netfind_has_v6())
        net_say("net: ipv6: hosting test: %s (game port %s, query port %s; %d IPv6 node(s) answered)%s",
        reach_text(st6),
            g_reach_got6[0] ? "reached" : "not reached", g_reach_got6[1] ? "reached" : "not reached", g_reach_acks6,
            st6 == 2 && !g_reach_got6[0] ? ": the router opened its IPv6 firewall" : st6 == 4 ? ": no IPv6 node could be asked" : "");
    /* the page: the better of the two families (a client of either reaches the server directly then) */
    best = st == 2 || g_reach6 == 2 ? 2 : st == 3 || g_reach6 == 3 ? 3 : 4;
    if (g_reach_page) apps_set_message(reach_text(best));
    if (g_role != NET_ROLE_HOST) {
        /* the settings' test: its ports and its router's mapping given back */
        for (k = 0; k < 2; k++) {
            if (g_tsock[k] >= 0) plat_udp_close(g_tsock[k]);
            g_tsock[k] = -1;
        }
        netgate_close(thread_now_s());
        return;
    }
    /* A server that can be reached announces its router's ports (or its own, forwarded by hand) and introduces others; one
       that cannot keeps in touch with introducers, its query port announced as the DHT's nodes see it. With no other
       node to ask (the first server around), a router that opened the ports and is not itself behind another NAT is
       taken at its word. */
    if (st == 4 && gr.state == NETGATE_OPEN && !gr.double_nat) {
        net_say("net: hosting test: no other node to confirm it; the router opened the ports: this server taken as reachable");
        st = g_reach = 2;
    }
    if (st == 2) {
        netfind_announce(1, g_reach_port[1], gr.state == NETGATE_OPEN ? 0 : 1, 1, thread_now_s());
        if (gr.state == NETGATE_OPEN && gr.ext_port[0] != my_game_port()) g_public_port = gr.ext_port[0];
    } else {
        g_registered = 1;
        g_reg_t = 0;
        plat_random(&g_reg_id, sizeof(g_reg_id));
        netfind_find_introducers(thread_now_s());
    }
}

static void reach_frame(double now) {
    int k;
    if (g_reach != 1) return;
    if (!g_reach_helpers) {
        for (k = 0; k < g_introducer_n && g_reach_helpers < 4; k++) g_reach_helper[g_reach_helpers++] = g_introducer[k];
        if (!g_reach_helpers) {
            if (now - g_reach_t0 > 15.0) reach_done(4);
            return;
        }
    }
    if (g_reach_got[0] && g_reach_got[1] && (!g_reach_helpers6 || (g_reach_got6[0] && g_reach_got6[1]))) {
        reach_done(2);
        return;
    }
    if (g_reach_first_ack > 0 && now - g_reach_first_ack > 2.5) {
        reach_done(3);
        return;
    }
    if (now - g_reach_t0 > 15.0) {
        reach_done(g_reach_acks ? 3 : 4);
        return;
    }
    if (now - g_reach_t > 1.0) {
        NetNat m;
        g_reach_t = now;
        memset(&m, 0, sizeof(m));
        m.kind = NET_NAT_REACH_ASK;
        m.nonce = g_reach_nonce;
        g_reach_helpers6 = 0;
        for (k = 0; k < g_reach_helpers; k++) {
            /* an IPv6 node probes this machine's own ports (no NAT in IPv6), an IPv4 one the router's */
            int v6 = g_reach_helper[k].v6;
            m.port[0] = v6 ? (unsigned short)my_game_port() : g_reach_port[0];
            m.port[1] = v6 ? (unsigned short)my_query_port() : g_reach_port[1];
            g_reach_helpers6 += v6;
            if (m.port[0] >= 1025 && m.port[1] >= 1025) nat_send(g_rsock, &g_reach_helper[k], &m);
        }
    }
}

/* A server that cannot be reached: registered with up to three introducers from both its sockets every 20 s (a home
   router keeps a UDP way open about 30 s), so that they can tell it who asks for it. */
static void register_frame(double now) {
    NetNat m;
    int k;
    if (!g_registered || g_role != NET_ROLE_HOST) return;
    if (g_my_intro_n < 3) {
        for (k = 0; k < g_introducer_n && g_my_intro_n < 3; k++) {
            int j;
            for (j = 0; j < g_my_intro_n && !addr_eq(&g_my_intro[j], &g_introducer[k]); j++) {
            }
            if (j == g_my_intro_n) g_my_intro[g_my_intro_n++] = g_introducer[k];
        }
    }
    if (!g_my_intro_n || now - g_reg_t < 20.0) return;
    g_reg_t = now;
    memset(&m, 0, sizeof(m));
    m.kind = NET_NAT_REGISTER;
    m.id = g_reg_id;
    for (k = 0; k < g_my_intro_n; k++) {
        m.which = 0;
        nat_send(g_qsock, &g_my_intro[k], &m);
        m.which = 1;
        nat_send(g_sock, &g_my_intro[k], &m);
    }
}

/* The list's address that did not answer: asked through the introducers known (they tell the server, which opens its
   router's way towards this machine; then the query is sent again). 1 asked. */
static int intro_ask(int sock, int which, const PlatAddr *target) {
    NetNat m;
    int k;
    if (!g_introducer_n) return 0;
    memset(&m, 0, sizeof(m));
    m.kind = NET_NAT_INTRO_ASK;
    m.which = (uint8_t)which;
    plat_random(&m.nonce, sizeof(m.nonce));
    nat_put(&m, 0, target);
    for (k = 0; k < g_introducer_n && k < 4; k++) nat_send(sock, &g_introducer[k], &m);
    return 1;
}

/* NET_NAT_REACH_ASK, as a helper of another node's hosting test: the probes go to the asker's own address only
   (never another), one test per address every 5 s. r: the answer, its nonce set. */
static void nat_reach_ask(int sock, const PlatAddr *from, const NetNat *m, NetNat *r, double now) {
    static struct {
        PlatAddr host;
        double t;
    } last[32];
    static int at;
    PlatAddr to = *from;
    char a[64];
    int k;
    for (k = 0; k < 32; k++) {
        if (na_host_eq(&last[k].host, from) && now - last[k].t < 5.0) return;
    }
    last[at].host = *from;
    last[at].t = now;
    at = (at + 1) % 32;
    r->kind = NET_NAT_REACH_ACK;
    nat_send(sock, from, r);
    r->kind = NET_NAT_PROBE;
    for (k = 0; k < 2; k++) {
        to.port = m->port[k];
        nat_send(sock, &to, r);
    }
    na_host_text(from, a, sizeof(a));
    net_say("net: hosting test of another node: %s's UDP %u and %u probed", a, m->port[0], m->port[1]);
}

/* NET_NAT_REGISTER, as an introducer (a server that can be reached): the registrations kept 60 s, 64 at most. r: the
   answer, its nonce set. */
static void nat_register(int sock, const PlatAddr *from, const NetNat *m, NetNat *r, double now) {
    int free_k = -1, k;
    if (g_role != NET_ROLE_HOST || g_reach != 2) return;
    for (k = 0; k < g_reg_n; k++) {
        if (g_reg[k].id == m->id && na_host_eq(&g_reg[k].q, from)) break;
        if (free_k < 0 && now - g_reg[k].t > 60.0) free_k = k;
    }
    if (k == g_reg_n) {
        char a[64];
        if (free_k >= 0) k = free_k;
        else if (g_reg_n < REG_MAX) k = g_reg_n++;
        else return;
        memset(&g_reg[k], 0, sizeof(g_reg[k]));
        g_reg[k].id = m->id;
        na_host_text(from, a, sizeof(a));
        net_say("net: introducer: a server registered from %s", a);
    }
    if (m->which == 0) g_reg[k].q = *from;
    else g_reg[k].g = *from;
    g_reg[k].t = now;
    r->kind = NET_NAT_REGISTER_ACK;
    r->which = m->which;
    nat_put(r, 0, from);
    nat_send(sock, from, r);
}

/* NET_NAT_REGISTER_ACK: the session port as the introducer saw it, the one an introduced client joins. */
static void nat_register_ack(int sock, const PlatAddr *from, const NetNat *m) {
    static PlatAddr last_host;
    static unsigned short last_port;
    char a[64];
    if (!(g_role == NET_ROLE_HOST && m->which == 1 && sock == g_sock && m->a_port && m->a_port != g_seen_game_port)) return;
    /* two introducers that see the same socket under two ports: a NAT that gives a new port to each address
       (symmetric): no introduction can reach this server; said once, and it is no more announced */
    if (g_seen_game_port && !g_symmetric && (!na_host_eq(&last_host, from) || last_port != from->port)) {
        g_symmetric = 1;
        netfind_announce(0, 0, 0, 0, thread_now_s());
        net_say("net: this server's router gives another port to each address it sends to (a symmetric NAT): it cannot be reached from "
            "the Internet, even introduced; forward its ports by hand, or let another player host (players on the LAN still can)");
        apps_set_message("Your router changes the port for each address: this server cannot be reached from the Internet");
    }
    last_host = *from;
    last_port = from->port;
    g_seen_game_port = m->a_port;
    if (g_reach != 2) g_public_port = (unsigned short)(m->a_port != my_game_port() ? m->a_port : 0);
    if (!g_symmetric)
        na_host_text(from, a, sizeof(a)), net_say("net: introducer %s: this server's session port seen as %u", a, m->a_port);
}

/* NET_NAT_INTRO_ASK, as an introducer: a client asks to reach a server registered here (50 asks a second at most).
   r: the answers, their nonce set. */
static void nat_intro_ask(int sock, const PlatAddr *from, const NetNat *m, NetNat *r, double now) {
    PlatAddr target;
    char a[64], b[64];
    int k;
    if (g_role != NET_ROLE_HOST || g_reach != 2) return;
    if (now - g_intro_rate_t >= 1.0) g_intro_rate_t = now, g_intro_rate_n = 0;
    if (++g_intro_rate_n > 50) return;
    nat_get(m, 0, &target);
    for (k = 0; k < g_reg_n; k++) {
        if (now - g_reg[k].t <= 60.0 && addr_eq(&g_reg[k].q, &target)) break;
    }
    if (k == g_reg_n || (m->which == 1 && !g_reg[k].g.port)) {
        r->kind = NET_NAT_INTRO_NO;
        nat_send(sock, from, r);
        return;
    }
    /* the server told where to open its way; the asker told where the server is: addresses only, never traffic. Sent
       from the query socket, which the server's two registrations reached (its router lets only that address back in
       towards either of its sockets). */
    r->kind = NET_NAT_INTRO_PEER;
    r->which = m->which;
    nat_put(r, 0, from);
    nat_send(g_qsock, m->which ? &g_reg[k].g : &g_reg[k].q, r);
    r->kind = NET_NAT_INTRO_OK;
    nat_put(r, 0, &g_reg[k].q);
    nat_put(r, 1, &g_reg[k].g);
    nat_send(sock, from, r);
    na_host_text(from, a, sizeof(a));
    na_text(&target, b, sizeof(b));
    net_say("net: introducer: %s introduced to the server at %s (%s)", a, b,
        m->which ? "its session" : "its list");
}

/* NET_NAT_INTRO_PEER, from this server's introducer: three empty datagrams towards the client, from the socket it
   asked for. r: the datagrams, their nonce set. */
static void nat_intro_peer(const PlatAddr *from, const NetNat *m, NetNat *r) {
    PlatAddr to;
    char a[64];
    int known = 0, k;
    for (k = 0; k < g_my_intro_n; k++) known |= na_host_eq(&g_my_intro[k], from);
    if (!known || g_role != NET_ROLE_HOST) return;
    nat_get(m, 0, &to);
    if (!addr_usable(&to)) return;
    r->kind = NET_NAT_PUNCH;
    for (k = 0; k < 3; k++) nat_send(m->which ? g_sock : g_qsock, &to, r);
    na_text(&to, a, sizeof(a));
    net_say("net: introduced: the way opened towards %s (%s)", a, m->which ? "a join" : "a list");
}

/* NET_NAT_INTRO_OK, on the list's socket (which 0): the server's query port asked again at once, its introducer kept
   for the join. */
static void nat_intro_ok(int which, const PlatAddr *from, const NetNat *m) {
    PlatAddr q, g;
    char a[64], b[64];
    int k;
    nat_get(m, 0, &q);
    nat_get(m, 1, &g);
    if (!addr_usable(&q)) return;
    if (which != 0) return;
    for (k = 0; k < g_introduced_n && !addr_eq(&g_introduced[k].q, &q); k++) {
    }
    if (k == g_introduced_n && g_introduced_n < 16) g_introduced_n++;
    if (k < 16) {
        g_introduced[k].q = q;
        g_introduced[k].via = *from;
        g_introduced[k].game = g;
    }
    for (k = 0; k < g_lq_n; k++) {
        if (addr_eq(&g_lq[k].a, &q)) {
            g_lq[k].sent = 0;
            g_lq[k].tries = 0;
        }
    }
    na_text(&q, a, sizeof(a));
    na_host_text(from, b, sizeof(b));
    net_say("net: list: introduced to %s by %s", a, b);
}

/* A NET_NAT message on one of this machine's sockets (which: 0 the query or list socket, 1 the session's). */
void nat_in(int sock, int which, const PlatAddr *from, const uint8_t *p, int n) {
    NetNat m, r;
    double now = thread_now_s();
    if (!net_read_nat(p, n, &m)) {
        refused(__func__);
        return;
    }
    memset(&r, 0, sizeof(r));
    r.nonce = m.nonce;
    switch (m.kind) {
    case NET_NAT_REACH_ASK: nat_reach_ask(sock, from, &m, &r, now); return;
    case NET_NAT_REACH_ACK:
        /* this machine's hosting test: the helper's answer on the test's socket */
        if (g_reach == 1 && m.nonce == g_reach_nonce && sock == g_rsock) {
            if (from->v6) g_reach_acks6++;
            else g_reach_acks++;
            if (g_reach_first_ack <= 0) g_reach_first_ack = now;
        }
        return;
    case NET_NAT_PROBE:
        /* this machine's hosting test: the helper's probe reached the session's or the query's socket */
        if (g_reach == 1 && m.nonce == g_reach_nonce) {
            int *got = from->v6 ? g_reach_got6 : g_reach_got;
            if (sock == g_sock || (sock >= 0 && sock == g_tsock[0])) got[0] = 1;
            if (sock == g_qsock || (sock >= 0 && sock == g_tsock[1])) got[1] = 1;
        }
        return;
    case NET_NAT_REGISTER: nat_register(sock, from, &m, &r, now); return;
    case NET_NAT_REGISTER_ACK: nat_register_ack(sock, from, &m); return;
    case NET_NAT_INTRO_ASK: nat_intro_ask(sock, from, &m, &r, now); return;
    case NET_NAT_INTRO_PEER: nat_intro_peer(from, &m, &r); return;
    case NET_NAT_INTRO_OK: nat_intro_ok(which, from, &m); return;
    case NET_NAT_RDV_JOIN:
    case NET_NAT_RDV_OK:
        rdv_nat_in(sock, from, &m);
        return;
    case NET_NAT_INTRO_NO:
    case NET_NAT_PUNCH:
    default:
        return;
    }
}

/* The router asked at a server's opening (~Router Port, the creation page's box), then the hosting test. */
void gate_log(const char *line) {
    net_say("%s", line);
}

void ways_frame(double now) {
    int s;
    for (s = 0; s < 3; s++) {
        int sock = s == 0 ? g_rsock : g_tsock[s - 1];
        uint8_t d[1500];
        PlatAddr from;
        int n, guard;
        for (guard = 0; sock >= 0 && guard < 16 && (n = net_recv(sock, &from, d, sizeof(d))) > 0; guard++) {
            NetHeader h;
            int off = net_header_read(d, n, &h);
            if (off >= 0 && h.type == NET_NAT) nat_in(sock, 2, &from, d + off, h.len);
        }
    }
    netgate_frame(now);
    if ((g_role == NET_ROLE_HOST || g_tsock[0] >= 0) && g_gate_asked && !g_gate_done) {
        NetGateResult gr;
        netgate_result(&gr);
        if (gr.state != NETGATE_WORKING) {
            g_gate_done = 1;
            if (gr.state == NETGATE_OPEN && gr.double_nat) net_say("net: the router opened the ports, but it is behind another NAT: the hosting test decides");
            reach_start(g_role != NET_ROLE_HOST);
        }
    }
    reach_frame(now);
    register_frame(now);
    /* a join through an introduction: asked again each second while the join waits, five times */
    if (g_join_intro && g_join_state == NET_JOIN_TRYING && g_join_intro_n < 5 && now - g_join_intro_t > 1.0) {
        NetNat m;
        g_join_intro_t = now;
        g_join_intro_n++;
        memset(&m, 0, sizeof(m));
        m.kind = NET_NAT_INTRO_ASK;
        m.which = 1;
        nat_put(&m, 0, &g_join_target);
        nat_send(g_sock, &g_join_via, &m);
    }
    rdv_frame(now);
}

/* ---- the favourites (bookmarks.xml, spec_multijoueur 1.3, 3.2) ---- */

/* (The favourites' table: above, with the list that asks them.) The profile's bookmarks.xml read again (netproto.c's
   reader: at most 64 KiB and 64 favourites). Its password is not
   kept (the port never keeps a password: the game's file has one; the join page asks for it). */
int net_bookmarks_load(const char *profile_dir) {
    char path[PATH_CAP], *text;
    int fd, n;
    g_book_n = 0;
    if (!profile_dir || !profile_dir[0]) return 0;
    snprintf(path, sizeof(path), "%s/bookmarks.xml", profile_dir);
    fd = plat_open(path, PLAT_O_READ);
    if (fd < 0) return 0;
    text = xmalloc(65536);
    n = plat_read(fd, text, 65536);
    plat_close(fd);
    g_book_n = net_read_bookmarks(text, n, g_book, BOOK_MAX);
    free(text);
    return g_book_n;
}

int net_bookmark_count(void) {
    return g_book_n;
}

const char *net_bookmark_name(int i) {
    return i >= 0 && i < g_book_n ? g_book[i].name : "";
}

/* A favourite asked for its information: it comes into the server list (MatcherAddServer, its query port: the game
   port less 100, the port's rule for a server's two ports). */
void net_bookmark_query(int i) {
    char a[96];
    if (i < 0 || i >= g_book_n) return;
    snprintf(a, sizeof(a), strchr(g_book[i].ip, ':') ? "[%s]:%d" : "%s:%d", g_book[i].ip, g_book[i].port > 100 ? g_book[i].port - 100 : g_book[i].port);
    net_add_server(a);
}

static void book_text(char *out, size_t cap, const char *s) {
    size_t n = 0;
    for (; s && *s && n + 7 < cap; s++) {
        const char *ent = *s == '&' ? "&amp;" : *s == '<' ? "&lt;" : *s == '>' ? "&gt;" : 0;
        if (ent) {
            memcpy(out + n, ent, strlen(ent));
            n += strlen(ent);
        } else if ((unsigned char)*s >= 32) {
            out[n++] = *s;
        }
    }
    out[n] = 0;
}

/* The vote page's Bookmark (APP_BUTTON_MULTIPLAYER_BOOKMARK): the server this client joined added to the profile's
   bookmarks.xml (written whole, the game's lines), once. 1 written. */
int net_bookmark_add(void) {
    char path[PATH_CAP], ip[64], *out, name[2 * (NET_GAME_MAX + 1) * 3], comment[300];
    size_t cap = 2048 + (size_t)BOOK_MAX * 512, n = 0;
    int k, fd, ok;
    if (g_role != NET_ROLE_CLIENT || !g_profile_dir[0]) return 0;
    net_bookmarks_load(g_profile_dir);
    na_host_text(&g_srv.addr, ip, sizeof(ip));
    for (k = 0; k < g_book_n; k++) {
        if (strcmp(g_book[k].ip, ip) == 0 && g_book[k].port == g_srv.addr.port) return 0;
    }
    if (g_book_n >= BOOK_MAX) return 0;
    str_copy(g_book[g_book_n].name, sizeof(g_book[0].name), g_si.name);
    str_copy(g_book[g_book_n].ip, sizeof(g_book[0].ip), ip);
    g_book[g_book_n].port = g_srv.addr.port;
    g_book[g_book_n].comment[0] = 0;
    g_book_n++;
    out = xmalloc(cap);
    n += (size_t)snprintf(out + n, cap - n, "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<bookmarklist>\n");
    for (k = 0; k < g_book_n && n < cap; k++) {
        book_text(name, sizeof(name), g_book[k].name);
        book_text(comment, sizeof(comment), g_book[k].comment);
        n += (size_t)snprintf(out + n, cap - n,
                              "  <bookmark>\n    <name>%s</name>\n    <ip>%s</ip>\n    <port>%i</port>\n    <password></password>\n"
                              "    <comment>%s</comment>\n  </bookmark>\n",
                              name, g_book[k].ip, g_book[k].port, comment);
    }
    if (n < cap) n += (size_t)snprintf(out + n, cap - n, "</bookmarklist>\n");
    snprintf(path, sizeof(path), "%s/bookmarks.xml", g_profile_dir);
    fd = plat_open(path, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_TRUNC);
    ok = fd >= 0 && n < cap && plat_write(fd, out, n) == (int)n;
    if (fd >= 0) plat_close(fd);
    free(out);
    net_say("net: bookmark \"%s\" %s:%u %s", g_si.name, ip, g_srv.addr.port,
        ok ? "added to bookmarks.xml" : "NOT written");
    return ok;
}
