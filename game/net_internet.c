/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The multiplayer's ways through the Internet that need no list server (docs/MULTIPLAYER.md, "The list
   server"): the open servers that introduce a player to a server behind a router; the simulated routers of the
   tests; the favourites (bookmarks.xml). */

#include "net.h"

#include "apps.h"
#include "build_id.h"
#include "common.h"
#include "listclient.h"
#include "net_internal.h"
#include "netaddr.h"
#include "netgate.h"
#include "netmet.h"
#include "plat.h"
#include "port.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

NetBookmark g_book[BOOK_MAX];
int g_book_n;

/* ---- the simulated routers of the tests ---- */

/* A test run's simulated routers (tools/natsim.py, on the loopback): "mpnat=127.0.0.1:P" puts every datagram of this
   machine through the simulated NAT at P (its destination in a 6-byte prefix) and takes only what comes from it (the
   true sender in the prefix): the machine is behind it as behind a home router; "mpgateway=127.0.0.1:P" is the default
   gateway netgate.h asks (SSDP at P, PCP / NAT-PMP at P + 1). */
PlatAddr g_nat;
int g_nat_on;
char g_test_gateway[40], g_test_gateway6[64];
int g_test_router = -1, g_test_reach;

/* Every datagram of the session, the list, the list server and the hosting test goes out here: a test run sends nothing outside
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

/* ---- the open servers' introductions (hole punching), beside the list server ----
   A server behind a router that lets nobody in registers with up to three servers that anyone reaches (the list server
   names them): a player who knows one of those can have it told, without the list server. Addresses alone pass, and
   nobody is aimed at: a registration and a question hold only with a cookie given to the address they come from, and
   the server obeys only with its registration's secret. */

#define REG_MAX 64       /* the servers registered here, as an introducer */
#define REG_PERIOD 20.0  /* a home router keeps a UDP way open some 30 s */
#define REG_KEPT 60.0
#define COOKIE_PERIOD 60.0
#define INTRO_KNOWN 16
static struct {
    uint8_t sid[8], secret[8];
    PlatAddr q, g;
    double t;
} g_reg[REG_MAX];
int g_reg_n;
/* A server that cannot be reached: its introducers and its registration. */
static PlatAddr g_my_intro[NET_INTRO_MAX];
int g_my_intro_n, g_registered;
static uint8_t g_reg_secret[8];
static double g_reg_t;
/* The introducers known (the list's open servers) and the list's introductions. */
static PlatAddr g_introducer[INTRO_KNOWN];
static int g_introducer_n;
static double g_intro_rate_t;
static int g_intro_rate_n;
/* A join through introductions: the introducers, the server's query address and its name; asked again each second. */
PlatAddr g_join_via[NET_INTRO_MAX], g_join_target;
int g_join_via_n, g_join_intro_n;
ListWho g_join_target_who;
double g_join_intro_t;
/* The list's introductions answered: the server's query address, its introducer, its session address as seen. */
static struct {
    PlatAddr q, via, game;
} g_introduced[INTRO_KNOWN];
static int g_introduced_n;
/* The Hosting Test of the network settings without a server: the two ports opened for the test only. */
int g_tsock[2] = {-1, -1};

int introduced_of(const PlatAddr *q, PlatAddr *via, PlatAddr *game) {
    int k;
    for (k = 0; k < g_introduced_n; k++) {
        if (!addr_eq(&g_introduced[k].q, q)) continue;
        *via = g_introduced[k].via;
        *game = g_introduced[k].game;
        return 1;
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

static int addr_among(const PlatAddr *a, const PlatAddr *list, int n) {
    int k;
    for (k = 0; k < n; k++) {
        if (addr_eq(&list[k], a)) return 1;
    }
    return 0;
}

/* A server that can be reached (it answered directly): kept as an introducer. */
void introducer_add(const PlatAddr *q) {
    if (addr_usable(q) && g_introducer_n < INTRO_KNOWN && !addr_among(q, g_introducer, g_introducer_n)) g_introducer[g_introducer_n++] = *q;
}

/* An introducer the list server names to this server. */
void intro_mine(const PlatAddr *q) {
    if (addr_usable(q) && g_my_intro_n < NET_INTRO_MAX && !addr_among(q, g_my_intro, g_my_intro_n)) g_my_intro[g_my_intro_n++] = *q;
}

/* The introducers told to a driver who joins: they can bring him back. */
void intro_tell(NetSession *s) {
    int k;
    s->intro_n = (uint8_t)(g_registered ? g_my_intro_n : 0);
    for (k = 0; k < s->intro_n; k++) {
        s->intro[k].v6 = g_my_intro[k].v6;
        memcpy(s->intro[k].ip, g_my_intro[k].ip, sizeof(s->intro[k].ip));
        s->intro[k].port = g_my_intro[k].port;
    }
}

/* This server cannot be reached: registered with its introducers from now on. */
void intro_register(void) {
    if (!g_registered) plat_random(g_reg_secret, sizeof(g_reg_secret));
    g_registered = 1;
    g_reg_t = 0;
}

static void register_with(const PlatAddr *introducer, int which, const uint8_t cookie[8]) {
    NetNat m;
    memset(&m, 0, sizeof(m));
    m.kind = NET_NAT_REGISTER;
    m.which = (uint8_t)which;
    memcpy(m.sid, g_sid, 8);
    memcpy(m.secret, g_reg_secret, 8);
    if (cookie) memcpy(m.cookie, cookie, 8);
    nat_send(which ? g_sock : g_qsock, introducer, &m);
}

static void register_frame(double now) {
    int k;
    if (!g_registered || g_role != NET_ROLE_HOST || !g_my_intro_n || now - g_reg_t < REG_PERIOD) return;
    g_reg_t = now;
    for (k = 0; k < g_my_intro_n; k++) {
        register_with(&g_my_intro[k], 0, 0);
        register_with(&g_my_intro[k], 1, 0);
    }
}

static void intro_question(NetNat *m, int which, const PlatAddr *target, const ListWho *who) {
    memset(m, 0, sizeof(*m));
    m->kind = NET_NAT_INTRO_ASK;
    m->which = (uint8_t)which;
    if (who) memcpy(m->sid, who->sid, 8);
    plat_random(&m->nonce, sizeof(m->nonce));
    nat_put(m, 0, target);
}

/* A server of the list that did not answer: the open servers known asked to tell it (it opens its router's way towards
   this machine; then the query is sent again). 1 asked. */
int intro_ask(int sock, int which, const PlatAddr *target, const ListWho *who) {
    NetNat m;
    int k;
    intro_question(&m, which, target, who);
    for (k = 0; k < g_introducer_n && k < 4; k++) nat_send(sock, &g_introducer[k], &m);
    return g_introducer_n > 0;
}

/* A join through introductions: asked again each second while the join waits. */
static void join_intro_frame(double now) {
    NetNat m;
    int k;
    if (!g_join_via_n || g_join_state != NET_JOIN_TRYING || g_join_intro_n >= 8 || now - g_join_intro_t < 1.0) return;
    g_join_intro_t = now;
    g_join_intro_n++;
    intro_question(&m, 1, &g_join_target, &g_join_target_who);
    for (k = 0; k < g_join_via_n; k++) nat_send(g_sock, &g_join_via[k], &m);
}

/* The cookie of an address, as an introducer: nothing is kept for it. 1: this message holds the right one; else the
   asker is given one and asks again. */
static int nat_cookie_good(int sock, const PlatAddr *from, const NetNat *m) {
    static const uint8_t k_use[16] = "introductions";
    long minute = (long)(thread_now_s() / COOKIE_PERIOD);
    uint8_t want[16];
    NetNat r = *m;
    int ago;
    for (ago = 1; ago >= 0; ago--) {
        cookie_of(from, k_use, minute - ago, want);
        if (memcmp(want, m->cookie, 8) == 0) return 1;
    }
    r.kind = NET_NAT_COOKIE;
    r.again = m->kind;
    memcpy(r.cookie, want, 8);
    nat_send(sock, from, &r);
    return 0;
}

/* NET_NAT_COOKIE: an introducer's, the question sent again with it. */
static void nat_cookie_in(int sock, int which, const PlatAddr *from, const NetNat *m) {
    NetNat r = *m;
    if (m->again == NET_NAT_REGISTER && g_registered && which < 2 && addr_among(from, g_my_intro, g_my_intro_n)) {
        register_with(from, which, m->cookie);
    } else if (m->again == NET_NAT_INTRO_ASK &&
               (addr_among(from, g_introducer, g_introducer_n) || addr_among(from, g_join_via, g_join_via_n))) {
        r.kind = NET_NAT_INTRO_ASK;
        r.again = 0;
        nat_send(sock, from, &r);
    }
}

/* NET_NAT_REGISTER, as an introducer (a server that can be reached): REG_MAX at most, each kept a minute. */
static void nat_register(int sock, const PlatAddr *from, const NetNat *m, double now) {
    int free_k = -1, k;
    char a[64];
    NetNat r;
    if (g_role != NET_ROLE_HOST || g_reach != 2 || !sid_set(m->sid) || !nat_cookie_good(sock, from, m)) return;
    for (k = 0; k < g_reg_n; k++) {
        if (memcmp(g_reg[k].sid, m->sid, 8) == 0 && memcmp(g_reg[k].secret, m->secret, 8) == 0) break;
        if (free_k < 0 && now - g_reg[k].t > REG_KEPT) free_k = k;
    }
    if (k == g_reg_n) {
        if (free_k >= 0) k = free_k;
        else if (g_reg_n < REG_MAX) k = g_reg_n++;
        else return;
        memset(&g_reg[k], 0, sizeof(g_reg[k]));
        memcpy(g_reg[k].sid, m->sid, 8);
        memcpy(g_reg[k].secret, m->secret, 8);
        na_host_text(from, a, sizeof(a));
        net_say("net: introducer: a server registered from %s", a);
    }
    if (m->which == 0) g_reg[k].q = *from;
    else g_reg[k].g = *from;
    g_reg[k].t = now;
    memset(&r, 0, sizeof(r));
    r.kind = NET_NAT_REGISTER_ACK;
    r.which = m->which;
    nat_put(&r, 0, from);
    nat_send(sock, from, &r);
}

/* NET_NAT_REGISTER_ACK: the session's socket as the introducer saw it: under another port than the list server did, the
   router gives a new one to each address it sends to. */
static void nat_register_ack(int sock, const PlatAddr *from, const NetNat *m) {
    PlatAddr seen[2], told;
    char a[64];
    nat_get(m, 0, &told);
    if (g_role != NET_ROLE_HOST || m->which != 1 || sock != g_sock || !addr_among(from, g_my_intro, g_my_intro_n)) return;
    if (told.v6 || !listclient_seen(LC_SESSION, 0, seen, 2) || !na_host_eq(&seen[0], &told) || seen[0].port == told.port) return;
    na_host_text(from, a, sizeof(a));
    net_say("net: introducer %s sees this server's session port as %u, the list server as %u", a, told.port, seen[0].port);
    rdv_symmetric();
}

/* NET_NAT_INTRO_ASK, as an introducer: a client asks to reach a server registered here (50 a second at most), named by
   its identifier or, without one, by its query address. */
static void nat_intro_ask(int sock, const PlatAddr *from, const NetNat *m, double now) {
    PlatAddr target;
    NetNat r;
    char a[64];
    int k, named = sid_set(m->sid);
    if (g_role != NET_ROLE_HOST || g_reach != 2) return;
    if (now - g_intro_rate_t >= 1.0) g_intro_rate_t = now, g_intro_rate_n = 0;
    if (++g_intro_rate_n > 50 || !nat_cookie_good(sock, from, m)) return;
    nat_get(m, 0, &target);
    for (k = 0; k < g_reg_n; k++) {
        if (now - g_reg[k].t <= REG_KEPT && (named ? memcmp(g_reg[k].sid, m->sid, 8) == 0 : addr_eq(&g_reg[k].q, &target))) break;
    }
    memset(&r, 0, sizeof(r));
    r.nonce = m->nonce;
    if (k == g_reg_n || !g_reg[k].q.port || (m->which == 1 && !g_reg[k].g.port)) {
        r.kind = NET_NAT_INTRO_NO;
        nat_send(sock, from, &r);
        return;
    }
    /* the server told where to open its way; the asker told where the server is: addresses only, never traffic. Sent
       from the query socket, which the server's two registrations reached (its router lets only that address back in
       towards either of its sockets). */
    r.kind = NET_NAT_INTRO_PEER;
    r.which = m->which;
    memcpy(r.secret, g_reg[k].secret, 8);
    nat_put(&r, 0, from);
    nat_send(g_qsock, m->which ? &g_reg[k].g : &g_reg[k].q, &r);
    memset(r.secret, 0, 8);
    r.kind = NET_NAT_INTRO_OK;
    memcpy(r.sid, m->sid, 8);
    nat_put(&r, 0, named ? &target : &g_reg[k].q);
    nat_put(&r, 1, &g_reg[k].g);
    nat_send(sock, from, &r);
    na_host_text(from, a, sizeof(a));
    net_say("net: introducer: %s introduced to a server registered here (%s)", a, m->which ? "its session" : "its list");
}

/* NET_NAT_INTRO_PEER, from this server's introducer: the socket asked for sends towards the client. */
static void nat_intro_peer(const PlatAddr *from, const NetNat *m, double now) {
    PlatAddr to;
    char a[64];
    if (g_role != NET_ROLE_HOST || !g_registered || !addr_among(from, g_my_intro, g_my_intro_n)) return;
    if (memcmp(m->secret, g_reg_secret, 8) != 0) return;
    nat_get(m, 0, &to);
    if (!rdv_target(&to, m->which, now)) return;
    addr_text(&to, a, sizeof(a));
    net_say("net: introduced: the way opened towards %s (%s)", a, m->which ? "a join" : "a list");
}

/* NET_NAT_INTRO_OK: on the list's socket (which 0), the server's query port asked again at once, its introducer kept
   for the join; on the session's, its session's address. */
static void nat_intro_ok(int which, const PlatAddr *from, const NetNat *m) {
    PlatAddr q, g;
    char a[64], b[64];
    int k;
    nat_get(m, 0, &q);
    nat_get(m, 1, &g);
    if (!addr_usable(&q) || !(addr_among(from, g_introducer, g_introducer_n) || addr_among(from, g_join_via, g_join_via_n))) return;
    if (which == 1) {
        rdv_answered(&g, "an introducer");
        return;
    }
    if (which != 0) return;
    for (k = 0; k < g_introduced_n && !addr_eq(&g_introduced[k].q, &q); k++) {
    }
    if (k == g_introduced_n && g_introduced_n < INTRO_KNOWN) g_introduced_n++;
    if (k < INTRO_KNOWN) {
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
    addr_text(&q, a, sizeof(a));
    na_host_text(from, b, sizeof(b));
    net_say("net: list: introduced to %s by %s", a, b);
}

/* A NET_NAT message on one of this machine's sockets (which: 0 the query or list socket, 1 the session's). */
void nat_in(int sock, int which, const PlatAddr *from, const uint8_t *p, int n) {
    NetNat m;
    double now = thread_now_s();
    if (!net_read_nat(p, n, &m)) {
        refused(__func__);
        return;
    }
    switch (m.kind) {
    case NET_NAT_COOKIE: nat_cookie_in(sock, which, from, &m); return;
    case NET_NAT_REGISTER: nat_register(sock, from, &m, now); return;
    case NET_NAT_REGISTER_ACK: nat_register_ack(sock, from, &m); return;
    case NET_NAT_INTRO_ASK: nat_intro_ask(sock, from, &m, now); return;
    case NET_NAT_INTRO_PEER: nat_intro_peer(from, &m, now); return;
    case NET_NAT_INTRO_OK: nat_intro_ok(which, from, &m); return;
    case NET_NAT_RDV_JOIN:
    case NET_NAT_RDV_OK:
        rdv_nat_in(sock, from, &m);
        return;
    default: /* (INTRO_NO, PUNCH: nothing to do, their coming opened the way) */
        return;
    }
}

void introductions_frame(double now) {
    register_frame(now);
    join_intro_frame(now);
}

/* This server closes, or the join is over. */
void introductions_over(void) {
    g_registered = g_my_intro_n = g_reg_n = 0;
    g_join_via_n = 0;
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
